/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's USB and M.2 drive roots and its lost-source rule
 * (launcher/register.h, sdk/PROPOSAL-usb-sftp.md 3A, sdk/PROPOSAL-nvme-games.md step 4;
 * ShadowMountPlus 3530d8d include/sm_paths.h:25-45, src/sm_scan.c:715-724).
 *
 * On a temporary root (config.ini: stability_wait_seconds=0, the default roots):
 *   1. the default roots are ShadowMountPlus's, /mnt/ext0 left out: 29, in its order; a path is
 *      in the tree under /data, /mnt/usb0..7 and /mnt/ext1 only (/mnt/ext0, /mnt/ext1x refused);
 *   2. an app at the top level of a drive (/mnt/usb0/<folder>) is linked by a full resync;
 *   3. the drive comes back as /mnt/usb1 (the folder moved): the next full resync drops the dead
 *      registration and links the app at its new place; root scans of usb0 (its removal) then usb1
 *      do the same;
 *   4. a real folder (a dump) and a link pointing outside the scan roots are never touched;
 *   5. /mnt/ext1 (the M.2 drive, read only): a title directly inside it and one in
 *      /mnt/ext1/homebrew linked, nothing under /mnt/ext1 written; a scanpath /mnt/ext0 or
 *      /mnt/ext1x refused; a folder still changing waits; a title deleted there is dropped.
 * Controls, each must be seen failing its check: REG_CTL_DATA_ONLY (the /data-only rule of
 * before: the drive's app is not linked), REG_CTL_NO_PRUNE (the registration kept: the app
 * stays stuck behind the dead link of usb0, or of the deleted ext1 title), REG_CTL_NO_EXT1 (the
 * rule of before step 4: /mnt/ext1's titles not linked), REG_CTL_EXT_ANY (a "/mnt/ext" prefix
 * instead of /mnt/ext1 exactly: /mnt/ext0 and /mnt/ext1x taken), a stability wait of 0 (the fresh
 * folder linked) and a file touched under /mnt/ext1 (the no-write check sees it).
 *
 * Exit: 0 every check and control as expected, 1 otherwise. Needs no device; writes only under a
 * temporary folder.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "launcher/register.h"

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void sh(const char *fmt, const char *a, const char *b)
{
	char cmd[4096];
	snprintf(cmd, sizeof cmd, fmt, a, b);
	if (system(cmd) != 0)
		fprintf(stderr, "reg_usb_test: '%s' failed\n", cmd);
}

static void write_file(const char *p, const char *s)
{
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(s, f);
		fclose(f);
	}
}

static void app(const char *dir, const char *id)
{
	char p[1100], js[256];
	snprintf(p, sizeof p, "%s/sce_sys", dir);
	sh("mkdir -p '%s' '%s'", dir, p);
	snprintf(p, sizeof p, "%s/eboot.bin", dir);
	write_file(p, "");
	snprintf(p, sizeof p, "%s/sce_sys/param.json", dir);
	snprintf(js, sizeof js,
	         "{\"titleId\":\"%s\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"App\"}}}\n",
	         id);
	write_file(p, js);
}

/* user/app/<id> is a link to <root><console> */
static bool linked_to(const char *root, const char *id, const char *console)
{
	char p[1024], want[1024], text[1024];
	snprintf(p, sizeof p, "%s/user/app/%s", root, id);
	snprintf(want, sizeof want, "%s%s", root, console);
	struct stat st;
	if (lstat(p, &st) || !S_ISLNK(st.st_mode))
		return false;
	const ssize_t n = readlink(p, text, sizeof text - 1);
	if (n <= 0)
		return false;
	text[n] = 0;
	return !strcmp(text, want);
}

static bool exists_l(const char *root, const char *rel)
{
	char p[1024];
	snprintf(p, sizeof p, "%s%s", root, rel);
	struct stat st;
	return !lstat(p, &st);
}

