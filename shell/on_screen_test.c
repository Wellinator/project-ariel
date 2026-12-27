/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - launcher/on_screen.h, CPU only, on a made-up card:
 *   - "no monitor" only when every connector says disconnected; the other causes of ariel_display_open()'s failure are not;
 *   - "a screen I cannot use" when the screen's grid is not the one the covers were made for, by the launcher's geometry;
 *   - the first frame's file: not before a flip is delivered, then this pid, once.
 * Controls: "any failure of ariel_display_open is no monitor" and a file written at the modeset, judged by the same facts.
 */
#include <stdlib.h>
#include <string.h>
#include <xf86drmMode.h>

static int card_n;                      /* connectors; -1: no resources (a render node) */
static int card_state[4];               /* drmModeConnection; -1: the connector cannot be read */
static uint32_t card_ids[4] = { 0, 1, 2, 3 };
static drmModeRes card_res;
static drmModeConnector card_conn;
static drmModeRes *fake_res(int fd)
{
	(void)fd;
	if (card_n < 0)
		return NULL;
	card_res.count_connectors = card_n;
	card_res.connectors = card_ids;
	return &card_res;
}
static drmModeConnector *fake_conn(int fd, uint32_t id)
{
	(void)fd;
	if (card_state[id] < 0)
		return NULL;
	card_conn.connection = (drmModeConnection)card_state[id];
	return &card_conn;
}
static void fake_free_res(drmModeRes *r) { (void)r; }
static void fake_free_conn(drmModeConnector *c) { (void)c; }
#define drmModeGetResources fake_res
#define drmModeGetConnectorCurrent fake_conn
#define drmModeFreeResources fake_free_res
#define drmModeFreeConnector fake_free_conn
#include "launcher/on_screen.h"
#include "launcher/layout.h"
#include "launcher/library.h"

static int fails;
static void check(int ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]" : "[FAIL]", what);
	fails += !ok;
}
static bool none(int n, int a, int b)
{
	card_n = n;
	card_state[0] = a;
	card_state[1] = b;
	return on_screen_no_monitor(3);
}
/* the launcher as PID 1 starts it (no --size: made for 2560 x 1080) on a w x h screen */
static int on_screen_of(unsigned w, unsigned h)
{
	return on_screen_unusable(lib_geom_for(ui_grid_h(2560, 1080)).cover, lib_geom_for(ui_grid_h(w, h)).cover);
}
static int said_pid(const char *path)
{
	int pid = -1;
	FILE *f = fopen(path, "r");
	if (f) {
		if (fscanf(f, "%d", &pid) != 1)
			pid = -2;
		fclose(f);
	}
	return pid;
}

int main(void)
{
	const int on = DRM_MODE_CONNECTED, off = DRM_MODE_DISCONNECTED, unknown = DRM_MODE_UNKNOWNCONNECTION;
	check(none(2, off, off) && none(1, off, 0), "every connector disconnected: no monitor");
	check(!none(2, off, on), "a connected monitor (no mode, or no CRTC): a failure, not \"no monitor\"");
	check(!none(-1, 0, 0), "no KMS resources (a render node): a failure");
	check(!none(0, 0, 0), "a card with no connector: a failure");
	check(!none(2, off, -1) && !none(2, off, unknown), "a connector unread or unknown: a failure");
	check(LAUNCHER_NO_MONITOR > 9 && LAUNCHER_NO_MONITOR < 126, "the exit status is none of the launcher's or the shell's");

	check(!on_screen_of(2560, 1080) && !on_screen_of(1920, 1080) && !on_screen_of(1920, 1200), "a grid of 1080 lines: usable");
	check(on_screen_of(3840, 2160) == LAUNCHER_SCREEN_UNUSABLE && on_screen_of(1280, 720) == LAUNCHER_SCREEN_UNUSABLE &&
	      on_screen_of(2560, 1440) == LAUNCHER_SCREEN_UNUSABLE, "another grid: \"a screen I cannot use\"");
	check(LAUNCHER_SCREEN_UNUSABLE > 9 && LAUNCHER_SCREEN_UNUSABLE < 126 && LAUNCHER_SCREEN_UNUSABLE != LAUNCHER_NO_MONITOR,
	      "its exit status is its own");

	char dir[] = "/tmp/on_screen_XXXXXX", path[64], tmp[80];
	if (!mkdtemp(dir))
		return 2;
	snprintf(path, sizeof path, "%s/shown", dir);
	snprintf(tmp, sizeof tmp, "%s.new", path);
	bool said = false;
	on_screen_say(0, &said, path);
	check(!said && said_pid(path) == -1, "the modeset alone, no flip delivered: nothing said");
	on_screen_say(1, &said, path);
	check(said && said_pid(path) == (int)getpid() && access(tmp, F_OK), "the first flip delivered: this pid, whole");
	unlink(path);
	on_screen_say(2, &said, path);
	check(said_pid(path) == -1, "said once");
	said = false;
	on_screen_say(1, &said, "/nonexistent/shown");
	check(said, "no folder (not started by PID 1): given up, no retry at every frame");

	const bool any_failure = true;          /* the rule without this header: every failed open is the same */
	check(any_failure != none(2, off, on), "control: \"any failure is no monitor\" differs on a connected monitor");
	said = false;
	on_screen_say(1, &said, path);          /* as a call at the modeset would */
	check(said_pid(path) != -1, "control: a file written at the modeset is seen");
	unlink(path);
	rmdir(dir);
	printf("on_screen_test: %d failed\n", fails);
	return fails != 0;
}
