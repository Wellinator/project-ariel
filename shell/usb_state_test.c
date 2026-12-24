/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the USB drives' reading state (launcher/usb_state.h; sdk/PROPOSAL-usb-state.md step 1, 2A and 3A),
 * on slot files written into a temporary root as usr/lib/arielos/usb-mount writes them (three lines, a new file renamed
 * over the old one), the folder followed by inotify, a scripted clock.
 *
 *   phases    no folder at the start (its parent watched), then slot0 SEEN, MOUNTING, MOUNTED (SCANNING), removed
 *             (NONE), slot2 FAILED with its reason; change_ns the clock of the read that first showed each phase and
 *             kept while it holds; a first line that is no phase is NONE; a label longer than the name's 63 bytes
 *             cut at a character's start (2-byte UTF-8 letters: 31 of them, 62 bytes)
 *   scan      the launcher's roots from register.h's defaults (29: /mnt/usb<N>, /homebrew, /etaHEN/games per drive):
 *             slot7 MOUNTED before the start is DONE at the first turn after the start's full scan and count, not
 *             fresh; slot0 mounted later: fresh once, SCANNING until its three roots were scanned and a count came
 *             after them (a count before, another drive's root, a scan reported before the mount was read: none
 *             ends it), then DONE with its own drive's count
 *   replug    a drive with 3 titles plugged (its scans register 3), pulled, plugged again (its scans register 0: the
 *             titles were registered already): DONE with 3 both times
 *   swap      drive A mounted and DONE, then A's slot file replaced by drive B's MOUNTED one (another token) with no
 *             read in between: B fresh, SCANNING, A's count not taken, DONE with B's own; a FAILED drive replaced by
 *             another FAILED one: a new change_ns
 *   timing    register.h's scheduler on the scripted clock: the drive's folder made at 1 s (the parent watch's change,
 *             register.h:688, ready after stability_wait_seconds = 10), its slot file MOUNTED; one scan a turn, a
 *             turn every 100 ms: DONE within 0.5 s of the mount (its three roots scanned at once, 3A)
 *
 * Controls, each must be seen failing its case: USB_STATE_CTL_NO_REREAD (phases: the folder's changes ignored),
 * USB_STATE_CTL_EARLY_COUNT (scan: a count before the scans ended taken), USB_STATE_CTL_REGISTERED (replug: the newly
 * registered count, 2B, says 0 the second time), USB_STATE_CTL_WAIT (timing: the 10 s wait kept, 3B; DONE only at the
 * full resync, 15 s), USB_STATE_CTL_NO_TOKEN (swap: the token ignored, A's state kept for B).
 *
 * Exit: 0 every check and control as expected, 1 otherwise. Needs no device; writes only under a temporary folder.
 */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "launcher/usb_state.h"
#include "launcher/register.h"

#define S  1000000000ull
#define MS 1000000ull

static int fails;               /* main's checks and controls */
static int bad;                 /* the case under way */
static bool loud;               /* the case's checks printed (false: a control's run, only what it sees) */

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

/* ---- the fake root: <root>/run/ariel/usb/slot<N> ---- */

static char root[64];
static char usbdir[128];

static void root_make(bool with_usb)
{
	snprintf(root, sizeof root, "/tmp/usb_state_test.XXXXXX");
	if (!mkdtemp(root)) {
		perror("mkdtemp");
		exit(1);
	}
	char p[128];
	snprintf(p, sizeof p, "%s/run", root);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/run/ariel", root);
	mkdir(p, 0755);
	snprintf(usbdir, sizeof usbdir, "%s/run/ariel/usb", root);
	if (with_usb)
		mkdir(usbdir, 0755);
}

static void root_drop(void)
{
	char p[192];
	for (unsigned k = 0; k < USB_SLOTS; k++) {
		snprintf(p, sizeof p, "%s/slot%u", usbdir, k);
		unlink(p);
	}
	rmdir(usbdir);
	snprintf(p, sizeof p, "%s/run/ariel", root);
	rmdir(p);
	snprintf(p, sizeof p, "%s/run", root);
	rmdir(p);
	rmdir(root);
}

/* usb-mount's write: four lines into a new file, renamed over the slot's; token: the arrival's */
static void slot_put(unsigned k, const char *phase, const char *name, const char *reason, const char *token)
{
	char tmp[192], dst[192];
	snprintf(tmp, sizeof tmp, "%s/.slot%u", usbdir, k);
	snprintf(dst, sizeof dst, "%s/slot%u", usbdir, k);
	FILE *f = fopen(tmp, "w");
	if (!f) {
		perror(tmp);
		exit(1);
	}
	fprintf(f, "%s\n%s\n%s\n%s\n", phase, name, reason, token);
	fclose(f);
	if (rename(tmp, dst)) {
		perror(dst);
		exit(1);
	}
}

static void slot_rm(unsigned k)
{
	char p[192];
	snprintf(p, sizeof p, "%s/slot%u", usbdir, k);
	unlink(p);
}

static const char *phase_name(enum usb_phase p)
{
	static const char *const n[] = { "NONE", "SEEN", "MOUNTING", "SCANNING", "DONE", "FAILED" };
	return p <= USB_PHASE_FAILED ? n[p] : "?";
}

/* the launcher's roots (register.h's defaults under the fake root) named to the tracker */
static struct reg_cfg cfg;
static void roots_name(struct usb_track *t)
{
	reg_config_ctl(&cfg, root, false, getuid(), getgid(), 0);
	for (unsigned r = 0; r < cfg.nroots; r++)
		usb_track_root(t, r, cfg.roots[r]);
}

static int root_index(const char *p)
{
	for (unsigned r = 0; r < cfg.nroots; r++)
		if (!strcmp(cfg.roots[r], p))
			return (int)r;
	return -1;
}

static void root_done(struct usb_track *t, const char *p, int nreg)
{
	const int r = root_index(p);
	if (r < 0) {
		printf("no root %s in register.h's defaults\n", p);
		exit(1);
	}
	usb_track_root_done(t, (unsigned)r, nreg);
}

/* ---- the cases ---- */

static bool case_phases(unsigned ctl, bool print)
{
	bad = 0;
	loud = print;
	root_make(false);
	struct usb_track t;
	struct usb_state s;
	usb_track_open(&t, root, ctl);
	ck(t.fd >= 0 && t.wd >= 0 && t.on_parent, "no run/ariel/usb at the start: its parent watched (fd %d wd %d parent %d)",
	   t.fd, t.wd, t.on_parent);
	usb_state_read(&t, 1 * S, &s);
	bool none = true;
	for (unsigned k = 0; k < USB_SLOTS; k++)
		none &= s.drive[k].phase == USB_PHASE_NONE;
	ck(none, "no folder: every slot NONE");
	mkdir(usbdir, 0755);
	slot_put(0, "SEEN", "MY GAMES", "", "a0");
	usb_state_read(&t, 2 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_SEEN && !strcmp(s.drive[0].name, "MY GAMES") && s.drive[0].change_ns == 2 * S,
	   "the folder made, slot0 SEEN: %s '%s' at %.1f s", phase_name(s.drive[0].phase), s.drive[0].name,
	   s.drive[0].change_ns / 1e9);
	ck(!t.on_parent, "the folder itself watched once made");
	usb_state_read(&t, 3 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_SEEN && s.drive[0].change_ns == 2 * S,
	   "no change: SEEN kept, change_ns still 2.0 s (%.1f)", s.drive[0].change_ns / 1e9);
	slot_put(0, "MOUNTING", "MY GAMES", "", "a0");
	usb_state_read(&t, 4 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_MOUNTING && s.drive[0].change_ns == 4 * S, "slot0 MOUNTING at 4 s: %s at %.1f s",
	   phase_name(s.drive[0].phase), s.drive[0].change_ns / 1e9);
	slot_put(2, "FAILED", "USB drive 3", "not exFAT, FAT or NTFS", "c2");
	usb_state_read(&t, 5 * S, &s);
	ck(s.drive[2].phase == USB_PHASE_FAILED && !strcmp(s.drive[2].reason, "not exFAT, FAT or NTFS") &&
	   !strcmp(s.drive[2].name, "USB drive 3") && s.drive[2].change_ns == 5 * S,
	   "slot2 FAILED at 5 s: %s '%s' '%s'", phase_name(s.drive[2].phase), s.drive[2].name, s.drive[2].reason);
	ck(s.drive[0].phase == USB_PHASE_MOUNTING && s.drive[0].change_ns == 4 * S, "slot0 untouched by slot2's write");
	slot_put(0, "MOUNTED", "MY GAMES", "", "a0");
	usb_state_read(&t, 6 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_SCANNING && s.drive[0].change_ns == 6 * S && !s.drive[0].reason[0],
	   "slot0 MOUNTED: SCANNING at 6 s (%s at %.1f s)", phase_name(s.drive[0].phase), s.drive[0].change_ns / 1e9);
	slot_rm(0);
	usb_state_read(&t, 7 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_NONE && !s.drive[0].name[0] && s.drive[0].change_ns == 7 * S,
	   "slot0 removed: NONE at 7 s, no name (%s '%s')", phase_name(s.drive[0].phase), s.drive[0].name);
	slot_put(3, "BOGUS", "X", "", "x3");
	usb_state_read(&t, 8 * S, &s);
	ck(s.drive[3].phase == USB_PHASE_NONE, "a first line that is no phase: NONE (%s)", phase_name(s.drive[3].phase));
	char lab[128] = "";
	for (unsigned i = 0; i < 40; i++)
		strcat(lab, "\xc3\xa9");        /* U+00E9, 2 bytes */
	slot_put(4, "MOUNTING", lab, "", "l4");
	usb_state_read(&t, 9 * S, &s);
	ck(strlen(s.drive[4].name) == 62 && !strncmp(s.drive[4].name, lab, 62),
	   "an 80-byte label: cut to 62 bytes, 31 whole letters (%zu bytes)", strlen(s.drive[4].name));
	usb_track_close(&t);
	root_drop();
	return !bad;
}


static bool case_scan(unsigned ctl, bool print)
{
	bad = 0;
	loud = print;
	root_make(true);
	struct usb_track t;
	struct usb_state s;
	slot_put(7, "MOUNTED", "ARIEL-GAMES", "", "g7");     /* the system disk's games partition, before the launcher */
	usb_track_open(&t, root, ctl);
	roots_name(&t);
	ck(t.roots[0] == ((1ull << root_index("/mnt/usb0")) | (1ull << root_index("/mnt/usb0/homebrew")) |
	                  (1ull << root_index("/mnt/usb0/etaHEN/games"))) && t.roots[7] && !(t.roots[0] & t.roots[7]),
	   "slot0's roots: /mnt/usb0, /mnt/usb0/homebrew, /mnt/usb0/etaHEN/games (mask %#llx of %u roots)",
	   (unsigned long long)t.roots[0], cfg.nroots);
	/* the launcher's start: the first read, its full scan, its first count */
	usb_state_read(&t, 1 * S, &s);
	ck(s.drive[7].phase == USB_PHASE_SCANNING, "the start: slot7 MOUNTED before the launcher, SCANNING (%s)",
	   phase_name(s.drive[7].phase));
	ck(!usb_track_take_fresh(&t), "the start: slot7 not fresh (the start's full scan covers it)");
	usb_track_full_done(&t, 2);
	usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [7] = 2 });
	usb_state_read(&t, 1 * S + 1, &s);
	ck(s.drive[7].phase == USB_PHASE_DONE && s.drive[7].titles == 2,
	   "the first turn: slot7 DONE, 2 titles (%s, %u)", phase_name(s.drive[7].phase), s.drive[7].titles);
	/* slot0 mounted while the launcher runs */
	slot_put(0, "MOUNTED", "MY GAMES", "", "b0");
	usb_state_read(&t, 2 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_SCANNING && s.drive[0].change_ns == 2 * S, "slot0 MOUNTED: SCANNING at 2 s");
	const unsigned fr = usb_track_take_fresh(&t);
	ck(fr == 1u, "slot0 fresh: its immediate scan asked for (mask %#x)", fr);
	ck(!usb_track_take_fresh(&t), "fresh returned once");
	root_done(&t, "/mnt/usb0", 0);
	usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [0] = 9, [7] = 2 });
	usb_state_read(&t, 3 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_SCANNING, "one root of three scanned, a count (9) reported: still SCANNING (%s %u)",
	   phase_name(s.drive[0].phase), s.drive[0].titles);
	root_done(&t, "/mnt/usb1/homebrew", 0);
	root_done(&t, "/mnt/usb0/homebrew", 1);
	usb_state_read(&t, 4 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_SCANNING, "another drive's root and the second root: still SCANNING");
	root_done(&t, "/mnt/usb0/etaHEN/games", 0);
	usb_state_read(&t, 5 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_SCANNING, "every root scanned, no count since: still SCANNING (%s)",
	   phase_name(s.drive[0].phase));
	usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [0] = 4, [1] = 7, [7] = 3 });
	usb_state_read(&t, 6 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_DONE && s.drive[0].titles == 4 && s.drive[0].change_ns == 6 * S,
	   "the count after the scans: slot0 DONE at 6 s with its own drive's 4 titles (%s, %u)",
	   phase_name(s.drive[0].phase), s.drive[0].titles);
	ck(s.drive[7].phase == USB_PHASE_DONE && s.drive[7].titles == 2 && s.drive[7].change_ns == 1 * S + 1,
	   "slot7 kept: DONE, 2 titles, its change time (a later count changes nothing shown)");
	/* a scan reported before the mount was read began before it: it does not count */
	slot_put(1, "MOUNTED", "USB drive 2", "", "b1");
	usb_track_full_done(&t, 0);
	usb_state_read(&t, 7 * S, &s);
	usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [1] = 5 });
	usb_state_read(&t, 8 * S, &s);
	ck(s.drive[1].phase == USB_PHASE_SCANNING, "a full scan reported before slot1's MOUNTED was read: still SCANNING (%s)",
	   phase_name(s.drive[1].phase));
	usb_track_full_done(&t, 0);
	usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [1] = 5 });
	usb_state_read(&t, 9 * S, &s);
	ck(s.drive[1].phase == USB_PHASE_DONE && s.drive[1].titles == 5, "a full scan after it, then the count: DONE, 5 (%s %u)",
	   phase_name(s.drive[1].phase), s.drive[1].titles);
	usb_track_close(&t);
	root_drop();
	return !bad;
}