/* a fresh root: config.ini (wait 0), the given drive's app; the root's path in out */
static void fresh(char *out, size_t n, const char *drive_app, const char *id)
{
	snprintf(out, n, "/tmp/reg_usb_test.XXXXXX");
	if (!mkdtemp(out)) {
		out[0] = 0;
		return;
	}
	char p[1024];
	sh("mkdir -p '%s/user/app' '%s/data/shadowmount'", out, out);
	snprintf(p, sizeof p, "%s/data/shadowmount/config.ini", out);
	write_file(p, "stability_wait_seconds=0\n");
	snprintf(p, sizeof p, "%s%s", out, drive_app);
	app(p, id);
	sleep(1); /* stability_wait_seconds=0 needs an age > 0 */
}

/* The drive's app linked by a full resync (the check; the control REG_CTL_DATA_ONLY must fail it) */
static bool drive_linked(unsigned ctl)
{
	char root[64];
	fresh(root, sizeof root, "/mnt/usb0/Game", "USBG00001");
	if (!root[0])
		return false;
	struct reg_cfg c;
	reg_config_ctl(&c, root, false, getuid(), getgid(), ctl);
	reg_scan(&c, false, NULL);
	const bool ok = linked_to(root, "USBG00001", "/mnt/usb0/Game");
	sh("rm -rf '%s'%s", root, "");
	return ok;
}

/* The drive back as usb1: relinked by a full resync (by_root: by a root scan of usb1 alone)
 * (the check; the control REG_CTL_NO_PRUNE must fail it) */
static bool drive_moved(unsigned ctl, bool by_root)
{
	char root[64], from[128], to[128];
	fresh(root, sizeof root, "/mnt/usb0/Game", "USBG00002");
	if (!root[0])
		return false;
	struct reg_cfg c;
	reg_config_ctl(&c, root, false, getuid(), getgid(), ctl);
	reg_scan(&c, false, NULL);
	bool ok = linked_to(root, "USBG00002", "/mnt/usb0/Game");
	snprintf(from, sizeof from, "%s/mnt/usb0", root);
	snprintf(to, sizeof to, "%s/mnt/usb1", root);
	sh("mv '%s' '%s'", from, to);
	if (by_root) { /* usb0's removal makes its root ready at once, then usb1's arrival */
		static const char *const order[] = { "/mnt/usb0", "/mnt/usb1" };
		for (unsigned k = 0; k < 2; k++) {
			unsigned r = 0;
			while (r < c.nroots && strcmp(c.roots[r], order[k]))
				r++;
			reg_scan_root(&c, r, false, NULL);
		}
	} else {
		reg_scan(&c, false, NULL);
	}
	ok = ok && linked_to(root, "USBG00002", "/mnt/usb1/Game");
	sh("rm -rf '%s'%s", root, "");
	return ok;
}

/* A scan root that is itself a title (a game unzipped straight into /mnt/usb0/homebrew), deleted as ariel_copy does
 * (renamed aside, then removed), then made again: linked, dropped, linked again by the watches alone, with no full
 * resync in between (the check; the control REG_CTL_NO_PRUNE must fail it) */
static bool root_title(unsigned ctl)
{
	char root[64], p[128];
	fresh(root, sizeof root, "/mnt/usb0/homebrew", "USBG00004");
	if (!root[0])
		return false;
	struct reg_cfg c;
	reg_config_ctl(&c, root, false, getuid(), getgid(), ctl);
	static struct reg_live l;
	struct reg_res res;
	uint64_t now = reg_secs(c.interval_s);
	bool full = false;
	reg_live_init(&l, &c, 0, 0);
	reg_live_step(&l, now, false, false, &res);     /* the full resync */
	bool ok = linked_to(root, "USBG00004", "/mnt/usb0/homebrew");
	sh("cd '%s/mnt/usb0' && mv homebrew .copy-x.del && rm -r .copy-x.del%s", root, "");
	for (unsigned k = 0; k < 4; k++)
		full |= reg_live_step(&l, now += reg_secs(1), false, false, &res) == REG_DUE_FULL;
	ok = ok && !exists_l(root, "/user/app/USBG00004");
	snprintf(p, sizeof p, "%s/mnt/usb0/homebrew", root);
	app(p, "USBG00004");
	sleep(1);
	for (unsigned k = 0; k < 4; k++)
		full |= reg_live_step(&l, now += reg_secs(1), false, false, &res) == REG_DUE_FULL;
	ok = ok && !full && linked_to(root, "USBG00004", "/mnt/usb0/homebrew");
	close(l.w.fd);
	sh("rm -rf '%s'%s", root, "");
	return ok;
}

