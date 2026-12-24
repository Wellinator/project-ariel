/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's wiring of the USB drives' reading state (launcher/usb_reg.h; sdk/PROPOSAL-usb-state.md
 * step 2): the calls launcher.c makes, in its order, on a temporary root with real folders, register.h's real
 * scheduler and watches (inotify), usb_state.h's tracker on usb-mount's slot files, and usb_sign.h's turn for the
 * toasts. The scheduler's clock is scripted (a turn every 100 ms); the folders' stability is register.h's, on the real
 * clock: config.ini sets stability_wait_seconds=1 and the titles are made 2 s before the first scan.
 *
 * A turn as launcher.c runs it: on the system screens usb_reg_read (the sign's state, the fresh drive's roots due now)
 * and usb_sign_turn, then usb_reg_step, then the count when the scan registered anything (the library read again,
 * storage_refresh) or a drive awaits it (usb_reg_awaits_count); under a title usb_reg_step only (reg_title_turn).
 * The count stands in for storage_refresh's: the links of user/app whose folder is under <root>/mnt/usb<N> (by path;
 * the board's count is by st_dev, not judged here).
 *
 *   boot     ARIEL-GAMES mounted at /mnt/usb7 before the start: the start's scan and count, then the first turn shows
 *            it DONE with 1 title and posts nothing
 *   plug     drive A (its title in homebrew/) moved into /mnt/usb0, its slot file MOUNTED: the sign up while it
 *            reads, DONE with 1 title within 0.5 s of the plug, one toast "1 title on MY GAMES"
 *   replug   A pulled and plugged again with no turn between (its link still there: its scans register 0): DONE
 *            with 1 title, the toast again "1 title on MY GAMES"
 *   title    drive B plugged at /mnt/usb1 while a title is in front (20 s of steps, no read): back on the system
 *            screens, DONE within 0.5 s and one toast "1 title on USB drive 2", posted once
 *
 * Controls, each must be seen failing: USB_REG_CTL_NO_FRESH (3A not wired: the plug waits for the full resync, 15 s),
 * USB_REG_CTL_NO_ROOT_DONE (the root scans' ends not told: the same), USB_STATE_CTL_REGISTERED (the count by newly
 * registered, 2B: the replug says "No titles").
 *
 * Exit: 0 every check and control as expected, 1 otherwise. Needs no device; writes only under a temporary folder.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "launcher/register.h"
#include "launcher/usb_reg.h"
#include "launcher/usb_sign.h"

#define S  1000000000ull
#define MS 1000000ull

static int fails, bad;
static bool loud;

static void ck(bool ok, const char *fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	if (!ok)
		bad++;
	if (loud || !ok) {
		if (loud)
			printf("[%s] ", ok ? "ok" : "bad");
		else
			printf("    the control sees: ");
		vprintf(fmt, a);
		printf("\n");
	}
	va_end(a);
}

static void expect(bool ok, const char *what)
{
	printf("[%s] %s\n", ok ? "ok" : "bad", what);
	if (!ok)
		fails++;
}

static char root[64];

static void sh(const char *fmt, ...)
{
	char cmd[1024];
	va_list a;
	va_start(a, fmt);
	vsnprintf(cmd, sizeof cmd, fmt, a);
	va_end(a);
	if (system(cmd)) {
		printf("failed: %s\n", cmd);
		exit(1);
	}
}

static void write_file(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	if (!f) {
		perror(path);
		exit(1);
	}
	fputs(text, f);
	fclose(f);
}

/* an app folder: eboot.bin, sce_sys/param.json */
static void app(const char *dir, const char *id)
{
	char p[512], js[256];
	sh("mkdir -p '%s/sce_sys'", dir);
	snprintf(p, sizeof p, "%s/eboot.bin", dir);
	write_file(p, "");
	snprintf(p, sizeof p, "%s/sce_sys/param.json", dir);
	snprintf(js, sizeof js,
	         "{\"titleId\":\"%s\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"App\"}}}\n",
	         id);
	write_file(p, js);
}

/* usb-mount's write: four lines, a new file renamed over the slot's */
static void slot_put(unsigned k, const char *phase, const char *name, const char *token)
{
	char tmp[192], dst[192], text[256];
	snprintf(tmp, sizeof tmp, "%s/run/ariel/usb/.slot%u", root, k);
	snprintf(dst, sizeof dst, "%s/run/ariel/usb/slot%u", root, k);
	snprintf(text, sizeof text, "%s\n%s\n\n%s\n", phase, name, token);
	write_file(tmp, text);
	if (rename(tmp, dst)) {
		perror(dst);
		exit(1);
	}
}