static bool case_replug(unsigned ctl, bool print)
{
	bad = 0;
	loud = print;
	root_make(true);
	struct usb_track t;
	struct usb_state s;
	usb_track_open(&t, root, ctl);
	roots_name(&t);
	usb_state_read(&t, 1 * S, &s);
	static const char *const r0[] = { "/mnt/usb0", "/mnt/usb0/homebrew", "/mnt/usb0/etaHEN/games" };
	for (unsigned plug = 0; plug < 2; plug++) {
		const uint64_t t0 = (2 + 10 * plug) * S;
		slot_put(0, "MOUNTED", "MY GAMES", "", plug ? "p2" : "p1");
		usb_state_read(&t, t0, &s);
		usb_track_take_fresh(&t);
		for (unsigned i = 0; i < 3; i++)        /* the first plug registers the 3 titles, the second none */
			root_done(&t, r0[i], !plug && i == 1 ? 3 : 0);
		usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [0] = 3 });
		usb_state_read(&t, t0 + S, &s);
		ck(s.drive[0].phase == USB_PHASE_DONE && s.drive[0].titles == 3,
		   "%s plug, its scans registering %d: DONE with the drive's 3 titles (%s, %u)", plug ? "the second" : "the first",
		   plug ? 0 : 3, phase_name(s.drive[0].phase), s.drive[0].titles);
		slot_rm(0);
		usb_state_read(&t, t0 + 2 * S, &s);
		ck(s.drive[0].phase == USB_PHASE_NONE, "pulled: NONE");
	}
	usb_track_close(&t);
	root_drop();
	return !bad;
}

