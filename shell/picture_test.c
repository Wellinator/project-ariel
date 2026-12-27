/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - launcher/picture.h, CPU only: sdk/src/display.c itself (its fit, its commits), the commits taken by a
 * made-up display that answers as the plane's limits say (launcher/picture.h, "What the plane takes").
 *   1. the picture for each mode of the table, and where the plane shows it;
 *   2. a sweep of modes, odd and degenerate ones: the grid always the 1080 lines the covers are made for, the place
 *      inside the mode, the scaling inside the plane's limits, the textures inside a GFX10 image;
 *   3. the launch bar's box on the CRTC (picture_box);
 *   4. picture_modeset: accepted; refused scaled up (unscaled, centred, every later commit too); refused scaled down (a
 *      screen it cannot use, only when the same modeset unscaled passes the display's check); refused for another reason
 *      or at 1:1 (a failure of the system).
 * Controls: the launcher of before (covers made for 2560x1080, the picture the mode's own) and a picture always
 * 1920x1080, judged by the checks of 1 and 2; the modeset with no fallback, and the one that took any refusal at 720p for
 * the scaling's, by those of 4.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static int fake_refuse;                 /* the errno of a scaled commit (0: taken) */
static int fake_refuse_all;             /* the errno of every commit */
static int fake_refuse_late;            /* the errno of every commit that passed its check (no memory for the picture) */
static uint64_t fake_v[16];             /* the last commit's properties by the ids below */
static uint64_t fake_1to1[6];           /* the last unscaled check's P_SRC_W to P_H */
static unsigned fake_commits, fake_checks;      /* those asked to be done; those only checked */
enum { P_SRC_W = 1, P_SRC_H, P_X, P_Y, P_W, P_H, P_OTHER };
static int fake_add(drmModeAtomicReq *r, uint32_t obj, uint32_t prop, uint64_t v)
{
	(void)r, (void)obj;
	fake_v[prop & 15u] = v;
	return 0;
}
static int fake_commit(int fd, drmModeAtomicReq *r, uint32_t flags, void *user)
{
	(void)fd, (void)r, (void)user;
	const bool ask = flags & DRM_MODE_ATOMIC_TEST_ONLY;
	*(ask ? &fake_checks : &fake_commits) += 1;
	const bool scaled = fake_v[P_SRC_W] >> 16 != fake_v[P_W] || fake_v[P_SRC_H] >> 16 != fake_v[P_H];
	errno = fake_refuse_all ? fake_refuse_all : scaled ? fake_refuse : 0;
	if (!errno && !ask)
		errno = fake_refuse_late;
	if (ask && !scaled)
		memcpy(fake_1to1, fake_v + P_SRC_W, sizeof fake_1to1);
	return errno ? -errno : 0;
}
static drmModeCrtc *fake_crtc(int fd, uint32_t id)
{
	(void)fd, (void)id;
	return NULL;
}
#define drmModeAtomicAddProperty fake_add
#define drmModeAtomicCommit fake_commit
#define drmModeGetCrtc fake_crtc
#include "../sdk/src/display.c"

#include "launcher/picture.h"
#include "launcher/library.h"
#include "launcher/backdrop.h"

static int fails;
static void check(int ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]" : "[FAIL]", what);
	fails += !ok;
}

typedef void rule(unsigned mw, unsigned mh, unsigned *w, unsigned *h);
static void rule_before(unsigned mw, unsigned mh, unsigned *w, unsigned *h) { *w = mw, *h = mh; }
static void rule_1080p(unsigned mw, unsigned mh, unsigned *w, unsigned *h) { (void)mw, (void)mh, *w = 1920, *h = 1080; }

static const struct { unsigned mw, mh, w, h; int x, y; unsigned pw, ph; } table[] = {
	{ 2560, 1080, 2560, 1080, 0, 0, 2560, 1080 }, { 1920, 1080, 1920, 1080, 0, 0, 1920, 1080 },
	{ 1920, 1200, 1920, 1200, 0, 0, 1920, 1200 }, { 3840, 1080, 3840, 1080, 0, 0, 3840, 1080 },
	{ 3840, 2160, 1920, 1080, 0, 0, 3840, 2160 }, { 2560, 1440, 1920, 1080, 0, 0, 2560, 1440 },
	{ 1280, 720, 1920, 1080, 0, 0, 1280, 720 },   { 3440, 1440, 2580, 1080, 0, 0, 3440, 1440 },
	{ 5120, 1440, 3840, 1080, 0, 0, 5120, 1440 }, { 7680, 4320, 1920, 1080, 0, 0, 7680, 4320 },
	{ 2560, 1600, 1920, 1200, 0, 0, 2560, 1600 }, { 1280, 1024, 1920, 1536, 0, 0, 1280, 1024 },
	{ 1024, 768, 1920, 1440, 0, 0, 1024, 768 },   { 1366, 768, 1920, 1080, 0, 0, 1365, 768 },
	{ 1360, 768, 1920, 1084, 0, 0, 1360, 768 },   { 1080, 1920, 1920, 3412, 0, 0, 1080, 1920 },
};
#define NT (sizeof table / sizeof *table)

static unsigned table_wrong(rule *f)
{
	unsigned bad = 0;
	for (unsigned i = 0; i < NT; i++) {
		unsigned w, h;
		struct ariel_place p;
		f(table[i].mw, table[i].mh, &w, &h);
		place_fit(w, h, table[i].mw, table[i].mh, &p);
		if (w != table[i].w || h != table[i].h || p.x != table[i].x || p.y != table[i].y || p.w != table[i].pw ||
		    p.h != table[i].ph) {
			bad++;
			if (f == picture_for)
				printf("       %ux%u: %ux%u at (%d, %d) %ux%u\n", table[i].mw, table[i].mh, w, h, p.x, p.y, p.w, p.h);
		}
	}
	return bad;
}

/* one mode: 0, or the first thing wrong with its picture */
static const char *mode_wrong(rule *f, unsigned mw, unsigned mh)
{
	unsigned w = 0, h = 0;
	struct ariel_place p;
	f(mw, mh, &w, &h);
	if (!w || !h)
		return "no size";
	if (lib_geom_for(ui_grid_h(w, h)).cover != lib_geom_for(1080).cover)
		return "the covers' side";
	if (back_tex_w(w) > 16384 || back_tex_h(h) > 16384)
		return "a texture over 16384";
	if (!mw || !mh)
		return NULL;
	place_fit(w, h, mw, mh, &p);
	if (p.x < 0 || p.y < 0 || p.x + p.w > mw || p.y + p.h > mh)
		return "outside the mode";
	if (ui_grid_h(mw, mh) == 1080 && mw <= PICTURE_1TO1_W && mh <= PICTURE_MAX_H && (p.w != w || p.h != h || p.w != mw || p.h != mh))
		return "a 1080-line mode not 1:1";
	const uint64_t sx = (uint64_t)p.w * 1000 / w, sy = (uint64_t)p.h * 1000 / h;
	if (sx < 250 || sx > 16000 || sy < 250 || sy > 16000 || p.w < 24 || p.h < 12 || (p.w < w && w > 3840))
		return "outside the plane's limits";
	return NULL;
}
static unsigned sweep_wrong(rule *f, unsigned *n)
{
	unsigned bad = 0;
	*n = 0;
	for (unsigned mh = 480; mh <= 4320; mh += 37)           /* the plane's 4x down starts at 480 across */
		for (unsigned mw = 640; mw <= 7680; mw += 41) {
			const char *why = mode_wrong(f, mw, mh);
			++*n;
			if (why && !bad++ && f == picture_for)
				printf("       %ux%u: %s\n", mw, mh, why);
		}
	return bad;
}

static struct ariel_device dev = { .fd = -1 };
/* a display as ariel_display_place() leaves it, the property ids the fake's */
static struct ariel_display screen(unsigned mw, unsigned mh)
{
	unsigned w, h;
	struct ariel_display ds = { .dev = &dev, .nfb = 1, .shown = -1, .queued = -1, .hotplug_fd = -1 };
	picture_for(mw, mh, &w, &h);
	ds.mode.hdisplay = (uint16_t)mw;
	ds.mode.vdisplay = (uint16_t)mh;
	ds.width = w;
	ds.height = h;
	place_fit(w, h, mw, mh, &ds.place);
	ds.place.on = true;
	ds.place.src_w = P_SRC_W, ds.place.src_h = P_SRC_H;
	ds.place.crtc_x = P_X, ds.place.crtc_y = P_Y, ds.place.crtc_w = P_W, ds.place.crtc_h = P_H;
	ds.place.fb_id = ds.place.crtc_id = ds.place.src_x = ds.place.src_y = P_OTHER;
	ds.place.mode_id = ds.place.active = ds.place.conn_crtc_id = P_OTHER;
	memset(fake_v, 0, sizeof fake_v);
	memset(fake_1to1, 0, sizeof fake_1to1);
	fake_commits = fake_checks = 0;
	return ds;
}
static bool sent(unsigned x, unsigned y, unsigned w, unsigned h)
{
	return fake_v[P_X] == x && fake_v[P_Y] == y && fake_v[P_W] == w && fake_v[P_H] == h;
}
typedef int modeset_fn(struct ariel_display *ds);
static int modeset_before(struct ariel_display *ds) { return ariel_display_modeset(ds, 0) ? 1 : 0; }
/* a refused scaling: shown unscaled on a larger mode, "cannot use" on a smaller one */
static bool falls_back(modeset_fn *f)
{
	fake_refuse = ERANGE;
	struct ariel_display ds = screen(3840, 2160);
	const bool up = f(&ds) == 0 && fake_commits == 2 && sent(960, 540, 1920, 1080) && ds.shown == 0;
	const bool later = up && !ariel_display_modeset(&ds, 0) && sent(960, 540, 1920, 1080);  /* back from a title */
	fake_refuse = EINVAL;
	ds = screen(1280, 720);
	const bool down = f(&ds) == LAUNCHER_SCREEN_UNUSABLE && ds.shown == -1;
	fake_refuse = 0;
	return up && later && down;
}
/* the rule of before: any refusal on a smaller mode is the scaling's */
static int modeset_blames(struct ariel_display *ds)
{
	if (!ariel_display_modeset(ds, 0))
		return 0;
	return errno == EINVAL || errno == ERANGE || errno == ENOSPC ? LAUNCHER_SCREEN_UNUSABLE : 1;
}
/* a 720p screen on a broken system: 1, whether the check or what follows it refuses */
static bool breaks(modeset_fn *f)
{
	fake_refuse_all = EINVAL;               /* a kernel that refuses every modeset */
	struct ariel_display ds = screen(1280, 720);
	const bool all = f(&ds) == 1 && fake_commits == 1 && ds.shown == -1;
	fake_refuse_all = 0;
	fake_refuse_late = ENOSPC;              /* the check passes, the commit does not */
	ds = screen(1280, 720);
	const bool late = f(&ds) == 1 && fake_commits == 1 && ds.shown == -1;
	fake_refuse_late = 0;
	return all && late;
}
/* the check without the scaling: the picture cut to w x h, 1:1, in the middle of the mode; nothing but the first modeset
 * asked to be done */
static bool cropped(unsigned mw, unsigned mh, unsigned w, unsigned h)
{
	fake_refuse = EINVAL;
	struct ariel_display ds = screen(mw, mh);
	const bool ok = picture_modeset(&ds) == LAUNCHER_SCREEN_UNUSABLE && fake_commits == 1 && fake_checks == 2 &&
	                fake_1to1[0] == (uint64_t)w << 16 && fake_1to1[1] == (uint64_t)h << 16 &&
	                fake_1to1[2] == (mw - w) / 2 && fake_1to1[3] == (mh - h) / 2 && fake_1to1[4] == w && fake_1to1[5] == h;
	fake_refuse = 0;
	return ok;
}

int main(void)
{
	unsigned n = 0;
	setvbuf(stdout, NULL, _IOLBF, 0);
	check(!table_wrong(picture_for), "1. the picture and its place for every mode of the table");
	const unsigned bad = sweep_wrong(picture_for, &n);
	printf("       %u modes, %u wrong\n", n, bad);
	check(!bad, "2. 640x480 to 7680x4320: 1080 design lines, inside the mode and the plane's limits");
	check(!mode_wrong(picture_for, 0, 0) && !mode_wrong(picture_for, 0, 1080) && !mode_wrong(picture_for, 1920, 0),
	      "2. a mode with a side of 0: a size all the same");
	bool sized = true;
	static const unsigned odd[][2] = { { 1, 1 }, { 1, 65535 }, { 65535, 1 }, { 65535, 65535 }, { 1920, 9000 }, { 16384, 1080 } };
	for (unsigned i = 0; i < sizeof odd / sizeof *odd; i++) {
		unsigned w = 0, h = 0;
		picture_for(odd[i][0], odd[i][1], &w, &h);
		sized &= w >= 1920 && h >= 1080 && back_tex_w(w) <= 16384 && back_tex_h(h) <= 16384 && ui_grid_h(w, h) == 1080;
	}
	check(sized, "2. degenerate modes (1x1, 1x65535, 65535x1...): a picture that can be made");

	struct ariel_display ds = screen(3840, 2160);
	int x = 660, y = 901, w = 600, h = 4;
	picture_box(&ds, &x, &y, &w, &h);
	const bool twice = x == 1320 && y == 1802 && w == 1200 && h == 8;
	ds = screen(2560, 1080);
	x = 980, y = 901, w = 600, h = 4;
	picture_box(&ds, &x, &y, &w, &h);
	check(twice && x == 980 && y == 901 && w == 600 && h == 4, "3. the launch bar on the overlay: twice at 4K, the same at 1:1");

	fake_refuse = fake_refuse_all = 0;
	ds = screen(3840, 2160);
	check(!picture_modeset(&ds) && fake_commits == 1 && sent(0, 0, 3840, 2160) && fake_v[P_SRC_W] == 1920u << 16 &&
	      fake_v[P_SRC_H] == 1080u << 16, "4. the scaling taken: one commit, 1920x1080 over the whole 3840x2160");
	check(falls_back(picture_modeset), "4. the scaling refused: unscaled in the middle at 4K, \"cannot use\" at 720p");
	fake_refuse = EACCES;
	ds = screen(3840, 2160);
	const bool master = picture_modeset(&ds) == 1 && fake_commits == 1;
	fake_refuse = 0;
	fake_refuse_all = EINVAL;
	ds = screen(2560, 1080);
	const bool plain = picture_modeset(&ds) == 1 && fake_commits == 1;
	ds = screen(3840, 2160);
	const bool both = picture_modeset(&ds) == 1 && fake_commits == 2;
	fake_refuse_all = 0;
	check(master && plain && both, "4. not DRM master, a refusal at 1:1, or of both: a failure of the system");
	check(cropped(1280, 720, 1280, 720) && cropped(1280, 1024, 1280, 1024) && cropped(1080, 1920, 1080, 1920),
	      "4. \"cannot use\" at 720p, 1280x1024, 1080x1920: only after a check with the picture cut to the mode, 1:1");
	check(breaks(picture_modeset), "4. 720p, every modeset refused, or refused after its check: a failure of the system");

	const unsigned tb = table_wrong(rule_before), sb = sweep_wrong(rule_before, &n);
	check(tb && sb && mode_wrong(rule_before, 3840, 2160) && mode_wrong(rule_before, 2560, 1440) &&
	      mode_wrong(rule_before, 1280, 720) && !mode_wrong(rule_before, 2560, 1080),
	      "control: the launcher of before fails at 4K, 1440p and 720p, not at 2560x1080");
	check(table_wrong(rule_1080p) && mode_wrong(rule_1080p, 2560, 1080), "control: a picture always 1920x1080 fails at 2560x1080");
	check(!falls_back(modeset_before), "control: the modeset with no fallback fails 4");
	check(!breaks(modeset_blames), "control: any refusal at 720p taken for the scaling's fails that one");
	printf("picture_test: %d failed\n", fails);
	return fails != 0;
}