static void slot_rm(unsigned k)
{
	char p[192];
	snprintf(p, sizeof p, "%s/run/ariel/usb/slot%u", root, k);
	unlink(p);
}

/* a drive's folder moved in or out of /mnt (the mount appearing and going, as the parent watch sees it) */
static void move(const char *from, const char *to)
{
	char a[192], b[192];
	snprintf(a, sizeof a, "%s/%s", root, from);
	snprintf(b, sizeof b, "%s/%s", root, to);
	if (rename(a, b)) {
		perror(b);
		exit(1);
	}
}

struct sim {
	struct usb_reg u;
	struct reg_live l;
	struct reg_cfg c;
	struct usb_sign g;
	struct usb_state s;
	uint64_t now;
	char toast[16][USB_TOAST_MAX];
	unsigned ntoast;
	bool sign_seen;
};

/* the stand-in for storage_refresh's count: user/app's links whose folder is under <root>/mnt/usb<N> */
static void count(struct sim *m)
{
	unsigned n[USB_SLOTS] = { 0 };
	char app_dir[128], link[512], text[512];
	snprintf(app_dir, sizeof app_dir, "%s/user/app", root);
	DIR *d = opendir(app_dir);
	for (struct dirent *e; d && (e = readdir(d));) {
		if (e->d_name[0] == '.')
			continue;
		snprintf(link, sizeof link, "%s/%s", app_dir, e->d_name);
		const ssize_t k = readlink(link, text, sizeof text - 1);
		struct stat st;
		if (k <= 0 || stat(link, &st))
			continue;
		text[k] = 0;
		for (unsigned s = 0; s < USB_SLOTS; s++) {
			char mp[160];
			snprintf(mp, sizeof mp, "%s/mnt/usb%u/", root, s);
			if (!strncmp(text, mp, strlen(mp)))
				n[s]++;
		}
	}
	if (d)
		closedir(d);
	usb_reg_counted(&m->u, n);
}

/* one launcher turn at m->now, then the clock 100 ms on */
static void turn(struct sim *m, bool title)
{
	if (!title) {
		usb_reg_read(&m->u, &m->l, m->now, &m->s);
		char line[USB_TOAST_MAX];
		if (usb_sign_turn(&m->g, &m->s, false, false, m->now, line, sizeof line) && m->ntoast < 16)
			snprintf(m->toast[m->ntoast++], USB_TOAST_MAX, "%s", line);
		m->sign_seen |= m->g.on;
	}
	struct reg_res res;
	usb_reg_step(&m->u, &m->l, m->now, title, false, &res);
	if (!title && (res.n > 0 || usb_reg_awaits_count(&m->u)))
		count(m);
	m->now += 100 * MS;
}

/* turns until slot k is DONE (at most `limit`); the time from `from` to the read that showed it, or UINT64_MAX */
static uint64_t until_done(struct sim *m, unsigned k, uint64_t from, uint64_t limit)
{
	const uint64_t end = m->now + limit;
	while (m->now <= end) {
		turn(m, false);
		if (m->s.drive[k].phase == USB_PHASE_DONE)
			return m->now - 100 * MS - from;
	}
	return UINT64_MAX;
}

static unsigned toasts_since(const struct sim *m, unsigned from, const char *text)
{
	unsigned n = 0;
	for (unsigned i = from; i < m->ntoast; i++)
		n += !strcmp(m->toast[i], text);
	return n;
}