/* Drive A mounted and DONE, then A's slot file replaced by drive B's MOUNTED one with no read in between (a swap while a
 * title is in front): B is fresh, SCANNING, then DONE with its own count; a FAILED drive replaced by another FAILED one
 * gets a new change_ns (its own result). */
static bool case_swap(unsigned ctl, bool print)
{
	bad = 0;
	loud = print;
	root_make(true);
	struct usb_track t;
	struct usb_state s;
	usb_track_open(&t, root, ctl);
	roots_name(&t);
	usb_state_read(&t, 1 * S, &s);
	slot_put(0, "MOUNTED", "DRIVE A", "", "tok-a");
	usb_state_read(&t, 2 * S, &s);
	usb_track_take_fresh(&t);
	usb_track_full_done(&t, 3);
	usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [0] = 3 });
	usb_state_read(&t, 3 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_DONE && s.drive[0].titles == 3, "drive A: DONE, 3 titles (%s, %u)",
	   phase_name(s.drive[0].phase), s.drive[0].titles);
	slot_rm(0);                                     /* pulled, B plugged: no read in between */
	slot_put(0, "SEEN", "DRIVE B", "", "tok-b");
	slot_put(0, "MOUNTED", "DRIVE B", "", "tok-b");
	usb_state_read(&t, 10 * S, &s);
	const unsigned fr = usb_track_take_fresh(&t);
	ck(s.drive[0].phase == USB_PHASE_SCANNING && s.drive[0].change_ns == 10 * S && !strcmp(s.drive[0].name, "DRIVE B"),
	   "A's file replaced by B's MOUNTED one between two reads: SCANNING at 10 s, 'DRIVE B' (%s at %.1f s, '%s')",
	   phase_name(s.drive[0].phase), s.drive[0].change_ns / 1e9, s.drive[0].name);
	ck(fr == 1u, "B fresh: its immediate scan asked for (mask %#x)", fr);
	usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [0] = 3 });
	usb_state_read(&t, 11 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_SCANNING, "A's count before B's scans: B still SCANNING (%s %u)",
	   phase_name(s.drive[0].phase), s.drive[0].titles);
	usb_track_full_done(&t, 0);
	usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [0] = 5 });
	usb_state_read(&t, 12 * S, &s);
	ck(s.drive[0].phase == USB_PHASE_DONE && s.drive[0].titles == 5, "B's scans, then the count: DONE with B's 5 (%s, %u)",
	   phase_name(s.drive[0].phase), s.drive[0].titles);
	slot_put(1, "FAILED", "USB drive 2", "not exFAT, FAT or NTFS", "tok-c");
	usb_state_read(&t, 13 * S, &s);
	slot_put(1, "FAILED", "USB drive 2", "not exFAT, FAT or NTFS", "tok-d");
	usb_state_read(&t, 14 * S, &s);
	ck(s.drive[1].phase == USB_PHASE_FAILED && s.drive[1].change_ns == 14 * S,
	   "a FAILED drive replaced by another FAILED one: change_ns 14 s, its own result (%.1f s)", s.drive[1].change_ns / 1e9);
	usb_track_close(&t);
	root_drop();
	return !bad;
}