/* A dump folder and a foreign dead link are left alone by the rule */
static bool others_kept(void)
{
	char root[64], p[1024];
	fresh(root, sizeof root, "/mnt/usb0/Game", "USBG00003");
	if (!root[0])
		return false;
	sh("mkdir -p '%s/user/app/DUMP00001/sce_sys'%s", root, ""); /* a dump with no eboot.bin */
	snprintf(p, sizeof p, "%s/user/app/OTHR00001", root);
	const bool made = !symlink("/nonexistent/OTHR00001", p);
	struct reg_cfg c;
	reg_config(&c, root, false, getuid(), getgid());
	reg_scan(&c, false, NULL);
	const bool ok = made && exists_l(root, "/user/app/DUMP00001/sce_sys") && exists_l(root, "/user/app/OTHR00001") &&
	                linked_to(root, "USBG00003", "/mnt/usb0/Game");
	sh("rm -rf '%s'%s", root, "");
	return ok;
}

/* the listing of <root>/mnt/ext1 (names, sizes, mtimes, ctimes) into out */
static void ext1_listing(const char *root, const char *out)
{
	sh("find '%s/mnt/ext1' -printf '%%p %%s %%T@ %%C@ %%m\\n' | sort > '%s'", root, out);
}

static bool same_file(const char *a, const char *b)
{
	char cmd[2400];
	snprintf(cmd, sizeof cmd, "cmp -s '%s' '%s'", a, b);
	return system(cmd) == 0;
}

/* /mnt/ext1's titles linked by a full resync: one directly inside, one in its homebrew folder;
 * nothing under /mnt/ext1 changed (touch: the control writes a file there between the listings) */
static bool ext1_linked(unsigned ctl, bool touch, bool *unwritten)
{
	char root[64], p[1024], before[1100], after[1100];
	fresh(root, sizeof root, "/mnt/ext1/CUSA00001-app", "EXTG00001");
	if (!root[0])
		return false;
	snprintf(p, sizeof p, "%s/mnt/ext1/homebrew/Hb", root);
	app(p, "EXTG00002");
	sleep(1);
	snprintf(before, sizeof before, "%s/before.lst", root);
	snprintf(after, sizeof after, "%s/after.lst", root);
	ext1_listing(root, before);
	struct reg_cfg c;
	reg_config_ctl(&c, root, false, getuid(), getgid(), ctl);
	reg_scan(&c, false, NULL);
	if (touch)
		sh("touch '%s/mnt/ext1/written'%s", root, "");
	ext1_listing(root, after);
	if (unwritten)
		*unwritten = same_file(before, after);
	const bool ok = linked_to(root, "EXTG00001", "/mnt/ext1/CUSA00001-app") &&
	                linked_to(root, "EXTG00002", "/mnt/ext1/homebrew/Hb");
	sh("rm -rf '%s'%s", root, "");
	return ok;
}

/* scanpath=/mnt/ext0 and scanpath=/mnt/ext1x refused, scanpath=/mnt/ext1 taken: only ext1's title
 * linked (the control REG_CTL_EXT_ANY links the other two) */
static bool ext_scanpaths(unsigned ctl)
{
	char root[64], p[1024];
	fresh(root, sizeof root, "/mnt/ext1/A", "EXTG00011");
	if (!root[0])
		return false;
	snprintf(p, sizeof p, "%s/mnt/ext0/B", root);
	app(p, "EXTG00012");
	snprintf(p, sizeof p, "%s/mnt/ext1x/C", root);
	app(p, "EXTG00013");
	snprintf(p, sizeof p, "%s/data/shadowmount/config.ini", root);
	write_file(p, "stability_wait_seconds=0\nscanpath=/mnt/ext0\nscanpath=/mnt/ext1x/\nscanpath=/mnt/ext1\n");
	sleep(1);
	struct reg_cfg c;
	reg_config_ctl(&c, root, false, getuid(), getgid(), ctl);
	reg_scan(&c, false, NULL);
	const bool ok = c.nroots == 1 && !strcmp(c.roots[0], "/mnt/ext1") && linked_to(root, "EXTG00011", "/mnt/ext1/A") &&
	                !exists_l(root, "/user/app/EXTG00012") && !exists_l(root, "/user/app/EXTG00013");
	sh("rm -rf '%s'%s", root, "");
	return ok;
}

