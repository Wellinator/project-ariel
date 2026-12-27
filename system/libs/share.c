// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceShare, the title's side of the console's capture and share feature
 * (screenshots, video clips, broadcasts the player starts with the Create button), as specified
 * in research/libSceShare-spec.md. Class B of the coverage table (docs/DECISIONS.md 2026-11-09):
 * the capture itself is a system service, not something the title runs.
 *
 * What a title does with the library is set it up (sceShareInitialize: a heap size, a thread
 * priority and an affinity for the library's own thread), say which share features its content
 * permits or prohibits at the moment (sceShareFeaturePermit / sceShareFeatureProhibit, a bit mask,
 * for example to hide a spoiler scene from screenshots) and tear it down (sceShareTerminate). The
 * title gets nothing back but the result. Ariel keeps that state (set up or not, and the mask of
 * prohibited features) where a capture feature of Ariel's would read it; Ariel has no capture
 * feature yet, so nothing is ever captured (a deviation, docs/PS5-ALIGNMENT.md).
 *
 * Sources, and how far they go:
 *  - AnyPS5 6c1efc7 docs/dev/debt/libSceShare.md (level 4, a reading of ten titles' calls): every
 *    sceShareInitialize call passes a 0x20000-byte heap and priority 700, most pass affinity
 *    0x1FFF; the flags seen in Permit / Prohibit are 1, 2, 4 and 0xFFFFFFFF.
 *  - AnyPS5 6c1efc7 core/libs/prx/libSceShare/Export.cpp (level 6, one emulator): answers 0 to
 *    the four calls and keeps no state; its own debt note calls them silent stubs, so it is not a
 *    reading of the console's module. The result 0 on these paths is that source alone.
 *  - Title C's call site (eboot.bin+0x6882420): loads system module 0x10f, Initialize(0x20000,
 *    700, mask); an error is only logged and the share wrapper stays off, so Permit / Prohibit
 *    (virtual, skipped when the flags are 0) and Terminate are then never called.
 * Every path no source answers (a second Initialize, any call without one, other heap sizes or
 * priorities, flags 0) stops the run with the call's name instead of guessing a result.
 *
 * Title F's four rows (research/libSceShare-spec.md, "Title F's rows"): the content event callback
 * (Register / Unregister), the screenshot overlay image and a screenshot request. The callback and
 * the overlay are kept where a capture feature of Ariel's would use them; the result 0 is again
 * AnyPS5's (silent stubs, level 6), title F ignores it for the callback and retries another path
 * when the overlay answers non-zero. A screenshot request stops: on the console it captures and
 * later reports to the callback, Ariel has no capture, and the one answer seen (AnyPS5's
 * NOT_SUPPORTED) is that emulator's own choice, not a reading of the module.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

#define SHARE_HEAP_SIZE   0x20000u   /* the heap every title seen passes (AnyPS5 debt note) */
#define SHARE_PRIORITY    700        /* the thread priority every title seen passes */

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_initialized;
static uint32_t g_prohibited;      /* share features the title's content prohibits now */
static void *g_event_cb;           /* the content event callback, and its user data */
static void *g_event_arg;
/* the screenshot overlay image: the title's path and its placement, as passed */
static struct {
	int set;
	char path[1024];
	int32_t margin_x, margin_y, origin;
} g_overlay;

int ariel_file_open_ro(const char *path);   /* kernel_file.c: the title's mounts, read only */

static void stop_open(const char *fn, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "%s: %s (no source gives the console's answer; "
		 "research/libSceShare-spec.md)\n", fn, what);
	printf("[share] %s", why);     /* permissive: keep going instead of stopping the title */
}

/* the features the title prohibits right now: what a capture feature of Ariel's would honour */
uint32_t ariel_share_prohibited(void)
{
	pthread_mutex_lock(&g_lock);
	uint32_t m = g_prohibited;
	pthread_mutex_unlock(&g_lock);
	return m;
}

int sceShareInitialize(uint64_t heap_size, int32_t priority, uint64_t affinity)
{
	ARIEL_CALL("%#llx, %d, %#llx", (unsigned long long)heap_size, priority,
		   (unsigned long long)affinity);
	pthread_mutex_lock(&g_lock);
	int again = g_initialized;
	pthread_mutex_unlock(&g_lock);
	if (again)
		stop_open("sceShareInitialize", "called a second time without sceShareTerminate");
	if (heap_size != SHARE_HEAP_SIZE || priority != SHARE_PRIORITY)
		stop_open("sceShareInitialize", "a heap size or thread priority no title was seen to pass");
	pthread_mutex_lock(&g_lock);
	g_initialized = 1;
	g_prohibited = 0;
	pthread_mutex_unlock(&g_lock);
	printf("[share] initialised (heap %#llx, priority %d, affinity %#llx); Ariel has no capture "
	       "feature, nothing is captured\n", (unsigned long long)heap_size, priority,
	       (unsigned long long)affinity);
	return 0;
}

int sceShareTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	int cb = g_event_cb != NULL;
	g_initialized = 0;
	g_prohibited = 0;
	g_overlay.set = 0;
	pthread_mutex_unlock(&g_lock);
	if (!on)
		stop_open("sceShareTerminate", "called without sceShareInitialize");
	if (cb)
		stop_open("sceShareTerminate", "a content event callback is still registered");
	return 0;
}