static bool case_timing(unsigned ctl, bool print)
{
	bad = 0;
	loud = print;
	root_make(true);
	struct usb_track t;
	struct usb_state s;
	usb_track_open(&t, root, ctl);
	roots_name(&t);
	static struct reg_sched sch;
	reg_sched_init(&sch, &cfg, 0, 0);
	usb_state_read(&t, 0, &s);
	const uint64_t mount = 1 * S;
	uint64_t done = 0;
	unsigned scans = 0;
	for (uint64_t now = mount; now <= 20 * S && !done; now += 100 * MS) {
		if (now == mount) {
			/* the drive's folder made: register.h's parent watch makes /mnt/usb0 ready after the wait
			 * (reg_watch_drain, register.h:688); usb-mount's slot file MOUNTED */
			reg_sched_change(&sch, &cfg, (unsigned)root_index("/mnt/usb0"), now, false);
			slot_put(0, "MOUNTED", "MY GAMES", "", "t0");
		}
		usb_state_read(&t, now, &s);
		if (s.drive[0].phase == USB_PHASE_DONE) {
			done = now;
			break;
		}
		const unsigned fresh = usb_track_take_fresh(&t);
		for (unsigned k = 0; k < USB_SLOTS; k++)
			for (unsigned r = 0; (fresh & (1u << k)) && r < cfg.nroots; r++)
				if (t.roots[k] & (1ull << r))
					reg_sched_change(&sch, &cfg, r, now, true);
		unsigned r = 0;
		const enum reg_due due = reg_sched_due(&sch, cfg.nroots, now, &r);
		if (due == REG_DUE_ROOT) {
			usb_track_root_done(&t, r, 0);
			reg_sched_root_done(&sch, &cfg, r, now, false);
			scans++;
		} else if (due == REG_DUE_FULL) {
			usb_track_full_done(&t, 0);
			reg_sched_full_done(&sch, &cfg, now, false);
			scans++;
		}
		usb_track_counted(&t, (const unsigned[USB_SLOTS]){ [0] = 2 });
	}
	ck(done && done - mount <= 500 * MS, "mounted at 1.0 s, wait %u s, full resync every %u s: DONE at %.1f s, %.1f s "
	   "after the mount, %u scans (at most 0.5 s)", cfg.wait_s, cfg.interval_s, done / 1e9, (done - mount) / 1e9, scans);
	usb_track_close(&t);
	root_drop();
	return !bad;
}

int main(void)
{
	printf("usb_state_test: launcher/usb_state.h on slot files in a temporary root\n");
	expect(case_phases(0, true), "phases from the slot files, the folder followed");
	expect(case_scan(0, true), "SCANNING to DONE on the drive's scans and the count after them");
	expect(case_replug(0, true), "the title count by drive on a second plug");
	expect(case_swap(0, true), "a drive swapped into the slot between two reads: another arrival");
	expect(case_timing(0, true), "a fresh mount scanned at once (3A)");
	expect(!case_phases(USB_STATE_CTL_NO_REREAD, false), "control: the folder's changes ignored is seen");
	expect(!case_scan(USB_STATE_CTL_EARLY_COUNT, false), "control: a count before the scans ended taken is seen");
	expect(!case_replug(USB_STATE_CTL_REGISTERED, false), "control: the newly registered count (2B) is seen");
	expect(!case_timing(USB_STATE_CTL_WAIT, false), "control: the wait kept (3B) is seen");
	expect(!case_swap(USB_STATE_CTL_NO_TOKEN, false), "control: the arrival's token ignored is seen");
	printf("usb_state_test: %d failure(s)\n", fails);
	return fails ? 1 : 0;
}