/* a title just written into /mnt/ext1 waits for its quiet (stability_wait_seconds = wait_s): the
 * check is "not linked" with the default 10 s; the control, a wait of 0, links it */
static bool ext1_waits(unsigned wait_s)
{
	char root[64];
	fresh(root, sizeof root, "/mnt/ext1/New", "EXTG00021");
	if (!root[0])
		return false;
	struct reg_cfg c;
	reg_config(&c, root, false, getuid(), getgid());
	c.wait_s = wait_s;
	reg_scan(&c, false, NULL);
	const bool ok = !exists_l(root, "/user/app/EXTG00021");
	sh("rm -rf '%s'%s", root, "");
	return ok;
}

/* a title deleted from /mnt/ext1 (from Bazzite): the next full resync drops its registration */
static bool ext1_lost(unsigned ctl)
{
	char root[64];
	fresh(root, sizeof root, "/mnt/ext1/Gone", "EXTG00031");
	if (!root[0])
		return false;
	struct reg_cfg c;
	reg_config_ctl(&c, root, false, getuid(), getgid(), ctl);
	reg_scan(&c, false, NULL);
	bool ok = linked_to(root, "EXTG00031", "/mnt/ext1/Gone");
	sh("rm -rf '%s/mnt/ext1/Gone'%s", root, "");
	reg_scan(&c, false, NULL);
	ok = ok && !exists_l(root, "/user/app/EXTG00031");
	sh("rm -rf '%s'%s", root, "");
	return ok;
}

/* the reg_in_tree rule for the M.2 drive: /mnt/ext1 and below taken, /mnt/ext0, /mnt/ext1x,
 * /mnt/ext and a '..' out of it refused */