static bool scenario(unsigned ctl, unsigned track_ctl, bool print)
{
	bad = 0;
	loud = print;
	static struct sim m;
	memset(&m, 0, sizeof m);
	snprintf(root, sizeof root, "/tmp/usb_reg_test.XXXXXX");
	if (!mkdtemp(root)) {
		perror("mkdtemp");
		exit(1);
	}
	sh("mkdir -p '%s/data/shadowmount' '%s/user/app' '%s/mnt' '%s/run/ariel/usb' '%s/stage'", root, root, root, root,
	   root);
	char p[256];
	snprintf(p, sizeof p, "%s/data/shadowmount/config.ini", root);
	write_file(p, "stability_wait_seconds=1\n");
	snprintf(p, sizeof p, "%s/mnt/usb7/homebrew/ARWT00007", root);
	app(p, "ARWT00007");
	snprintf(p, sizeof p, "%s/stage/a/homebrew/ARWT00001", root);
	app(p, "ARWT00001");
	snprintf(p, sizeof p, "%s/stage/b/homebrew/ARWT00002", root);
	app(p, "ARWT00002");
	slot_put(7, "MOUNTED", "ARIEL-GAMES", "g7");
	struct timespec two = { 2, 100000000L };        /* the titles older than stability_wait_seconds */
	nanosleep(&two, NULL);

	/* boot: launcher.c's start */
	reg_config(&m.c, root, false, getuid(), getgid());
	usb_reg_open(&m.u, &m.c, root, 0, ctl, track_ctl);
	usb_reg_full(&m.u, reg_scan(&m.c, false, NULL));
	count(&m);                                      /* the first settings_refresh, before the loop */
	reg_live_init(&m.l, &m.c, 0, 0);
	turn(&m, false);
	ck(m.s.drive[7].phase == USB_PHASE_DONE && m.s.drive[7].titles == 1 && !m.ntoast && !m.g.on,
	   "boot: ARIEL-GAMES DONE with 1 title at the first turn, no toast, no sign (%u, %u titles, %u toasts)",
	   m.s.drive[7].phase, m.s.drive[7].titles, m.ntoast);

	/* plug A */
	while (m.now < 1 * S)
		turn(&m, false);
	const uint64_t plug = m.now;
	move("stage/a", "mnt/usb0");
	slot_put(0, "MOUNTED", "MY GAMES", "a1");
	unsigned t0 = m.ntoast;
	uint64_t dt = until_done(&m, 0, plug, 20 * S);
	for (unsigned i = 0; i < 5; i++)
		turn(&m, false);
	ck(dt <= 500 * MS && m.s.drive[0].titles == 1 && m.sign_seen,
	   "plug: DONE with %u title %.1f s after the plug (at most 0.5 s), the sign up while it read", m.s.drive[0].titles,
	   dt == UINT64_MAX ? -1.0 : dt / 1e9);
	ck(toasts_since(&m, t0, "1 title on MY GAMES") == 1 && m.ntoast == t0 + 1, "plug: one toast '%s'",
	   m.ntoast > t0 ? m.toast[t0] : "(none)");

	/* replug A, no turn between */
	move("mnt/usb0", "stage/a");
	slot_rm(0);
	move("stage/a", "mnt/usb0");
	slot_put(0, "MOUNTED", "MY GAMES", "a2");
	const uint64_t replug = m.now;
	t0 = m.ntoast;
	dt = until_done(&m, 0, replug, 20 * S);
	for (unsigned i = 0; i < 5; i++)
		turn(&m, false);
	ck(dt <= 500 * MS && m.s.drive[0].titles == 1 && toasts_since(&m, t0, "1 title on MY GAMES") == 1,
	   "replug (its scans register 0): DONE with %u title in %.1f s, toast '%s'", m.s.drive[0].titles,
	   dt == UINT64_MAX ? -1.0 : dt / 1e9, m.ntoast > t0 ? m.toast[t0] : "(none)");

	/* B plugged while a title is in front */
	move("stage/b", "mnt/usb1");
	slot_put(1, "MOUNTED", "USB drive 2", "b1");
	for (unsigned i = 0; i < 200; i++)
		turn(&m, true);
	const uint64_t back = m.now;
	t0 = m.ntoast;
	dt = until_done(&m, 1, back, 20 * S);
	for (unsigned i = 0; i < 20; i++)
		turn(&m, false);
	ck(dt <= 500 * MS && m.s.drive[1].titles == 1 && toasts_since(&m, t0, "1 title on USB drive 2") == 1 &&
	   m.ntoast == t0 + 1,
	   "B plugged under a title: back on the system screens DONE with %u title in %.1f s, %u toast(s) '%s'",
	   m.s.drive[1].titles, dt == UINT64_MAX ? -1.0 : dt / 1e9, m.ntoast - t0, m.ntoast > t0 ? m.toast[t0] : "(none)");

	usb_reg_close(&m.u);
	if (m.l.w.fd >= 0)
		close(m.l.w.fd);
	sh("rm -rf '%s'", root);
	return !bad;
}

int main(void)
{
	printf("usb_reg_test: launcher/usb_reg.h, register.h's scheduler and usb_state.h on a temporary root\n");
	expect(scenario(0, 0, true), "boot, plug, replug and a plug under a title, in launcher.c's order");
	expect(!scenario(USB_REG_CTL_NO_FRESH, 0, false), "control: 3A not wired is seen");
	expect(!scenario(USB_REG_CTL_NO_ROOT_DONE, 0, false), "control: the root scans' ends not told is seen");
	expect(!scenario(0, USB_STATE_CTL_REGISTERED, false), "control: the count by newly registered (2B) is seen");
	printf("usb_reg_test: %d failure(s)\n", fails);
	return fails ? 1 : 0;
}
