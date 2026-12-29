/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - homebrew titles found in the user's folders and put in the library. Header-only: the launcher
 * (launcher.c, usb_reg.h), ariel_copy (the configuration's reader: where a title may be deleted) and the CPU tests
 * (reg_sched_test, reg_usb_test, usb_state_test, usb_reg_test).
 *
 * Installing a title is copying its folder into one of the scan folders, here called roots. This file finds it and
 * makes one symbolic link, <root>/user/app/<title id>, to the folder; the library reads user/app. That link is all
 * it writes: a real folder already under that name (a dump) is never replaced, nor another title's link.
 *
 * What counts as a title: a folder with a regular sce_sys/param.json that names a title id, and an eboot.bin (or the
 * app.exfat of a title installed as a disk image, title_exe.h: so below, wherever eboot.bin is said). It is registered once stable, that is, once sce_sys has not changed for the stability wait.
 *
 * Lost sources: before a scan, a registration under the scanned roots whose folder or eboot.bin is gone is dropped,
 * so the same title can come back from another drive. Gone is "no such file"; a drive that fails or does not answer
 * (slow_at.h) says nothing of its files, and its registrations stay.
 *
 * What the user's files may say. Their places, keys and the default folder list are ShadowMountPlus's, the program
 * users of a jailbroken console know, so its files keep working here:
 *   /data/shadowmount/config.ini   key=value lines; a key not listed here is ignored
 *     scanpath                     a root; repeatable, and the first one replaces the whole default list
 *     scan_depth                   1 or 2: titles directly in the root, or also one folder further down
 *     recursive_scan               true: the same as depth 2
 *     scan_interval_seconds        1 to 3600, default 15: between two scans of everything
 *     stability_wait_seconds       0 to 3600, default 10: the quiet asked of a root and of a title's sce_sys
 *   /data/shadowmount/manual.lst   one title folder a line
 * Paths outside Ariel's tree (/data, /mnt/usb0 to /mnt/usb7, /mnt/ext1) are reported and skipped.
 *
 * The 29 default roots, in order: /data/homebrew, /data/etaHEN/games; /mnt/ext1/homebrew, /mnt/ext1/etaHEN/games;
 * /mnt/usb0 to 7 each with /homebrew, then each with /etaHEN/games, then each drive's top folder; /mnt/ext1.
 * /mnt/ext0 is left out: on the console it is USB storage, which Ariel mounts as /mnt/usb<N>.
 *
 * When a scan runs is the scheduler's part (struct reg_sched, below), fed by folder watches (struct reg_watch).
 * Rules approved in sdk/PROPOSAL-homebrew-install.md, restated in research/clean-room/register.md.
 */
#ifndef ARIEL_LAUNCHER_REGISTER_H
#define ARIEL_LAUNCHER_REGISTER_H

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "param.h"
#include "slow_at.h"
#include "title_exe.h"

#define REG_MAX_ROOTS   32              /* the 29 default roots, room for a scanpath list */
#define REG_MAX_MANUAL  32
#define REG_PATH        512
#define REG_USB_DRIVES  8               /* /mnt/usb0 .. /mnt/usb7 */

/* Controls of the configuration's rules (struct reg_cfg ctl, reg_config_ctl), for the tests only */
#define REG_CTL_DATA_ONLY  8u   /* control: only /data read (the rule of before the USB roots) */
#define REG_CTL_NO_PRUNE   16u  /* control: a registration whose folder is gone is kept */
#define REG_CTL_NO_EXT1    32u  /* control: /mnt/ext1 neither a root nor in the tree (the rule of before) */
#define REG_CTL_EXT_ANY    64u  /* control: any path starting "/mnt/ext" taken (no exact ext1 match) */
#define REG_CTL_OPEN_ANY   128u /* control: config.ini and manual.lst opened whatever they are (a pipe waits) */
#define REG_CTL_PRUNE_ANY  256u /* control: a registration dropped whatever error its eboot.bin gives */

struct reg_cfg {
	unsigned ctl;                           /* the REG_CTL_* controls above; 0 normally */
	char root[REG_PATH];                    /* the system root on the host ("" for "/") */
	char roots[REG_MAX_ROOTS][REG_PATH];    /* console paths */
	unsigned nroots;
	char manual[REG_MAX_MANUAL][REG_PATH];  /* console paths of single app folders */
	unsigned nmanual;
	unsigned depth, interval_s, wait_s;
	bool sudo;
	uid_t uid;
	gid_t gid;
};

static inline char *reg_trim(char *s)
{
	while (isspace((unsigned char)*s))
		s++;
	char *e = s + strlen(s);
	while (e > s && isspace((unsigned char)e[-1]))
		*--e = 0;
	return s;
}

static inline bool reg_u32(const char *v, unsigned lo, unsigned hi, unsigned *out)
{
	char *end;
	errno = 0;
	const unsigned long x = strtoul(v, &end, 10);
	if (errno || end == v || *end || x < lo || x > hi)
		return false;
	*out = (unsigned)x;
	return true;
}

static inline bool reg_bool(const char *v, bool *out)
{
	if (!strcasecmp(v, "1") || !strcasecmp(v, "true") || !strcasecmp(v, "yes") || !strcasecmp(v, "on"))
		return (*out = true);
	if (!strcasecmp(v, "0") || !strcasecmp(v, "false") || !strcasecmp(v, "no") || !strcasecmp(v, "off"))
		return !(*out = false);
	return false;
}

/* p is base or a path under it */
static inline bool reg_under(const char *p, const char *base)
{
	const size_t n = strlen(base);
	return !strncmp(p, base, n) && (p[n] == 0 || p[n] == '/');
}

/* a console path in Ariel's tree (under /data, under a USB drive's /mnt/usb0..7, or under the
 * M.2 path /mnt/ext1), cleaned of trailing '/'; false otherwise. The controls:
 * REG_CTL_DATA_ONLY /data only; REG_CTL_NO_EXT1 /mnt/ext1 refused; REG_CTL_EXT_ANY every
 * "/mnt/ext..." taken. */
static inline bool reg_in_tree(char *p, unsigned ctl)
{
	size_t l = strlen(p);
	while (l > 1 && p[l - 1] == '/')
		p[--l] = 0;
	const bool dotdot = strstr(p, "/../") || (l >= 3 && !strcmp(p + l - 3, "/.."));
	const bool usb = !strncmp(p, "/mnt/usb", 8) && p[8] >= '0' && p[8] < '0' + REG_USB_DRIVES &&
	                 (p[9] == 0 || p[9] == '/');
	const bool ext1 = (ctl & REG_CTL_EXT_ANY) ? !strncmp(p, "/mnt/ext", 8) : reg_under(p, "/mnt/ext1");
	const bool mnt = (usb || (ext1 && !(ctl & REG_CTL_NO_EXT1))) && !(ctl & REG_CTL_DATA_ONLY);
	return (reg_under(p, "/data") || mnt) && !dotdot && l < REG_PATH;
}

static inline void reg_host(const struct reg_cfg *c, const char *console, char *out, size_t n)
{
	snprintf(out, n, "%s%s", c->root, console);
}

/* The default roots added to c: ShadowMountPlus's, its order, /mnt/ext0 left out (the header) */
static inline void reg_default_roots(struct reg_cfg *c)
{
	const bool ext1 = !(c->ctl & (REG_CTL_DATA_ONLY | REG_CTL_NO_EXT1));
	static const char *const sub[] = { "/homebrew", "/etaHEN/games", "" };
	snprintf(c->roots[c->nroots++], REG_PATH, "/data/homebrew");
	snprintf(c->roots[c->nroots++], REG_PATH, "/data/etaHEN/games");
	for (unsigned s = 0; ext1 && s < 2; s++)
		snprintf(c->roots[c->nroots++], REG_PATH, "/mnt/ext1%s", sub[s]);
	if (!(c->ctl & REG_CTL_DATA_ONLY))
		for (unsigned s = 0; s < sizeof sub / sizeof sub[0]; s++)
			for (unsigned u = 0; u < REG_USB_DRIVES; u++)
				snprintf(c->roots[c->nroots++], REG_PATH, "/mnt/usb%u%s", u, sub[s]);
	if (ext1)
		snprintf(c->roots[c->nroots++], REG_PATH, "/mnt/ext1");
}

static inline bool reg_is_file(const char *p)
{
	struct stat st;
	return slow_at(p) && !stat(p, &st) && S_ISREG(st.st_mode);
}

/* The configuration: config.ini and manual.lst under <root>/data/shadowmount, or the defaults.
 * ctl: 0, or the tests' REG_CTL_* controls. */
static inline void reg_config_ctl(struct reg_cfg *c, const char *root, bool sudo, uid_t uid, gid_t gid,
                                  unsigned ctl)
{
	memset(c, 0, sizeof(*c));
	c->ctl = ctl;
	snprintf(c->root, sizeof c->root, "%s", strcmp(root, "/") ? root : "");
	c->sudo = sudo;
	c->uid = uid;
	c->gid = gid;
	c->depth = 1;
	c->interval_s = 15;
	c->wait_s = 10;
	char path[REG_PATH + 64], line[512];
	bool custom = false, recursive = false;
	snprintf(path, sizeof path, "%s/data/shadowmount/config.ini", c->root);
	FILE *f = (ctl & REG_CTL_OPEN_ANY) || reg_is_file(path) ? fopen(path, "r") : NULL;  /* a pipe there would be waited for */
	if (f) {
		while (fgets(line, sizeof line, f)) {
			char *s = reg_trim(line);
			if (!*s || *s == '#' || *s == ';' || *s == '[' || !strchr(s, '='))
				continue;
			char *eq = strchr(s, '=');
			*eq = 0;
			char *key = reg_trim(s), *val = reg_trim(eq + 1);
			val[strcspn(val, "#;")] = 0;
			val = reg_trim(val);
			if (!*key || !*val)
				continue;
			unsigned u;
			bool b;
			if (!strcasecmp(key, "scanpath")) {
				if (!custom) {
					c->nroots = 0;
					custom = true;
				}
				char v[REG_PATH];
				snprintf(v, sizeof v, "%s", val);
				if (!reg_in_tree(v, c->ctl))
					printf("[register] scanpath=%s: not under /data, /mnt/usb0..7 or /mnt/ext1, outside Ariel's tree; "
					       "skipped\n", val);
				else if (c->nroots < REG_MAX_ROOTS)
					snprintf(c->roots[c->nroots++], REG_PATH, "%s", v);
			} else if (!strcasecmp(key, "scan_depth") && reg_u32(val, 1, 2, &u)) {
				c->depth = u;
			} else if (!strcasecmp(key, "recursive_scan") && reg_bool(val, &b)) {
				recursive |= b;
			} else if ((!strcasecmp(key, "scan_interval_seconds") || !strcasecmp(key, "scan_interval_sec")) &&
			           reg_u32(val, 1, 3600, &u)) {
				c->interval_s = u;
			} else if ((!strcasecmp(key, "stability_wait_seconds") || !strcasecmp(key, "stability_wait_sec")) &&
			           reg_u32(val, 0, 3600, &u)) {
				c->wait_s = u;
			}
		}
		fclose(f);
	}
	if (recursive)
		c->depth = 2;
	if (!custom)
		reg_default_roots(c);
	snprintf(path, sizeof path, "%s/data/shadowmount/manual.lst", c->root);
	if (((ctl & REG_CTL_OPEN_ANY) || reg_is_file(path)) && (f = fopen(path, "r"))) {
		while (fgets(line, sizeof line, f)) {
			char *s = reg_trim(line);
			if (!*s || *s == '#')
				continue;
			char v[REG_PATH];
			snprintf(v, sizeof v, "%s", s);
			if (!reg_in_tree(v, c->ctl))
				printf("[register] manual.lst %s: not under /data, /mnt/usb0..7 or /mnt/ext1, outside Ariel's tree; "
				       "skipped\n", s);
			else if (c->nmanual < REG_MAX_MANUAL)
				snprintf(c->manual[c->nmanual++], REG_PATH, "%s", v);
		}
		fclose(f);
	}
}

static inline void reg_config(struct reg_cfg *c, const char *root, bool sudo, uid_t uid, gid_t gid)
{
	reg_config_ctl(c, root, sudo, uid, gid, 0);
}

static inline bool reg_title_id_ok(const char *id)
{
	for (int i = 0; i < 9; i++)
		if (i < 4 ? !(id[i] >= 'A' && id[i] <= 'Z') : !(id[i] >= '0' && id[i] <= '9'))
			return false;
	return id[9] == 0;
}

/* 1 when the folder is an app folder (sce_sys/param.json, eboot.bin, a title id), id filled */
static inline int reg_app(const char *host, char *id, size_t idn)
{
	char p[REG_PATH + 64];
	snprintf(p, sizeof p, "%s/sce_sys/param.json", host);
	if (!reg_is_file(p))
		return 0;
	snprintf(p, sizeof p, "%s/%s", host, title_exe_name(host));
	if (!reg_is_file(p))
		return 0;
	snprintf(p, sizeof p, "%s/sce_sys/param.json", host);
	FILE *f = fopen(p, "rb");
	if (!f)
		return 0;
	const size_t max = 1u << 20;
	char *js = malloc(max);         /* not static: a scan left behind (slow_io.h) may still be in here */
	const size_t len = js ? fread(js, 1, max - 1, f) : 0;
	fclose(f);
	struct param_info pi;
	char err[160];
	if (js)
		js[len] = 0;
	const bool ok = js && !param_parse(js, len, &pi, err, sizeof err) && reg_title_id_ok(pi.title_id);
	free(js);
	if (!ok)
		return 0;
	if (idn < 10)
		return 0;
	memcpy(id, pi.title_id, 10);    /* nine characters and the nul: reg_title_id_ok */
	return 1;
}

/* What a scan did: the count registered, whether a folder was still changing (waiting for its
 * quiet: the scheduler tries again after stability_wait_seconds), the last registered title id. */
struct reg_res {
	int n;
	bool unstable;
	char id[10];
};

/* one folder: registered (1), already or not (0); verbose prints the waits and refusals */
static inline int reg_one(const struct reg_cfg *c, const char *console, time_t now, bool verbose, struct reg_res *res)
{
	char host[REG_PATH * 2], id[32], p[REG_PATH * 2 + 64];
	reg_host(c, console, host, sizeof host);
	if (!reg_app(host, id, sizeof id))
		return 0;
	struct stat st;
	snprintf(p, sizeof p, "%s/sce_sys", host);
	if (stat(p, &st))
		return 0;
	const time_t last = st.st_ctime > st.st_mtime ? st.st_ctime : st.st_mtime;
	const double age = difftime(now, last);
	if (age >= 0 && age <= (double)c->wait_s) {
		if (res)
			res->unstable = true;
		if (verbose)
			printf("[register] %s (%s): sce_sys changed %.0f s ago, waiting for %u s of quiet\n", console, id, age,
			       c->wait_s);
		return 0;
	}
	char app[REG_PATH + 16], link[REG_PATH + 64], text[REG_PATH * 2];
	snprintf(app, sizeof app, "%s/user/app", c->root);
	snprintf(link, sizeof link, "%s/%s", app, id);
	if (lstat(link, &st) == 0) {
		ssize_t n = S_ISLNK(st.st_mode) ? readlink(link, text, sizeof text - 1) : -1;
		if (n > 0)
			text[n] = 0;
		if (n > 0 && !strcmp(text, host))
			return 0;
		if (verbose)
			printf("[register] %s (%s): /user/app/%s is %s; not registered\n", console, id, id,
			       S_ISLNK(st.st_mode) ? "another app's registration" : "a folder (a dump)");
		return 0;
	}
	if (mkdir(app, 0755) == 0 && c->sudo && chown(app, c->uid, c->gid)) {}
	if (symlink(host, link)) {
		printf("[register] %s (%s): the link /user/app/%s could not be made: %s\n", console, id, id, strerror(errno));
		return 0;
	}
	if (c->sudo && lchown(link, c->uid, c->gid))
		printf("[register] chown of /user/app/%s: %s\n", id, strerror(errno));
	printf("[register] %s registered as /user/app/%s\n", console, id);
	if (res)
		memcpy(res->id, id, sizeof res->id);
	return 1;
}

/* ShadowMountPlus's lost-source rule (the header): the registrations whose folder is gone or has
 * no eboot.bin are dropped. Only this launcher's registrations: a link in user/app pointing under
 * a scan root or at a manual folder (under: one root's console path; NULL: every root and manual
 * folder). A real folder (a dump) and any other link are never touched. The count dropped. */
static inline int reg_prune(const struct reg_cfg *c, const char *under)
{
	if (c->ctl & REG_CTL_NO_PRUNE)
		return 0;
	char app[REG_PATH + 16];
	snprintf(app, sizeof app, "%s/user/app", c->root);
	DIR *d = opendir(app);
	if (!d)
		return 0;
	const size_t rl = strlen(c->root);
	int n = 0;
	for (struct dirent *e; (e = readdir(d));) {
		if (e->d_name[0] == '.')
			continue;
		char link[REG_PATH * 2], text[REG_PATH * 2], eboot[REG_PATH * 2 + 16];
		struct stat st;
		if ((size_t)snprintf(link, sizeof link, "%s/%s", app, e->d_name) >= sizeof link ||
		    lstat(link, &st) || !S_ISLNK(st.st_mode))
			continue;
		const ssize_t k = readlink(link, text, sizeof text - 1);
		if (k <= 0)
			continue;
		text[k] = 0;
		if (strncmp(text, c->root, rl) || text[rl] != '/')
			continue;
		const char *console = text + rl;
		bool ours = false;
		if (under) {
			ours = reg_under(console, under);
		} else {
			for (unsigned r = 0; r < c->nroots && !ours; r++)
				ours = reg_under(console, c->roots[r]);
			for (unsigned m = 0; m < c->nmanual && !ours; m++)
				ours = !strcmp(console, c->manual[m]);
		}
		if (!ours)
			continue;
		snprintf(eboot, sizeof eboot, "%s/%s", text, title_exe_name(text));
		errno = 0;
		const bool there = reg_is_file(eboot);
		const bool unknown = !there && slow_failed(errno);
		slow_off();
		if (there || (unknown && !(c->ctl & REG_CTL_PRUNE_ANY)))
			continue;
		if (unlink(link)) {
			printf("[register] /user/app/%s: its folder %s is gone, but the link could not be removed: %s\n",
			       e->d_name, console, strerror(errno));
			continue;
		}
		printf("[register] /user/app/%s: its folder %s is gone (no eboot.bin); registration dropped\n", e->d_name,
		       console);
		n++;
	}
	closedir(d);
	return n;
}

/* One root (to the configured depth), no pruning: the body of reg_scan_root and of the full resync. */
static inline int reg_scan_root_only(const struct reg_cfg *c, unsigned r, bool verbose, struct reg_res *res)
{
	const time_t now = time(NULL);
	int n = 0;
	char host[REG_PATH * 2];
	if (r >= c->nroots)
		return 0;
	reg_host(c, c->roots[r], host, sizeof host);
	errno = 0;
	DIR *d = slow_opendir(host);
	if (!d) {
		slow_failed(errno);
		slow_off();
		return 0;
	}
	for (struct dirent *e; (e = readdir(d));) {
		if (e->d_name[0] == '.')
			continue;
		char child[REG_PATH * 2], id[32];
		if ((size_t)snprintf(child, sizeof child, "%s/%s", c->roots[r], e->d_name) >= REG_PATH)
			continue;
		char ch[REG_PATH * 3];
		reg_host(c, child, ch, sizeof ch);
		if (reg_app(ch, id, sizeof id)) {
			n += reg_one(c, child, now, verbose, res);
			continue;
		}
		if (c->depth < 2)
			continue;
		DIR *d2 = slow_opendir(ch);
		if (!d2)
			continue;
		for (struct dirent *e2; (e2 = readdir(d2));) {
			char gc[REG_PATH * 3];
			if (e2->d_name[0] != '.' && (size_t)snprintf(gc, sizeof gc, "%s/%s", child, e2->d_name) < REG_PATH)
				n += reg_one(c, gc, now, verbose, res);
		}
		closedir(d2);
	}
	closedir(d);
	slow_off();
	if (res)
		res->n += n;
	return n;
}

/* One root: ShadowMountPlus's scan of a dirty root, its lost sources dropped first
 * (sm_scan.c cleanup_lost_sources_for_scan_root). res (may be NULL) gathers; the count registered. */
static inline int reg_scan_root(const struct reg_cfg *c, unsigned r, bool verbose, struct reg_res *res)
{
	if (r < c->nroots)
		reg_prune(c, c->roots[r]);
	return reg_scan_root_only(c, r, verbose, res);
}

/* One pass over the roots (to the configured depth) and the manual folders: the full resync, every
 * lost source dropped first (sm_scan.c cleanup_lost_sources_before_scan). res (may be NULL)
 * gathers; the count registered. */
static inline int reg_scan(const struct reg_cfg *c, bool verbose, struct reg_res *res)
{
	int n = 0;
	reg_prune(c, NULL);
	for (unsigned r = 0; r < c->nroots; r++)
		n += reg_scan_root_only(c, r, verbose, res);
	const time_t now = time(NULL);
	int m = 0;
	for (unsigned k = 0; k < c->nmanual; k++)
		m += reg_one(c, c->manual[k], now, verbose, res);
	if (res)
		res->n += m;
	return n + m;
}

/* The scheduler: which scan is due, and when. It keeps an agenda of visits, one at most for each root, soonest first,
 * and beside it the time of the next full scan. Times are CLOCK_MONOTONIC nanoseconds given by the caller.
 *   a change in a root books its visit wait_s ahead, a further change books it again from its own time;
 *   an immediate one (the folder gone, a drive just mounted) brings the visit forward to now, never back;
 *   visits go on while a title runs, so a store's download appears without leaving the store;
 *   the full scan comes every interval_s, never while a title runs, and at once when the title ends; it covers
 *   every root, so it goes before the visits and empties the agenda;
 *   a scan that met a folder still changing is followed by another wait_s later. */
#define REG_CTL_NO_EVENTS  1u   /* control: the changes ignored */
#define REG_CTL_NO_RETRY   2u   /* control: no second look at a folder still changing */
#define REG_CTL_NO_SUSPEND 4u   /* control: the full scan goes on under a title */

/* A build of reg_sched_test with one rule broken, which it must catch: 1 a further change does not put the visit
 * off, 2 an immediate change postpones an overdue visit, 3 a full scan keeps the agenda, 4 no full scan at a title's
 * end, 5 the newest overdue visit first, 6 the second look after interval_s. 0: the launcher. */
#ifndef REG_SCHED_MUTATION
#define REG_SCHED_MUTATION 0
#endif

#define REG_NO_VISIT UINT64_MAX

enum reg_due { REG_DUE_NONE, REG_DUE_FULL, REG_DUE_ROOT };

struct reg_visit {
	uint64_t at;
	unsigned root;
};

struct reg_sched {
	struct reg_visit agenda[REG_MAX_ROOTS]; /* by time; equal times in the order booked */
	unsigned nvisits;
	uint64_t full_at;
	bool title;                             /* a title runs: no full scan */
	unsigned ctl;
};

static inline uint64_t reg_secs(unsigned s)
{
	return s * UINT64_C(1000000000);
}

/* takes the root's visit off the agenda; the time it had, REG_NO_VISIT when there was none */
static inline uint64_t reg_visit_cancel(struct reg_sched *s, unsigned root)
{
	for (unsigned i = 0; i < s->nvisits; i++) {
		if (s->agenda[i].root != root)
			continue;
		const uint64_t at = s->agenda[i].at;
		s->nvisits--;
		memmove(&s->agenda[i], &s->agenda[i + 1], (s->nvisits - i) * sizeof s->agenda[0]);
		return at;
	}
	return REG_NO_VISIT;
}

/* root: in range and not on the agenda, so there is room */
static inline void reg_visit_book(struct reg_sched *s, unsigned root, uint64_t at)
{
	unsigned i = s->nvisits++;
	for (; i && s->agenda[i - 1].at > at; i--)
		s->agenda[i] = s->agenda[i - 1];
	s->agenda[i] = (struct reg_visit){ at, root };
}

static inline bool reg_root_ok(const struct reg_cfg *c, unsigned root)
{
	return root < c->nroots && root < REG_MAX_ROOTS;
}

/* how long after a scan the folder it met still changing is looked at again */
static inline uint64_t reg_second_look(const struct reg_cfg *c)
{
	return reg_secs(REG_SCHED_MUTATION == 6 ? c->interval_s : c->wait_s);
}

static inline void reg_sched_init(struct reg_sched *s, const struct reg_cfg *c, uint64_t now, unsigned ctl)
{
	*s = (struct reg_sched){ .full_at = now + reg_secs(c->interval_s), .ctl = ctl };
}

static inline void reg_sched_change(struct reg_sched *s, const struct reg_cfg *c, unsigned root, uint64_t now,
                                    bool immediate)
{
	if (!reg_root_ok(c, root) || (s->ctl & REG_CTL_NO_EVENTS))
		return;
	const uint64_t had = reg_visit_cancel(s, root);
	uint64_t at = immediate ? now : now + reg_secs(c->wait_s);
	if (immediate && had < now && REG_SCHED_MUTATION != 2)
		at = had;
	if (REG_SCHED_MUTATION == 1 && !immediate && had != REG_NO_VISIT)
		at = had;
	reg_visit_book(s, root, at);
}

/* called every turn; only a title's start or end does anything */
static inline void reg_sched_title(struct reg_sched *s, bool active, uint64_t now)
{
	if (s->title == active || (s->ctl & REG_CTL_NO_SUSPEND))
		return;
	s->title = active;
	if (!active && REG_SCHED_MUTATION != 4)
		s->full_at = now;
}

static inline enum reg_due reg_sched_due(const struct reg_sched *s, unsigned nroots, uint64_t now, unsigned *root)
{
	if (!s->title && s->full_at <= now)
		return REG_DUE_FULL;
	enum reg_due due = REG_DUE_NONE;
	for (unsigned i = 0; i < s->nvisits && s->agenda[i].at <= now; i++) {
		if (s->agenda[i].root >= nroots)
			continue;
		*root = s->agenda[i].root;
		due = REG_DUE_ROOT;
		if (REG_SCHED_MUTATION != 5)
			break;
	}
	return due;
}

/* unstable: the scan met a folder still changing */
static inline void reg_sched_full_done(struct reg_sched *s, const struct reg_cfg *c, uint64_t now, bool unstable)
{
	if (REG_SCHED_MUTATION != 3)
		s->nvisits = 0;
	uint64_t pause = reg_secs(c->interval_s);
	if (unstable && !(s->ctl & REG_CTL_NO_RETRY) && reg_second_look(c) < pause)
		pause = reg_second_look(c);
	s->full_at = now + pause;
}

static inline void reg_sched_root_done(struct reg_sched *s, const struct reg_cfg *c, unsigned root, uint64_t now,
                                       bool unstable)
{
	if (!reg_root_ok(c, root))
		return;
	reg_visit_cancel(s, root);
	if (unstable && !(s->ctl & REG_CTL_NO_RETRY))
		reg_visit_book(s, root, now + reg_second_look(c));
}

/* The scans run on a thread of their own (launcher/lib_look.h), each booked as done when it starts: the second look of
 * one, begun at then, that met a folder still changing. What was booked meanwhile stays. */
static inline void reg_sched_again(struct reg_sched *s, const struct reg_cfg *c, enum reg_due what, unsigned root, uint64_t then)
{
	const uint64_t at = then + reg_second_look(c);
	if (s->ctl & REG_CTL_NO_RETRY)
		return;
	if (what == REG_DUE_FULL && at < s->full_at)
		s->full_at = at;
	if (what != REG_DUE_ROOT || !reg_root_ok(c, root))
		return;
	const uint64_t had = reg_visit_cancel(s, root);
	reg_visit_book(s, root, had < at ? had : at);
}

/* The watches (inotify). A root's folder and its folders to the scan depth; a missing root's parent. */
#define REG_MAX_WATCH 512
#define REG_IN_MASK (IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF)

struct reg_watch {
	int fd;
	unsigned n;
	struct {
		int wd;
		unsigned root;
		bool parent;                    /* the parent of a missing root */
	} w[REG_MAX_WATCH];
	bool present[REG_MAX_ROOTS];
};

static inline bool reg_is_dir(const char *p)
{
	struct stat st;
	return slow_at(p) && !stat(p, &st) && S_ISDIR(st.st_mode);
}

static inline void reg_watch_add(struct reg_watch *w, const char *host, unsigned r, bool parent)
{
	if (!slow_at(host))
		return;
	const int wd = inotify_add_watch(w->fd, host, REG_IN_MASK | IN_ONLYDIR);
	if (wd < 0)
		return;
	for (unsigned i = 0; i < w->n; i++)
		if (w->w[i].wd == wd) {
			w->w[i].root = r;
			w->w[i].parent = parent;
			return;
		}
	if (w->n < REG_MAX_WATCH)
		w->w[w->n++] = (typeof(w->w[0])){ wd, r, parent };
	else
		inotify_rm_watch(w->fd, wd);
}

static inline void reg_watch_tree(struct reg_watch *w, const char *host, unsigned r, unsigned left)
{
	reg_watch_add(w, host, r, false);
	if (!left)
		return;
	DIR *d = slow_opendir(host);
	if (!d)
		return;
	for (struct dirent *e; (e = readdir(d));) {
		char p[REG_PATH * 3];
		if (e->d_name[0] != '.' && (size_t)snprintf(p, sizeof p, "%s/%s", host, e->d_name) < sizeof p &&
		    reg_is_dir(p))
			reg_watch_tree(w, p, r, left - 1);
	}
	closedir(d);
}

/* the watches made again after a scan or a change of the folders (an existing one is kept) */
static inline void reg_watch_sync(struct reg_watch *w, const struct reg_cfg *c)
{
	if (w->fd < 0)
		return;
	for (unsigned r = 0; r < c->nroots && r < REG_MAX_ROOTS; r++) {
		char host[REG_PATH * 2];
		reg_host(c, c->roots[r], host, sizeof host);
		w->present[r] = reg_is_dir(host);
		if (w->present[r]) {
			reg_watch_tree(w, host, r, c->depth);
			slow_off();
			continue;
		}
		char *slash = strrchr(host, '/');
		if (slash && slash != host) {
			*slash = 0;
			if (reg_is_dir(host))
				reg_watch_add(w, host, r, true);
		}
		slow_off();
	}
}

static inline void reg_watch_open(struct reg_watch *w)
{
	memset(w, 0, sizeof *w);
	w->fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (w->fd < 0)
		printf("[register] no folder watch (inotify: %s): the full resync only\n", strerror(errno));
}

/* the changes since the last call into the scheduler; the count of changes seen */
static inline int reg_watch_drain(struct reg_watch *w, const struct reg_cfg *c, struct reg_sched *s, uint64_t now)
{
	if (w->fd < 0)
		return 0;
	char buf[8192] __attribute__((aligned(__alignof__(struct inotify_event))));
	int seen = 0;
	bool sync = false;
	for (;;) {
		const ssize_t len = read(w->fd, buf, sizeof buf);
		if (len <= 0)
			break;
		for (const char *p = buf; p < buf + len;) {
			const struct inotify_event *e = (const void *)p;
			p += sizeof *e + e->len;
			if (e->mask & IN_Q_OVERFLOW) {  /* events lost: every root may have changed */
				for (unsigned r = 0; r < c->nroots; r++)
					reg_sched_change(s, c, r, now, false);
				sync = true;
				seen++;
				continue;
			}
			unsigned i = 0;
			while (i < w->n && w->w[i].wd != e->wd)
				i++;
			if (i == w->n)
				continue;
			const unsigned r = w->w[i].root;
			if (e->mask & IN_IGNORED) {     /* the folder is gone: its watch with it */
				w->w[i] = w->w[--w->n];
				sync = true;
				continue;
			}
			if (w->w[i].parent) {           /* a missing root's parent: did the root come or go? */
				char host[REG_PATH * 2];
				reg_host(c, c->roots[r], host, sizeof host);
				const bool now_present = reg_is_dir(host);
				if (now_present != w->present[r]) {
					w->present[r] = now_present;
					reg_sched_change(s, c, r, now, !now_present);
					sync = true;
					seen++;
				}
				continue;
			}
			const bool self = (e->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT)) != 0;
			reg_sched_change(s, c, r, now, self);
			if (self || ((e->mask & IN_ISDIR) && (e->mask & (IN_CREATE | IN_MOVED_TO))))
				sync = true;
			seen++;
		}
	}
	if (sync)
		reg_watch_sync(w, c);
	return seen;
}