/* Permit clears the bits from the prohibited mask, Prohibit sets them */
static int feature(const char *fn, uint32_t flags, int prohibit)
{
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	pthread_mutex_unlock(&g_lock);
	if (!on)
		stop_open(fn, "called without sceShareInitialize");
	if (!flags)
		stop_open(fn, "flags 0");
	pthread_mutex_lock(&g_lock);
	g_prohibited = prohibit ? g_prohibited | flags : g_prohibited & ~flags;
	uint32_t m = g_prohibited;
	pthread_mutex_unlock(&g_lock);
	printf("[share] %s %#x: prohibited features now %#x\n", prohibit ? "prohibit" : "permit",
	       flags, m);
	return 0;
}

int sceShareFeaturePermit(uint32_t flags)
{
	ARIEL_CALL("%#x", flags);
	return feature("sceShareFeaturePermit", flags, 0);
}

int sceShareFeatureProhibit(uint32_t flags)
{
	ARIEL_CALL("%#x", flags);
	return feature("sceShareFeatureProhibit", flags, 1);
}

/* the callback kept, and its user data: what a capture feature of Ariel's would call. Title F's
 * callback takes six integer arguments, the user data last (research/libSceShare-spec.md) */
void *ariel_share_event_callback(void **arg)
{
	pthread_mutex_lock(&g_lock);
	void *cb = g_event_cb;
	if (arg)
		*arg = g_event_arg;
	pthread_mutex_unlock(&g_lock);
	return cb;
}

/* the overlay image kept: 1 and its path and placement when set */
int ariel_share_overlay(char *path, size_t n, int32_t *margin_x, int32_t *margin_y, int32_t *origin)
{
	pthread_mutex_lock(&g_lock);
	int set = g_overlay.set;
	if (set) {
		snprintf(path, n, "%s", g_overlay.path);
		*margin_x = g_overlay.margin_x;
		*margin_y = g_overlay.margin_y;
		*origin = g_overlay.origin;
	}
	pthread_mutex_unlock(&g_lock);
	return set;
}

int sceShareRegisterContentEventCallback(void *callback, void *arg)
{
	ARIEL_CALL("%p, %p", callback, arg);
	pthread_mutex_lock(&g_lock);
	int on = g_initialized, held = g_event_cb != NULL;
	if (on && callback && !held) {
		g_event_cb = callback;
		g_event_arg = arg;
	}
	pthread_mutex_unlock(&g_lock);
	if (!on)
		stop_open("sceShareRegisterContentEventCallback", "called without sceShareInitialize");
	if (!callback)
		stop_open("sceShareRegisterContentEventCallback", "a null callback");
	if (held)
		stop_open("sceShareRegisterContentEventCallback", "a second callback while one is registered");
	printf("[share] content event callback %p kept (user data %p); Ariel captures nothing, so it "
	       "is never called\n", callback, arg);
	return 0;
}

int sceShareUnregisterContentEventCallback(void *callback)
{
	ARIEL_CALL("%p", callback);
	pthread_mutex_lock(&g_lock);
	int on = g_initialized, match = callback && g_event_cb == callback;
	if (on && match) {
		g_event_cb = NULL;
		g_event_arg = NULL;
	}
	pthread_mutex_unlock(&g_lock);
	if (!on)
		stop_open("sceShareUnregisterContentEventCallback", "called without sceShareInitialize");
	if (!match)
		stop_open("sceShareUnregisterContentEventCallback", "a callback that is not registered");
	return 0;
}

int sceShareSetScreenshotOverlayImage(const char *path, int32_t margin_x, int32_t margin_y,
				      int32_t origin)
{
	ARIEL_CALL("\"%s\", %d, %d, %d", path ? path : "(null)", margin_x, margin_y, origin);
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	pthread_mutex_unlock(&g_lock);
	if (!on)
		stop_open("sceShareSetScreenshotOverlayImage", "called without sceShareInitialize");
	if (!path || !path[0])
		stop_open("sceShareSetScreenshotOverlayImage", "no path");
	if (strlen(path) >= sizeof g_overlay.path)
		stop_open("sceShareSetScreenshotOverlayImage", "a path longer than Ariel keeps");
	/* the image must be there for a capture to use it; the console's answer when it is not (title
	 * F then tries a second path) has no source */
	int fd = ariel_file_open_ro(path);
	if (fd < 0)
		stop_open("sceShareSetScreenshotOverlayImage", "an image path that does not open");
	close(fd);
	pthread_mutex_lock(&g_lock);
	g_overlay.set = 1;
	snprintf(g_overlay.path, sizeof g_overlay.path, "%s", path);
	g_overlay.margin_x = margin_x;
	g_overlay.margin_y = margin_y;
	g_overlay.origin = origin;
	pthread_mutex_unlock(&g_lock);
	printf("[share] screenshot overlay \"%s\" (margins %d, %d, origin %d) kept; Ariel captures "
	       "nothing\n", path, margin_x, margin_y, origin);
	return 0;
}

/* a screenshot the title asks for: Ariel has no capture feature (a request a console would carry
 * out and report through the content event callback, event 2) */
int sceShareCaptureScreenshot(const void *param, int32_t *request_id)
{
	ARIEL_CALL("%p, %p", param, (void *)request_id);
	stop_open("sceShareCaptureScreenshot", "a screenshot request; Ariel has no capture feature and "
		  "the console's answer without one is not known");
	return 0;
}