static bool ext_tree(unsigned ctl, bool *refused)
{
	char a1[] = "/mnt/ext1", a2[] = "/mnt/ext1/homebrew/", r1[] = "/mnt/ext0", r2[] = "/mnt/ext1x",
	     r3[] = "/mnt/ext0/homebrew", r4[] = "/mnt/ext1/../data", r5[] = "/srv/games";
	const bool taken = reg_in_tree(a1, ctl) && reg_in_tree(a2, ctl) && !strcmp(a2, "/mnt/ext1/homebrew");
	*refused = !reg_in_tree(r1, ctl) && !reg_in_tree(r2, ctl) && !reg_in_tree(r3, ctl) && !reg_in_tree(r4, ctl) &&
	           !reg_in_tree(r5, ctl);
	return taken;
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	struct reg_cfg c;
	reg_config(&c, "/nonexistent-root", false, getuid(), getgid());
	bool order = c.nroots == 29 && !strcmp(c.roots[0], "/data/homebrew") && !strcmp(c.roots[1], "/data/etaHEN/games") &&
	             !strcmp(c.roots[2], "/mnt/ext1/homebrew") && !strcmp(c.roots[3], "/mnt/ext1/etaHEN/games") &&
	             !strcmp(c.roots[4], "/mnt/usb0/homebrew") && !strcmp(c.roots[11], "/mnt/usb7/homebrew") &&
	             !strcmp(c.roots[12], "/mnt/usb0/etaHEN/games") && !strcmp(c.roots[19], "/mnt/usb7/etaHEN/games") &&
	             !strcmp(c.roots[20], "/mnt/usb0") && !strcmp(c.roots[27], "/mnt/usb7") && !strcmp(c.roots[28], "/mnt/ext1");
	for (unsigned r = 0; r < c.nroots; r++)
		order = order && strncmp(c.roots[r], "/mnt/ext0", 9);
	printf("== the default roots (ShadowMountPlus include/sm_paths.h:25-45, /mnt/ext0 left out)\n");
	expect(order, "29 roots in ShadowMountPlus's order: /data x2, /mnt/ext1/homebrew, /mnt/ext1/etaHEN/games, "
	              "/mnt/usb<N>/homebrew, /mnt/usb<N>/etaHEN/games, /mnt/usb<N>, /mnt/ext1");
	char v1[] = "/mnt/usb7/homebrew/", v2[] = "/mnt/usb8", v3[] = "/mnt/usb0/../data";
	expect(reg_in_tree(v1, 0) && !strcmp(v1, "/mnt/usb7/homebrew") && !reg_in_tree(v2, 0) && !reg_in_tree(v3, 0),
	       "a scanpath: /mnt/usb0..7 taken, /mnt/usb8 and a '..' refused");
	bool refused = false;
	const bool taken = ext_tree(0, &refused);
	expect(taken, "a scanpath: /mnt/ext1 and /mnt/ext1/homebrew/ taken (the trailing '/' dropped)");
	expect(refused, "a scanpath: /mnt/ext0, /mnt/ext1x, /mnt/ext0/homebrew, /mnt/ext1/../data and /srv/games refused");

	printf("== real folders under /tmp\n");
	expect(drive_linked(0), "an app at a drive's top level (/mnt/usb0/Game) is linked by a full resync");
	expect(drive_moved(0, false), "the drive back as /mnt/usb1: the dead registration dropped, the app linked there (full resync)");
	expect(drive_moved(0, true), "the same by root scans: /mnt/usb0 (its removal), then /mnt/usb1");
	expect(root_title(0), "a root that is itself a title: dropped once deleted, linked again once back, by the watches alone");
	expect(others_kept(), "a dump folder and a link pointing outside the scan roots are never touched");

	bool unwritten = false;
	expect(ext1_linked(0, false, &unwritten), "/mnt/ext1: a title directly inside and one in /mnt/ext1/homebrew linked");
	expect(unwritten, "/mnt/ext1: nothing under it written by the scan (names, sizes, times, modes the same)");
	expect(ext_scanpaths(0), "scanpath=/mnt/ext0 and /mnt/ext1x/ refused, scanpath=/mnt/ext1 taken: only its title linked");
	expect(ext1_waits(10), "/mnt/ext1: a title written 1 s ago waits for 10 s of quiet (not linked)");
	expect(ext1_lost(0), "/mnt/ext1: a title deleted there is dropped by the next full resync");

	printf("== controls (each check must fail)\n");
	expect(!drive_linked(REG_CTL_DATA_ONLY), "control: the /data-only rule of before does not link the drive's app");
	expect(!drive_moved(REG_CTL_NO_PRUNE, false), "control: without the lost-source rule the app stays behind usb0's dead link");
	expect(!drive_moved(REG_CTL_NO_PRUNE, true), "control: the same by a root scan");
	expect(!root_title(REG_CTL_NO_PRUNE), "control: without the lost-source rule the deleted root's title stays");
	bool unused = false;
	expect(!ext1_linked(REG_CTL_NO_EXT1, false, NULL), "control: the rule of before step 4 does not link /mnt/ext1's titles");
	expect(!ext_tree(REG_CTL_NO_EXT1, &unused), "control: the rule of before step 4 refuses /mnt/ext1 as a scanpath");
	ext_tree(REG_CTL_EXT_ANY, &refused);
	expect(!refused, "control: a \"/mnt/ext\" prefix rule takes /mnt/ext0 or /mnt/ext1x");
	expect(!ext_scanpaths(REG_CTL_EXT_ANY), "control: with that prefix rule the /mnt/ext0 and /mnt/ext1x titles are linked");
	ext1_linked(0, true, &unwritten);
	expect(!unwritten, "control: a file written under /mnt/ext1 is seen by the no-write check");
	expect(!ext1_waits(0), "control: with no stability wait the fresh /mnt/ext1 title is linked");
	expect(!ext1_lost(REG_CTL_NO_PRUNE), "control: without the lost-source rule the deleted /mnt/ext1 title stays");

	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