/* The scheduler and its watches together, as the launcher runs them. */
struct reg_live {
	const struct reg_cfg *c;
	struct reg_sched s;
	struct reg_watch w;
	unsigned root;                          /* the root the last step scanned (REG_DUE_ROOT) */
};

/* No folder is watched yet: the first full scan of lib_look.h sets the watches, off the menu thread. */
static inline void reg_live_open(struct reg_live *l, const struct reg_cfg *c, uint64_t now, unsigned ctl)
{
	l->c = c;
	reg_sched_init(&l->s, c, now, ctl);
	reg_watch_open(&l->w);
}
static inline void reg_live_init(struct reg_live *l, const struct reg_cfg *c, uint64_t now, unsigned ctl)
{
	reg_live_open(l, c, now, ctl);
	reg_watch_sync(&l->w, c);
}

/* One turn: the changes, then the scan due (none, the full resync or one root); res filled. */
static inline enum reg_due reg_live_step(struct reg_live *l, uint64_t now, bool title_active, bool verbose,
                                         struct reg_res *res)
{
	*res = (struct reg_res){ 0 };
	reg_watch_drain(&l->w, l->c, &l->s, now);
	reg_sched_title(&l->s, title_active, now);
	unsigned r = 0;
	const enum reg_due d = reg_sched_due(&l->s, l->c->nroots, now, &r);
	if (d == REG_DUE_FULL) {
		reg_scan(l->c, verbose, res);
		reg_watch_sync(&l->w, l->c);
		reg_sched_full_done(&l->s, l->c, now, res->unstable);
	} else if (d == REG_DUE_ROOT) {
		l->root = r;
		reg_scan_root(l->c, r, true, res);
		reg_sched_root_done(&l->s, l->c, r, now, res->unstable);
	}
	return d;
}

#endif /* ARIEL_LAUNCHER_REGISTER_H */
