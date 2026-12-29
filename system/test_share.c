// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/share.c against research/libSceShare-spec.md.
 * Run by `make -C system check`. Exit 0 = every expectation held and the controls failed as they
 * must.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceShareInitialize(uint64_t heap_size, int32_t priority, uint64_t affinity);
int sceShareTerminate(void);
int sceShareFeaturePermit(uint32_t flags);
int sceShareFeatureProhibit(uint32_t flags);
uint32_t ariel_share_prohibited(void);
int sceShareRegisterContentEventCallback(void *callback, void *arg);
int sceShareUnregisterContentEventCallback(void *callback);
int sceShareSetScreenshotOverlayImage(const char *path, int32_t margin_x, int32_t margin_y, int32_t origin);
int sceShareCaptureScreenshot(const void *param, int32_t *request_id);
void *ariel_share_event_callback(void **arg);
int ariel_share_overlay(char *path, size_t n, int32_t *margin_x, int32_t *margin_y, int32_t *origin);

/* kernel_file.c's read-only open through the title's mounts: here the host path itself */
int ariel_file_open_ro(const char *path) { return open(path, O_RDONLY); }
void ariel_file_close_ro(int fd) { close(fd); }

/* an image that exists (made in main) and one that does not */
static char g_image[64] = "/tmp/test_share_XXXXXX";
static const char *g_missing = "/nonexistent/test_share/image0.png";

/* title F's callback takes six integer arguments, the user data last; it is never called here */
static void title_f_cb(int32_t id, int32_t event, int32_t result, uint64_t a3, uint64_t a4, void *arg)
{
	(void)id; (void)event; (void)result; (void)a3; (void)a4; (void)arg;
}
static void other_cb(int32_t id, int32_t event, int32_t result, uint64_t a3, uint64_t a4, void *arg)
{
	(void)id; (void)event; (void)result; (void)a3; (void)a4; (void)arg;
}
static int g_obj;   /* stands for title F's share object, the user data */

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* the exit status of fn in a child (7 = ariel_stop) */
static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		fn();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* title C's call: a 0x20000 heap, priority 700, the mask its own function computes */
static int init_c(void) { return sceShareInitialize(0x20000, 700, 0x1fff); }

static void terminate_cold(void) { sceShareTerminate(); }
static void permit_cold(void) { sceShareFeaturePermit(1); }
static void prohibit_cold(void) { sceShareFeatureProhibit(1); }
static void init_twice(void) { init_c(); init_c(); }
static void init_other_heap(void) { sceShareInitialize(0x40000, 700, 0x1fff); }
static void init_other_priority(void) { sceShareInitialize(0x20000, 256, 0x1fff); }
static void init_other_affinity(void) { if (sceShareInitialize(0x20000, 700, 0x3f)) _exit(1); }
static void prohibit_zero(void) { init_c(); sceShareFeatureProhibit(0); }
static void permit_zero(void) { init_c(); sceShareFeaturePermit(0); }
static void reg_cold(void) { sceShareRegisterContentEventCallback((void *)title_f_cb, &g_obj); }
static void reg_null(void) { init_c(); sceShareRegisterContentEventCallback(NULL, &g_obj); }
static void reg_twice(void)
{
	init_c();
	sceShareRegisterContentEventCallback((void *)title_f_cb, &g_obj);
	sceShareRegisterContentEventCallback((void *)other_cb, &g_obj);
}
static void unreg_cold(void) { sceShareUnregisterContentEventCallback((void *)title_f_cb); }
static void unreg_none(void) { init_c(); sceShareUnregisterContentEventCallback((void *)title_f_cb); }
static void unreg_other(void)
{
	init_c();
	sceShareRegisterContentEventCallback((void *)title_f_cb, &g_obj);
	sceShareUnregisterContentEventCallback((void *)other_cb);
}
static void term_with_cb(void)
{
	init_c();
	sceShareRegisterContentEventCallback((void *)title_f_cb, &g_obj);
	sceShareTerminate();
}
static void overlay_cold(void) { sceShareSetScreenshotOverlayImage(g_image, 0, 0, 0); }
static void overlay_null(void) { init_c(); sceShareSetScreenshotOverlayImage(NULL, 0, 0, 0); }
static void overlay_empty(void) { init_c(); sceShareSetScreenshotOverlayImage("", 0, 0, 0); }
static void overlay_missing(void) { init_c(); sceShareSetScreenshotOverlayImage(g_missing, 0, 0, 0); }
static void overlay_long(void)
{
	static char p[2048];
	memset(p, 'a', sizeof p - 1);
	init_c();
	sceShareSetScreenshotOverlayImage(p, 0, 0, 0);
}
static void overlay_present(void) { if (init_c() || sceShareSetScreenshotOverlayImage(g_image, 0, 0, 0)) _exit(1); }
static void capture(void)
{
	uint8_t param[32] = {0};
	int32_t id = 0;
	init_c();
	sceShareCaptureScreenshot(param, &id);
}
/* title F's calls (eboot.bin, read statically): Initialize, Register, the overlay, then at the end
 * Unregister with the same callback and Terminate */
