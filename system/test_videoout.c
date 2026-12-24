// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/videoout.c against research/libSceVideoOut-spec.md: the
 * port's open, its checks and their answers. Run by `make -C system check`. Exit 0 = every
 * expectation held and the control failed as it must.
 *
 * On the virtual clock (libs/vclock.c, built with ARIEL_VCLOCK; tools/README.md, "The virtual
 * clock"): every time read, sleep and poll of this file, of the fake display's ops and of the
 * libraries goes through libs/clock_seam.h, so the time bounds judge the logic in virtual time and a
 * host scheduler stall changes nothing (stall_checks(): a real 300 ms stall of the flip worker
 * leaves the log byte-identical; make check runs the test twice and diffs the logs). A change to
 * the fake display with the move (S3, 2026-12-02): its page flip's event lands at the next 60 Hz
 * vblank after the commit, no longer at once. On the virtual clock an event at once costs no time,
 * so the loops that flip until a time (wedge, late back, ebusy wedge) never reached it: a livelock
 * at one virtual instant (on the host's clock each flip had cost microseconds). The process time, its
 * counter (CLK_VTSC_HZ) and the TSC are the virtual clock. videoout.c's g_lock and g_held_mu,
 * kernel_equeue.c's g_reg and each queue's mutex are watched (a park holding one aborts). Real
 * timing is judged on the board only. Real I/O stays real (the perf CSV, the frame dump).
 */
#define _GNU_SOURCE             /* memfd_create */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <drm_fourcc.h>
#include <xf86drm.h>

#include "process.h"
#include "ariel/display.h"
#include "libs/frame_ring.h"
#include "libs/clock_seam.h"

#ifndef ARIEL_VCLOCK
#error "test_videoout runs on the virtual clock: built with ARIEL_VCLOCK and libs/vclock.c (system/Makefile)"
#endif

struct ariel_process g_ariel;

/* the test's hooks under ARIEL_VCLOCK (videoout.c, kernel_equeue.c): the libraries' mutexes watched
 * by the virtual clock (a park holding one aborts at the park, not as "stuck" 30 s later) */
void ariel_videoout_vclock_watch(void);
void ariel_equeue_vclock_watch(uint64_t eq);
int sceKernelCreateEqueue(uint64_t *out, const char *name);
/* a queue created and its mutex watched */
static int create_eq(uint64_t *eq, const char *name)
{
	int r = sceKernelCreateEqueue(eq, name);
	if (!r)
		ariel_equeue_vclock_watch(*eq);
	return r;
}

/* every child of the test: its clock goes on from the parent's (vclock.c's fork rule), its watchdog
 * from its first park; a child blocked for real before any park (no watchdog yet) is ended by this
 * real-time backstop (SIGALRM: no result, the parent counts it bad). The longest child takes well
 * under a second of real time on the virtual clock. In practice the parent fails first: blocked in
 * read() / waitpid() it holds the baton, so its own watchdog aborts it as "stuck" after 30 real
 * seconds (naming the parent, not the hung child); the alarm then only ends the orphaned child */
#define CHILD_BACKSTOP_S 60u
static pid_t child_fork(void)
{
	pid_t p = fork();
	if (p == 0)
		alarm(CHILD_BACKSTOP_S);
	return p;
}

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

int sceVideoOutOpen(int user_id, int bus_type, int index, const void *param);
int ariel_videoout_is_open(int handle);
int sceVideoOutGetOutputStatus(int handle, void *status);
int sceVideoOutAllowOutputResolutionWqhdDetection(int handle);
void ariel_videoout_set_output(unsigned w, unsigned h, unsigned hz);
int sceVideoOutAddFlipEvent(uint64_t eq, int handle, void *udata);
int sceVideoOutDeleteFlipEvent(uint64_t eq, int handle);
int sceVideoOutVrrPegToFixedRate(int handle, uint64_t a, uint64_t b);
int sceVideoOutVrrUnpegFromFixedRate(int handle);
int sceVideoOutGetEventId(const struct ariel_kevent *ev);
int sceVideoOutSubmitFlip(int handle, int index, int mode, int64_t arg);
int sceVideoOutConfigureOutput(int handle, uint64_t mode, const uint32_t *o, void *rp, uint64_t r);
void sceVideoOutSetBufferAttribute2(void *a, uint64_t pf, uint32_t tiling, uint32_t w, uint32_t h, uint64_t opt,
				    uint32_t dcc, uint64_t clear);
int sceVideoOutRegisterBuffers2(int handle, int set, int start, const void *b, int n, const void *a, int category,
				void *option);
static int register_status(int category, uint32_t dcc)
{
	uint8_t a[80];
	const void *b[4] = { (void *)0x1000, NULL, NULL, NULL };
	sceVideoOutSetBufferAttribute2(a, 0x8000000000000000ull, 0, 1920, 1080, 0, dcc, 0);
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0)
		_exit(sceVideoOutRegisterBuffers2(1, 3, 12, b, 1, a, category, NULL) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
/* the process clocks on the virtual clock (clock_seam.h): time in us; the counter is the virtual
 * time-stamp counter at CLK_VTSC_HZ, so the vblank status's process time, counter and TSC are one
 * clock read three ways */
static uint64_t mono_ns(void)
{
	return clk_now_ns();
}
uint64_t sceKernelGetProcessTime(void) { return clk_now_ns() / 1000u; }
uint64_t sceKernelGetProcessTimeCounter(void) { return clk_tsc(); }
uint64_t sceKernelGetProcessTimeCounterFrequency(void) { return CLK_VTSC_HZ; }
static double now_ms(void)
{
	return (double)clk_now_ns() / 1e6;
}

/* lot 5 (research/libSceVideoOut-spec.md, "Lot 5") */
int sceVideoOutInitializeOutputOptions(uint32_t *options);
int sceVideoOutColorSettingsSetGamma_(void *s, float gamma, uint32_t size);
int sceVideoOutAdjustColor_(int handle, const void *s, uint32_t size);
int sceVideoOutAddVblankEvent(uint64_t eq, int handle, void *udata);
int sceVideoOutGetVblankStatus(int handle, void *status);
int sceVideoOutSubmitChangeBufferAttribute2(int handle, int set, const void *a, void *option);
static uint8_t g_lot5_attr[80];
/* the exit status of lot 5's call `which` in a child (7 = the run stopped) */
static int lot5_status(int which)
{
	uint8_t cs[16] = { 0 }, a[80], vs[40];
	memcpy(a, g_lot5_attr, sizeof a);
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0) {
		int r = 0;
		switch (which) {
		case 0: r = sceVideoOutColorSettingsSetGamma_(cs, 1.0f, 15); break;
		case 1: r = sceVideoOutColorSettingsSetGamma_(cs, 2.5f, 16); break;
		case 2: r = sceVideoOutColorSettingsSetGamma_(cs, __builtin_nanf(""), 16); break;
		case 3: r = sceVideoOutColorSettingsSetGamma_(NULL, 1.0f, 16); break;
		case 4: r = sceVideoOutAdjustColor_(3, cs, 16); break;
		case 5: r = sceVideoOutAdjustColor_(1, cs, 8); break;
		case 6: r = sceVideoOutGetVblankStatus(1, NULL); break;
		case 7: r = sceVideoOutGetVblankStatus(3, vs); break;
		case 8: r = sceVideoOutSubmitChangeBufferAttribute2(1, 2, a, NULL); break;      /* set 2 not registered */
		case 9: r = sceVideoOutSubmitChangeBufferAttribute2(1, 0, a, (void *)8); break; /* an option */
		case 10: r = sceVideoOutSubmitChangeBufferAttribute2(1, 0, NULL, NULL); break;
		case 11: a[12] ^= 1; r = sceVideoOutSubmitChangeBufferAttribute2(1, 0, a, NULL); break; /* width */
		case 12: a[40] = 1; r = sceVideoOutSubmitChangeBufferAttribute2(1, 0, a, NULL); break;  /* clear colour, uncompressed */
		case 13: r = sceVideoOutSubmitChangeBufferAttribute2(3, 0, a, NULL); break;
		case 14: r = sceVideoOutAddVblankEvent(0x777, 1, NULL); break;
		}
		_exit(r == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int submit_status(int index, int mode)
{
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0)
		_exit(sceVideoOutSubmitFlip(1, index, mode, 0) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
int sceVideoOutGetResolutionStatus(int handle, void *status);
int ariel_videoout_nonblack(const void *data, uint32_t width, uint32_t height, uint32_t pitch, uint64_t pf);
int ariel_videoout_sample(const void *data, uint32_t width, uint32_t height, uint32_t pitch, uint64_t pf,
			  uint64_t *sig);
uint32_t ariel_videoout_drm_format(uint64_t pixel_format);
/* the red channel of a little-endian 32-bit pixel as the plane reads it in `fourcc` (drm_fourcc.h:
 * XBGR8888 = [31:0] x:B:G:R, XRGB8888 = [31:0] x:R:G:B 8:8:8:8; XBGR2101010 = x:B:G:R,
 * XRGB2101010 = x:R:G:B 2:10:10:10); 0xffff for another format */
static unsigned plane_red(uint32_t fourcc, uint32_t word)
{
	if (fourcc == DRM_FORMAT_XBGR8888)
		return word & 0xffu;
	if (fourcc == DRM_FORMAT_XRGB8888)
		return (word >> 16) & 0xffu;
	if (fourcc == DRM_FORMAT_XBGR2101010)
		return word & 0x3ffu;
	if (fourcc == DRM_FORMAT_XRGB2101010)
		return (word >> 20) & 0x3ffu;
	return 0xffffu;
}
int ariel_videoout_frame_dump(const char *dir, const char *name, const void *data, uint32_t w, uint32_t h,
			      bool tiled, uint32_t pitch_px, uint64_t pf, uint64_t ms);
void ariel_videoout_dump_setup(const char *at, unsigned burst);
bool ariel_videoout_dump_burst_on(void);
int ariel_videoout_dump_due(uint64_t ms, char *name, size_t len);
int sceVideoOutWaitVblank(int handle);
int sceVideoOutUnregisterBuffers(int handle, int set);
int sceVideoOutClose(int handle);
static int fork_status(int which, int arg)
{
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0) {
		int r = which == 0 ? sceVideoOutWaitVblank(arg) : which == 1 ? sceVideoOutUnregisterBuffers(1, arg)
									   : sceVideoOutClose(arg);
		_exit(r == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int vblank_stops(int handle) { return fork_status(0, handle); }
static int unregister_stops(int set) { return fork_status(1, set); }
static int close_stops(int handle) { return fork_status(2, handle); }
int sceVideoOutSetFlipRate(int handle, int rate);
int ariel_videoout_flip_rate(int handle);
void ariel_videoout_flip_rate_cap_word(const _Atomic uint32_t *w);
void ariel_videoout_flip_rate_cap_option(int n);
int sceVideoOutIsFlipPending(int handle);
int sceVideoOutGetFlipStatus(int handle, void *status);
int sceVideoOutIsOutputSupported(int handle, uint64_t mode, const uint32_t *options, void *rp, uint64_t r);
void ariel_videoout_flip_done(int handle, int64_t flip_arg);
int sceKernelWaitEqueue(uint64_t eq, struct ariel_kevent *ev, int num, int *out, const unsigned *timo);

static int addflip_status(uint64_t eq)
{
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0)
		_exit(sceVideoOutAddFlipEvent(eq, 1, NULL) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int status_status(int handle, void *status)
{
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0)
		_exit(sceVideoOutGetOutputStatus(handle, status) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

#define E_VALUE ((int)0x80290001u)
#define E_BUSY  ((int)0x80290009u)

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

/* the exit status of an open in a child (7 = the run stopped) */
static int open_status(int user, int bus, int index, const void *param)
{
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0)
		_exit(sceVideoOutOpen(user, bus, index, param) > 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* an open of the headset bus (0x20) in a child: 0 when it answered INVALID_VALUE, 1 for any other
 * answer, 7 when the run stopped */
static int hmd2_status(int user, const void *param)
{
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0)
		_exit(sceVideoOutOpen(user, 0x20, 0, param) == E_VALUE ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* a DCC registration (category 1, tiled, with metadata) in a child, set 3 slot 12: 0 taken, 7 the
 * run stopped */
static int register_dcc_status(uint32_t dcc)
{
	uint8_t a[80];
	const void *b[4] = { (void *)0x1000, (void *)0x2000, NULL, NULL };
	sceVideoOutSetBufferAttribute2(a, 0x8000000022000000ull, 0, 1920, 1080, 0, dcc, 0);
	fflush(stdout);
	pid_t p = child_fork();
	if (p == 0)
		_exit(sceVideoOutRegisterBuffers2(1, 3, 12, b, 1, a, 1, NULL) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the screen path (ariel-run --display) is not run here: no direct memory */
int ariel_direct_bo_at(uint64_t va, uint64_t len, void *bo, uint64_t *offset) { return -1; }
int ariel_direct_to_vram(uint64_t va, uint64_t len) { return -1; }

/* ---- the screen going away and back (sdk/PROPOSAL-display-hotplug.md A), on a fake display ----
 * The flip worker's screen ops replaced: a page flip's event comes only while g_f.events is 1, the
 * connector reads g_f.conn, a uevent is g_f.uevent. The layout of videoout.c's struct vo_screen_ops. */
struct vo_screen_ops {
	int (*modeset)(struct ariel_display *ds, unsigned buffer);
	int (*flip)(struct ariel_display *ds, unsigned buffer, uint64_t user, int timeout_ms);
	int (*dispatch)(struct ariel_display *ds, int timeout_ms);
	int (*connected)(struct ariel_display *ds);
	int (*hotplug_read)(struct ariel_display *ds);
	int (*lease_held)(struct ariel_display *ds);
};
void ariel_videoout_screen_fake(const struct vo_screen_ops *ops, unsigned nfb, int bound_ms);
void ariel_videoout_screen_away(unsigned *times, unsigned *backs, int *away);
int ariel_videoout_buffer_busy(int handle, int index);
void ariel_videoout_turn_lines(unsigned *turn, unsigned *late);
void ariel_videoout_hold_flips(int handle, int hold);
int ariel_videoout_flip_vblanks(int handle, int64_t arg, uint64_t *submitted_k, uint64_t *shown_k);
unsigned ariel_videoout_frames(struct ariel_frame_rec *out, unsigned max);
void ariel_videoout_frame_clock_cpu(int on);
void ariel_videoout_frame_gpu_late(int on);
int ariel_videoout_submit_flip_gpu(int handle, int index, int mode, int64_t arg, uint32_t gpu_ns, uint32_t extra_ns,
				   uint32_t gpu_flags);
void ariel_videoout_gpu_source(int (*take)(uint32_t *gpu_ns, uint32_t *extra_ns));
static struct {
	_Atomic int events, conn, uevent, modesets, flips;
	_Atomic int firsts;                 /* the flips made with nothing shown: the display's first commits */
	_Atomic int modeset_ms;             /* the fake modeset's own time */
	/* a wedged commit (its event never came): every flip answers EBUSY at its deadline until the
	 * blocking modeset clears it (and the screen answers again); modeset_fail: the modeset refused
	 * (EINVAL); in_modeset: the modeset running, other_calls: the other ops called meanwhile;
	 * flip_calls: every call of the flip op */
	_Atomic int wedged, modeset_fail, in_modeset, other_calls, flip_calls;
	/* late_ms: a first commit's event (a return's) comes only that long after the commit */
	_Atomic int late_ms, late_this, slow_ms;       /* slow_ms: every flip's event that late */
	double late_at;
	uint64_t commit_ns;                 /* the last page flip's commit (virtual ns) */
	_Atomic int ebusy, flip_timeout;    /* ebusy: the SDK's flip answers -EBUSY at its deadline */
	/* stall_ms: the next flip op call first stalls that long, for real outside the seam (a raw
	 * nanosleep syscall: the host scheduler's stall) or, stall_seam, through the seam (the control) */
	_Atomic int stall_ms, stall_seam;
	_Atomic int enoent, lease_gone;     /* the atomic flip refused with ENOENT; the lease empty */
	/* the flip events' scripted vblank count and time: event e (from 1) advances the count by 3
	 * when long_every divides e - long_off (e above long_off), else by 1; its time is
	 * vb0 + count * 16.666667 ms */
	unsigned evn, long_every, long_off;
	uint32_t seq;
	uint64_t vb0;
} g_f;
#define F_PERIOD_NS 16666667ull
static int f_modeset(struct ariel_display *ds, unsigned b)
{
	g_f.modesets++;
	g_f.in_modeset = 1;
	if (g_f.modeset_ms)     /* a blocking modeset that holds the caller (the failing first run's) */
		clk_sleep_us((useconds_t)g_f.modeset_ms * 1000u);
	g_f.in_modeset = 0;
	if (g_f.modeset_fail) {
		errno = EINVAL;
		return -1;
	}
	if (g_f.wedged) {       /* the blocking commit gets past the wedged one (the kernel's 10 s waits) */
		g_f.wedged = 0;
		g_f.events = 1;
	}
	ds->shown = (int)b;
	return 0;
}
static void f_other(void)
{
	if (g_f.in_modeset)
		g_f.other_calls++;
}
static int f_flip(struct ariel_display *ds, unsigned b, uint64_t user, int timeout_ms)
{
	(void)user;
	f_other();
	g_f.flip_calls++;
	g_f.flip_timeout = timeout_ms;
	int stall = __atomic_exchange_n(&g_f.stall_ms, 0, __ATOMIC_SEQ_CST);
	if (stall && g_f.stall_seam) {
		clk_sleep_us((useconds_t)stall * 1000u);
	} else if (stall) {
		struct timespec ts = { stall / 1000, (long)(stall % 1000) * 1000000L };
		while (syscall(SYS_nanosleep, &ts, &ts) && errno == EINTR)
			;
	}
	if (g_f.ebusy || g_f.wedged) {
		/* ariel_display_flip() with the kernel answering EBUSY: the whole timeout, then -EBUSY */
		clk_sleep_us((useconds_t)timeout_ms * 1000u);
		return -EBUSY;
	}
	if (g_f.enoent) {
		/* ariel_display_flip() on a lessee whose objects are gone: the atomic ioctl's ENOENT, -1 */
		errno = ENOENT;
		return -1;
	}
	if (ds->queued >= 0)
		return -1;
	if (ds->shown < 0)
		g_f.firsts++;
	g_f.late_this = ds->shown < 0 && g_f.late_ms ? g_f.late_ms : g_f.slow_ms;      /* its event's delay */
	g_f.late_at = now_ms();
	g_f.commit_ns = clk_now_ns();
	ds->queued = (int)b;
	g_f.flips++;
	return 0;
}
static int f_dispatch(struct ariel_display *ds, int timeout_ms)
{
	f_other();
	if (g_f.events && ds->queued >= 0 && (!g_f.late_this || now_ms() - g_f.late_at >= g_f.late_this)) {
		/* the page flip lands at the screen's next vblank after its commit (a 60 Hz grid from 0), as
		 * the kernel's does: on the virtual clock a flip costs time, as it did on the host's (an
		 * event at once cost no virtual time, and the title's loops bounded by time never ended).
		 * A dispatch given less than that waits it out and sees no event, as one past its timeout */
		const uint64_t due = (g_f.commit_ns / F_PERIOD_NS + 1u) * F_PERIOD_NS, now = clk_now_ns();
		if (now < due) {
			if (timeout_ms <= 0 || due - now > (uint64_t)timeout_ms * 1000000u) {
				if (timeout_ms > 0)
					clk_sleep_us((useconds_t)timeout_ms * 1000u);
				return 1;
			}
			clk_sleep_until(due);
		}
		/* the flip event as sdk display.c's flip_handler() hands it over */
		unsigned e = ++g_f.evn;
		g_f.seq += g_f.long_every && e > g_f.long_off && (e - g_f.long_off) % g_f.long_every == 0 ? 3u : 1u;
		struct ariel_flip_event ev = { .buffer = (unsigned)ds->queued, .sequence = g_f.seq,
					       .vblank_ns = g_f.vb0 + g_f.seq * F_PERIOD_NS };
		ds->shown = ds->queued;
		ds->queued = -1;
		if (ds->on_flip)
			ds->on_flip(ds->on_flip_arg, &ev);
		return 0;
	}
	if (timeout_ms > 0)
		clk_sleep_us((useconds_t)timeout_ms * 1000u);
	return 1;
}
static int f_connected(struct ariel_display *ds) { (void)ds; f_other(); return g_f.conn; }
static int f_hotplug(struct ariel_display *ds) { (void)ds; f_other(); return __atomic_exchange_n(&g_f.uevent, 0, __ATOMIC_SEQ_CST); }
static int f_lease(struct ariel_display *ds) { (void)ds; f_other(); return g_f.lease_gone ? 0 : 1; }

/* in a child (the flip worker must not run yet): port 1, two buffers, the fake display with `bound`
 * ms; writes its checks and bad ones to `out` */
static void screen_child(int out, int bound)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000, t200 = 200000;
	unsigned times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "screen");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, bound);
	if (!bound) {
		/* the control: no bound, a flip whose event does not come stays pending (the old stop
		 * comes at 2 s); at 1.3 s it is still there, then the event lets it through */
		sceVideoOutSubmitFlip(1, 0, 1, 1);
		sceKernelWaitEqueue(eq, &fe, 1, &n, &t200);
		g_f.events = 0;
		sceVideoOutSubmitFlip(1, 1, 1, 2);
		clk_sleep_us(1300000);
		expect("control, no bound: the flip still pending at 1.3 s", sceVideoOutIsFlipPending(1), 1);
		ariel_videoout_screen_away(&times, &backs, &away);
		expect("control, no bound: never away", times, 0);
		g_f.events = 1;
		expect("control, no bound: the event lets it through", sceKernelWaitEqueue(eq, &fe, 1, &n, &t200), 0);
		int st[2] = { g_checks, g_bad };
		write(out, st, sizeof st);
		_exit(0);
	}
	/* the monitor there (a placed display, as ariel-run's): the first flip is the display's first
	 * commit, by the flip op like the others (amendment 1, M-A), the next a page flip. The "shown" waits
	 * judge that the event comes, not when: 2 s, the away case's bound (200 ms timed out twice
	 * under make check's load, 2026-11-17) */
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("screen: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("screen: the second flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("screen: no modeset (the title never sets up the screen)", g_f.modesets, 0);
	expect("screen: the first flip the display's first commit, by the flip op", g_f.firsts, 1);
	expect("screen: two commits by the flip op", g_f.flips, 2);
	unsigned tl, ll;
	ariel_videoout_turn_lines(&tl, &ll);
	expect("screen: the first flip's turn line, once", tl, 1);
	expect("screen: a fast first flip, no past-the-bound line (the late line's control)", ll, 0);
	/* the monitor switched away keeping its HPD: no flip event; away after the 1 s bound */
	g_f.events = 0;
	double t0 = now_ms();
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("away: the flip's event still comes", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	double waited = now_ms() - t0;
	printf("[videoout] screen: the flip with no event shown on the clock after %.0f ms\n", waited);
	expect("away: after the bound (>= 990 ms)", waited >= 990.0, 1);
	expect("away: within the bound and one dispatch slice (<= 1300 ms)", waited <= 1300.0, 1);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("away: once", times, 1);
	ariel_videoout_turn_lines(&tl, &ll);
	expect("away: the flip's commit and event at the bound get their own line", ll >= 1, 1);
	expect("away: now", away, 1);
	/* the next flips on the clock: an event each within 40 ms, the count, the buffers free */
	int pflips = g_f.flips;
	uint8_t fs[136];
	uint64_t c0, c1;
	sceVideoOutGetFlipStatus(1, fs);
	memcpy(&c0, fs, 8);
	int ok = 1;
	for (int i = 0; i < 4; i++) {
		double a = now_ms();
		sceVideoOutSubmitFlip(1, 1 - (i & 1), 1, 10 + i);
		ok &= sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0 && now_ms() - a <= 40.0;
	}
	expect("away: 4 flips each shown within 40 ms", ok, 1);
	sceVideoOutGetFlipStatus(1, fs);
	memcpy(&c1, fs, 8);
	expect("away: the flip count + 4", (long long)(c1 - c0), 4);
	expect("away: no page flip asked of the display", g_f.flips - pflips, 0);
	expect("away: the buffer not shown is free for rendering", ariel_videoout_buffer_busy(1, 1), 0);
	expect("away: the one shown is not", ariel_videoout_buffer_busy(1, 0), 1);
	/* the monitor back: the old flip's event comes, the connector reads connected; within one
	 * 500 ms look the latest buffer (0) is shown again by a first commit through the flip op */
	g_f.events = 1;
	clk_sleep_us(700000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("back: within one look (700 ms)", backs, 1);
	expect("back: not away", away, 0);
	expect("back: a second first commit, no modeset", g_f.firsts == 2 && g_f.modesets == 0, 1);
	ariel_videoout_turn_lines(&tl, &ll);
	expect("back: the return's turn line", tl, 2);
	pflips = g_f.flips;
	sceVideoOutSubmitFlip(1, 1, 1, 20);
	expect("back: the flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("back: by a page flip", g_f.flips - pflips, 1);
	/* a uevent with the connector gone: away at once, no bound */
	g_f.conn = 0;
	g_f.uevent = 1;
	t0 = now_ms();
	sceVideoOutSubmitFlip(1, 0, 1, 21);
	expect("uevent: the flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("uevent: on the clock at once (<= 40 ms)", now_ms() - t0 <= 40.0, 1);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("uevent: away a second time", times == 2 && away, 1);
	/* still gone after a look: stays away */
	clk_sleep_us(600000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("uevent: gone, still away after a look", away, 1);
	/* connected again (a uevent): back by a first commit of buffer 0 */
	g_f.conn = 1;
	g_f.uevent = 1;
	clk_sleep_us(700000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("uevent: back", backs == 2 && !away, 1);
	expect("uevent: a third first commit, no modeset", g_f.firsts == 3 && g_f.modesets == 0, 1);
	ariel_videoout_turn_lines(&tl, &ll);
	expect("uevent: the return's turn line", tl, 3);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: the kernel refusing page flips with EBUSY (sdk/PROPOSAL-display-flip-bound.md A).
 * With the bound: the screen away at the bound, the title's flips on the clock, back by a first commit.
 * Bound 0, the control: the old way, the refusal stops the run (the child exits 7, no result). */
static int g_stall_ms, g_stall_seam;   /* stall_run()'s, read by ebusy_child() */

static void ebusy_child(int out, int bound)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000;
	unsigned times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "ebusy");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, bound);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("ebusy: the first flip shown (the first commit)", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	int pf = g_f.flips;
	g_f.ebusy = 1;
	g_f.stall_ms = g_stall_ms;      /* stall_run(): the refused flip's op stalled first */
	g_f.stall_seam = g_stall_seam;
	double t0 = now_ms();
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("ebusy: the refused flip still shown, on the clock", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	double waited = now_ms() - t0;
	printf("[videoout] ebusy: the refused flip shown on the clock after %.0f ms\n", waited);
	expect("ebusy: the flip given the away bound as its timeout", g_f.flip_timeout, bound);
	expect("ebusy: at the bound (>= 990 ms)", waited >= 990.0, 1);
	expect("ebusy: within the bound and a vblank (<= 1100 ms)", waited <= 1100.0, 1);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("ebusy: away once", times == 1 && away, 1);
	expect("ebusy: no page flip queued", g_f.flips - pf, 0);
	/* the kernel accepting again: within one 500 ms look, back by a first commit of the latest buffer */
	g_f.ebusy = 0;
	clk_sleep_us(700000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("ebusy: back within one look", backs == 1 && !away, 1);
	expect("ebusy: back by a second first commit, no modeset", g_f.firsts == 2 && g_f.modesets == 0, 1);
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("ebusy: the next flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("ebusy: by a page flip (after the return's commit)", g_f.flips - pf, 2);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: the title's first flip on the screen whose event never comes (the AR-203 case of
 * title E's first run from the launcher, sdk/PROPOSAL-display-hotplug.md amendment 1, M-A). With the
 * bound: the first flip is a flip like the others, the screen away within the bound, display
 * buffer 0 released once buffer 1 is flipped (the title's rendering wait on it ends), the next
 * flips on the clock, then the screen back by a first commit. The fake modeset blocks 2.5 s (the
 * failing run's worker held past the title's 2 s wait): a first flip made by the modeset again is
 * seen past the bound. Bound 0, the control: the old stop (a flip event did not come in 2 s; the
 * child exits 7, no result). */
static void first_child(int out, int bound)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000, t200 = 200000, t3s = 3000000;
	unsigned times, backs;
	int away;
	g_f.events = 0;
	g_f.conn = 1;
	g_f.modeset_ms = 2500;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "first");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, bound);
	double t0 = now_ms();
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("first: the first flip's event still comes", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	double waited = now_ms() - t0;
	printf("[videoout] first: the first flip with no event shown on the clock after %.0f ms\n", waited);
	expect("first: away at the bound (>= 990 ms)", waited >= 990.0, 1);
	expect("first: within the bound + 300 ms (below the title's 2 s rendering wait)", waited <= bound + 300.0, 1);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("first: away once", times == 1 && away, 1);
	unsigned tl, ll;
	ariel_videoout_turn_lines(&tl, &ll);
	expect("first: the first flip's turn line and a past-the-bound line", tl == 1 && ll >= 1, 1);
	expect("first: the first commit by the flip op, no modeset", g_f.firsts == 1 && g_f.modesets == 0, 1);
	/* buffer 1 flipped: buffer 0 off the screen for the title (its rendering wait ends), then on */
	double a = now_ms();
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("first: the next flip shown on the clock within 40 ms",
	       sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0 && now_ms() - a <= 40.0, 1);
	expect("first: display buffer 0 released", ariel_videoout_buffer_busy(1, 0), 0);
	int ok = 1;
	for (int i = 0; i < 4; i++) {
		a = now_ms();
		sceVideoOutSubmitFlip(1, i & 1, 1, 10 + i);
		ok &= sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0 && now_ms() - a <= 40.0;
	}
	expect("first: 4 more flips each on the clock within 40 ms", ok, 1);
	expect("first: no commit asked of the display while away", g_f.flips, 1);
	/* the screen answering again: the pending commit's event taken at the look, then the latest
	 * buffer (1) committed again as a first commit */
	g_f.events = 1;
	clk_sleep_us(700000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("first: back within one look by a second first commit", backs == 1 && !away && g_f.firsts == 2 &&
	       g_f.modesets == 0, 1);
	sceVideoOutSubmitFlip(1, 0, 1, 20);
	expect("first: back, the flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("first: back, by a page flip", g_f.flips, 3);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: a return whose commit's event never comes (screen_back()'s own bound). The screen
 * away by a uevent with no commit pending, then connected again while the display gives no event:
 * the way back is tried once, its event waited for within the bound, then the screen stays away;
 * the title's flips meanwhile wait at most that once (bound + 300 ms) and keep their pace after.
 * The reviewer's mutation (screen_back() waiting 10 x the bound) must fail it. */
static void back_noevent_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000, t3s = 3000000;
	unsigned times, backs, tl0, ll0, tl, ll;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "backno");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("back no event: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("back no event: the second flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	g_f.conn = 0;
	g_f.uevent = 1;
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("back no event: the uevent's flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("back no event: away by the uevent", times == 1 && away, 1);
	ariel_videoout_turn_lines(&tl0, &ll0);
	int firsts0 = g_f.firsts;
	/* connected again, the display giving no event; the title flipping for 2.5 s meanwhile */
	g_f.events = 0;
	g_f.conn = 1;
	g_f.uevent = 1;
	double worst = 0, t0 = now_ms();
	int slow = 0, shown = 0, flips = 0;
	while (now_ms() - t0 < 2500.0) {
		double a = now_ms();
		sceVideoOutSubmitFlip(1, flips & 1, 1, 10 + flips);
		shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s) == 0;
		flips++;
		double w = now_ms() - a;
		worst = w > worst ? w : worst;
		slow += w > 40.0;
	}
	printf("[videoout] back no event: %d flips, the slowest %.0f ms, %d over 40 ms\n", flips, worst, slow);
	expect("back no event: every flip shown", shown, flips);
	expect("back no event: the way back tried (a first commit)", g_f.firsts - firsts0, 1);
	expect("back no event: a flip waited at most the bound + 300 ms", worst <= 1300.0, 1);
	expect("back no event: one flip held by the way back, the others on the clock's pace", slow <= 1, 1);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("back no event: still away, never back", backs == 0 && away, 1);
	ariel_videoout_turn_lines(&tl, &ll);
	expect("back no event: no return's turn line, the event wait's past-the-bound line", tl == tl0 && ll > ll0, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

static void back_noevent_run(void)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		back_noevent_child(p[1]);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the back-no-event child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* ---- the wedged commit: the system's blocking modeset apart (sdk/PROPOSAL-display-hotplug.md,
 * "What M-A does not settle", decided 2026-11-30) ----
 * In a child: the first flips shown, then a flip whose event never comes (the screen away at the
 * bound) and from then on every flip refused with EBUSY (the wedge: no nonblocking commit gets past
 * it). The forced wait shortened to 2 s (ariel_videoout_screen_force_ms(), the test's setter; 10 s
 * in a run). fail 0: the modeset (1.5 s, blocking) clears the wedge: one modeset, made apart, the
 * title flipping all along at its pace (the slowest flip within bound + 300 ms, at most one over
 * 40 ms), no other op on the display while it runs, then back and page flips. fail 1: the modeset
 * refused: still away, no nonblocking try, the next modeset only a force period later. */
void ariel_videoout_screen_force_ms(int ms);
void ariel_videoout_hold_delay_ms(int ms);

static void wedge_child(int out, int fail)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000, t3s = 3000000;
	unsigned times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "wedge");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	ariel_videoout_screen_force_ms(fail ? 1500 : 2000);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("wedge: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("wedge: the second flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	/* the flip whose event never comes: away at the bound, its commit pending, the wedge on */
	g_f.events = 0;
	g_f.modeset_ms = fail ? 200 : 1500;
	g_f.modeset_fail = fail != 0;
	g_f.lease_gone = fail == 2;     /* fail 2: refused with the lease revoked (the title closed) */
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("wedge: the flip with no event shown on the clock", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.wedged = 1;
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("wedge: away", times == 1 && away, 1);
	int calls0 = g_f.flip_calls, firsts0 = g_f.firsts;
	unsigned tlA, llA;
	ariel_videoout_turn_lines(&tlA, &llA);
	double worst = 0, t0 = now_ms(), back_ms = -1, refused_ms = -1;
	int slow = 0, shown = 0, flips = 0, m_at_check = -1;
	/* the title flipping: fail 0, until back and 1 s more (at most 6 s); fail 1, 3.3 s (the force
	 * period counts from the pending flip's commit, 1 s before the away: modesets at about 0.5 and
	 * 2.2 s, the third would come at 3.9 s); fail 2, 4 s */
	while (now_ms() - t0 < (fail == 1 ? 3300.0 : fail ? 4000.0 : 6000.0)) {
		double a = now_ms();
		sceVideoOutSubmitFlip(1, flips & 1, 1, 10 + flips);
		shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s) == 0;
		flips++;
		double w = now_ms() - a;
		worst = w > worst ? w : worst;
		slow += w > 40.0;
		ariel_videoout_screen_away(&times, &backs, &away);
		if (!fail && backs && back_ms < 0)
			back_ms = now_ms() - t0;
		if (!fail && back_ms >= 0 && now_ms() - t0 > back_ms + 1000.0)
			break;
		if (fail && g_f.modesets == 1 && refused_ms < 0 && !g_f.in_modeset)
			refused_ms = now_ms() - t0;
		if (fail && refused_ms >= 0 && m_at_check < 0 && now_ms() - t0 > refused_ms + 1200.0)
			m_at_check = g_f.modesets;      /* 1.2 s after the refusal: within the force period */
	}
	printf("[videoout] wedge%s: %d flips, the slowest %.0f ms, %d over 40 ms, back at %.0f ms, %d modeset(s)\n",
	       fail == 2 ? " (refused, the lease revoked)" : fail ? " (the modeset refused)" : "", flips, worst, slow,
	       back_ms, (int)g_f.modesets);
	expect("wedge: every flip shown", shown, flips);
	expect("wedge: the slowest flip within the bound + 300 ms", worst <= 1300.0, 1);
	expect("wedge: at most one flip over 40 ms (the title at its pace)", slow <= 1, 1);
	expect("wedge: no op on the display while the modeset runs", g_f.other_calls, 0);
	ariel_videoout_screen_away(&times, &backs, &away);
	if (!fail) {
		expect("wedge: one modeset", g_f.modesets, 1);
		expect("wedge: back after the modeset, within the test's 6 s", back_ms >= 0 && backs == 1 && !away, 1);
		unsigned tlB, llB;
		ariel_videoout_turn_lines(&tlB, &llB);
		expect("wedge: the return by the modeset apart prints its turn line", tlB - tlA, 1);
		expect("wedge: no first commit for the return (the modeset showed the buffer)", g_f.firsts, firsts0);
		expect("wedge: page flips again after the return", g_f.flips > 3 + 10, 1);
		/* the hold stage's own line: the next turn's hold look made 1050 ms long (the test's hook) */
		unsigned tl0, ll0, tl1, ll1;
		ariel_videoout_turn_lines(&tl0, &ll0);
		ariel_videoout_hold_delay_ms(1050);
		sceVideoOutSubmitFlip(1, flips & 1, 1, 9000);
		expect("wedge: the flip after a long hold look shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
		ariel_videoout_turn_lines(&tl1, &ll1);
		expect("wedge: a hold look at the bound gets its own line (one, no other)", ll1 - ll0 == 1 && tl1 == tl0, 1);
	} else if (fail == 2) {
		expect("wedge revoked: still away, never back", backs == 0 && away, 1);
		expect("wedge revoked: no second modeset (away for good)", g_f.modesets, 1);
		expect("wedge revoked: no nonblocking try", g_f.flip_calls, calls0);
	} else {
		expect("wedge refused: still away, never back", backs == 0 && away, 1);
		expect("wedge refused: no second modeset within the force period after the refusal", m_at_check, 1);
		expect("wedge refused: tried again one force period later", g_f.modesets, 2);
		expect("wedge refused: no nonblocking try while wedged", g_f.flip_calls, calls0);
	}
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: the kernel answering EBUSY with no commit of the title pending (the plane holding
 * an unfinished commit: the launcher's, or an older one whose event never came). The page flip
 * refused at the bound sends the screen away (one slow flip); the way back tries once (1 ms) and,
 * refused with EBUSY, takes it as a wedge: no more nonblocking tries, the force period (2 s here)
 * from that refusal, then the system's blocking modeset apart, which gets past it. The title's
 * flips after the first away keep their pace (none over 40 ms). The mutation (the old 1 s EBUSY
 * wait in the return) must fail it. */
static void ebusy_wedge_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000, t3s = 3000000, times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "ebusywedge");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	ariel_videoout_screen_force_ms(2000);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("ebusy wedge: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	g_f.wedged = 1;                 /* every flip EBUSY, no commit of ours pending */
	g_f.modeset_ms = 500;
	int calls0 = g_f.flip_calls, calls_back = -1;
	double t0 = now_ms(), worst = 0, back_ms = -1;
	int flips = 0, slow = 0, shown = 0;
	while (now_ms() - t0 < 7000.0) {
		double a = now_ms();
		sceVideoOutSubmitFlip(1, (flips + 1) & 1, 1, 10 + flips);
		shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s) == 0;
		double w = now_ms() - a;
		if (flips > 0) {        /* the first: the page flip refused at the bound (the away) */
			worst = w > worst ? w : worst;
			slow += w > 40.0;
		}
		flips++;
		ariel_videoout_screen_away(&times, &backs, &away);
		if (g_f.modesets && calls_back < 0)     /* the modeset apart started: the tries before it */
			calls_back = g_f.flip_calls - calls0;
		if (backs && back_ms < 0)
			back_ms = now_ms() - t0;
		if (back_ms >= 0 && now_ms() - t0 > back_ms + 500.0)
			break;
	}
	printf("[videoout] ebusy wedge: %d flips, after the first the slowest %.0f ms and %d over 40 ms, back at %.0f ms, "
	       "%d modeset(s), %d flip op call(s) before\n", flips, worst, slow, back_ms, (int)g_f.modesets, calls_back);
	expect("ebusy wedge: every flip shown", shown, flips);
	expect("ebusy wedge: after the first away, no flip over 40 ms", slow, 0);
	expect("ebusy wedge: back by one modeset apart", back_ms >= 0 && g_f.modesets == 1, 1);
	expect("ebusy wedge: two flip op calls before the modeset (the refused page flip, the return's one try)", calls_back, 2);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("ebusy wedge: on the screen at the end", !away && backs == 1, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child (the review's repro, 2026-11-30): a return whose commit is accepted but whose event
 * comes 1.2 s later, past the bound. The way back is tried once (the title's flips held at most
 * that once, bound + 300 ms), never committed again while pending; the late event, taken at a
 * look, brings the screen back; exactly one return commit. The mutation (a commit again at each
 * look) must fail it. */
static void late_back_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000, t3s = 3000000, times, backs, tl0, ll0, tl, ll;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "lateback");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("late back: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	g_f.conn = 0;
	g_f.uevent = 1;
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("late back: the uevent's flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("late back: away by the uevent", times == 1 && away, 1);
	int firsts0 = g_f.firsts;
	ariel_videoout_turn_lines(&tl0, &ll0);
	g_f.late_ms = 1200;
	g_f.conn = 1;
	g_f.uevent = 1;
	double t0 = now_ms(), worst = 0, back_ms = -1;
	int flips = 0, slow = 0, slow300 = 0, shown = 0;
	while (now_ms() - t0 < 5000.0) {
		double a = now_ms();
		sceVideoOutSubmitFlip(1, flips & 1, 1, 10 + flips);
		shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s) == 0;
		flips++;
		double w = now_ms() - a;
		worst = w > worst ? w : worst;
		slow += w > 40.0;
		slow300 += w > 300.0;
		ariel_videoout_screen_away(&times, &backs, &away);
		if (backs && back_ms < 0)
			back_ms = now_ms() - t0;
		if (back_ms >= 0 && now_ms() - t0 > back_ms + 1000.0)
			break;
	}
	printf("[videoout] late back: %d flips, the slowest %.0f ms, %d over 40 ms, back at %.0f ms, %d return commit(s)\n",
	       flips, worst, slow, back_ms, (int)(g_f.firsts - firsts0));
	expect("late back: every flip shown", shown, flips);
	expect("late back: one flip held by the try (within bound + 300 ms), the rest at pace",
	       worst <= 1300.0 && slow <= 1 && slow300 <= 1, 1);
	expect("late back: exactly one return commit", g_f.firsts - firsts0, 1);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("late back: back by the late event, on the screen at the end", back_ms >= 0 && backs == 1 && !away, 1);
	ariel_videoout_turn_lines(&tl, &ll);
	expect("late back: the return's turn line", tl - tl0, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

static void late_back_run(void)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		late_back_child(p[1]);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the late-back child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* in a child (the review's P1, 2026-11-30): a slow screen, every flip's event 900 ms after its
 * commit (inside the 1 s bound). The screen away by a uevent, then connected again: the return in
 * the next flip's turn shows that flip's own buffer, so the flip waits one event (within bound +
 * 300 ms), never a return's and then its own page flip's (about 1.8 s, near the title's 2 s
 * stop). The mutation (the return showing the title's latest buffer, the flip then its own page
 * flip) must fail it. */
static void slow_return_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t5s = 5000000, times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "slowret");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	g_f.slow_ms = 900;
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("slow return: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t5s), 0);
	g_f.conn = 0;
	g_f.uevent = 1;
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("slow return: the uevent's flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t5s), 0);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("slow return: away", away, 1);
	int firsts0 = g_f.firsts, flips0 = g_f.flips;
	g_f.conn = 1;
	g_f.uevent = 1;
	double a = now_ms();
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("slow return: the return turn's flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t5s), 0);
	double w = now_ms() - a;
	printf("[videoout] slow return: the return turn's flip waited %.0f ms\n", w);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("slow return: back", backs == 1 && !away, 1);
	expect("slow return: the turn's flip waited one event, within the bound + 300 ms", w <= 1300.0, 1);
	expect("slow return: one commit in the turn (the return's, of the flip's own buffer)",
	       g_f.firsts - firsts0 == 1 && g_f.flips - flips0 == 1, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: the wedge cleared by a hold. The return refused with EBUSY (a wedge: no nonblocking
 * try until the modeset apart, 10 s), then the system holds the screen (its take() commits on the
 * plane) and gives it back: the return tries a nonblocking commit again at once. The mutation (the
 * wedge kept through the hold) must fail it. */
static double held_wait_ack(struct ariel_frame_ring *pg, uint32_t want, double max_ms);
void ariel_videoout_screen_held(unsigned *times, int *held, int off);

static void held_unwedge_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n, held;
	unsigned t3s = 3000000, htimes;
	struct ariel_frame_ring *pg = calloc(1, sizeof *pg);
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "unwedge");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	g_ariel.system_page = pg;
	ariel_videoout_screen_held(&htimes, &held, 0);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("unwedge: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.wedged = 1;
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("unwedge: the refused flip shown on the clock", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	clk_sleep_us(800000);                 /* one look: the return's one try, EBUSY, the wedge */
	int calls0 = g_f.flip_calls;
	clk_sleep_us(1100000);                /* two more looks: no try while wedged */
	expect("unwedge: wedged, no nonblocking try at the looks", g_f.flip_calls, calls0);
	__atomic_store_n(&pg->hold, 1u, __ATOMIC_RELEASE);
	ariel_system_set(pg, ARIEL_SYS_DISPLAY_HELD);
	expect("unwedge: the hold answered", held_wait_ack(pg, 1, 1000.0) <= 100.0, 1);
	clk_sleep_us(50000);
	int calls1 = g_f.flip_calls;
	ariel_system_set(pg, 0);
	expect("unwedge: given back, answered 0", held_wait_ack(pg, 0, 1000.0) <= 100.0, 1);
	clk_sleep_us(100000);
	expect("unwedge: given back, the return tries a nonblocking commit at once", g_f.flip_calls - calls1, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

static void small_run(void (*child)(int), const char *name)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		child(p[1]);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the %s child ended without its result\n", name);
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* in a child (the review's repro, 2026-11-30): a commit whose event never comes, then a hold. The
 * launcher's take() replaces the plane's state, so the answered hold drops our pending commit: the
 * give-back's return makes a nonblocking first commit at once (not 10 s of waiting for the forced
 * way). The display gives no event at all here, so that return stays pending. The mutation (the
 * pending commit kept through the hold) must fail it. */
static void held_dead_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n, held;
	unsigned t3s = 3000000, htimes, times, backs;
	int away;
	struct ariel_frame_ring *pg = calloc(1, sizeof *pg);
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "helddead");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	g_ariel.system_page = pg;
	ariel_videoout_screen_held(&htimes, &held, 0);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("held dead: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.events = 0;                 /* the display's events dead from now on */
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("held dead: the flip with no event shown on the clock", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("held dead: away", away, 1);
	clk_sleep_us(1200000);
	__atomic_store_n(&pg->hold, 1u, __ATOMIC_RELEASE);
	ariel_system_set(pg, ARIEL_SYS_DISPLAY_HELD);
	expect("held dead: the hold answered", held_wait_ack(pg, 1, 1000.0) <= 100.0, 1);
	clk_sleep_us(300000);
	int calls0 = g_f.flip_calls, firsts0 = g_f.firsts;
	ariel_system_set(pg, 0);
	expect("held dead: given back, answered 0", held_wait_ack(pg, 0, 1000.0) <= 100.0, 1);
	clk_sleep_us(1500000);
	printf("[videoout] held dead: after the give-back %d flip op call(s), %d first commit(s)\n",
	       (int)(g_f.flip_calls - calls0), (int)(g_f.firsts - firsts0));
	expect("held dead: given back, the return makes one nonblocking first commit at once",
	       g_f.flip_calls - calls0 == 1 && g_f.firsts - firsts0 == 1 && g_f.modesets == 0, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: a return made by the idle look (the title not flipping) whose event comes 900 ms after
 * its commit. The idle look does not wait for it: a title flip asked 100 ms after the commit goes
 * on the clock at once (< 40 ms), and the screen is back when the event comes. The mutation (the
 * idle return waiting for its event as a turn's does) must fail it. */
static void idle_return_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t3s = 3000000, times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "idleret");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("idle return: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.conn = 0;
	g_f.uevent = 1;
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("idle return: the uevent's flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("idle return: away", away, 1);
	/* the title idle; the monitor back with a slow screen: the idle look's return commits */
	int firsts0 = g_f.firsts;
	g_f.slow_ms = 900;
	g_f.conn = 1;
	g_f.uevent = 1;
	double t0 = now_ms();
	while (g_f.firsts == firsts0 && now_ms() - t0 < 2000.0)
		clk_sleep_us(1000);
	expect("idle return: the idle look's return committed", g_f.firsts - firsts0, 1);
	clk_sleep_us(100000);
	double a = now_ms();
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("idle return: the flip asked meanwhile shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	double w = now_ms() - a;
	ariel_videoout_screen_away(&times, &backs, &away);
	printf("[videoout] idle return: the flip asked 100 ms after the return's commit waited %.0f ms\n", w);
	expect("idle return: that flip on the clock at once (< 40 ms), the screen still away", w < 40.0 && away, 1);
	clk_sleep_us(1000000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("idle return: back once the event came, one return commit", backs == 1 && !away &&
	       g_f.firsts - firsts0 == 1, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: a long absence (the force period 2 s, away 3 s), then a return whose event comes
 * 1.2 s after its commit: its force period counts from that commit, so the screen comes back by its
 * event, with no blocking modeset. The mutation (counted from the away start) must fail it. */
static void long_away_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t3s = 3000000, times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "longaway");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	ariel_videoout_screen_force_ms(2000);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("long away: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.conn = 0;
	g_f.uevent = 1;
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("long away: the uevent's flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	clk_sleep_us(3000000);                /* away 3 s, past the force period */
	int firsts0 = g_f.firsts;
	g_f.late_ms = 1200;
	g_f.conn = 1;
	g_f.uevent = 1;
	clk_sleep_us(2000000);
	ariel_videoout_screen_away(&times, &backs, &away);
	printf("[videoout] long away: %d return commit(s), %d modeset(s), back %u\n", (int)(g_f.firsts - firsts0),
	       (int)g_f.modesets, backs);
	expect("long away: back by the return's late event, one return commit, no modeset",
	       backs == 1 && !away && g_f.firsts - firsts0 == 1 && g_f.modesets == 0, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child (the review's repro, 2026-11-30): away longer than the force period (2 s), then a
 * return in a flip turn whose event comes 1.8 s after its commit (pending past the bound), and a
 * monitor blip about 1 s after that commit. The force period counts from the commit still queued,
 * not from the away start: no blocking modeset; the late event, still taken at each look, brings
 * the screen back. The mutation (forced from the away start) must fail it. */
static void blip_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t3s = 3000000, times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "blip");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	ariel_videoout_screen_force_ms(2000);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("blip: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.conn = 0;
	g_f.uevent = 1;
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("blip: the uevent's flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	clk_sleep_us(3000000);                /* away 3 s, past the force period */
	int firsts0 = g_f.firsts;
	g_f.late_ms = 1800;             /* the return's event 1.8 s after its commit */
	g_f.conn = 1;
	g_f.uevent = 1;
	sceVideoOutSubmitFlip(1, 0, 1, 3);      /* its turn: the return's commit, no event within the bound */
	expect("blip: the return turn's flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.conn = 0;                   /* the blip: HPD low ... */
	g_f.uevent = 1;
	sceVideoOutSubmitFlip(1, 1, 1, 4);
	expect("blip: the flip during the blip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.conn = 1;                   /* ... and high again */
	g_f.uevent = 1;
	for (int i = 0; i < 120; i++) { /* 2 s of flips: the late event comes 1.8 s after the commit */
		sceVideoOutSubmitFlip(1, i & 1, 1, 5 + i);
		sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s);
	}
	ariel_videoout_screen_away(&times, &backs, &away);
	printf("[videoout] blip: %d modeset(s), %d return commit(s), back %u, away %d\n", (int)g_f.modesets,
	       (int)(g_f.firsts - firsts0), backs, away);
	expect("blip: no blocking modeset within the force period after the return's commit", g_f.modesets, 0);
	expect("blip: back by the return's late event, one return commit", backs == 1 && !away &&
	       g_f.firsts - firsts0 == 1, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

static void ebusy_wedge_run(void)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		ebusy_wedge_child(p[1]);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the ebusy-wedge child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

static void wedge_run(int fail)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		wedge_child(p[1], fail);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the wedge child (fail %d) ended without its result\n", fail);
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

static void first_run(int bound)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		first_child(p[1], bound);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (!bound) {
		/* the control must see the defect: with no bound the first flip with no event stops the run */
		expect("first control, no bound: the first flip with no event stops the run (exit 7, no result)",
		       got != (ssize_t)sizeof st && WIFEXITED(ws) && WEXITSTATUS(ws) == 7, 1);
		return;
	}
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the first child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* ---- the SDK's own first commit on a placed display (sdk display.c ariel_display_flip()) ----
 * drmModeAtomicCommit and drmModeGetCrtc wrapped at link time (system/Makefile, -Wl,--wrap): while
 * g_w.on the commit records its flags and property count and answers by g_w.refuse (0 accept;
 * 1 EINVAL without ALLOW_MODESET, as drm_atomic_check_only() for a CRTC needing a modeset; 2 EINVAL
 * always). Off, both go to libdrm. */
static struct {
	int on, refuse, n, getcrtc_n, getcrtc_at;
	uint32_t flags[4];
	int props[4];
	/* IN_FENCE_FD (property 214 here) in each commit: how many times, and its value */
	int fence_cur, fences[4];
	uint64_t fence_cur_val, fence_val[4];
} g_w;
#define T_IN_FENCE_FD 214u
/* drmModeAtomicAddProperty wrapped too: while g_w.on, IN_FENCE_FD's additions counted for the next
 * commit (sdk/PROPOSAL-display-hotplug.md amendment 2, N-A 1) */
int __real_drmModeAtomicAddProperty(drmModeAtomicReqPtr req, uint32_t object_id, uint32_t property_id, uint64_t value);
int __wrap_drmModeAtomicAddProperty(drmModeAtomicReqPtr req, uint32_t object_id, uint32_t property_id, uint64_t value)
{
	if (g_w.on && property_id == T_IN_FENCE_FD) {
		g_w.fence_cur++;
		g_w.fence_cur_val = value;
	}
	return __real_drmModeAtomicAddProperty(req, object_id, property_id, value);
}
int __real_drmModeAtomicCommit(int fd, drmModeAtomicReqPtr req, uint32_t flags, void *user);
int __wrap_drmModeAtomicCommit(int fd, drmModeAtomicReqPtr req, uint32_t flags, void *user)
{
	if (!g_w.on)
		return __real_drmModeAtomicCommit(fd, req, flags, user);
	if (g_w.n < 4) {
		g_w.flags[g_w.n] = flags;
		g_w.props[g_w.n] = drmModeAtomicGetCursor(req);
		g_w.fences[g_w.n] = g_w.fence_cur;
		g_w.fence_val[g_w.n] = g_w.fence_cur_val;
	}
	g_w.fence_cur = 0;
	g_w.fence_cur_val = 0;
	g_w.n++;
	if (g_w.refuse == 2 || (g_w.refuse == 1 && !(flags & DRM_MODE_ATOMIC_ALLOW_MODESET))) {
		errno = EINVAL;
		return -1;
	}
	return 0;
}
drmModeCrtcPtr __real_drmModeGetCrtc(int fd, uint32_t crtc_id);
drmModeCrtcPtr __wrap_drmModeGetCrtc(int fd, uint32_t crtc_id)
{
	if (!g_w.on)
		return __real_drmModeGetCrtc(fd, crtc_id);
	g_w.getcrtc_n++;
	g_w.getcrtc_at = g_w.n;         /* the commits made before it */
	return calloc(1, sizeof(drmModeCrtc));
}

/* the explicit fence's fd for sdk_first() (-1: a display without IN_FENCE_FD) */
static int g_sdk_fence_fd = -1;

/* a placed display by hand: 2 buffers, nothing shown or queued; one ariel_display_flip() of buffer 0 */
static int sdk_first(int refuse, struct ariel_display *ds, struct ariel_device *dev)
{
	memset(ds, 0, sizeof *ds);
	memset(dev, 0, sizeof *dev);
	memset(&g_w, 0, sizeof g_w);
	dev->fd = -1;
	ds->dev = dev;
	ds->crtc_id = 41;
	ds->conn_id = 77;
	ds->width = 1920;
	ds->height = 1080;
	ds->nfb = 2;
	ds->fb[0].fb_id = 101;
	ds->fb[1].fb_id = 102;
	ds->shown = ds->queued = -1;
	ds->hotplug_fd = -1;
	ds->place.on = true;
	ds->place.plane_id = 51;
	ds->place.mode_blob = 61;
	ds->place.w = 1920;
	ds->place.h = 1080;
	/* property ids made up for the fake commit (non-zero: libdrm may refuse 0) */
	struct ariel_place *p = &ds->place;
	p->fb_id = 201, p->crtc_id = 202, p->src_x = 203, p->src_y = 204, p->src_w = 205, p->src_h = 206;
	p->crtc_x = 207, p->crtc_y = 208, p->crtc_w = 209, p->crtc_h = 210;
	p->mode_id = 211, p->active = 212, p->conn_crtc_id = 213;
	if (g_sdk_fence_fd >= 0)        /* the explicit fence as ariel_display_place() keeps it */
		p->in_fence_fd = T_IN_FENCE_FD, p->fence_syncobj = 5, p->fence_fd = g_sdk_fence_fd;
	g_w.on = 1;
	g_w.refuse = refuse;
	int r = ariel_display_flip(ds, 0, 7, 1000);
	g_w.on = 0;
	drmModeFreeCrtc(ds->saved);
	ds->saved = NULL;
	return r;
}

/* ---- ariel_display_place() on a fake KMS (sdk/PROPOSAL-display-hotplug.md amendment 2, N-A 1) ----
 * The libdrm calls of the place wrapped while g_pl.on (system/Makefile, -Wl,--wrap): one CRTC (41),
 * one connector (77), one primary plane (51) with the standard properties (ids 201..213 as
 * sdk_first() uses, the plane's "type" 220) and IN_FENCE_FD (214) unless g_pl.no_fence;
 * drmSyncobjCreate refused when g_pl.no_syncobj; the export hands a real fd (/dev/null);
 * drmSyncobjDestroy recorded. Off, all go to libdrm. */
static struct {
	int on, no_fence, no_syncobj;
	int created, exported_fd, destroyed;
	uint32_t create_flags, destroyed_handle;
} g_pl;
static const struct { uint32_t id, obj; const char *name; uint64_t value; } g_pl_props[] = {
	{ 201, 51, "FB_ID", 0 }, { 202, 51, "CRTC_ID", 0 }, { 203, 51, "SRC_X", 0 }, { 204, 51, "SRC_Y", 0 },
	{ 205, 51, "SRC_W", 0 }, { 206, 51, "SRC_H", 0 }, { 207, 51, "CRTC_X", 0 }, { 208, 51, "CRTC_Y", 0 },
	{ 209, 51, "CRTC_W", 0 }, { 210, 51, "CRTC_H", 0 }, { 220, 51, "type", DRM_PLANE_TYPE_PRIMARY },
	{ T_IN_FENCE_FD, 51, "IN_FENCE_FD", 0 },
	{ 211, 41, "MODE_ID", 0 }, { 212, 41, "ACTIVE", 0 }, { 213, 77, "CRTC_ID", 0 },
};
#define PL_NPROPS (sizeof g_pl_props / sizeof g_pl_props[0])
int __real_drmSetClientCap(int fd, uint64_t cap, uint64_t value);
int __wrap_drmSetClientCap(int fd, uint64_t cap, uint64_t value)
{
	return g_pl.on ? 0 : __real_drmSetClientCap(fd, cap, value);
}
drmModeResPtr __real_drmModeGetResources(int fd);
drmModeResPtr __wrap_drmModeGetResources(int fd)
{
	if (!g_pl.on)
		return __real_drmModeGetResources(fd);
	drmModeResPtr r = calloc(1, sizeof *r);
	r->count_crtcs = 1;
	r->crtcs = calloc(1, sizeof(uint32_t));
	r->crtcs[0] = 41;
	return r;
}
drmModePlaneResPtr __real_drmModeGetPlaneResources(int fd);
drmModePlaneResPtr __wrap_drmModeGetPlaneResources(int fd)
{
	if (!g_pl.on)
		return __real_drmModeGetPlaneResources(fd);
	drmModePlaneResPtr r = calloc(1, sizeof *r);
	r->count_planes = 1;
	r->planes = calloc(1, sizeof(uint32_t));
	r->planes[0] = 51;
	return r;
}
drmModePlanePtr __real_drmModeGetPlane(int fd, uint32_t plane_id);
drmModePlanePtr __wrap_drmModeGetPlane(int fd, uint32_t plane_id)
{
	if (!g_pl.on)
		return __real_drmModeGetPlane(fd, plane_id);
	drmModePlanePtr p = calloc(1, sizeof *p);
	p->plane_id = plane_id;
	p->possible_crtcs = 1;
	return p;
}
drmModeObjectPropertiesPtr __real_drmModeObjectGetProperties(int fd, uint32_t object_id, uint32_t object_type);
drmModeObjectPropertiesPtr __wrap_drmModeObjectGetProperties(int fd, uint32_t object_id, uint32_t object_type)
{
	if (!g_pl.on)
		return __real_drmModeObjectGetProperties(fd, object_id, object_type);
	drmModeObjectPropertiesPtr o = calloc(1, sizeof *o);
	o->props = calloc(PL_NPROPS, sizeof(uint32_t));
	o->prop_values = calloc(PL_NPROPS, sizeof(uint64_t));
	for (unsigned i = 0; i < PL_NPROPS; i++) {
		if (g_pl_props[i].obj != object_id || (g_pl.no_fence && g_pl_props[i].id == T_IN_FENCE_FD))
			continue;
		o->props[o->count_props] = g_pl_props[i].id;
		o->prop_values[o->count_props++] = g_pl_props[i].value;
	}
	return o;
}
drmModePropertyPtr __real_drmModeGetProperty(int fd, uint32_t property_id);
drmModePropertyPtr __wrap_drmModeGetProperty(int fd, uint32_t property_id)
{
	if (!g_pl.on)
		return __real_drmModeGetProperty(fd, property_id);
	for (unsigned i = 0; i < PL_NPROPS; i++)
		if (g_pl_props[i].id == property_id) {
			drmModePropertyPtr p = calloc(1, sizeof *p);
			p->prop_id = property_id;
			snprintf(p->name, sizeof p->name, "%s", g_pl_props[i].name);
			return p;
		}
	return NULL;
}
int __real_drmModeCreatePropertyBlob(int fd, const void *data, size_t size, uint32_t *id);
int __wrap_drmModeCreatePropertyBlob(int fd, const void *data, size_t size, uint32_t *id)
{
	if (!g_pl.on)
		return __real_drmModeCreatePropertyBlob(fd, data, size, id);
	*id = 61;
	return 0;
}
int __real_drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle);
int __wrap_drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle)
{
	if (!g_pl.on)
		return __real_drmSyncobjCreate(fd, flags, handle);
	g_pl.created++;
	g_pl.create_flags = flags;
	if (g_pl.no_syncobj) {
		errno = EINVAL;
		return -EINVAL;
	}
	*handle = 9;
	return 0;
}
int __real_drmSyncobjExportSyncFile(int fd, uint32_t handle, int *sync_file_fd);
int __wrap_drmSyncobjExportSyncFile(int fd, uint32_t handle, int *sync_file_fd)
{
	if (!g_pl.on)
		return __real_drmSyncobjExportSyncFile(fd, handle, sync_file_fd);
	*sync_file_fd = g_pl.exported_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
	return handle == 9 && *sync_file_fd >= 0 ? 0 : -EINVAL;
}
int __real_drmSyncobjDestroy(int fd, uint32_t handle);
int __wrap_drmSyncobjDestroy(int fd, uint32_t handle)
{
	if (!g_pl.on)
		return __real_drmSyncobjDestroy(fd, handle);
	g_pl.destroyed++;
	g_pl.destroyed_handle = handle;
	return 0;
}

/* ariel_display_place() on the fake KMS, its stdout captured: the lines that say "without
 * IN_FENCE_FD" counted (and echoed) */
static int sdk_place(struct ariel_display *ds, struct ariel_device *dev, int no_fence, int no_syncobj, int *lines)
{
	memset(ds, 0, sizeof *ds);
	memset(dev, 0, sizeof *dev);
	memset(&g_pl, 0, sizeof g_pl);
	g_pl.exported_fd = -1;
	dev->fd = -1;
	ds->dev = dev;
	ds->crtc_id = 41;
	ds->conn_id = 77;
	ds->shown = ds->queued = -1;
	ds->hotplug_fd = -1;
	ds->mode.hdisplay = 1920;
	ds->mode.vdisplay = 1080;
	g_pl.on = 1;
	g_pl.no_fence = no_fence;
	g_pl.no_syncobj = no_syncobj;
	int p[2], saved = -1;
	fflush(stdout);
	if (!pipe(p)) {
		saved = dup(1);
		dup2(p[1], 1);
	}
	int r = ariel_display_place(ds, 1280, 720);
	fflush(stdout);
	char buf[4096] = { 0 };
	*lines = 0;
	if (saved >= 0) {
		dup2(saved, 1);
		close(saved);
		close(p[1]);
		ssize_t n = read(p[0], buf, sizeof buf - 1);
		close(p[0]);
		buf[n > 0 ? n : 0] = 0;
		for (const char *c = buf; (c = strstr(c, "without IN_FENCE_FD")); c++)
			(*lines)++;
		fputs(buf, stdout);
	}
	g_pl.on = 0;
	return r;
}

static void sdk_place_checks(void)
{
	struct ariel_display ds;
	struct ariel_device dev;
	int lines = 0;
	/* the plane has IN_FENCE_FD: one signalled syncobj, its sync_file fd kept, no log line */
	int r = sdk_place(&ds, &dev, 0, 0, &lines);
	expect("sdk place: placed", r == 0 && ds.place.on, 1);
	expect("sdk place: IN_FENCE_FD's property id looked up", (int)ds.place.in_fence_fd, (int)T_IN_FENCE_FD);
	expect("sdk place: one syncobj made signalled",
	       g_pl.created == 1 && g_pl.create_flags == DRM_SYNCOBJ_CREATE_SIGNALED && ds.place.fence_syncobj == 9, 1);
	expect("sdk place: its sync_file fd kept", ds.place.fence_fd >= 0 && ds.place.fence_fd == g_pl.exported_fd, 1);
	expect("sdk place: no log line", lines, 0);
	/* every commit of the placed display carries it: the first flip, then the blocking modeset */
	ds.nfb = 2;
	ds.fb[0].fb_id = 101;
	ds.fb[1].fb_id = 102;
	memset(&g_w, 0, sizeof g_w);
	g_w.on = 1;
	r = ariel_display_flip(&ds, 0, 7, 1000);
	g_w.on = 0;
	expect("sdk place: the first flip carries IN_FENCE_FD = the kept fd",
	       r == 0 && g_w.n == 1 && g_w.fences[0] == 1 && g_w.fence_val[0] == (uint64_t)ds.place.fence_fd, 1);
	drmModeFreeCrtc(ds.saved);
	ds.saved = NULL;
	ds.queued = -1;
	memset(&g_w, 0, sizeof g_w);
	g_w.on = 1;
	r = ariel_display_modeset(&ds, 1);
	g_w.on = 0;
	expect("sdk place: the blocking modeset carries it too",
	       r == 0 && g_w.n == 1 && (g_w.flags[0] & DRM_MODE_ATOMIC_ALLOW_MODESET) && g_w.fences[0] == 1 &&
	       g_w.fence_val[0] == (uint64_t)ds.place.fence_fd, 1);
	drmModeFreeCrtc(ds.saved);
	ds.saved = NULL;
	/* close: the fd closed, the syncobj destroyed */
	int kept = ds.place.fence_fd;
	ds.nfb = 0;
	ds.shown = -1;
	ds.place.mode_blob = 0;
	g_pl.on = 1;
	ariel_display_close(&ds);
	g_pl.on = 0;
	expect("sdk place: close destroys the syncobj", g_pl.destroyed == 1 && g_pl.destroyed_handle == 9, 1);
	errno = 0;
	expect("sdk place: close closes the fd", fcntl(kept, F_GETFD) == -1 && errno == EBADF, 1);
	/* the control: a plane without IN_FENCE_FD: placed, one log line, no syncobj, the commits
	 * without it (as before the amendment) */
	r = sdk_place(&ds, &dev, 1, 0, &lines);
	expect("sdk place control: no IN_FENCE_FD: still placed", r == 0 && ds.place.on, 1);
	expect("sdk place control: no IN_FENCE_FD: one log line", lines, 1);
	expect("sdk place control: no IN_FENCE_FD: no syncobj, no fd",
	       g_pl.created == 0 && ds.place.fence_syncobj == 0 && ds.place.in_fence_fd == 0, 1);
	ds.nfb = 2;
	ds.fb[0].fb_id = 101;
	ds.fb[1].fb_id = 102;
	memset(&g_w, 0, sizeof g_w);
	g_w.on = 1;
	r = ariel_display_flip(&ds, 0, 7, 1000);
	g_w.on = 0;
	expect("sdk place control: no IN_FENCE_FD: the first flip without it, 10 properties",
	       r == 0 && g_w.n == 1 && g_w.fences[0] == 0 && g_w.props[0] == 10, 1);
	drmModeFreeCrtc(ds.saved);
	ds.saved = NULL;
	/* the syncobj refused: one log line, no fd, the commits without it */
	r = sdk_place(&ds, &dev, 0, 1, &lines);
	expect("sdk place: the syncobj refused: placed, one log line, no IN_FENCE_FD",
	       r == 0 && lines == 1 && ds.place.in_fence_fd == 0 && ds.place.fence_syncobj == 0, 1);
}

static void sdk_first_checks(void)
{
	struct ariel_display ds;
	struct ariel_device dev;
	const uint32_t flip = DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT;
	/* the explicit fence as ariel_display_place() keeps it (amendment 2, N-A 1): a real fd */
	g_sdk_fence_fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
	const uint64_t fv = (uint64_t)g_sdk_fence_fd;
	/* the plane-only commit taken: one commit, no ALLOW_MODESET, the plane's 10 properties and
	 * IN_FENCE_FD */
	int r = sdk_first(0, &ds, &dev);
	expect("sdk first: plane-only taken, the flip queued", r == 0 && ds.queued == 0 && ds.queued_user == 7, 1);
	expect("sdk first: plane-only taken, one commit NONBLOCK | PAGE_FLIP_EVENT", g_w.n == 1 && g_w.flags[0] == flip, 1);
	expect("sdk first: plane-only taken, the plane's 10 properties and IN_FENCE_FD", g_w.props[0], 11);
	expect("sdk first: plane-only taken, IN_FENCE_FD once, the kept fd", g_w.fences[0] == 1 && g_w.fence_val[0] == fv, 1);
	expect("sdk first: the CRTC to restore read once, before the commit", g_w.getcrtc_n == 1 && g_w.getcrtc_at == 0, 1);
	/* refused as needing a modeset: the same commit once with ALLOW_MODESET (and the connector's
	 * CRTC_ID, the CRTC's MODE_ID and ACTIVE: 14 properties with IN_FENCE_FD) */
	r = sdk_first(1, &ds, &dev);
	expect("sdk first: EINVAL, the fallback queued", r == 0 && ds.queued == 0, 1);
	expect("sdk first: EINVAL, two commits", g_w.n, 2);
	expect("sdk first: EINVAL, the first without ALLOW_MODESET", g_w.flags[0], flip);
	expect("sdk first: EINVAL, the second with ALLOW_MODESET added, still nonblocking",
	       g_w.flags[1], flip | DRM_MODE_ATOMIC_ALLOW_MODESET);
	expect("sdk first: EINVAL, the second with the connector, mode and ACTIVE", g_w.props[1], 14);
	expect("sdk first: EINVAL, both commits carry IN_FENCE_FD = the kept fd",
	       g_w.fences[0] == 1 && g_w.fences[1] == 1 && g_w.fence_val[0] == fv && g_w.fence_val[1] == fv, 1);
	expect("sdk first: EINVAL, the CRTC read before the first commit", g_w.getcrtc_n == 1 && g_w.getcrtc_at == 0, 1);
	/* not the first commit (a buffer shown): a page flip with IN_FENCE_FD, never the fallback */
	sdk_first(0, &ds, &dev);
	ds.shown = 0;
	ds.queued = -1;
	memset(&g_w, 0, sizeof g_w);
	g_w.on = 1;
	r = ariel_display_flip(&ds, 1, 8, 1000);
	g_w.on = 0;
	expect("sdk first: a later flip carries IN_FENCE_FD = the kept fd",
	       r == 0 && g_w.n == 1 && g_w.fences[0] == 1 && g_w.fence_val[0] == fv, 1);
	sdk_first(0, &ds, &dev);
	ds.shown = 0;
	ds.queued = -1;
	memset(&g_w, 0, sizeof g_w);
	g_w.on = 1;
	g_w.refuse = 1;
	r = ariel_display_flip(&ds, 1, 8, 1000);
	g_w.on = 0;
	expect("sdk first: a later flip refused EINVAL is an error, no fallback, no CRTC read",
	       r != 0 && g_w.n == 1 && g_w.getcrtc_n == 0, 1);
	/* the control: refused even with ALLOW_MODESET: an error, no third try */
	r = sdk_first(2, &ds, &dev);
	expect("sdk first control: EINVAL with ALLOW_MODESET too: an error after two commits",
	       r != 0 && g_w.n == 2 && ds.queued == -1, 1);
	/* the control: a display without IN_FENCE_FD commits the plane's 10 properties only */
	close(g_sdk_fence_fd);
	g_sdk_fence_fd = -1;
	r = sdk_first(0, &ds, &dev);
	expect("sdk first control: no IN_FENCE_FD: the plane's 10 properties only, no fence",
	       r == 0 && g_w.props[0] == 10 && g_w.fences[0] == 0, 1);
	drmModeFreeCrtc(ds.saved);
	ds.saved = NULL;
	sdk_place_checks();
}

/* ---- the flip published before the CPU sample (sdk/PROPOSAL-display-hotplug.md amendment 2,
 * N-A 3) ----
 * In a child: the first flip's event never comes (title E's run) and the flip worker's sample is
 * made 1.5 s long (the test's hook, ariel_videoout_sample_delay_ms()): buffers 0 and 1 flipped
 * back to back; buffer 0 must be free for the title within the bound + 100 ms (the away at the
 * bound, then buffer 1's flip on the clock within a vblank; 100 ms of margin for the scheduler),
 * and no sample taken in the turns that went away. Removing that guard fails it (the away turn's
 * sample then holds buffer 0); the old order with the guard kept passes here and is seen by the
 * slow-sample-shown test below (the flip event before the sample). */
int ariel_videoout_sample_delay_ms(int ms);
static void slow_sample_away_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	const int bound = 1000;
	g_f.events = 0;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "slow-sample");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, bound);
	ariel_videoout_sample_delay_ms(1500);
	double t0 = now_ms(), freed = -1;
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	while (now_ms() - t0 < 4000.0) {
		if (!ariel_videoout_buffer_busy(1, 0)) {
			freed = now_ms() - t0;
			break;
		}
		clk_sleep_us(1000);
	}
	printf("[videoout] slow sample: display buffer 0 free %.0f ms after the first flip's submit\n", freed);
	unsigned times, backs;
	int away;
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("slow sample: away once (the first commit's event never came)", times == 1 && away, 1);
	expect("slow sample: buffer 0 free within the bound + 100 ms", freed >= 0 && freed <= bound + 100.0, 1);
	expect("slow sample: no sample in the turns that went away", ariel_videoout_sample_delay_ms(0), 1500);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: a flip shown with its event, the sample made 1.5 s long: the title's flip event comes
 * before the sample (within 300 ms: the fake's event at once, a vblank's wait, the scheduler), and
 * the sample is taken (the hook consumed). The old order sends the event after the 1.5 s. */
static void slow_sample_shown_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t300 = 300000;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "slow-sample-shown");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	ariel_videoout_sample_delay_ms(1500);
	double t0 = now_ms();
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	int got = sceKernelWaitEqueue(eq, &fe, 1, &n, &t300);
	printf("[videoout] slow sample (shown): the flip event after %.0f ms\n", now_ms() - t0);
	expect("slow sample shown: the flip event before the sample (within 300 ms)", got, 0);
	expect("slow sample shown: the buffer shown is busy for the title while sampled", ariel_videoout_buffer_busy(1, 0), 1);
	clk_sleep_us(1700000);
	expect("slow sample shown: the sample taken (the hook consumed)", ariel_videoout_sample_delay_ms(0), 0);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child: the launcher closing the title revokes its lease (shell/launcher/launcher.c, Close
 * title); the next flip's atomic commit fails with ENOENT. gone 1: the lease empty, the screen away
 * for good (the flip shown on the clock, no stop, no way back by a commit though the connector is
 * there and the kernel would accept). gone 0, the control: the same ENOENT with the lease still
 * held is a refusal, which stops the run (the child exits 7, no result). */
static void lease_child(int out, int gone)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000;
	unsigned times, backs;
	int away;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "lease");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("lease: the first flip shown (the first commit)", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	g_f.enoent = 1;
	g_f.lease_gone = gone;
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("lease: the refused flip still shown, on the clock", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("lease: away once", times == 1 && away, 1);
	/* the kernel would accept again and the connector is there: still no way back */
	g_f.enoent = 0;
	clk_sleep_us(700000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("lease: no way back after a look", backs == 0 && away, 1);
	expect("lease: no second first commit", g_f.firsts == 1 && g_f.modesets == 0, 1);
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("lease: the next flip shown on the clock", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("lease: no page flip queued (only the first commit)", g_f.flips, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

static void lease_run(int gone)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		lease_child(p[1], gone);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (!gone) {
		/* the control must see the defect: ENOENT with the lease held still stops the run */
		expect("lease control, lease held: the ENOENT refusal stops the run (exit 7, no result)",
		       got != (ssize_t)sizeof st && WIFEXITED(ws) && WEXITSTATUS(ws) == 7, 1);
		return;
	}
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the lease child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* in a child: frame telemetry (sdk/PROPOSAL-frame-telemetry.md 1A). 41 flips on the fake screen,
 * the first a modeset; the events' vblank count jumps by 3 at events 10, 20, 30 and 40 (a picture
 * held 3 vblanks). The records must carry the event's count and time: held 3 exactly there, the
 * screen times 16.67 ms and 50.00 ms. cpu: the control, timed with the CPU's clock after the flip
 * (the counter's way before 2026-11-17): it must not see the long pictures */
void ariel_videoout_frame_ring(struct ariel_frame_ring *ring);

static void pacing_child(int out, int cpu, int ring_fd, int private_map)
{
	if (ring_fd >= 0) {
		/* the records into the ring in shared memory (ARIEL_PERF_FD's way, step 2); the control maps
		 * it private, as a copy the reader never sees */
		struct ariel_frame_ring *ring = ariel_frame_ring_map(ring_fd);
		if (ring && private_map) {
			munmap(ring, sizeof *ring);
			ring = mmap(NULL, sizeof *ring, PROT_READ | PROT_WRITE, MAP_PRIVATE, ring_fd, 0);
			ring = ring == MAP_FAILED ? NULL : ring;
		}
		if (ring)
			ariel_videoout_frame_ring(ring);
		else
			printf("[bad] the shared ring cannot be mapped in the child\n");
	}
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t200 = 200000;
	g_f.events = 1;
	g_f.conn = 1;
	g_f.long_every = 10;
	/* the first flip is the display's first commit, with its own event (amendment 1, M-A): that
	 * event is count 0 and not long, so flip i's event is count i + 2 * (i / 10) as before */
	g_f.long_off = 1;
	g_f.seq = UINT32_MAX;
	g_f.vb0 = 5000000000ull;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "pacing");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	ariel_videoout_frame_clock_cpu(cpu);
	int shown = 0;
	for (int i = 0; i < 41; i++) {
		sceVideoOutSubmitFlip(1, i & 1, 1, 100 + i);
		shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0;
	}
	/* the same buffer asked again: no new picture */
	sceVideoOutSubmitFlip(1, 0, 1, 141);
	shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0;
	expect("pacing: 42 flips shown", shown, 42);
	static struct ariel_frame_rec r[ARIEL_FRAME_RING_N];
	unsigned nr = ariel_videoout_frames(r, ARIEL_FRAME_RING_N);
	expect("pacing: 42 records", nr, 42);
	if (nr == 42) {
		expect("pacing: record 0 is the modeset", (r[0].flags & ARIEL_FR_MODESET) != 0, 1);
		int ev_ok = 1, held_ok = 1, arg_ok = 1;
		for (unsigned i = 1; i <= 40; i++) {
			ev_ok &= r[i].flags == ARIEL_FR_SCREEN && r[i].vblank_seq == (uint32_t)(i + 2u * (i / 10u)) &&
				 r[i].shown_ns == g_f.vb0 + r[i].vblank_seq * F_PERIOD_NS;
			unsigned want = i == 1 ? 0u : i % 10u == 0 ? 3u : 1u;
			held_ok &= r[i].held == want;
			arg_ok &= r[i].flip_arg == 100 + (int64_t)i && r[i].index == (int32_t)(i & 1u) && r[i].n == i;
		}
		expect("pacing: records 1-40 carry the event's count and vblank time", ev_ok, 1);
		expect("pacing: held 3 at records 10, 20, 30, 40, 1 elsewhere, unknown after the modeset", held_ok, 1);
		expect("pacing: flip argument, buffer and number kept", arg_ok, 1);
		expect("pacing: record 41 is the buffer already shown", r[41].flags, ARIEL_FR_SCREEN | ARIEL_FR_SAME);
	}
	struct ariel_frame_stats s;
	ariel_frame_stats(r, nr, 0, UINT64_MAX, &s);
	printf("[videoout] pacing%s: %u pictures, %u times, p50 %.3f ms, p99 %.3f, max %.3f, 1%% low %.2f fps, held "
	       "1:%u 3:%u, median %u, long %u by %u, unmeasured %u, same %u\n", cpu ? " (control, CPU clock)" : "",
	       s.pictures, s.times, s.p50_ns / 1e6, s.p99_ns / 1e6, s.max_ns / 1e6, s.low1_fps, s.held[1], s.held[3],
	       s.held_median, s.long_frames, s.long_vblanks, s.unmeasured, s.same);
	expect("pacing stats: 41 pictures, 39 screen times, 1 not measured (after the modeset), 1 same", s.pictures == 41 &&
	       s.times == 39 && s.unmeasured == 1 && s.same == 1, 1);
	expect("pacing stats: held 1 x35, 3 x4, median 1", s.held[1] == 35 && s.held[3] == 4 && s.held_median == 1, 1);
	expect("pacing stats: 4 long pictures, 8 vblanks over the median", s.long_frames == 4 && s.long_vblanks == 8, 1);
	expect("pacing stats: p50 one period (16.667 ms)", (long long)s.p50_ns, (long long)F_PERIOD_NS);
	expect("pacing stats: max and p99 three periods (50.000 ms)", s.max_ns == 3 * F_PERIOD_NS &&
	       s.p99_ns == 3 * F_PERIOD_NS, 1);
	expect("pacing stats: 1% low 20 fps (the slowest of 39)", (long long)(s.low1_fps * 1000 + 0.5), 20000);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* ring: 0 the port's own ring; 1 a ring in a memfd the child writes and this process reads after
 * it ended (another process, as the launcher's HUD will); 2 the control: the child maps it private,
 * this process must not find the records */
static void pacing_run(int cpu, int ring)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	int fd = ring ? memfd_create("test_videoout-ring", MFD_CLOEXEC) : -1;
	if (ring && fd < 0)
		printf("[bad] memfd_create: %s\n", strerror(errno));
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		pacing_child(p[1], cpu, fd, ring == 2);
		_exit(1);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the pacing child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	if (ring) {
		/* the reader's side: the same 42 records, read from the shared memory after the writer ended */
		static struct ariel_frame_rec r[ARIEL_FRAME_RING_N];
		struct ariel_frame_ring *sh = fd >= 0 ? ariel_frame_ring_map(fd) : NULL;
		bool ready = sh && ariel_frame_ring_ready(sh);
		unsigned n = ready ? ariel_frame_copy(sh, r, ARIEL_FRAME_RING_N) : 0;
		bool same = n == 42 && (r[0].flags & ARIEL_FR_MODESET) && r[41].flags == (ARIEL_FR_SCREEN | ARIEL_FR_SAME);
		for (unsigned i = 1; same && i <= 40; i++)
			same = r[i].flags == ARIEL_FR_SCREEN && r[i].n == i && r[i].flip_arg == 100 + (int64_t)i &&
			       r[i].held == (i == 1 ? 0u : i % 10u == 0 ? 3u : 1u);
		printf("[videoout] shared ring%s: %s, %u record(s) read by the other process\n",
		       ring == 2 ? " (control, mapped private)" : "", ready ? "set up" : "no magic", n);
		if (ring == 1) {
			/* the CSV of the shared ring, drained as ariel-run --perf-csv does: perf_csv_check.sh
			 * reads it in make check (and a copy with a row cut out, its control) */
			FILE *cf = ready ? fopen("test_videoout_perf.csv", "w") : NULL;
			uint64_t next = 0, lost = 0, rows = 0;
			if (cf) {
				fputs(ARIEL_FRAME_CSV_HEADER, cf);
				for (unsigned k; (k = ariel_frame_drain(sh, &next, r, 16u, &lost));)
					for (unsigned i = 0; i < k; i++, rows++)
						ariel_frame_csv_row(cf, &r[i]);
				fclose(cf);
			}
			expect("shared ring: drained into test_videoout_perf.csv, 42 rows, none lost", cf && rows == 42 && !lost, 1);
			expect("shared ring: set up by the writer (magic, size)", ready, 1);
			expect("shared ring: the other process reads the 42 records, held 3 at 10/20/30/40", same, 1);
		} else {
			expect("shared ring control: a private mapping, the other process finds nothing", !ready && !same, 1);
		}
		if (sh)
			munmap(sh, sizeof *sh);
		close(fd);
		if (ring == 2)
			return;         /* the child's own checks ran in the shared run already */
	}
	if (cpu) {
		/* the control must see the defect: the CPU's clock misses the scripted long pictures */
		printf("[videoout] pacing control: %d of its %d checks failed (must be some)\n", st[1], st[0]);
		expect("pacing control: the CPU clock fails the pacing checks", st[1] > 0, 1);
		return;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* GPU time per frame, step 2 (sdk/PROPOSAL-gpu-frame-time.md): the values a flip carries land in
 * its own record and CSV row. The worker's flips bring their frame (ariel_videoout_submit_flip_gpu);
 * the title's CPU flips take theirs from the source at submission (3A), flagged; before a source is
 * set they have none. Headless (the vblank clock). The control hands each flip's values to the next
 * record (ariel_videoout_frame_gpu_late): the checks must fail. */
static int g_take_n;
static int fake_take(uint32_t *gpu_ns, uint32_t *extra_ns)
{
	if (g_take_n++ == 1)
		return 0;               /* the second CPU flip: a stamp missing */
	*gpu_ns = 7000000u;
	*extra_ns = 0;
	return 1;
}

static void gpu_child(int out, int ctl)
{
	uint64_t eq;
	struct ariel_kevent fe;
	int n, shown = 0;
	unsigned t200 = 200000;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "gpu");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_frame_gpu_late(ctl);
	sceVideoOutSubmitFlip(1, 0, 1, 1);                              /* the CPU's, no source yet */
	shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0;
	ariel_videoout_gpu_source(fake_take);
	ariel_videoout_submit_flip_gpu(1, 1, 1, 2, 5000000u, 26000u, ARIEL_FR_GPU);    /* the worker's, known */
	shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0;
	ariel_videoout_submit_flip_gpu(1, 0, 1, 3, 123u, 456u, 0);      /* the worker's, unknown: values dropped */
	shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0;
	sceVideoOutSubmitFlip(1, 1, 1, 4);                              /* the CPU's: the source, known */
	shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0;
	sceVideoOutSubmitFlip(1, 0, 1, 5);                              /* the CPU's: the source, unknown */
	shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0;
	ariel_videoout_submit_flip_gpu(1, 1, 1, 6, 4000000u, 0, ARIEL_FR_GPU);     /* the worker's: no take */
	shown += sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0;
	expect("gpu: 6 flips shown", shown, 6);
	static struct ariel_frame_rec r[ARIEL_FRAME_RING_N];
	unsigned nr = ariel_videoout_frames(r, ARIEL_FRAME_RING_N);
	static const uint32_t want[6][3] = {
		{ 0, 0, 0 }, { 5000000u, 26000u, ARIEL_FR_GPU }, { 0, 0, 0 },
		{ 7000000u, 0, ARIEL_FR_GPU | ARIEL_FR_GPU_CPUFLIP }, { 0, 0, ARIEL_FR_GPU_CPUFLIP }, { 4000000u, 0, ARIEL_FR_GPU },
	};
	int ok = nr == 6;
	for (unsigned i = 0; ok && i < 6; i++) {
		ok = r[i].gpu_ns == want[i][0] && r[i].gpu_extra_ns == want[i][1] && r[i].gpu_flags == want[i][2] &&
		     r[i].flip_arg == 1 + (int64_t)i && (r[i].flags & ARIEL_FR_CLOCK);
		if (!ok)
			printf("[videoout] gpu%s: record %u: %u ns, extra %u, flags %#x (want %u, %u, %#x)\n",
			       ctl ? " (control)" : "", i, r[i].gpu_ns, r[i].gpu_extra_ns, r[i].gpu_flags, want[i][0],
			       want[i][1], want[i][2]);
	}
	expect("gpu: each flip's GPU time in its own record (the worker's given, the CPU's taken and flagged, an "
	       "unknown one empty, none before the source)", ok, 1);
	expect("gpu: the worker's flips do not take the CPU flips' time (the source asked twice)", g_take_n, 2);
	char *csv = NULL;
	size_t len = 0;
	FILE *mf = open_memstream(&csv, &len);
	if (mf) {
		for (unsigned i = 0; i < nr && i < 6; i++)
			ariel_frame_csv_row(mf, &r[i]);
		fclose(mf);
	}
	char rows[6][160];
	unsigned nrow = 0;
	for (char *line = csv, *nl; line && *line && nrow < 6; line = nl + 1) {
		if (!(nl = strchr(line, '\n')))
			break;
		snprintf(rows[nrow++], sizeof rows[0], "%.*s", (int)(nl - line), line);
	}
	int commas = 1;
	for (unsigned i = 0; i < nrow; i++) {
		unsigned c = 0;
		for (const char *p = rows[i]; *p; p++)
			c += *p == ',';
		commas &= c == 12;
	}
	const size_t l1 = nrow > 1 ? strlen(rows[1]) : 0, l4 = nrow > 4 ? strlen(rows[4]) : 0;
	expect("gpu csv: 13 columns; the known row ends 5000000,26000, the unknown one with two empty columns",
	       nrow == 6 && commas && l1 > 14 && !strcmp(rows[1] + l1 - 14, ",5000000,26000") && l4 > 2 &&
	       !strcmp(rows[4] + l4 - 2, ",,"), 1);
	free(csv);
	/* the same rows to a file: make check runs perf_csv_check.sh --gpu on it (and on the pacing CSV,
	 * which has no GPU time: its control) */
	FILE *gf = ctl ? NULL : fopen("test_videoout_gpu.csv", "w");
	if (gf) {
		fputs(ARIEL_FRAME_CSV_HEADER, gf);
		for (unsigned i = 0; i < nr && i < 6; i++)
			ariel_frame_csv_row(gf, &r[i]);
		fclose(gf);
	}
	struct ariel_frame_stats s;
	ariel_frame_stats(r, nr, 0, UINT64_MAX, &s);
	printf("[videoout] gpu%s: %u of %u flips with GPU time, p50 %.3f ms, max %.3f, extra p50 %.3f\n",
	       ctl ? " (control)" : "", s.gpu_known, s.gpu_flips, s.gpu_p50_ns / 1e6, s.gpu_max_ns / 1e6,
	       s.gpu_extra_p50_ns / 1e6);
	expect("gpu stats: 3 of 6 known, p50 5 ms, max 7 ms, p99 7 ms", s.gpu_known == 3 && s.gpu_flips == 6 &&
	       s.gpu_p50_ns == 5000000u && s.gpu_max_ns == 7000000u && s.gpu_p99_ns == 7000000u, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

static void gpu_run(int ctl)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		gpu_child(p[1], ctl);
		_exit(1);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the gpu child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	if (ctl) {
		printf("[videoout] gpu control: %d of its %d checks failed (must be some)\n", st[1], st[0]);
		expect("gpu control: the values handed to the next record fail the checks", st[1] > 0, 1);
		return;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* ---- ariel-run --pad-control's `frame` (sdk/PROPOSAL-scripted-input.md step 2) ----
 * In a child, headless (the flips on the clock): two tiled 200x130 R8G8B8A8 buffers registered, each
 * 256 x 256 pixels with its 128 x 128 blocks (the frame dump's size), filled with different bytes. A
 * request, then a flip of buffer 0: frame-1.bin must be buffer 0 byte for byte, frame-1.txt its
 * frames.txt line, and the reply the path and the fields; a second request while the first is
 * pending is refused naming it. Then a request and a flip of buffer 1: frame-2.bin is buffer 1. The
 * control (ctl 1, the test's hook): the copy taken from the next slot's buffer instead of the shown
 * one must fail the byte checks. */
int ariel_videoout_frame_ask(const char *dir, unsigned *n, char *why, size_t why_n);
int ariel_videoout_frame_poll(unsigned n, char *out, size_t out_n);
int ariel_videoout_last_sample(uint64_t *sig);
void ariel_videoout_frame_next_buffer(int on);
#define FR_BYTES (256u * 256u * 4u)
/* the request's file once written (virtual time, 2 s at most): 1 and the reply's fields, else 0 */
static int frame_wait(unsigned n, char *out, size_t out_n)
{
	int r = 0;
	for (int i = 0; i < 2000 && !(r = ariel_videoout_frame_poll(n, out, out_n)); i++)
		clk_sleep_us(1000);
	return r;
}
/* the file's bytes equal buf's (exactly FR_BYTES of them) */
static int file_is(const char *path, const uint8_t *buf)
{
	static uint8_t back[FR_BYTES + 1];
	FILE *f = fopen(path, "rb");
	size_t got = f ? fread(back, 1, sizeof back, f) : 0;
	if (f)
		fclose(f);
	return got == FR_BYTES && !memcmp(back, buf, FR_BYTES);
}
/* the reply printed with its 8th field (ms since the start) as MS: libs/videoout.c's start time is
 * read before the virtual clock is installed, so it differs between two runs (the log's diff) */
static void frame_print(const char *tag, const char *r)
{
	char buf[600];
	size_t o = 0;
	int field = 1;
	for (const char *c = r; *c && o + 3 < sizeof buf; c++) {
		if (*c == ' ')
			field++;
		if (field == 8 && *c != ' ') {
			if (c == r || c[-1] == ' ')
				o += (size_t)snprintf(buf + o, sizeof buf - o, "MS");
			continue;
		}
		buf[o++] = *c;
	}
	buf[o] = 0;
	printf("[videoout] frame: %s: %s\n", tag, buf);
}
static void frame_child(int out, int ctl)
{
	const char *dir = ctl ? "/tmp/ariel_vo_frame_ctl" : "/tmp/ariel_vo_frame";
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t200 = 200000;
	mkdir(dir, 0700);
	uint8_t *b[2];
	for (int k = 0; k < 2; k++) {
		/* fixed addresses (the log names them; ASLR would change it between the two runs), past the
		 * main buffers' */
		void *va = (void *)(uintptr_t)(0x229000000ull + (uint64_t)k * 0x100000ull);
		b[k] = mmap(va, FR_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
		if (b[k] != va)
			_exit(1);
		for (uint32_t i = 0; i < FR_BYTES / 4u; i++)
			((uint32_t *)(void *)b[k])[i] = (i + 1u) * (k ? 2246822519u : 2654435761u);
	}
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "frame");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 200, 130, 8, 0, 0);
	const void *bufs[8] = { b[0], NULL, NULL, NULL, b[1], NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_frame_next_buffer(ctl);
	char r[600], why[300], path[300], layout[16];
	unsigned fn = 0, w = 0, h = 0, pitch = 0;
	unsigned long long pf = 0, bytes = 0, ms = 0;
	double copy = -1;
	expect("frame: the request taken, frame-1", ariel_videoout_frame_ask(dir, &fn, why, sizeof why) == 0 && fn == 1, 1);
	unsigned fn2 = 0;
	expect("frame: a second request while one is pending refused, naming it",
	       ariel_videoout_frame_ask(dir, &fn2, why, sizeof why) == -1 && !strncmp(why, "frame-1 still pending", 21), 1);
	printf("[videoout] frame: the second request: %s\n", why);
	expect("frame: pending before any flip", ariel_videoout_frame_poll(1, r, sizeof r), 0);
	uint64_t ls = 0, ws = 0, ws0 = 0;
	if (!ctl)
		expect("status sample: none before any flip", ariel_videoout_last_sample(&ls), -1);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("frame: buffer 0 shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t200), 0);
	expect("frame: frame-1 written", frame_wait(1, r, sizeof r), 1);
	frame_print("frame-1", r);
	expect("frame: the reply's fields", sscanf(r, "%299s %u %u %15s %u %llx %llu %llu copy_ms=%lf", path, &w, &h, layout,
	       &pitch, &pf, &bytes, &ms, &copy) == 9 && !strcmp(path, ctl ? "/tmp/ariel_vo_frame_ctl/frame-1.bin" :
	       "/tmp/ariel_vo_frame/frame-1.bin") && w == 200 && h == 130 && !strcmp(layout, "tiled") && pitch == 256 &&
	       pf == 0x8000000022000000ull && bytes == FR_BYTES && copy >= 0, 1);
	expect("frame: frame-1.bin is the shown buffer 0, byte for byte", file_is(path, b[0]), 1);
	/* the status line's sample (ariel-run --pad-control): the flip worker's stored lit and sig are
	 * the shown buffer's, as ariel_videoout_sample gives them (the store follows the copy: waited) */
	if (!ctl) {
		int wl = ariel_videoout_sample(b[0], 200, 130, 0, 0x8000000022000000ull, &ws0), ll = -1;
		for (int i = 0; i < 1000 && (ll = ariel_videoout_last_sample(&ls)) < 0; i++)
			clk_sleep_us(1000);
		expect("status sample: buffer 0's lit and sig stored", wl >= 0 && ll == wl && ls == ws0, 1);
	}
	char txt[300], line[300] = "", want[200];
	snprintf(txt, sizeof txt, "%s/frame-1.txt", dir);
	FILE *f = fopen(txt, "r");
	if (f) {
		if (!fgets(line, sizeof line, f))
			line[0] = 0;
		fclose(f);
	}
	snprintf(want, sizeof want, "frame-1.bin 200 130 tiled 256 0x8000000022000000 %u %llu\n", FR_BYTES, ms);
	expect("frame: frame-1.txt is its frames.txt line", !strcmp(line, want), 1);
	struct stat st;
	expect("frame: the file's mode 0600", stat(path, &st) == 0 && (st.st_mode & 0777) == 0600, 1);
	/* the next request: buffer 1 shown */
	expect("frame: the next request taken, frame-2", ariel_videoout_frame_ask(dir, &fn, why, sizeof why) == 0 && fn == 2, 1);
	expect("frame: the old number is not the last request", ariel_videoout_frame_poll(1, why, sizeof why), -1);
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("frame: buffer 1 shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t200), 0);
	expect("frame: frame-2 written", frame_wait(2, r, sizeof r), 1);
	frame_print("frame-2", r);
	snprintf(path, sizeof path, "%s/frame-2.bin", dir);
	expect("frame: frame-2.bin is the shown buffer 1, byte for byte", file_is(path, b[1]), 1);
	if (!ctl) {
		int wl = ariel_videoout_sample(b[1], 200, 130, 0, 0x8000000022000000ull, &ws), ll = -1;
		for (int i = 0; i < 1000 && ((ll = ariel_videoout_last_sample(&ls)) < 0 || ls == ws0); i++)
			clk_sleep_us(1000);
		expect("status sample: buffer 1's lit and sig stored (another sig)", ll == wl && ls == ws && ws != ws0, 1);
	}
	for (int k = 1; k <= 2; k++)
		for (int e = 0; e < 2; e++) {
			snprintf(path, sizeof path, "%s/frame-%d.%s", dir, k, e ? "txt" : "bin");
			unlink(path);
		}
	rmdir(dir);
	int res[2] = { g_checks, g_bad };
	write(out, res, sizeof res);
	_exit(0);
}

static void frame_run(int ctl)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		frame_child(p[1], ctl);
		_exit(1);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the frame child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	if (ctl) {
		if (st[1] > 0)
			printf("[videoout] frame control (the next slot's buffer copied): %d of its %d checks bad, failed as "
			       "it must\n", st[1], st[0]);
		expect("frame control: the next slot's buffer copied fails the byte checks", st[1] > 0, 1);
		return;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* the ring alone (frame_ring.h): order across the wrap, the copy's limit, the clock's records */
static void ring_checks(void)
{
	static struct ariel_frame_ring ring;
	static struct ariel_frame_rec out[ARIEL_FRAME_RING_N];
	memset(&ring, 0, sizeof ring);
	for (unsigned i = 0; i < 1500; i++) {
		struct ariel_frame_rec r = { .flags = ARIEL_FR_CLOCK, .vblank_seq = 2u * i, .held = i ? 2u : 0u,
					     .shown_ns = 1000000000ull + 2u * i * F_PERIOD_NS, .submitted_ns = 1000000000ull + 2u * i * F_PERIOD_NS - 5000000u };
		ariel_frame_push(&ring, &r);
	}
	unsigned n = ariel_frame_copy(&ring, out, ARIEL_FRAME_RING_N);
	int order = n == ARIEL_FRAME_RING_N - 64u;
	for (unsigned i = 0; order && i < n; i++)
		order = out[i].n == 1500u - n + i;
	expect("ring: after 1500 pushes the copy holds the last 960 in order", order, 1);
	struct ariel_frame_stats s;
	ariel_frame_stats(out, n, 0, UINT64_MAX, &s);
	expect("ring: 30 fps on the clock: every picture held 2, p50 33.333 ms, latency 5 ms",
	       s.held[2] == n - 1 && s.held_median == 2 && !s.long_frames && s.p50_ns == 2 * F_PERIOD_NS &&
	       s.latency_p50_ns == 5000000u, 1);
	/* a window: the pictures shown in [t, t + 1 s) */
	uint64_t t = out[100].shown_ns;
	ariel_frame_stats(out, n, t, t + 1000000000ull, &s);
	expect("ring: one second of a 30 fps clock holds 30 pictures (fps 30)", s.pictures == 30 &&
	       (unsigned)(s.fps + 0.5) == 30, 1);

	/* the drain (the CSV's reader): every record once, in order; a lap counted, not hidden */
	ariel_frame_ring_init(&ring);
	uint64_t next = 0, lost = 0, seen = 0, want = 0;
	int in_order = 1;
	for (unsigned i = 0; i < 100; i++) {
		struct ariel_frame_rec r = { .flags = ARIEL_FR_CLOCK, .vblank_seq = i };
		ariel_frame_push(&ring, &r);
	}
	for (unsigned k; (k = ariel_frame_drain(&ring, &next, out, 64u, &lost));)
		for (unsigned i = 0; i < k; i++, seen++)
			in_order &= out[i].n == want++;
	expect("drain: 100 records in 64-record pieces, in order, none lost", seen == 100 && in_order && !lost &&
	       next == 100, 1);
	for (unsigned i = 0; i < 1500; i++) {   /* the reader asleep while the writer laps it */
		struct ariel_frame_rec r = { .flags = ARIEL_FR_CLOCK, .vblank_seq = 100u + i };
		ariel_frame_push(&ring, &r);
	}
	seen = 0;
	want = 1600u - ARIEL_FRAME_RING_N + 1u;  /* record 576's slot is the one a push of 1600 would fill */
	for (unsigned k; (k = ariel_frame_drain(&ring, &next, out, 256u, &lost));)
		for (unsigned i = 0; i < k; i++, seen++)
			in_order &= out[i].n == want++;
	printf("[videoout] drain after a lap: %llu record(s) read, %llu lost\n", (unsigned long long)seen,
	       (unsigned long long)lost);
	expect("drain control: lapped by 1500 pushes, the 476 overwritten and the one a next push would overwrite "
	       "counted lost (477), the last 1023 read in order", seen == ARIEL_FRAME_RING_N - 1u &&
	       lost == 1600u - ARIEL_FRAME_RING_N - 100u + 1u && in_order, 1);

	/* the CSV rows: frame_csv.h's columns, then the record's; counts only where they are counts */
	static const struct ariel_frame_rec rows[4] = {
		{ .n = 0, .submitted_ns = 900, .shown_ns = 1000, .flip_arg = 7, .vblank_seq = 0, .flags = ARIEL_FR_SCREEN | ARIEL_FR_MODESET },
		{ .n = 1, .submitted_ns = 1900, .shown_ns = 2000, .flip_arg = 8, .vblank_seq = 41, .held = 0, .flags = ARIEL_FR_SCREEN, .index = 1 },
		{ .n = 2, .submitted_ns = 2900, .shown_ns = 3000, .flip_arg = -1, .vblank_seq = 44, .held = 3, .flags = ARIEL_FR_SCREEN, .index = -2 },
		{ .n = 3, .submitted_ns = 3900, .shown_ns = 4000, .flip_arg = 9, .vblank_seq = 44, .flags = ARIEL_FR_SCREEN | ARIEL_FR_SAME, .index = 1 },
	};
	static const char want_csv[] = ARIEL_FRAME_CSV_HEADER
		"0,,900,,,1000,,,9,0,7,,\n"
		"1,,1900,,,2000,41,,1,1,8,,\n"
		"2,,2900,,,3000,44,3,1,-2,-1,,\n"
		"3,,3900,,,4000,,,5,1,9,,\n";
	char *csv = NULL;
	size_t csv_len = 0;
	FILE *mf = open_memstream(&csv, &csv_len);
	if (mf) {
		fputs(ARIEL_FRAME_CSV_HEADER, mf);
		for (unsigned i = 0; i < 4; i++)
			ariel_frame_csv_row(mf, &rows[i]);
		fclose(mf);
	}
	expect("csv: header and 4 rows as written by hand (the modeset and the same buffer without a count)",
	       csv && !strcmp(csv, want_csv), 1);
	if (csv && strcmp(csv, want_csv))
		printf("[videoout] csv written:\n%s", csv);
	/* the control: the same buffer's row with its seq printed, as a writer that prints every seq would */
	static const char ctl_csv[] = ARIEL_FRAME_CSV_HEADER
		"0,,900,,,1000,,,9,0,7,,\n"
		"1,,1900,,,2000,41,,1,1,8,,\n"
		"2,,2900,,,3000,44,3,1,-2,-1,,\n"
		"3,,3900,,,4000,44,,5,1,9,,\n";
	expect("csv control: a row with the same buffer's seq printed differs", csv && strcmp(csv, ctl_csv) != 0, 1);
	free(csv);
}

/* the host's real time, outside the seam: only to prove that a stall happened, never printed */
static double real_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* ebusy_child(bound 1000) in a child whose stdout is captured (a memfd): its log into buf, its
 * checks and bad ones into st ({1, 1} when it ended without them), the child's real time */
static size_t ebusy_capture(int stall_ms, int seam, char *buf, size_t cap, int st[2], double *real)
{
	int p[2];
	int fd = memfd_create("test_videoout-stall", MFD_CLOEXEC);
	buf[0] = 0;
	st[0] = st[1] = 1;
	fflush(stdout);
	if (fd < 0 || pipe(p)) {
		printf("[bad] stall: no memfd or pipe\n");
		return 0;
	}
	g_stall_ms = stall_ms;
	g_stall_seam = seam;
	double r0 = real_ms();
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		dup2(fd, 1);
		g_checks = g_bad = 0;
		ebusy_child(p[1], 1000);
	}
	g_stall_ms = g_stall_seam = 0;
	close(p[1]);
	int got_st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], got_st, sizeof got_st);
	close(p[0]);
	waitpid(c, &ws, 0);
	*real = real_ms() - r0;
	if (got == (ssize_t)sizeof got_st)
		st[0] = got_st[0], st[1] = got_st[1];
	ssize_t n = pread(fd, buf, cap - 1, 0);
	close(fd);
	buf[n > 0 ? n : 0] = 0;
	return n > 0 ? (size_t)n : 0;
}

/* the stall proof (the virtual clock's guarantee, tools/README.md "The virtual clock"): the ebusy
 * case, whose checks judge the bound in time, run plain and with the flip worker stalled for real
 * for 300 ms inside the fake flip op (a raw nanosleep syscall, not the seam: what a host scheduler
 * stall does to it). The stalled run's whole log must equal the plain one, byte for byte. The
 * control: the same 300 ms through the seam (virtual time) must change the log (the refused flip
 * then shown 1300 ms after its submit, past the 1100 ms check) */
static void stall_checks(void)
{
	static char plain[65536], real[65536], seam[65536];
	int st_p[2], st_r[2], st_s[2];
	double rt_p, rt_r, rt_s;
	size_t np = ebusy_capture(0, 0, plain, sizeof plain, st_p, &rt_p);
	size_t nr = ebusy_capture(300, 0, real, sizeof real, st_r, &rt_r);
	size_t ns = ebusy_capture(300, 1, seam, sizeof seam, st_s, &rt_s);
	(void)rt_p;
	(void)rt_s;
	printf("[videoout] stall: the ebusy case's log %zu bytes plain, %zu with a real 300 ms stall, %zu with the "
	       "stall through the seam (control)\n", np, nr, ns);
	expect("stall: the plain ebusy case passes (its log the reference)", np > 0 && st_p[0] > 0 && st_p[1] == 0, 1);
	expect("stall: the flip worker stalled for real (the child took >= 300 ms of real time)", rt_r >= 300.0, 1);
	const int same = np == nr && !memcmp(plain, real, np);
	expect("stall: the log with a real 300 ms stall equals the plain one, byte for byte", same, 1);
	expect("stall: the same checks and results with the real stall", st_r[0] == st_p[0] && st_r[1] == st_p[1], 1);
	if (!same)
		printf("[videoout] stall: the plain log:\n%s[videoout] stall: the stalled log:\n%s", plain, real);
	expect("stall control: the same 300 ms through the seam changes the log and fails a timing check",
	       ns > 0 && (ns != np || memcmp(plain, seam, np)) && st_s[1] > 0, 1);
}

static void ebusy_run(int bound)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		ebusy_child(p[1], bound);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (!bound) {
		/* the control must see the defect: the old refusal stops the run */
		expect("ebusy control, no bound: the refusal stops the run (exit 7, no result)",
		       got != (ssize_t)sizeof st && WIFEXITED(ws) && WEXITSTATUS(ws) == 7, 1);
		return;
	}
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the ebusy child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* ---- the system holding the screen (sdk/PROPOSAL-home-with-title-open.md 1A, step 1) ----
 * In a child, on the fake display with the 1 s bound and a status page: the launcher's side sets
 * `hold` and ARIEL_SYS_DISPLAY_HELD and waits for `held_ack` (its bound 100 ms), with the title
 * idle and then while it flips; held, the flips go on the clock with no page flip; cleared, the
 * answer goes to 0 and the title's latest buffer comes back by a modeset, then page flips.
 * ctl: the control, the page not read (the old runtime): no answer and the flip page flipped. */
void ariel_videoout_screen_held(unsigned *times, int *held, int off);

static double held_wait_ack(struct ariel_frame_ring *pg, uint32_t want, double max_ms)
{
	double t0 = now_ms();
	while (ariel_system_held_ack(pg) != want && now_ms() - t0 < max_ms)
		clk_sleep_us(1000);
	return now_ms() - t0;
}

static void held_child(int out, int ctl)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n, away, held;
	unsigned t2s = 2000000, t200 = 200000, times, backs, htimes;
	struct ariel_frame_ring *pg = calloc(1, sizeof *pg);
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "held");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	g_ariel.system_page = pg;
	ariel_videoout_screen_held(&htimes, &held, ctl);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("held: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("held: the second flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	if (ctl) {
		/* the control must see the defect: the hold never answered, the title flips on screen */
		__atomic_store_n(&pg->hold, 1u, __ATOMIC_RELEASE);
		ariel_system_set(pg, ARIEL_SYS_DISPLAY_HELD);
		held_wait_ack(pg, 1, 150.0);
		expect("held control, the page not read: no answer in 150 ms", ariel_system_held_ack(pg), 0);
		int pf = g_f.flips;
		sceVideoOutSubmitFlip(1, 0, 1, 3);
		sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s);
		expect("held control: the title's flip page flipped over the system's screen", g_f.flips - pf, 1);
		int st[2] = { g_checks, g_bad };
		write(out, st, sizeof st);
		_exit(0);
	}
	/* the title idle: answered by the worker's idle look */
	__atomic_store_n(&pg->hold, 1u, __ATOMIC_RELEASE);
	ariel_system_set(pg, ARIEL_SYS_DISPLAY_HELD);
	double ms = held_wait_ack(pg, 1, 1000.0);
	printf("[videoout] held: hold 1 answered after %.1f ms (the title idle)\n", ms);
	expect("held: hold 1 answered within the launcher's 100 ms (title idle)", ms <= 100.0, 1);
	ariel_videoout_screen_held(&htimes, &held, -1);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("held: held once, now", htimes == 1 && held, 1);
	expect("held: the screen away for it", times == 1 && away, 1);
	/* held: flips on the clock, none asked of the display */
	int pf = g_f.flips, pm = g_f.modesets, p1 = g_f.firsts, ok = 1;
	for (int i = 0; i < 4; i++) {
		double a = now_ms();
		sceVideoOutSubmitFlip(1, 1 - (i & 1), 1, 10 + i);
		ok &= sceKernelWaitEqueue(eq, &fe, 1, &n, &t200) == 0 && now_ms() - a <= 40.0;
	}
	expect("held: 4 flips each shown on the clock within 40 ms", ok, 1);
	expect("held: no page flip and no modeset asked of the display", g_f.flips - pf + g_f.modesets - pm, 0);
	/* the monitor's own look finds it there: still held, no way back */
	g_f.uevent = 1;
	clk_sleep_us(30000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("held: a uevent with the monitor there does not bring the screen back", backs == 0 && away, 1);
	/* given back (the title idle): the answer 0, the latest buffer (0) by a first commit */
	ariel_system_set(pg, 0);
	ms = held_wait_ack(pg, 0, 1000.0);
	clk_sleep_us(30000);
	ariel_videoout_screen_away(&times, &backs, &away);
	ariel_videoout_screen_held(&htimes, &held, -1);
	printf("[videoout] held: given back, answered after %.1f ms\n", ms);
	expect("held: given back, answered 0 within 100 ms", ms <= 100.0, 1);
	expect("held: not held, the screen back", !held && backs == 1 && !away, 1);
	expect("held: back by one first commit, no modeset", g_f.firsts - p1 == 1 && g_f.modesets == pm, 1);
	pf = g_f.flips;
	sceVideoOutSubmitFlip(1, 1, 1, 20);
	expect("held: back, the flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("held: back, by a page flip", g_f.flips - pf, 1);
	/* hold 2 while the title flips: answered on the flip path */
	__atomic_store_n(&pg->hold, 2u, __ATOMIC_RELEASE);
	ariel_system_set(pg, ARIEL_SYS_DISPLAY_HELD);
	double t0 = now_ms();
	for (int i = 0; i < 12 && ariel_system_held_ack(pg) != 2; i++) {
		sceVideoOutSubmitFlip(1, i & 1, 1, 30 + i);
		sceKernelWaitEqueue(eq, &fe, 1, &n, &t200);
	}
	ms = now_ms() - t0;
	printf("[videoout] held: hold 2 answered after %.1f ms (the title flipping)\n", ms);
	expect("held: hold 2 answered within 100 ms (title flipping)", ariel_system_held_ack(pg) == 2 && ms <= 100.0, 1);
	pf = g_f.flips;
	sceVideoOutSubmitFlip(1, 0, 1, 50);
	expect("held: hold 2, the flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("held: hold 2, on the clock", g_f.flips - pf, 0);
	ariel_videoout_screen_held(&htimes, &held, -1);
	expect("held: held twice", htimes, 2);
	ariel_system_set(pg, 0);
	expect("held: hold 2 given back", held_wait_ack(pg, 0, 1000.0) <= 100.0, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* ---- a hold during the system's blocking modeset apart (shell/launcher/hold.h's order) ----
 * In a child, the wedge of wedge_child() with a status page: a hold set while the slow modeset
 * runs is not answered during it (the launcher would commit behind the blocking one, stalled in
 * take(); with no answer in 100 ms it revokes instead), answered at the first look after it ended;
 * given back, the screen returns by a first commit through the flip op. The mutation (the hold
 * answered during the modeset) must fail it. */
static int g_ha_fail;   /* held_apart_child: 1, the modeset apart refused (take() clears the wedge) */

static void held_apart_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n, away, held;
	unsigned t2s = 2000000, t3s = 3000000, times, backs, htimes;
	struct ariel_frame_ring *pg = calloc(1, sizeof *pg);
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "heldapart");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	ariel_videoout_screen_force_ms(1000);
	g_ariel.system_page = pg;
	ariel_videoout_screen_held(&htimes, &held, 0);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("held apart: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("held apart: the second flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	g_f.events = 0;
	g_f.modeset_ms = g_ha_fail ? 800 : 1500;
	g_f.modeset_fail = g_ha_fail;
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("held apart: the flip with no event shown on the clock", sceKernelWaitEqueue(eq, &fe, 1, &n, &t3s), 0);
	g_f.wedged = 1;
	double t0 = now_ms();
	while (!g_f.in_modeset && now_ms() - t0 < 3000.0)
		clk_sleep_us(1000);
	expect("held apart: the modeset apart running", g_f.in_modeset, 1);
	int firsts0 = g_f.firsts;
	__atomic_store_n(&pg->hold, 1u, __ATOMIC_RELEASE);
	ariel_system_set(pg, ARIEL_SYS_DISPLAY_HELD);
	held_wait_ack(pg, 1, 300.0);
	expect("held apart: no answer in 300 ms while the modeset runs", ariel_system_held_ack(pg) == 0 &&
	       g_f.in_modeset, 1);
	ariel_videoout_screen_held(&htimes, &held, -1);
	expect("held apart: not counted held while unanswered", htimes == 0 && !held, 1);
	while (g_f.in_modeset && now_ms() - t0 < 5000.0)
		clk_sleep_us(1000);
	double ms = held_wait_ack(pg, 1, 1000.0);
	printf("[videoout] held apart: hold 1 answered %.1f ms after the modeset ended\n", ms);
	expect("held apart: answered within 100 ms after the modeset ended", ariel_system_held_ack(pg) == 1 &&
	       ms <= 100.0, 1);
	clk_sleep_us(50000);
	if (g_ha_fail) {        /* the launcher's take() replaced the plane's state: the wedge gone */
		g_f.wedged = 0;
		g_f.events = 1;
	}
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("held apart: held, the screen still away", away && backs == 0, 1);
	/* given back: the screen by a first commit through the flip op, no second modeset */
	ariel_system_set(pg, 0);
	ms = held_wait_ack(pg, 0, 1000.0);
	clk_sleep_us(100000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("held apart: given back, answered 0 within 100 ms", ms <= 100.0, 1);
	expect("held apart: back by one first commit, one modeset in all", !away && backs == 1 &&
	       g_f.firsts - firsts0 == 1 && g_f.modesets == 1, 1);
	sceVideoOutSubmitFlip(1, 1, 1, 4);
	expect("held apart: back, the next flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

static void held_apart_run(int fail)
{
	g_ha_fail = fail;
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		held_apart_child(p[1]);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the held-apart child ended without its result\n");
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

static void held_run(int ctl)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		held_child(p[1], ctl);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the held child (control %d) ended without its result\n", ctl);
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* ---- the hold while the title loads (before port 1's first flip: no flip worker yet) ----
 * In a child, on the fake display: the page given (ariel_run's ariel_videoout_held_early()), the
 * title's screen not up yet (its buffers not registered). The hold answered within 100 ms by the
 * early look ("answered only"); the screen coming up while held goes away at once with no commit;
 * the title's first flip shown on the clock (no page flip, no modeset over the system's screen);
 * cleared: answered 0, then its latest buffer by one first commit and page flips.
 * ctl: the control, no look before the first flip (the runtime of step 1): no answer in 150 ms. */
void ariel_videoout_held_early(void);
void ariel_videoout_held_early_off(int off);
void ariel_videoout_screen_fake_up(int up);

static void held_early_child(int out, int ctl)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	uint64_t eq;
	struct ariel_kevent fe;
	int n, away, held;
	unsigned t2s = 2000000, t200 = 200000, times, backs, htimes;
	struct ariel_frame_ring *pg = calloc(1, sizeof *pg);
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "early");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	ariel_videoout_screen_fake_up(0);       /* loading: the title's screen not up yet */
	g_ariel.system_page = pg;
	ariel_videoout_held_early_off(ctl);
	ariel_videoout_held_early();
	clk_sleep_us(20000);
	__atomic_store_n(&pg->hold, 1u, __ATOMIC_RELEASE);
	ariel_system_set(pg, ARIEL_SYS_DISPLAY_HELD);
	if (ctl) {
		held_wait_ack(pg, 1, 150.0);
		expect("early control, no look before the first flip: no answer in 150 ms (the launcher revokes)",
		       ariel_system_held_ack(pg), 0);
		int st[2] = { g_checks, g_bad };
		write(out, st, sizeof st);
		_exit(0);
	}
	double ms = held_wait_ack(pg, 1, 1000.0);
	printf("[videoout] early: hold 1 answered after %.1f ms (the title loading, no flip yet)\n", ms);
	expect("early: hold 1 answered within 100 ms before any flip", ms <= 100.0, 1);
	ariel_videoout_screen_held(&htimes, &held, -1);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("early: held, the screen not up: answered only (not away)", held && !away, 1);
	int pf = g_f.flips, pm = g_f.modesets, p1 = g_f.firsts;
	ariel_videoout_screen_fake_up(1);       /* its buffers registered: the screen up while held */
	clk_sleep_us(40000);
	ariel_videoout_screen_away(&times, &backs, &away);
	expect("early: the screen up while held goes away at once", away && times == 1, 1);
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	expect("early: the first flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t200), 0);
	sceVideoOutSubmitFlip(1, 1, 1, 2);
	expect("early: the second flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t200), 0);
	expect("early: on the clock, no page flip and no modeset over the system's screen",
	       g_f.flips - pf + g_f.modesets - pm, 0);
	ariel_system_set(pg, 0);
	ms = held_wait_ack(pg, 0, 1000.0);
	clk_sleep_us(40000);
	ariel_videoout_screen_away(&times, &backs, &away);
	printf("[videoout] early: given back, answered after %.1f ms\n", ms);
	expect("early: given back, answered 0 within 100 ms", ms <= 100.0, 1);
	expect("early: the screen back by one first commit (the title's first on the screen), no modeset",
	       !away && backs == 1 && g_f.firsts - p1 == 1 && g_f.modesets == pm, 1);
	pf = g_f.flips;
	sceVideoOutSubmitFlip(1, 0, 1, 3);
	expect("early: back, the flip shown", sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s), 0);
	expect("early: back, by a page flip", g_f.flips - pf, 1);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

static void held_early_run(int ctl)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		held_early_child(p[1], ctl);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the early child (control %d) ended without its result\n", ctl);
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

static void screen_run(int bound)
{
	int p[2];
	fflush(stdout);
	if (pipe(p))
		return;
	pid_t c = child_fork();
	if (c == 0) {
		close(p[0]);
		g_checks = g_bad = 0;
		screen_child(p[1], bound);
	}
	close(p[1]);
	int st[2] = { 0, 1 }, ws = 0;
	ssize_t got = read(p[0], st, sizeof st);
	close(p[0]);
	waitpid(c, &ws, 0);
	if (got != (ssize_t)sizeof st) {
		printf("[bad] the screen child (bound %d) ended without its result\n", bound);
		st[0] = 1, st[1] = 1;
	}
	g_checks += st[0];
	g_bad += st[1];
}

/* ---- the user's frame-rate cap (sdk/PROPOSAL-frame-rate-cap.md, "Checks" 1-6 and 9) ----
 * Two flips of port 1 submitted held, then let go: the vblanks between them as the flip worker
 * recorded them (ariel_videoout_flip_vblanks), -1 when an event or a record is missing. Buffers
 * `b0` and `b1` (-1: blank, headless) */
static long long cap_pair_on(int h, uint64_t eq, int b0, int b1, int64_t arg)
{
	struct ariel_kevent fe;
	int n, ok = 1;
	unsigned t2s = 2000000;
	uint64_t ks, k0, k1;
	ariel_videoout_hold_flips(h, 1);
	ok &= sceVideoOutSubmitFlip(h, b0, 1, arg) == 0;
	ok &= sceVideoOutSubmitFlip(h, b1, 1, arg + 1) == 0;
	ariel_videoout_hold_flips(h, 0);
	ok &= sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s) == 0;
	ok &= sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s) == 0;
	ok &= ariel_videoout_flip_vblanks(h, arg, &ks, &k0) == 0 && ariel_videoout_flip_vblanks(h, arg + 1, &ks, &k1) == 0;
	return ok ? (long long)(k1 - k0) : -1;
}

static long long cap_pair(uint64_t eq, int b0, int b1, int64_t arg)
{
	return cap_pair_on(1, eq, b0, b1, arg);
}

/* in a child, headless (the review of step 1): the cap is port 1's only. Port 2 (the overlay bus)
 * keeps the title's rate under a cap of 2; port 1 in the same child, under the same word, is the
 * control that the cap is on */
static void cap_port_child(int out)
{
	static _Atomic uint32_t word;
	uint64_t eq1, eq2;
	expect("cap port: the main port opens as 1", sceVideoOutOpen(0xff, 0, 0, NULL), 1);
	expect("cap port: the overlay bus opens as 2", sceVideoOutOpen(0xff, 1, 0, NULL), 2);
	create_eq(&eq1, "cap-port-1");
	create_eq(&eq2, "cap-port-2");
	sceVideoOutAddFlipEvent(eq1, 1, NULL);
	sceVideoOutAddFlipEvent(eq2, 2, NULL);
	word = 2;
	ariel_videoout_flip_rate_cap_word(&word);
	expect("cap port: port 2, title rate 0 under cap 2: the next vblank", cap_pair_on(2, eq2, -1, -1, 0x300), 1);
	expect("cap port: port 1 under the same cap (the control): three apart", cap_pair_on(1, eq1, -1, -1, 0x310), 3);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* in a child (the flip worker must not run yet): checks 1 and 3 again on the fake screen, the
 * page-flip path, whose wait is placed by the turn's rate too */
static void cap_screen_child(int out)
{
	static const struct vo_screen_ops ops = { f_modeset, f_flip, f_dispatch, f_connected, f_hotplug, f_lease };
	static _Atomic uint32_t word;
	uint64_t eq;
	struct ariel_kevent fe;
	int n;
	unsigned t2s = 2000000;
	g_f.events = 1;
	g_f.conn = 1;
	sceVideoOutOpen(0xff, 0, 0, NULL);
	create_eq(&eq, "cap-screen");
	sceVideoOutAddFlipEvent(eq, 1, NULL);
	uint8_t attr[88] = { 0 };
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL);
	ariel_videoout_screen_fake(&ops, 2, 1000);
	/* the review of step 1: an uncapped run says no cap line (its log unchanged); this child's
	 * first flips are the process's first, so a line said at the first turn would be seen here */
	static char log[8192];
	int fd = memfd_create("test_videoout-cap-none", MFD_CLOEXEC), keep = dup(1);
	fflush(stdout);
	if (fd < 0 || keep < 0 || dup2(fd, 1) < 0) {
		printf("[bad] cap screen: no memfd for the log\n");
		_exit(1);
	}
	sceVideoOutSubmitFlip(1, 0, 1, 1);
	int first = sceKernelWaitEqueue(eq, &fe, 1, &n, &t2s);
	long long un = cap_pair(eq, 1, 0, 0x10);
	fflush(stdout);
	dup2(keep, 1);
	close(keep);
	ssize_t nl = pread(fd, log, sizeof log - 1, 0);
	close(fd);
	log[nl > 0 ? nl : 0] = 0;
	fputs(log, stdout);
	expect("cap screen: the first flip shown", first, 0);
	expect("cap screen: uncapped, the next vblank (the pairs' control)", un, 1);
	expect("cap screen: an uncapped run says no cap line", strstr(log, "frame-rate cap") != NULL, 0);
	word = 1;
	ariel_videoout_flip_rate_cap_word(&word);
	expect("cap screen 1: title rate 0, cap 1: two vblanks apart", cap_pair(eq, 1, 0, 0x20), 2);
	word = 2;
	sceVideoOutSetFlipRate(1, 0);
	expect("cap screen 3: cap 2, the title's rate 0 after it: three apart", cap_pair(eq, 1, 0, 0x30), 3);
	expect("cap screen 3: the title's rate stored, 0", ariel_videoout_flip_rate(1), 0);
	int st[2] = { g_checks, g_bad };
	write(out, st, sizeof st);
	_exit(0);
}

/* checks 1-6 on the headless grid (the flip worker running, port 1 open, its flip event on `eq`) */
static void cap_checks(uint64_t eq)
{
	static _Atomic uint32_t word;
	expect("cap: uncapped, the next vblank (the pairs' control)", cap_pair(eq, -1, -1, 0x100), 1);
	word = 1;
	ariel_videoout_flip_rate_cap_word(&word);
	expect("cap 1: title rate 0, cap 1: two vblanks apart", cap_pair(eq, -1, -1, 0x110), 2);
	sceVideoOutSetFlipRate(1, 2);
	expect("cap 2: title rate 2, cap 1: three apart (the title's higher rate kept)", cap_pair(eq, -1, -1, 0x120), 3);
	word = 2;
	sceVideoOutSetFlipRate(1, 0);
	expect("cap 3: cap 2, the title's rate 0 after it: three apart", cap_pair(eq, -1, -1, 0x130), 3);
	expect("cap 3: the title's rate stored, 0", ariel_videoout_flip_rate(1), 0);
	word = 1;
	expect("cap 4: cap 1 again: two apart", cap_pair(eq, -1, -1, 0x140), 2);
	word = 0;
	expect("cap 4: the word back to 0 between two flips: the next pair one apart", cap_pair(eq, -1, -1, 0x150), 1);
	/* 5: words outside 0..2, the log captured (a memfd on stdout) for the one line */
	static char log[16384];
	int fd = memfd_create("test_videoout-cap", MFD_CLOEXEC), keep = dup(1);
	fflush(stdout);
	if (fd < 0 || keep < 0 || dup2(fd, 1) < 0) {
		printf("[bad] cap 5: no memfd for the log\n");
		return;
	}
	word = 3;
	long long d3a = cap_pair(eq, -1, -1, 0x160), d3b = cap_pair(eq, -1, -1, 0x170);
	word = 0xffffffffu;
	long long dma = cap_pair(eq, -1, -1, 0x180), dmb = cap_pair(eq, -1, -1, 0x190);
	fflush(stdout);
	dup2(keep, 1);
	close(keep);
	ssize_t nl = pread(fd, log, sizeof log - 1, 0);
	close(fd);
	log[nl > 0 ? nl : 0] = 0;
	unsigned lines = 0;
	for (const char *q = log; (q = strstr(q, "the frame-rate cap's word reads")); q++)
		lines++;
	fputs(log, stdout);
	expect("cap 5: word 3 read as 0: one apart (two pairs)", d3a == 1 && d3b == 1, 1);
	expect("cap 5: word 0xffffffff read as 0: one apart (two pairs)", dma == 1 && dmb == 1, 1);
	expect("cap 5: one log line for the run (8 turns)", lines, 1);
	/* 6: no word, ariel-run's option (its setter, the call --flip-rate-cap makes) */
	ariel_videoout_flip_rate_cap_word(NULL);
	/* 10 (the proposal's Safety): the log says the cap at its first flip and at each change only;
	 * the window of check 6: rate 1 said once over two pairs, its end (rate 0, off) once */
	fd = memfd_create("test_videoout-cap-say", MFD_CLOEXEC), keep = dup(1);
	fflush(stdout);
	if (fd < 0 || keep < 0 || dup2(fd, 1) < 0) {
		printf("[bad] cap 10: no memfd for the log\n");
		return;
	}
	ariel_videoout_flip_rate_cap_option(1);
	long long o1a = cap_pair(eq, -1, -1, 0x1a0), o1b = cap_pair(eq, -1, -1, 0x1c0);
	ariel_videoout_flip_rate_cap_option(0);
	long long o0 = cap_pair(eq, -1, -1, 0x1b0);
	fflush(stdout);
	dup2(keep, 1);
	close(keep);
	nl = pread(fd, log, sizeof log - 1, 0);
	close(fd);
	log[nl > 0 ? nl : 0] = 0;
	unsigned said1 = 0, said0 = 0;
	for (const char *q = log; (q = strstr(q, "the system's frame-rate cap: rate 1\n")); q++)
		said1++;
	for (const char *q = log; (q = strstr(q, "the system's frame-rate cap: rate 0 (off")); q++)
		said0++;
	fputs(log, stdout);
	expect("cap 6: option 1, no word: two apart", o1a == 2 && o1b == 2, 1);
	expect("cap 6: option 0 again: one apart", o0, 1);
	expect("cap 10: the cap said once at its first flip (6 turns)", said1, 1);
	expect("cap 10: its end said once", said0, 1);
	sceVideoOutSetFlipRate(1, 0);
	/* 7 (step 2): the status page with its rate_cap word. The launcher's sizeof and the runtime's come from one
	 * header, whose static asserts hold both builds to records at 48 and the word right after them; the runtime's
	 * map refuses a block of the layout before the word (8 bytes shorter), a launcher of another build */
	int sfd = memfd_create("test_videoout-cap-short", MFD_CLOEXEC);
	bool short_refused = sfd >= 0 && !ftruncate(sfd, (off_t)(sizeof(struct ariel_frame_ring) - 8u)) &&
			     ariel_frame_ring_map(sfd) == NULL;
	if (sfd >= 0)
		close(sfd);
	expect("cap 7: the page's word after the records (offset 48 + 64 x N), the page 8 bytes past them",
	       offsetof(struct ariel_frame_ring, rate_cap) == 48u + 64u * ARIEL_FRAME_RING_N &&
	       sizeof(struct ariel_frame_ring) == offsetof(struct ariel_frame_ring, rate_cap) + 8u, 1);
	expect("cap 7: a block of the layout before rate_cap (8 bytes short) refused by the runtime's map", short_refused, 1);
	/* 8: the precedence, as ariel-run sets it: --flip-rate-cap 1 (the option), then the launcher's block mapped
	 * from its memfd and its word registered (perf_init): the word wins, 0 and 2 */
	int pfd = memfd_create("test_videoout-cap-page", MFD_CLOEXEC);
	struct ariel_frame_ring *page = pfd >= 0 ? ariel_frame_ring_map(pfd) : NULL;
	if (!page) {
		printf("[bad] cap 8: no page\n");
		g_checks++, g_bad++;
		return;
	}
	ariel_system_rate_cap_set(page, 0);
	ariel_videoout_flip_rate_cap_option(1);
	ariel_videoout_flip_rate_cap_word(ariel_system_rate_cap_word(page));
	long long p0 = cap_pair(eq, -1, -1, 0x1d0);
	ariel_system_rate_cap_set(page, 2);
	long long p2 = cap_pair(eq, -1, -1, 0x1e0);
	ariel_videoout_flip_rate_cap_word(NULL);
	long long pn = cap_pair(eq, -1, -1, 0x1f0);
	ariel_videoout_flip_rate_cap_option(0);
	long long pz = cap_pair(eq, -1, -1, 0x200);
	munmap(page, sizeof *page);
	close(pfd);
	expect("cap 8: option 1 with a page word 0: one apart (the word wins)", p0, 1);
	expect("cap 8: option 1 with a page word 2: three apart", p2, 3);
	expect("cap 8: the word gone, option 1 again: two apart", pn, 2);
	expect("cap 8: option 0, no word: one apart", pz, 1);
}

int main(void)
{
	/* the virtual clock first, before any thread or child: this thread its first registered one; the
	 * start a CLOCK_MONOTONIC-like 1000 s (not near UINT64_MAX: clock_seam.h) */
	vclock_install(1000000000000ull);
	ariel_videoout_vclock_watch();          /* videoout.c's g_lock and g_held_mu */
	ariel_equeue_vclock_watch(0);           /* kernel_equeue.c's g_reg (each queue's own: create_eq()) */
	setvbuf(stdout, NULL, _IOLBF, 0);
	/* the buffers registered below, there for the flip worker's once-a-second sample: zeros */
	for (int i = 0; i < 2; i++) {
		uint64_t va = i ? 0x228650000ull : 0x227de0000ull;
		if (mmap((void *)va, 1920u * 1080u * 4u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS |
			 MAP_FIXED_NOREPLACE, -1, 0) != (void *)va) {
			printf("[bad] the buffers' addresses cannot be mapped\n");
			return 1;
		}
	}
	/* the screen going away and back, on a fake display (children: no flip worker here yet) */
	screen_run(1000);
	screen_run(0);          /* the control: the bound off, the flip stays pending */
	ebusy_run(1000);        /* the kernel refusing flips with EBUSY: away at the bound */
	ebusy_run(0);           /* the control: the bound off, the refusal stops the run */
	stall_checks();         /* a real 300 ms stall of the flip worker leaves the log unchanged */
	first_run(1000);        /* the first flip with no event: away within the bound, buffer 0 released */
	first_run(0);           /* the control: the bound off, the old stop */
	back_noevent_run();     /* a return whose event never comes: screen_back()'s own bound */
	wedge_run(0);           /* a wedged commit: the system's blocking modeset apart, the title on the clock */
	wedge_run(1);           /* the modeset refused: still away, tried again a force period later */
	wedge_run(2);           /* the modeset refused, the lease revoked: away for good, no more modeset */
	ebusy_wedge_run();      /* EBUSY with no commit of ours pending: one try, then the modeset apart */
	late_back_run();        /* a return's event late past the bound: never committed again, back by it */
	small_run(slow_return_child, "slow-return");    /* the return in a flip's turn: one wait, not two */
	small_run(held_unwedge_child, "held-unwedge");  /* a hold clears the wedge: the return tries again */
	small_run(held_dead_child, "held-dead");        /* a hold drops a commit whose event never came */
	small_run(idle_return_child, "idle-return");    /* the idle look's return never holds a title flip */
	small_run(long_away_child, "long-away");        /* a pending return's force period from its commit */
	small_run(blip_child, "blip");                  /* a monitor blip keeps the pending return's commit */
	small_run(cap_screen_child, "cap-screen");      /* the frame-rate cap on the page-flip path */
	small_run(cap_port_child, "cap-port");          /* the frame-rate cap: port 1 only */
	sdk_first_checks();     /* the SDK's first commit: plane-only, the one ALLOW_MODESET fallback, IN_FENCE_FD */
	small_run(slow_sample_away_child, "slow-sample-away");   /* the flip published before the sample */
	small_run(slow_sample_shown_child, "slow-sample-shown"); /* the title's event before the sample */
	lease_run(1);           /* the lease revoked (Close title): the flip's ENOENT is the screen away */
	lease_run(0);           /* the control: ENOENT with the lease held stops the run */
	held_run(0);            /* the system holding the screen: the title's flips stand aside */
	held_run(1);            /* the control: the page not read, the hold never answered */
	held_apart_run(0);      /* a hold during the system's blocking modeset apart: answered after it */
	held_apart_run(1);      /* the same, the modeset refused: given back, a nonblocking first commit */
	held_early_run(0);      /* the hold while the title loads, before its first flip */
	held_early_run(1);      /* the control: no look before the first flip */
	pacing_run(0, 1);       /* frame telemetry: the records from the flip events, in shared memory */
	pacing_run(0, 2);       /* the control: the ring mapped private, the other process sees nothing */
	printf("[videoout] pacing control (must fail; its [bad] lines are expected):\n");
	pacing_run(1, 0);       /* the control: timed by the CPU's clock, the long pictures not seen */
	gpu_run(0);             /* GPU time per frame: each flip's values in its own record */
	printf("[videoout] gpu control (must fail; its [bad] lines are expected):\n");
	gpu_run(1);             /* the control: the values handed to the next record */
	frame_run(0);           /* --pad-control's frame: the shown buffer copied, written byte for byte */
	printf("[videoout] frame control (must fail; its [bad] lines are expected):\n");
	frame_run(1);           /* the control: the next slot's buffer copied */
	ring_checks();
	/* the uevent parser (sdk display.c): a DRM hotplug of card0 as the kernel sends it */
	static const char ue[] = "change@/devices/pci0000:00/0000:00:08.1/0000:01:00.0/drm/card0\0ACTION=change\0"
		"DEVPATH=/devices/pci0000:00/0000:00:08.1/0000:01:00.0/drm/card0\0SUBSYSTEM=drm\0HOTPLUG=1\0"
		"CONNECTOR=77\0DEVNAME=dri/card0\0DEVTYPE=drm_minor\0SEQNUM=4242\0MAJOR=226\0MINOR=0";
	expect("uevent: HOTPLUG=1 of dri/card0", ariel_display_uevent_hotplug(ue, sizeof ue, "dri/card0"), 1);
	expect("uevent: another card's", ariel_display_uevent_hotplug(ue, sizeof ue, "dri/card1"), 0);
	expect("uevent: a prefix of the name is not it", ariel_display_uevent_hotplug(ue, sizeof ue, "dri/card"), 0);
	static const char nohp[] = "change@/x\0ACTION=change\0SUBSYSTEM=drm\0HOTPLUG=0\0DEVNAME=dri/card0";
	expect("uevent: HOTPLUG=0 is not one", ariel_display_uevent_hotplug(nohp, sizeof nohp, "dri/card0"), 0);
	/* control: the parser cut short before HOTPLUG=1 does not see it */
	expect("uevent control: cut before HOTPLUG", ariel_display_uevent_hotplug(ue, 100, "dri/card0"), 0);

	/* title A's parameter (its call at eboot.bin+0xadc9c0): 16, 0, 0, 1, affinity 0x3e, zeros */
	uint8_t param[88] = { 0 };
	uint32_t head[4] = { 16, 0, 0, 1 };
	uint64_t aff = 0x3e;
	memcpy(param, head, 16);
	memcpy(param + 16, &aff, 8);

	expect("bus 0x20 (HMD2)", sceVideoOutOpen(0xff, 0x20, 0, NULL), E_VALUE);
	expect("nothing open yet", ariel_videoout_is_open(1), 0);
	expect("title A's open: handle = bus + 1", sceVideoOutOpen(0xff, 0, 0, param), 1);
	expect("port 1 open", ariel_videoout_is_open(1), 1);
	expect("main bus again: busy", sceVideoOutOpen(0xff, 0, 0, NULL), E_BUSY);
	expect("overlay bus, user 0, no param", sceVideoOutOpen(0, 1, 0, NULL), 2);

	/* what AnyPS5 throws for stops the run */
	uint8_t bad[88];
	memcpy(bad, param, sizeof bad);
	bad[0] = 24;
	expect("first word 24 stops", open_status(0xff, 2, 0, bad), 7);
	memcpy(bad, param, sizeof bad);
	aff = 0x2000;
	memcpy(bad + 16, &aff, 8);
	expect("affinity 0x2000 stops", open_status(0xff, 2, 0, bad), 7);
	expect("user 1 stops", open_status(1, 2, 0, NULL), 7);
	expect("bus 3 stops", open_status(0xff, 3, 0, NULL), 7);
	expect("index 1 stops", open_status(0xff, 2, 1, NULL), 7);
	/* the headset bus is answered INVALID_VALUE before anything that would stop the run (measured
	 * whatever the user and the parameter): user 1 and a parameter with first word 24 and affinity
	 * 0x2000, in a child (a stop would exit 7) */
	bad[0] = 24;
	expect("bus 0x20, user 1, bad param: INVALID_VALUE (child)", hmd2_status(1, bad), 0);
	expect("bus 0x20, user 0, null param: INVALID_VALUE (child)", hmd2_status(0, NULL), 0);
	expect("sub bus opens (child)", open_status(0xff, 2, 0, param), 0);

	/* the output status: the board's monitor, then a 4K one */
	uint8_t st[56];
	memset(st, 0xcc, sizeof st);
	ariel_videoout_set_output(2560, 1080, 60);
	expect("output status", sceVideoOutGetOutputStatus(1, st), 0);
	uint32_t res, dr;
	uint64_t rate, flags;
	memcpy(&res, st, 4), memcpy(&dr, st + 4, 4), memcpy(&rate, st + 8, 8), memcpy(&flags, st + 16, 8);
	expect("2560x1080: resolution 1", res, 1);
	expect("SDR", dr, 1);
	expect("refresh code 3 (59.94)", rate, 3);
	expect("flags 0", flags, 0);
	expect("reserved zero", st[24] | st[47], 0);
	expect("48 bytes only", st[48], 0xcc);
	ariel_videoout_set_output(3840, 2160, 60);
	sceVideoOutGetOutputStatus(1, st);
	memcpy(&res, st, 4);
	expect("3840x2160: resolution 2", res, 2);
	/* no monitor: the system's setting, 1080p SDR, and the run goes on (2026-11-08) */
	ariel_videoout_set_output(0, 0, 0);
	memset(st, 0xcc, sizeof st);
	expect("no monitor: output status OK", sceVideoOutGetOutputStatus(1, st), 0);
	memcpy(&res, st, 4), memcpy(&dr, st + 4, 4);
	expect("no monitor: resolution 1 (1080p)", res, 1);
	expect("no monitor: SDR", dr, 1);
	ariel_videoout_set_output(2560, 1080, 60);
	expect("null status stops", status_status(1, NULL), 7);
	expect("closed handle 3 stops", status_status(3, st), 7);
	/* the WQHD permission: 0 for the open port, twice; a handle with no port stops (the control: a
	 * function answering 0 to everything would exit 0 there) */
	expect("WQHD detection allowed", sceVideoOutAllowOutputResolutionWqhdDetection(1), 0);
	expect("... and again", sceVideoOutAllowOutputResolutionWqhdDetection(1), 0);
	fflush(stdout);
	pid_t wq = child_fork();
	if (wq == 0)
		_exit(sceVideoOutAllowOutputResolutionWqhdDetection(3) == 0 ? 0 : 1);
	int wqst = 0;
	waitpid(wq, &wqst, 0);
	expect("... a handle with no port stops", WIFEXITED(wqst) ? WEXITSTATUS(wqst) : -1, 7);

	/* flip events: ident 0, filter -13, EV_ADD, the title's udata; two flips before a wait are one
	 * record with count 2; reported once, then reset */
	uint64_t eq = 0;
	struct ariel_kevent ev[4];
	int n = -1;
	unsigned zero = 0;
	create_eq(&eq, "eq to wait flip");
	expect("add flip event, closed handle", sceVideoOutAddFlipEvent(eq, 3, NULL), (int)0x8029000bu);
	expect("add flip event", sceVideoOutAddFlipEvent(eq, 1, (void *)0x5150), 0);
	expect("again (replaces)", sceVideoOutAddFlipEvent(eq, 1, (void *)0x5151), 0);
	expect("no flip yet", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), (int)0x8002003Cu);
	ariel_videoout_flip_done(1, 0x112233445566778ll);
	ariel_videoout_flip_done(1, 0x0000aabbccddeeffll);
	memset(ev, 0, sizeof ev);
	expect("flip reported", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), 0);
	expect("one record", n, 1);
	expect("ident 0, filter -13, EV_ADD", ev[0].ident == 0 && ev[0].filter == -13 && ev[0].flags == 1, 1);
	expect("udata of the last add", (long long)(uintptr_t)ev[0].udata, 0x5151);
	expect("count 2 (bits 12-15)", ((uint64_t)ev[0].data >> 12) & 0xf, 2);
	expect("the last argument's 48 bits (16-63)", (uint64_t)ev[0].data >> 16, 0xaabbccddeeffull);
	expect("fflags 2", ev[0].fflags, 2);
	expect("reset after the report", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), (int)0x8002003Cu);
	ariel_videoout_flip_done(1, 1);
	sceKernelWaitEqueue(eq, ev, 4, &n, &zero);
	expect("a new flip: count 1 again", ((uint64_t)ev[0].data >> 12) & 0xf, 1);
	/* DeleteFlipEvent and the VRR calls (libs/videoout.c) */
	expect("delete flip event, closed handle", sceVideoOutDeleteFlipEvent(eq, 3), (int)0x8029000bu);
	expect("delete flip event", sceVideoOutDeleteFlipEvent(eq, 1), 0);
	ariel_videoout_flip_done(1, 2);
	expect("no flip reported after the delete", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), (int)0x8002003Cu);
	expect("delete again answers 0", sceVideoOutDeleteFlipEvent(eq, 1), 0);
	expect("add it back", sceVideoOutAddFlipEvent(eq, 1, (void *)0x5151), 0);
	expect("vrr peg", sceVideoOutVrrPegToFixedRate(1, 0, 0), 0);
	expect("vrr peg, closed handle", sceVideoOutVrrPegToFixedRate(3, 0, 0), (int)0x8029000bu);
	expect("vrr unpeg", sceVideoOutVrrUnpegFromFixedRate(1), 0);
	expect("vrr unpeg, closed handle", sceVideoOutVrrUnpegFromFixedRate(3), (int)0x8029000bu);
	expect("event id of the reported flip record: FLIP 0", sceVideoOutGetEventId(&ev[0]), 0);
	struct ariel_kevent other = ev[0];
	other.filter = -11;     /* EVFILT_USER */
	expect("event id control: a user-event record is INVALID_EVENT", sceVideoOutGetEventId(&other),
	       (int)0x8029000du);
	other.filter = -13;
	other.ident = 16;
	expect("event id: VRR_STATUS 16", sceVideoOutGetEventId(&other), 16);
	other.ident = 3;
	expect("event id: ident 3 is INVALID_EVENT", sceVideoOutGetEventId(&other), (int)0x8029000du);
	expect("event id: a null record is INVALID_ADDRESS", sceVideoOutGetEventId(NULL), (int)0x80290002u);
	expect("null queue stops", addflip_status(0), 7);
	expect("unknown queue stops", addflip_status(0x777), 7);

	/* output modes: 1 yes; 15 by the display's rate (0 at 60 Hz, 1 at 120 Hz); the listed ones
	 * unsupported; title A's 0xd000000a unknown; options and reserved checked */
	uint32_t opt[16] = { 0x00ff0000u };
	expect("mode 1 supported", sceVideoOutIsOutputSupported(1, 1, NULL, NULL, 0), 1);
	expect("mode 1 with valid options", sceVideoOutIsOutputSupported(1, 1, opt, NULL, 0), 1);
	/* word 0: a block nobody initialised (0) and one bit off the initialised value are refused */
	opt[0] = 0;
	expect("options word 0 of 0: INVALID_VALUE", sceVideoOutIsOutputSupported(1, 1, opt, NULL, 0), (int)0x80290001u);
	opt[0] = 0x00ff0001u;
	expect("options word 0 of 0x00ff0001: INVALID_VALUE", sceVideoOutIsOutputSupported(1, 1, opt, NULL, 0),
	       (int)0x80290001u);
	opt[0] = 0x00ff0000u;
	opt[3] = 0x1234;
	expect("word 3 is free", sceVideoOutIsOutputSupported(1, 1, opt, NULL, 0), 1);
	opt[5] = 1;
	expect("word 5 set: INVALID_VALUE", sceVideoOutIsOutputSupported(1, 1, opt, NULL, 0), (int)0x80290001u);
	/* the options are checked before the mode is answered (research/clean-room/av-videoout.md V3,
	 * decided 2026-12-21): a malformed block is refused for the modes that answer 0 or an error too */
	expect("word 5 set, mode 15: INVALID_VALUE", sceVideoOutIsOutputSupported(1, 15, opt, NULL, 0),
	       (int)0x80290001u);
	expect("word 5 set, mode 4: INVALID_VALUE", sceVideoOutIsOutputSupported(1, 4, opt, NULL, 0), (int)0x80290001u);
	opt[5] = 0;
	expect("mode 15 at 60 Hz: 0", sceVideoOutIsOutputSupported(1, 15, opt, NULL, 0), 0);
	ariel_videoout_set_output(2560, 1080, 120);
	expect("mode 15 at 120 Hz: 1", sceVideoOutIsOutputSupported(1, 15, NULL, NULL, 0), 1);
	ariel_videoout_set_output(2560, 1080, 60);
	expect("mode 4 unsupported", sceVideoOutIsOutputSupported(1, 4, NULL, NULL, 0), (int)0x80290016u);
	/* the rest of the measured unsupported list, and 0x12: 0x8029001E as two of three consoles
	 * answered (research/clean-room/av-videoout.md V2); its neighbours 0x11 and 0x13 unsupported,
	 * 0x14 unknown */
	{
		static const uint64_t unsupported[] = { 0x7, 0x8, 0xc, 0xd, 0xe, 0x10, 0x11, 0x13 };
		int wrong = 0;
		for (unsigned i = 0; i < sizeof unsupported / sizeof unsupported[0]; i++)
			if (sceVideoOutIsOutputSupported(1, unsupported[i], NULL, NULL, 0) != (int)0x80290016u) {
				printf("[videoout] mode %#llx is not answered UNSUPPORTED\n", (unsigned long long)unsupported[i]);
				wrong++;
			}
		expect("modes 7 8 0xc-0xe 0x10 0x11 0x13 unsupported", wrong, 0);
		expect("mode 0x13 unsupported", sceVideoOutIsOutputSupported(1, 0x13, NULL, NULL, 0), (int)0x80290016u);
		expect("mode 0xc unsupported", sceVideoOutIsOutputSupported(1, 0xc, NULL, NULL, 0), (int)0x80290016u);
		expect("mode 0x12: 0x8029001E", sceVideoOutIsOutputSupported(1, 0x12, NULL, NULL, 0), (int)0x8029001eu);
		expect("mode 0x14 unknown", sceVideoOutIsOutputSupported(1, 0x14, NULL, NULL, 0), (int)0x8029001eu);
		expect("mode 0 unknown", sceVideoOutIsOutputSupported(1, 0, NULL, NULL, 0), (int)0x8029001eu);
	}
	expect("title A's mode 0xd000000a unknown", sceVideoOutIsOutputSupported(1, 0xd000000aull, NULL, NULL, 0),
	       (int)0x8029001eu);
	expect("reserved set: INVALID_VALUE", sceVideoOutIsOutputSupported(1, 1, NULL, NULL, 1), (int)0x80290001u);
	expect("closed handle: INVALID_HANDLE", sceVideoOutIsOutputSupported(3, 1, NULL, NULL, 0), (int)0x8029000bu);

	/* flip status on a new port: nothing pending; 128 bytes, zero but flipArg and currentBuffer -1 */
	expect("no flip pending", sceVideoOutIsFlipPending(1), 0);
	expect("pending, closed handle", sceVideoOutIsFlipPending(3), (int)0x8029000bu);
	uint8_t fs[136];
	memset(fs, 0xcc, sizeof fs);
	expect("flip status", sceVideoOutGetFlipStatus(1, fs), 0);
	int64_t farg;
	int32_t cur;
	memcpy(&farg, fs + 24, 8), memcpy(&cur, fs + 56, 4);
	expect("flipArg -1", farg, -1);
	expect("currentBuffer -1", cur, -1);
	int nz = 0;
	for (int i = 0; i < 128; i++)
		if ((i < 24 || i >= 32) && (i < 56 || i >= 60) && fs[i])
			nz++;
	expect("the rest zero", nz, 0);
	expect("128 bytes only", fs[128], 0xcc);
	expect("null status: INVALID_ADDRESS", sceVideoOutGetFlipStatus(1, NULL), (int)0x80290002u);
	memset(fs, 0xcc, sizeof fs);
	expect("closed handle: INVALID_HANDLE", sceVideoOutGetFlipStatus(3, fs), (int)0x8029000bu);
	expect("closed handle: nothing written", fs[0], 0xcc);

	/* flip rate: 0..2 recorded, 3 refused */
	expect("flip rate 1", sceVideoOutSetFlipRate(1, 1), 0);
	expect("recorded", ariel_videoout_flip_rate(1), 1);
	expect("flip rate 3: INVALID_VALUE", sceVideoOutSetFlipRate(1, 3), (int)0x80290001u);
	expect("flip rate -1: INVALID_VALUE", sceVideoOutSetFlipRate(1, -1), (int)0x80290001u);
	expect("still 1", ariel_videoout_flip_rate(1), 1);
	sceVideoOutSetFlipRate(1, 0);

	/* the flip queue (headless: a 60 Hz vblank clock). Title A's first flip: blank (-1), vsync, 0 */
	struct ariel_kevent fe;
	unsigned t200 = 200000;
	/* the refusals first, in children, before the flip worker runs (fork with no other thread) */
	expect("register: category 2 stops", register_status(2, 0), 7);
	expect("register: DCC control on an uncompressed buffer stops", register_status(0, 0x4), 7);
	expect("register: DCC without metadata stops", register_status(1, 0), 7);
	expect("register: a valid one (child)", register_status(0, 0), 0);
	/* the DCC control fields taken: the block layout of CB_COLOR0_DCC_CONTROL (Mesa gfx10.json),
	 * 0x10027c (research/clean-room/av-videoout.md N2); each field alone taken, each other bit stops */
	expect("register DCC: title A's 0x48 taken", register_dcc_status(0x48), 0);
	expect("register DCC: MIN_COMPRESSED_BLOCK_SIZE (bit 4) taken", register_dcc_status(0x10), 0);
	expect("register DCC: INDEPENDENT_128B_BLOCKS (bit 20) taken", register_dcc_status(0x100000), 0);
	expect("register DCC: the whole layout 0x10027c taken", register_dcc_status(0x10027c), 0);
	expect("register DCC: OVERWRITE_COMBINER_DISABLE (bit 0) stops", register_dcc_status(0x1), 7);
	expect("register DCC: COLOR_TRANSFORM (bit 7) stops", register_dcc_status(0x80), 7);
	expect("register DCC: ENABLE_CONSTANT_ENCODE_REG_WRITE (bit 19) stops", register_dcc_status(0x80000), 7);
	expect("unregistered buffer 0 stops", submit_status(0, 1), 7);
	expect("mode 7 stops", submit_status(-1, 7), 7);
	expect("index -3 stops", submit_status(-3, 1), 7);
	/* The pending counts are read with the worker held (review R7: "pending 1" failed once, the
	 * flip shown at a vblank between the submission and the read); the vblank a flip lands on is
	 * the worker's record, not the waiter's wall clock (printed only). The control: held, no
	 * event comes in 50 ms (three vblanks) and the count stays 1, so 1 is not a lucky read. */
	unsigned t50 = 50000;
	uint64_t ks, kv, kv2;
	double t_sub = now_ms();
	ariel_videoout_hold_flips(1, 1);
	expect("submit blank flip", sceVideoOutSubmitFlip(1, -1, 1, 0x42), 0);
	expect("pending 1", sceVideoOutIsFlipPending(1), 1);
	expect("control, held: no flip event in 50 ms", sceKernelWaitEqueue(eq, &fe, 1, &n, &t50), (int)0x8002003Cu);
	expect("control, held: still pending 1", sceVideoOutIsFlipPending(1), 1);
	ariel_videoout_hold_flips(1, 0);
	expect("flip event within 200 ms", sceKernelWaitEqueue(eq, &fe, 1, &n, &t200), 0);
	printf("[videoout] the first flip's event %.1f ms after its submission (50 of them held)\n", now_ms() - t_sub);
	expect("event argument 0x42", (uint64_t)fe.data >> 16, 0x42);
	expect("its vblanks recorded", ariel_videoout_flip_vblanks(1, 0x42, &ks, &kv), 0);
	expect("shown at the first vblank after its submission", kv - ks, 1);
	sceVideoOutGetFlipStatus(1, fs);
	uint64_t fcount;
	int32_t pend;
	memcpy(&fcount, fs, 8), memcpy(&farg, fs + 24, 8), memcpy(&pend, fs + 52, 4), memcpy(&cur, fs + 56, 4);
	expect("status count 1", fcount, 1);
	expect("status flipArg 0x42", farg, 0x42);
	expect("status pending 0", pend, 0);
	expect("status currentBuffer -1", cur, -1);
	/* two flips at rate 0: consecutive vblanks; at rate 2 three apart. Each pair is the other's
	 * control: a worker that ignored the rate, or spaced every flip by three, fails one of them */
	ariel_videoout_hold_flips(1, 1);
	sceVideoOutSubmitFlip(1, -2, 1, 1);
	sceVideoOutSubmitFlip(1, -1, 1, 2);
	expect("pending 2", sceVideoOutIsFlipPending(1), 2);
	ariel_videoout_hold_flips(1, 0);
	sceKernelWaitEqueue(eq, &fe, 1, &n, &t200);
	double a = now_ms();
	sceKernelWaitEqueue(eq, &fe, 1, &n, &t200);
	double b = now_ms();
	expect("second argument 2", (uint64_t)fe.data >> 16, 2);
	expect("rate 0: both recorded", ariel_videoout_flip_vblanks(1, 1, &ks, &kv) |
	       ariel_videoout_flip_vblanks(1, 2, &ks, &kv2), 0);
	expect("rate 0: the next vblank", kv2 - kv, 1);
	printf("[videoout] flip spacing at rate 0: %.1f ms\n", b - a);
	sceVideoOutSetFlipRate(1, 2);
	sceVideoOutSubmitFlip(1, -1, 1, 3);
	sceVideoOutSubmitFlip(1, -1, 1, 4);
	sceKernelWaitEqueue(eq, &fe, 1, &n, &t200);
	a = now_ms();
	sceKernelWaitEqueue(eq, &fe, 1, &n, &t200);
	b = now_ms();
	expect("rate 2: both recorded", ariel_videoout_flip_vblanks(1, 3, &ks, &kv) |
	       ariel_videoout_flip_vblanks(1, 4, &ks, &kv2), 0);
	expect("rate 2: three vblanks apart", kv2 - kv, 3);
	expect("rate 2: the rate, not the submission, placed it", kv2 - ks > 1, 1);
	printf("[videoout] flip spacing at rate 2: %.1f ms\n", b - a);
	sceVideoOutSetFlipRate(1, 0);
	cap_checks(eq);         /* the user's frame-rate cap: a floor on the title's rate */

	/* the attribute: 80 bytes, fields at their offsets; two buffers registered in set 0, then the
	 * same slots again SLOT_OCCUPIED, slots past 15 INVALID_VALUE; a flip of slot 1 is accepted */
	uint8_t attr[88];
	memset(attr, 0xcc, sizeof attr);
	sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, 1920, 1080, 8, 0, 0);
	uint32_t a32[6];
	uint64_t a64[3];
	memcpy(a32, attr, 24), memcpy(a64, attr + 24, 24);
	expect("attr tiling 0, width, height", a32[1] == 0 && a32[3] == 1920 && a32[4] == 1080, 1);
	expect("attr reserved, aspect, pitch 0", a32[0] | a32[2] | a32[5], 0);
	expect("attr option 8, pixel format", a64[0] == 8 && a64[1] == 0x8000000022000000ull, 1);
	expect("attr 80 bytes only", attr[80], 0xcc);
	const void *bufs[8] = { (void *)0x227de0000ull, NULL, NULL, NULL, (void *)0x228650000ull, NULL, NULL, NULL };
	expect("register 2 buffers", sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL), 0);
	expect("same slots: SLOT_OCCUPIED", sceVideoOutRegisterBuffers2(1, 1, 1, bufs, 1, attr, 0, NULL),
	       (int)0x80290010u);
	expect("past slot 15: INVALID_VALUE", sceVideoOutRegisterBuffers2(1, 1, 15, bufs, 2, attr, 0, NULL),
	       (int)0x80290001u);
	{
		/* past slot 15 over occupied slots (slot 1 holds a buffer): INVALID_VALUE comes first, as the
		 * PS4 library answers (research/clean-room/av-videoout.md section 3) */
		const void *many[16 * 4] = { 0 };
		for (int i = 0; i < 16; i++)
			many[i * 4] = (const void *)(0x230000000ull + 0x1000000ull * (uint64_t)i);
		expect("past slot 15 over occupied slots: INVALID_VALUE",
		       sceVideoOutRegisterBuffers2(1, 1, 1, many, 16, attr, 0, NULL), (int)0x80290001u);
	}
	expect("flip of slot 1", sceVideoOutSubmitFlip(1, 1, 1, 9), 0);
	sceKernelWaitEqueue(eq, &fe, 1, &n, &t200);
	sceVideoOutGetFlipStatus(1, fs);
	memcpy(&cur, fs + 56, 4);
	expect("currentBuffer 1", cur, 1);

	/* configure output: mode 1 ok; 15 at 60 Hz unavailable; 4 unsupported passed through */
	expect("configure mode 1", sceVideoOutConfigureOutput(1, 1, NULL, NULL, 0), 0);
	expect("configure mode 15 at 60 Hz: UNAVAILABLE", sceVideoOutConfigureOutput(1, 15, NULL, NULL, 0), (int)0x80290019u);
	expect("configure mode 4: UNSUPPORTED", sceVideoOutConfigureOutput(1, 4, NULL, NULL, 0), (int)0x80290016u);

	/* title H's four. Resolution status (48 bytes): the output class's size (2560 x 1080 is class
	 * 1: 1920 x 1080), pane = full, refresh rate 3, screen size 0, flags 0; no port 0x8029000b */
	{
		uint8_t rs[56];
		uint32_t w[4];
		uint64_t rr;
		float inch;
		uint16_t fl;
		memset(rs, 0xcc, sizeof rs);
		expect("resolution status: answers 0", sceVideoOutGetResolutionStatus(1, rs), 0);
		memcpy(w, rs, 16), memcpy(&rr, rs + 16, 8), memcpy(&inch, rs + 24, 4), memcpy(&fl, rs + 28, 2);
		expect("resolution status: 1920 x 1080, pane the same", w[0] == 1920 && w[1] == 1080 && w[2] == 1920 && w[3] == 1080, 1);
		expect("resolution status: refresh 3, 0 inches, flags 0", rr == 3 && inch == 0.0f && fl == 0, 1);
		expect("resolution status: 48 bytes only", rs[47] == 0 && rs[48] == 0xcc, 1);
		ariel_videoout_set_output(3840, 2160, 60);
		sceVideoOutGetResolutionStatus(1, rs);
		memcpy(w, rs, 16);
		expect("resolution status, a 4K output: 3840 x 2160", w[0] == 3840 && w[1] == 2160, 1);
		ariel_videoout_set_output(2560, 1080, 60);
		expect("resolution status, no port: INVALID_HANDLE", sceVideoOutGetResolutionStatus(0, rs), (int)0x8029000bu);
	}

	/* WaitVblank: the port's flips run on a 60 Hz grid; a wait ends within one period, two waits
	 * one period apart (16.7 ms; 2 ms of scheduling allowed either way) */
	{
		sceVideoOutWaitVblank(1);
		double a = now_ms();
		sceVideoOutWaitVblank(1);
		double b = now_ms();
		sceVideoOutWaitVblank(1);
		double c = now_ms();
		printf("[videoout] vblank waits: %.2f ms, %.2f ms\n", b - a, c - b);
		expect("vblank waits one period apart", b - a > 14.6 && b - a < 18.7 && c - b > 14.6 && c - b < 18.7, 1);
		expect("vblank wait on a port not open stops", vblank_stops(0), 7);
	}

	/* lot 5. InitializeOutputOptions: 64 bytes, word 0 0x00ff0000, the rest 0, what
	 * IsOutputSupported takes (title C's use: mode 15 asked with them); null INVALID_ADDRESS */
	{
		uint32_t o[17];
		memset(o, 0xcc, sizeof o);
		expect("output options: answers 0", sceVideoOutInitializeOutputOptions(o), 0);
		int rest = 0;
		for (int i = 1; i < 16; i++)
			rest |= o[i] != 0;
		expect("output options: word 0 0x00ff0000, the rest 0", o[0] == 0x00ff0000u && !rest, 1);
		expect("output options: 64 bytes only", o[16], 0xccccccccu);
		expect("output options: taken by IsOutputSupported", sceVideoOutIsOutputSupported(1, 1, o, NULL, 0), 1);
		expect("output options: mode 15 at 60 Hz with them: 0", sceVideoOutIsOutputSupported(1, 15, o, NULL, 0), 0);
		expect("output options: null INVALID_ADDRESS", sceVideoOutInitializeOutputOptions(NULL), (int)0x80290002u);
	}
	/* the colour settings (title B: 16 bytes zeroed, the gamma set, the port adjusted, size 16) */
	{
		uint8_t cs[20];
		memset(cs, 0, 16);
		memset(cs + 16, 0xcc, 4);
		float g;
		expect("set gamma 1.2", sceVideoOutColorSettingsSetGamma_(cs, 1.2f, 16), 0);
		memcpy(&g, cs, 4);
		expect("gamma written at 0", g == 1.2f, 1);
		expect("reserved words untouched", cs[4] | cs[15], 0);
		expect("16 bytes only", cs[16], 0xcc);
		expect("set gamma 0.1 and 2.0 (the ends)", sceVideoOutColorSettingsSetGamma_(cs, 0.1f, 16) |
		       sceVideoOutColorSettingsSetGamma_(cs, 2.0f, 16), 0);
		expect("adjust colour", sceVideoOutAdjustColor_(1, cs, 16), 0);
		expect("set gamma: size 15 stops", lot5_status(0), 7);
		expect("set gamma: 2.5 stops", lot5_status(1), 7);
		expect("set gamma: NaN stops", lot5_status(2), 7);
		expect("set gamma: null stops", lot5_status(3), 7);
		expect("adjust colour: a port not open stops", lot5_status(4), 7);
		expect("adjust colour: size 8 stops", lot5_status(5), 7);
	}
	/* SubmitChangeBufferAttribute2 on set 0 (uncompressed, registered above): the same attribute
	 * 0; a layout change or DCC fields on it stop; a DCC set takes a new clear colour (title A's
	 * use: set 0, the clear colour at +0x28, a null option) */
	{
		memcpy(g_lot5_attr, attr, 80);
		expect("change attribute: the same", sceVideoOutSubmitChangeBufferAttribute2(1, 0, attr, NULL), 0);
		expect("change attribute: a set not registered stops", lot5_status(8), 7);
		expect("change attribute: an option stops", lot5_status(9), 7);
		expect("change attribute: null stops", lot5_status(10), 7);
		expect("change attribute: a new width stops", lot5_status(11), 7);
		expect("change attribute: a clear colour on an uncompressed set stops", lot5_status(12), 7);
		expect("change attribute: a port not open stops", lot5_status(13), 7);
		fflush(stdout);
		pid_t p = child_fork();
		if (p == 0) {
			uint8_t d[80];
			const void *db[4] = { (void *)0x229000000ull, (void *)0x229900000ull, NULL, NULL };
			sceVideoOutSetBufferAttribute2(d, 0x8000000022000000ull, 0, 1920, 1080, 0, 0x48, 0);
			if (sceVideoOutRegisterBuffers2(1, 3, 12, db, 1, d, 1, NULL))
				_exit(2);
			uint64_t clear = 0x3f8000003f800000ull;
			memcpy(d + 40, &clear, 8);
			_exit(sceVideoOutSubmitChangeBufferAttribute2(1, 3, d, NULL) == 0 ? 0 : 1);
		}
		int st = 0;
		waitpid(p, &st, 0);
		expect("change attribute: a DCC set takes a new clear colour (child)", WIFEXITED(st) ? WEXITSTATUS(st) : -1, 0);
	}
	/* the vblank status: after a wait at vblank k it reads k, its time that vblank's (within 2 ms
	 * of the wait's return: scheduling), the counter the same instant; flags 0x04 as measured,
	 * phase 0, 40 bytes; the next wait k + 1 */
	uint64_t vb_k = 0;
	{
		uint8_t vs[48];
		uint64_t c0, pt, tsc, ptc, c1;
		memset(vs, 0xcc, sizeof vs);
		sceVideoOutWaitVblank(1);
		uint64_t back_us = mono_ns() / 1000u;
		expect("vblank status: answers 0", sceVideoOutGetVblankStatus(1, vs), 0);
		memcpy(&c0, vs, 8), memcpy(&pt, vs + 8, 8), memcpy(&tsc, vs + 16, 8), memcpy(&ptc, vs + 24, 8);
		expect("vblank status: its time that vblank's (within 2 ms)", pt <= back_us + 1 && back_us - pt < 2000, 1);
		const uint64_t ptc_us = ptc / (CLK_VTSC_HZ / 1000000u);      /* the counter's ticks in us */
		expect("vblank status: the counter the same instant (1 us)", ptc_us + 1 >= pt && ptc_us <= pt + 1, 1);
		expect("vblank status: the third word a TSC, nonzero", tsc != 0, 1);
		expect("vblank status: flags 0x04, phase 0, padding 0", vs[32] == 4 && vs[33] == 0 && !(vs[34] | vs[39]), 1);
		expect("vblank status: 40 bytes only", vs[40], 0xcc);
		/* WaitVblank ends at the grid's next vblank after its call (videoout.c), so the count
		 * is one more than the vblank the call was made in: c0 plus the whole periods from
		 * vblank c0's time (pt) to the call, plus one. A boundary between the time read here and
		 * the wait's own read adds one more; nothing else may. (c0 + 1 alone failed under make
		 * check's load, 2026-11-17: the thread ran 12 periods late.) */
		const uint64_t call_us = mono_ns() / 1000u;
		sceVideoOutWaitVblank(1);
		sceVideoOutGetVblankStatus(1, vs);
		memcpy(&c1, vs, 8);
		const uint64_t lo = c0 + 1u + (call_us > pt ? (call_us - pt) * 1000u / F_PERIOD_NS : 0u);
		if (c1 != lo)
			printf("[videoout] the next wait: count %llu, from the call's vblank %llu (called %.1f ms after "
			       "vblank %llu)\n", (unsigned long long)c1, (unsigned long long)lo,
			       call_us > pt ? (call_us - pt) / 1e3 : 0.0, (unsigned long long)c0);
		expect("vblank status: the next wait counts one more than the call's vblank", c1 == lo || c1 == lo + 1u, 1);
		printf("[videoout] vblank count %llu after the waits\n", (unsigned long long)c1);
		vb_k = c1;
		expect("vblank status: null stops", lot5_status(6), 7);
		expect("vblank status: a port not open stops", lot5_status(7), 7);
	}
	/* the vblank event, on a queue of its own: ident 1, filter -13, the udata; reported once per
	 * vblank 16.7 ms apart (14.6..18.7 ms judged, as the waits), the count as payload, one more
	 * each time; unread for 50 ms, one record counting the 3 vblanks it missed (3..4) */
	uint64_t vq = 0;
	create_eq(&vq, "vblank");
	{
		struct ariel_kevent v[4];
		unsigned t100 = 100000;
		expect("vblank event: a port not open", sceVideoOutAddVblankEvent(vq, 3, NULL), (int)0x8029000bu);
		expect("vblank event: an unknown queue stops", lot5_status(14), 7);
		expect("vblank event: add", sceVideoOutAddVblankEvent(vq, 1, (void *)0x77), 0);
		memset(v, 0, sizeof v);
		expect("vblank event: reported", sceKernelWaitEqueue(vq, v, 4, &n, &t100), 0);
		double a = now_ms();
		expect("vblank event: ident 1, filter -13, udata", v[0].ident == 1 && v[0].filter == -13 &&
		       (uintptr_t)v[0].udata == 0x77, 1);
		expect("vblank event: event id VBLANK 1", sceVideoOutGetEventId(&v[0]), 1);
		uint64_t k1 = (uint64_t)v[0].data >> 16;
		expect("vblank event: the count past the status's", k1 > vb_k, 1);
		sceKernelWaitEqueue(vq, v, 4, &n, &t100);
		double b = now_ms();
		uint64_t k2 = (uint64_t)v[0].data >> 16;
		printf("[videoout] vblank events %.2f ms apart, counts %llu, %llu\n", b - a,
		       (unsigned long long)k1, (unsigned long long)k2);
		expect("vblank event: one period apart", b - a > 14.6 && b - a < 18.7, 1);
		expect("vblank event: one more each time", k2, k1 + 1);
		expect("vblank event: one vblank since the report", ((uint64_t)v[0].data >> 12) & 0xf, 1);
		clk_sleep_us(50000);
		sceKernelWaitEqueue(vq, v, 4, &n, &t100);
		uint64_t missed = ((uint64_t)v[0].data >> 12) & 0xf;
		expect("vblank event: one record for the vblanks unread (3..4)", n == 1 && missed >= 3 && missed <= 4, 1);
	}

	/* UnregisterBuffers: set 0 holds buffer 1 on the screen: RESOURCE_BUSY (measured), still
	 * registered; after a blank flip it goes, its slots free for a new registration */
	expect("unregister the set on the screen: RESOURCE_BUSY", sceVideoOutUnregisterBuffers(1, 0), (int)0x80290009u);
	expect("still registered: SLOT_OCCUPIED", sceVideoOutRegisterBuffers2(1, 1, 0, bufs, 1, attr, 0, NULL),
	       (int)0x80290010u);
	sceVideoOutSubmitFlip(1, -1, 1, 10);
	sceKernelWaitEqueue(eq, &fe, 1, &n, &t200);
	expect("unregister set 0 after a blank flip", sceVideoOutUnregisterBuffers(1, 0), 0);
	expect("unregister a set not registered stops", unregister_stops(0), 7);
	expect("slots free again: register in set 0", sceVideoOutRegisterBuffers2(1, 0, 0, bufs, 2, attr, 0, NULL), 0);
	expect("unregister again", sceVideoOutUnregisterBuffers(1, 0), 0);

	/* Close: 0, the port free to open again (handle 1 again); a port not open stops */
	expect("close", sceVideoOutClose(1), 0);
	expect("closed: not open", ariel_videoout_is_open(1), 0);
	expect("close a port not open stops", close_stops(1), 7);
	{
		struct ariel_kevent v[4];
		unsigned t50 = 50000;
		while (sceKernelWaitEqueue(vq, v, 4, &n, &zero) == 0)     /* the records before the close */
			;
		expect("closed: no vblank event in 50 ms", sceKernelWaitEqueue(vq, v, 4, &n, &t50), (int)0x8002003Cu);
	}
	expect("open again after the close: handle 1", sceVideoOutOpen(0xff, 0, 0, NULL), 1);

	/* the screen's DRM format of each pixel format (AnyPS5 DisplayFormat.cpp DisplayRedLow()): the
	 * title writes red at byte 0 (R8G8B8A8) or byte 2 (B8G8R8A8); the plane must read the same red */
	{
		const uint64_t rgba = 0x8000000022000000ull, bgra = 0x8000000000000000ull;
		uint32_t f_rgba = ariel_videoout_drm_format(rgba), f_bgra = ariel_videoout_drm_format(bgra);
		expect("drm format: R8G8B8A8 is XBGR8888", f_rgba == DRM_FORMAT_XBGR8888, 1);
		expect("drm format: B8G8R8A8 is XRGB8888", f_bgra == DRM_FORMAT_XRGB8888, 1);
		expect("drm format: R8G8B8A8 red at byte 0 read as red", plane_red(f_rgba, 0xff332211u), 0x11);
		expect("drm format: B8G8R8A8 red at byte 2 read as red", plane_red(f_bgra, 0xff112233u), 0x11);
		/* the 10-bit variants (bit 56, AnyPS5 DisplayFormat.cpp:18-20, :41): A2B10G10R10 red in bits
		 * 0-9, A2R10G10B10 (title F's 0x8100000000000000) red in bits 20-29 */
		uint32_t f_rgba10 = ariel_videoout_drm_format(rgba | 0x0100000000000000ull);
		uint32_t f_bgra10 = ariel_videoout_drm_format(bgra | 0x0100000000000000ull);
		expect("drm format: 10-bit R8G8B8A8 (bit 56) is XBGR2101010", f_rgba10 == DRM_FORMAT_XBGR2101010, 1);
		expect("drm format: 10-bit B8G8R8A8 (title F) is XRGB2101010", f_bgra10 == DRM_FORMAT_XRGB2101010, 1);
		expect("drm format: 10-bit R8G8B8A8 red in bits 0-9 read as red",
		       plane_red(f_rgba10, 0xc0000000u | (0x155u << 20) | (0x0aau << 10) | 0x2d3u), 0x2d3);
		expect("drm format: 10-bit B8G8R8A8 red in bits 20-29 read as red",
		       plane_red(f_bgra10, 0xc0000000u | (0x2d3u << 20) | (0x0aau << 10) | 0x155u), 0x2d3);
		expect("drm format: the two 10-bit orders are different DRM formats", f_rgba10 != f_bgra10, 1);
		expect("drm format: 10-bit PQ R10G10B10A2 (0x8100070422000000) not mapped",
		       (int)ariel_videoout_drm_format(0x8100070422000000ull), 0);
		expect("drm format: 10-bit PQ B10G10R10A2 (0x8100070400000000) not mapped",
		       (int)ariel_videoout_drm_format(0x8100070400000000ull), 0);
		expect("drm format: bit 56 on another format not mapped",
		       (int)ariel_videoout_drm_format(0x8100000000000001ull), 0);
		expect("drm format: half float R16G16B16A16 not mapped",
		       (int)ariel_videoout_drm_format(0xc001000622000000ull), 0);
		/* control: the B8G8R8A8 buffer read in R8G8B8A8's format gives blue, not red */
		expect("drm format control: B8G8R8A8 in XBGR8888 is not red", plane_red(f_rgba, 0xff112233u) != 0x11, 1);
	}

	/* a flipped buffer's content (the run's summary): 4096 samples, colour = the low 24 bits */
	{
		uint32_t *px = (uint32_t *)(uintptr_t)0x227de0000ull;
		uint32_t n = 1920u * 1080u;
		const uint64_t rgba = 0x8000000022000000ull, bgra = 0x8000000000000000ull;
		memset(px, 0, (size_t)n * 4u);
		expect("nonblack: zeros", ariel_videoout_nonblack(px, 1920, 1080, 0, rgba), 0);
		for (uint32_t i = 0; i < n; i++)
			px[i] = 0xff000000u;
		expect("nonblack: alpha only is black", ariel_videoout_nonblack(px, 1920, 1080, 0, rgba), 0);
		for (uint32_t i = 0; i < n / 4u; i++)
			px[i] = 0xff0000ffu;
		expect("nonblack: the first quarter red", ariel_videoout_nonblack(px, 1920, 1080, 0, rgba), 1024);
		expect("nonblack: the same in B8G8R8A8", ariel_videoout_nonblack(px, 1920, 1080, 0, bgra), 1024);
		for (uint32_t i = 0; i < n; i++)
			px[i] = 0x00010000u;
		expect("nonblack: one bit of blue everywhere", ariel_videoout_nonblack(px, 1920, 1080, 0, rgba), 4096);
		expect("nonblack: another format not sampled", ariel_videoout_nonblack(px, 1920, 1080, 0, 0x80000000ull),
		       -1);
		/* 10-bit (bit 56): the colour is the low 30 bits; the top of red/blue's field is bits 24-29 */
		for (uint32_t i = 0; i < n; i++)
			px[i] = i < n / 2u ? 0x3f000000u : 0xc0000000u;
		expect("nonblack: 10-bit, the top 6 bits of the high colour field lit in half",
		       ariel_videoout_nonblack(px, 1920, 1080, 0, bgra | 0x0100000000000000ull), 2048);
		expect("nonblack: 10-bit R8G8B8A8 the same",
		       ariel_videoout_nonblack(px, 1920, 1080, 0, rgba | 0x0100000000000000ull), 2048);
		expect("nonblack control: the same words as 8-bit are black (bits 24-31 are alpha there)",
		       ariel_videoout_nonblack(px, 1920, 1080, 0, bgra), 0);
		expect("nonblack: 10-bit PQ not sampled",
		       ariel_videoout_nonblack(px, 1920, 1080, 0, 0x8100070400000000ull), -1);
		{
			uint64_t t1 = 0, t2 = 0;
			ariel_videoout_sample(px, 1920, 1080, 0, bgra | 0x0100000000000000ull, &t1);
			px[0] = 0x3e000000u;    /* bits 24-29 changed in a sampled pixel, still lit */
			ariel_videoout_sample(px, 1920, 1080, 0, bgra | 0x0100000000000000ull, &t2);
			expect("sig: 10-bit, a change in bits 24-29 changes the signature", t1 != t2, 1);
		}
		expect("nonblack: null not sampled", ariel_videoout_nonblack(NULL, 1920, 1080, 0, rgba), -1);
		memset(px, 0, (size_t)n * 4u);
		/* control: a lit pixel between two samples is not seen; pixel 0, a sample, is */
		px[1] = 0xffffffffu;
		expect("nonblack: a pixel between samples is not seen", ariel_videoout_nonblack(px, 1920, 1080, 0, rgba),
		       0);
		px[0] = 0x000000ffu;
		expect("nonblack: pixel 0 is a sample", ariel_videoout_nonblack(px, 1920, 1080, 0, rgba), 1);
		/* the signature (--pad-control's status, sdk/PROPOSAL-scripted-input.md step 3): the same
		 * buffer the same; one sampled pixel changed, with the same lit count, a different one; a
		 * pixel between samples changed, the same. Control: VO_SIG_MUTATION 1 (over the count) */
		{
			uint64_t s1 = 0, s2 = 0, s3 = 0, s4 = 0, s5 = 0;
			int l1 = ariel_videoout_sample(px, 1920, 1080, 0, rgba, &s1);
			ariel_videoout_sample(px, 1920, 1080, 0, rgba, &s2);
			expect("sig: the same buffer, the same signature", s1 == s2, 1);
			px[0] = 0x0000ff00u;    /* another colour, still one lit sample */
			int l3 = ariel_videoout_sample(px, 1920, 1080, 0, rgba, &s3);
			expect("sig: one sampled pixel changed, the lit count kept", l1 == 1 && l3 == 1, 1);
			expect("sig: one sampled pixel changed, another signature", s3 != s1, 1);
			px[1] = 0x00123456u;    /* between samples */
			ariel_videoout_sample(px, 1920, 1080, 0, rgba, &s4);
			expect("sig: a pixel between samples changed, the same", s4 == s3, 1);
			px[(size_t)4095 * n / 4096] = 0x00000001u;   /* the last sample, one bit */
			ariel_videoout_sample(px, 1920, 1080, 0, rgba, &s5);
			expect("sig: the last sample's one bit changes it", s5 != s4, 1);
			expect("sig: alpha is not part of it", ({ px[0] |= 0xff000000u; uint64_t s6 = 0;
				ariel_videoout_sample(px, 1920, 1080, 0, rgba, &s6); s6 == s5; }), 1);
		}
		memset(px, 0, (size_t)n * 4u);

		/* the frame dump (ARIEL_FRAME_DUMP): a tiled 200x130 buffer is written whole, its 128 x 128
		 * blocks included (256 x 256); a linear one pitch x height; the index names both */
		char dir[] = "/tmp/ariel_frameXXXXXX";
		expect("frame dump: a temp dir", mkdtemp(dir) != NULL, 1);
		for (uint32_t i = 0; i < 256u * 256u; i++)
			px[i] = i * 2654435761u;
		expect("frame dump: tiled, the blocks whole", ariel_videoout_frame_dump(dir, "t.bin", px, 200, 130, true,
		       0, rgba, 7), 256 * 256 * 4);
		expect("frame dump: linear, pitch 256 x 130", ariel_videoout_frame_dump(dir, "l.bin", px, 200, 130,
		       false, 256, bgra, 9), 256 * 130 * 4);
		char path[256], line[256];
		snprintf(path, sizeof path, "%s/t.bin", dir);
		FILE *f = fopen(path, "rb");
		static uint32_t back[256u * 256u];
		size_t got = f ? fread(back, 4, 256u * 256u + 1u, f) : 0;
		if (f)
			fclose(f);
		expect("frame dump: the bytes as in memory", got == 256u * 256u && !memcmp(back, px, sizeof back), 1);
		snprintf(path, sizeof path, "%s/frames.txt", dir);
		f = fopen(path, "r");
		expect("frame dump: index line 1", f && fgets(line, sizeof line, f) &&
		       !strcmp(line, "t.bin 200 130 tiled 256 0x8000000022000000 262144 7\n"), 1);
		expect("frame dump: index line 2", f && fgets(line, sizeof line, f) &&
		       !strcmp(line, "l.bin 200 130 linear 256 0x8000000000000000 133120 9\n"), 1);
		if (f)
			fclose(f);
		/* control: a dir that does not exist writes nothing */
		expect("frame dump control: no dir, nothing", ariel_videoout_frame_dump("/nonexistent/x", "t.bin", px,
		       200, 130, true, 0, rgba, 0), -1);
		snprintf(path, sizeof path, "%s/t.bin", dir);
		unlink(path);
		snprintf(path, sizeof path, "%s/l.bin", dir);
		unlink(path);
		snprintf(path, sizeof path, "%s/frames.txt", dir);
		unlink(path);
		rmdir(dir);
		memset(px, 0, (size_t)n * 4u);

		/* ARIEL_FRAME_DUMP_BURST: from 3 s and from 5 s, 3 flips in a row (one every ~16.7 ms),
		 * each named by its time and place; between bursts no flip is wanted */
		char nm[64];
		ariel_videoout_dump_setup("3,5", 3);
		expect("burst: before 3 s nothing", ariel_videoout_dump_due(2990, nm, sizeof nm), 0);
		expect("burst: before 3 s no flip wanted", ariel_videoout_dump_burst_on(), 0);
		expect("burst: 3 s, frame 0", ariel_videoout_dump_due(3004, nm, sizeof nm) && !strcmp(nm,
		       "frame-003s-0.bin"), 1);
		expect("burst: the next flip is wanted", ariel_videoout_dump_burst_on(), 1);
		expect("burst: frame 1 on the next flip", ariel_videoout_dump_due(3021, nm, sizeof nm) &&
		       !strcmp(nm, "frame-003s-1.bin"), 1);
		expect("burst: frame 2", ariel_videoout_dump_due(3038, nm, sizeof nm) && !strcmp(nm,
		       "frame-003s-2.bin"), 1);
		expect("burst: over after 3", ariel_videoout_dump_burst_on(), 0);
		expect("burst: the 4th flip not written", ariel_videoout_dump_due(3054, nm, sizeof nm), 0);
		expect("burst: 5 s starts the next", ariel_videoout_dump_due(5001, nm, sizeof nm) && !strcmp(nm,
		       "frame-005s-0.bin"), 1);
		/* a burst that runs past the next time still ends whole, and that time is not lost */
		ariel_videoout_dump_setup("3,4", 2);
		ariel_videoout_dump_due(3999, nm, sizeof nm);
		expect("burst: across a time, still frame 1 of 3 s", ariel_videoout_dump_due(4010, nm, sizeof nm)
		       && !strcmp(nm, "frame-003s-1.bin"), 1);
		expect("burst: then 4 s", ariel_videoout_dump_due(4027, nm, sizeof nm) && !strcmp(nm,
		       "frame-004s-0.bin"), 1);
		/* the old names with no burst, and a burst above the cap held at 64 */
		ariel_videoout_dump_setup(NULL, 0);
		expect("burst 1: the old name", ariel_videoout_dump_due(3500, nm, sizeof nm) && !strcmp(nm,
		       "frame-003s.bin"), 1);
		expect("burst 1: no next flip wanted", ariel_videoout_dump_burst_on(), 0);
		ariel_videoout_dump_setup("1", 1000);
		int wrote = 0;
		for (uint64_t t = 1000; t < 1000 + 200u * 17u; t += 17)
			wrote += ariel_videoout_dump_due(t, nm, sizeof nm);
		expect("burst: held at 64", wrote, 64);
		/* control: the once-a-second sampling alone (burst 1) gives one frame from these 3 flips */
		ariel_videoout_dump_setup("3", 1);
		wrote = ariel_videoout_dump_due(3004, nm, sizeof nm) + ariel_videoout_dump_due(3021, nm, sizeof nm) +
			ariel_videoout_dump_due(3038, nm, sizeof nm);
		expect("burst control: burst 1 writes one of three", wrote, 1);
		ariel_videoout_dump_setup(NULL, 1);
	}

	/* control: the same check, expecting the handle a fresh port would give, must fail */
	int before = g_bad;
	printf("[videoout] control (must fail):\n");
	expect("control: main bus again gives handle 1", sceVideoOutOpen(0xff, 0, 0, NULL), 1);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[videoout] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}
	printf("[videoout] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