static void title_f_life(void)
{
	if (init_c() || sceShareRegisterContentEventCallback((void *)title_f_cb, &g_obj) ||
	    sceShareSetScreenshotOverlayImage(g_image, 32, 24, 1) ||
	    sceShareUnregisterContentEventCallback((void *)title_f_cb) || sceShareTerminate())
		_exit(1);
}
static void title_c_life(void)
{
	if (init_c() || sceShareFeatureProhibit(2) || sceShareFeaturePermit(2) || sceShareTerminate())
		_exit(1);
}

int main(void)
{
	/* the paths no source answers stop the run */
	expect("Terminate without Initialize stops", in_child(terminate_cold), 7);
	expect("Permit without Initialize stops", in_child(permit_cold), 7);
	expect("Prohibit without Initialize stops", in_child(prohibit_cold), 7);
	expect("a second Initialize stops", in_child(init_twice), 7);
	expect("Initialize with another heap size stops", in_child(init_other_heap), 7);
	expect("Initialize with another priority stops", in_child(init_other_priority), 7);
	expect("Prohibit 0 stops", in_child(prohibit_zero), 7);
	expect("Permit 0 stops", in_child(permit_zero), 7);
	expect("title C's life runs to the end", in_child(title_c_life), 0);

	/* title F's rows */
	int fd = mkstemp(g_image);
	if (fd < 0) {
		printf("[bad] mkstemp\n");
		return 1;
	}
	close(fd);
	expect("Register without Initialize stops", in_child(reg_cold), 7);
	expect("Register a null callback stops", in_child(reg_null), 7);
	expect("a second callback stops", in_child(reg_twice), 7);
	expect("Unregister without Initialize stops", in_child(unreg_cold), 7);
	expect("Unregister with nothing registered stops", in_child(unreg_none), 7);
	expect("Unregister another callback stops", in_child(unreg_other), 7);
	expect("Terminate with a callback registered stops", in_child(term_with_cb), 7);
	expect("the overlay without Initialize stops", in_child(overlay_cold), 7);
	expect("the overlay with no path stops", in_child(overlay_null), 7);
	expect("the overlay with an empty path stops", in_child(overlay_empty), 7);
	expect("the overlay with a path that does not open stops", in_child(overlay_missing), 7);
	expect("the overlay with a path longer than kept stops", in_child(overlay_long), 7);
	expect("a screenshot request stops", in_child(capture), 7);
	expect("title F's life runs to the end", in_child(title_f_life), 0);

	void *arg = NULL;
	char path[1024];
	int32_t mx = 0, my = 0, org = 0;
	expect("F: Initialize", init_c(), 0);
	expect("  no callback yet", ariel_share_event_callback(NULL) == NULL, 1);
	expect("  no overlay yet", ariel_share_overlay(path, sizeof path, &mx, &my, &org), 0);
	expect("F: Register", sceShareRegisterContentEventCallback((void *)title_f_cb, &g_obj), 0);
	expect("  the callback kept", ariel_share_event_callback(&arg) == (void *)title_f_cb, 1);
	expect("  its user data kept", arg == &g_obj, 1);
	expect("F: the overlay", sceShareSetScreenshotOverlayImage(g_image, 32, 24, 1), 0);
	expect("  overlay kept", ariel_share_overlay(path, sizeof path, &mx, &my, &org), 1);
	expect("  its path", strcmp(path, g_image), 0);
	expect("  margin x", mx, 32);
	expect("  margin y", my, 24);
	expect("  origin", org, 1);
	expect("F: a second overlay replaces it", sceShareSetScreenshotOverlayImage(g_image, 8, 4, 2), 0);
	ariel_share_overlay(path, sizeof path, &mx, &my, &org);
	expect("  margins and origin replaced", mx == 8 && my == 4 && org == 2, 1);
	expect("F: Unregister", sceShareUnregisterContentEventCallback((void *)title_f_cb), 0);
	expect("  the callback gone", ariel_share_event_callback(&arg) == NULL, 1);
	expect("  its user data gone", arg == NULL, 1);
	expect("F: Register again after Unregister", sceShareRegisterContentEventCallback((void *)other_cb, NULL), 0);
	expect("F: Unregister it", sceShareUnregisterContentEventCallback((void *)other_cb), 0);
	expect("F: Terminate", sceShareTerminate(), 0);
	expect("  Terminate drops the overlay", ariel_share_overlay(path, sizeof path, &mx, &my, &org), 0);

	/* the state */
	expect("Initialize with another affinity", in_child(init_other_affinity), 0);
	expect("Initialize", init_c(), 0);
	expect("  nothing prohibited", ariel_share_prohibited(), 0);
	expect("Prohibit 1", sceShareFeatureProhibit(1), 0);
	expect("Prohibit 4", sceShareFeatureProhibit(4), 0);
	expect("  1 and 4 prohibited", ariel_share_prohibited(), 5);
	expect("Prohibit 1 again", sceShareFeatureProhibit(1), 0);
	expect("  still 5", ariel_share_prohibited(), 5);
	expect("Permit 1", sceShareFeaturePermit(1), 0);
	expect("  4 left", ariel_share_prohibited(), 4);
	expect("Permit 2, never prohibited", sceShareFeaturePermit(2), 0);
	expect("  4 left", ariel_share_prohibited(), 4);
	expect("Prohibit all", sceShareFeatureProhibit(0xffffffffu), 0);
	expect("  all", ariel_share_prohibited(), 0xffffffffu);
	expect("Permit all", sceShareFeaturePermit(0xffffffffu), 0);
	expect("  none", ariel_share_prohibited(), 0);
	expect("Prohibit 2 before the end", sceShareFeatureProhibit(2), 0);
	expect("Terminate", sceShareTerminate(), 0);
	expect("  Terminate clears the mask", ariel_share_prohibited(), 0);
	expect("Initialize after Terminate", init_c(), 0);
	expect("  starts with nothing prohibited", ariel_share_prohibited(), 0);
	expect("Terminate again", sceShareTerminate(), 0);
	expect("a Terminate after the Terminate stops", in_child(terminate_cold), 7);

	/* controls: a stop the child does not reach is seen (exit 0 is not 7), and a Permit that
	 * set bits instead of clearing them would be seen by the mask check */
	int control1 = in_child(title_c_life) != 7;
	/* the overlay's stop is the path's: the same call opens with an image that exists (a check
	 * that stopped on every path would be seen), and an Unregister that kept the callback would
	 * make the next Register stop */
	int control3 = in_child(overlay_present) == 0 && in_child(overlay_missing) == 7;
	int control4 = init_c() == 0 &&
		       sceShareRegisterContentEventCallback((void *)title_f_cb, &g_obj) == 0 &&
		       sceShareUnregisterContentEventCallback((void *)title_f_cb) == 0 &&
		       ariel_share_event_callback(NULL) == NULL && sceShareTerminate() == 0;
	unlink(g_image);
	int control2 = init_c() == 0 && sceShareFeatureProhibit(6) == 0 && sceShareFeaturePermit(2) == 0 &&
		       ariel_share_prohibited() != 6 && ariel_share_prohibited() == 4;
	printf("controls: a run without a stop %s, a permit %s, the overlay %s, an unregister %s\n",
	       control1 ? "told apart" : "TAKEN FOR A STOP", control2 ? "clears its bit" : "DOES NOT CLEAR",
	       control3 ? "stops only on a missing image" : "DOES NOT TELL THE PATHS APART",
	       control4 ? "drops the callback" : "KEEPS THE CALLBACK");
	if (!control1 || !control2 || !control3 || !control4)
		g_bad++;
	printf("test_share: %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
