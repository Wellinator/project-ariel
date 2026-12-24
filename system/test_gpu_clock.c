// SPDX-License-Identifier: MIT
/*
 * Project Ariel - host test of libs/gpu_clock.h, the GPU clock chosen by the user
 * (sdk/PROPOSAL-manual-gpu-clock.md, step 1). CPU only, make check-gpu-clock.
 *
 * The writer is the image's own usr/lib/arielos/gpu-clock-set, run on a fake /sys tree (the tree
 * of os/image/gpu-clock-test.sh: the AMD device, amdgpu bound, pp_od_clk_voltage with the kernel's
 * OD_RANGE text, and its hwmon temp1_input). It is called through a small wrapper that only puts
 * the kernel's text back into the fake file before each run (a write replaces it) and records the
 * pair and ARIEL_GPU_CEIL it was given, then execs the real script: every refusal and answer is
 * the real tool's (the S11 lesson: a stand-in must answer as the real program does).
 *
 * Cases: the values (the five accepted, others refused); the choice file (missing, saved, refused,
 * corrupt); stepping; the launcher's start (1000 written, with the raised ceiling); a title's
 * start and reap; a failed start; the latch at 85000 m°C and not at 84999, the next start held at
 * 1000, the latch kept by a new launcher start; the recovery (not at 75000, 5 reads in a row
 * below it, a warm read restarts the count, the title's clock written back, nothing written with
 * no title, the limit again after a recovery); the test threshold (lowers, never raises); no
 * watch at 1000; a write the setter refuses (the clock unknown, no second value, 1000 at the
 * reap); not managed (no setter, ARIEL_GPU_CLOCK=off).
 * Controls (GCLK_MUTATION, gpu_clock.h's list): 1 "[bad] value", 2 "[bad] missing", 3 "[bad] latch",
 * 4 "[bad] reap", 5 "[bad] latched", 6 "[bad] keep", 7 "[bad] start", 8 "[bad] ceiling",
 * 9 "[bad] raise", 10 "[bad] failstart", 11 "[bad] hyster", 12 "[bad] hold", 13 "[bad] back", 14 "[bad] retry",
 * 15 "[bad] userlimit", 16 "[bad] limit". Exit 0 = no [bad] line.
 */
#include "libs/gpu_clock.h"

#include <stdarg.h>
#include <stdlib.h>

#pragma GCC diagnostic ignored "-Wformat-truncation"

#define REAL_SETTER "../os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/gpu-clock-set"

static int g_bad;
static char g_work[PATH_MAX], g_root[PATH_MAX], g_run[PATH_MAX], g_sys[PATH_MAX], g_setter[PATH_MAX];
static char g_calls[PATH_MAX], g_temp[PATH_MAX], g_od[PATH_MAX];

static void bad(const char *tag, const char *fmt, ...)
{
	va_list ap;
	printf("[bad] %s: ", tag);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\n");
	g_bad++;
}

static void quiet(const char *line)
{
	printf("  %s\n", line);
}

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	if (!f) {
		bad("setup", "cannot write %s", path);
		return;
	}
	fputs(text, f);
	fclose(f);
}

static void sh(const char *cmd)
{
	if (system(cmd))
		bad("setup", "%s", cmd);
}

/* The calls the wrapper recorded, one line each: "<MHz> <mV> ceil=<ceiling|none>". */
static int calls(char out[][48], int max)
{
	FILE *f = fopen(g_calls, "r");
	int n = 0;
	char line[128];
	if (!f)
		return 0;
	while (n < max && fgets(line, sizeof line, f)) {
		line[strcspn(line, "\n")] = 0;
		snprintf(out[n++], 48, "%s", line);
	}
	fclose(f);
	return n;
}

static void reset_calls(void)
{
	unlink(g_calls);
}

static void setup(void)
{
	char real[PATH_MAX], cmd[PATH_MAX * 3], pci[PATH_MAX];
	snprintf(g_work, sizeof g_work, "/tmp/gclk-test-XXXXXX");
	if (!mkdtemp(g_work)) {
		bad("setup", "mkdtemp");
		exit(1);
	}
	if (!realpath(REAL_SETTER, real)) {
		bad("setup", "no %s", REAL_SETTER);
		exit(1);
	}
	snprintf(g_root, sizeof g_root, "%s/root", g_work);
	snprintf(g_run, sizeof g_run, "%s/run", g_work);
	snprintf(g_sys, sizeof g_sys, "%s/fake", g_work);
	snprintf(pci, sizeof pci, "%s/sys/bus/pci/devices/0000:01:00.0", g_sys);
	snprintf(g_od, sizeof g_od, "%s/pp_od_clk_voltage", pci);
	snprintf(g_temp, sizeof g_temp, "%s/hwmon/hwmon0/temp1_input", pci);
	snprintf(g_calls, sizeof g_calls, "%s/calls", g_work);
	snprintf(g_setter, sizeof g_setter, "%s/gpu-clock-set", g_work);
	snprintf(cmd, sizeof cmd,
		 "mkdir -p '%s' '%s/hwmon/hwmon0' '%s/sys/bus/pci/drivers/amdgpu' '%s/sys/class/drm/card0' && "
		 "echo 0x1002 > '%s/vendor' && echo 0x030000 > '%s/class' && "
		 "ln -s ../../../../bus/pci/drivers/amdgpu '%s/driver' && "
		 "ln -s ../../../bus/pci/devices/0000:01:00.0 '%s/sys/class/drm/card0/device'",
		 g_root, pci, g_sys, g_sys, pci, pci, pci, g_sys);
	sh(cmd);
	put(g_temp, "45000\n");
	/* the wrapper: the kernel's text back (v6.18 cyan_skillfish_print_clk_levels, as gpu-clock-test.sh),
	 * the call recorded, then the real script */
	FILE *f = fopen(g_setter, "w");
	if (!f) {
		bad("setup", "wrapper");
		exit(1);
	}
	fprintf(f, "#!/bin/sh\n"
		   "printf 'OD_SCLK:\\n0: 37Mhz *\\nOD_VDDC:\\n0: 899mV *\\nOD_RANGE:\\nSCLK:    1000Mhz       2000Mhz\\n"
		   "VDDC:     700mV        1129mV\\n' > '%s'\n"
		   "echo \"$(cat \"$1\") ceil=${ARIEL_GPU_CEIL:-none}\" >> '%s'\n"
		   "ARIEL_GPU_WAIT=0 exec sh '%s' \"$@\"\n", g_od, g_calls, real);
	fclose(f);
	chmod(g_setter, 0755);
}

static void start(struct gclk *g)
{
	gclk_init(g, g_root, g_run, g_setter, g_sys);
	g->log = quiet;
}

static void choose(const char *text)
{
	char d[PATH_MAX];
	snprintf(d, sizeof d, "%s%s", g_root, GCLK_DIR_REL);
	if (!text) {
		char p[PATH_MAX];
		wgpf_path(p, sizeof p, d, GCLK_NAME);
		unlink(p);
		return;
	}
	char why[PATH_MAX + 64];
	if (gclk_choice_save(d, 1000, why, sizeof why))      /* the folder, made the UI's way */
		bad("setup", "save: %s", why);
	char p[PATH_MAX];
	wgpf_path(p, sizeof p, d, GCLK_NAME);
	put(p, text);
}

static void case_values(void)
{
	const int good[] = { 1000, 1250, 1500, 1750, 2000 };
	const char *refused[] = { "fixed 1100", "fixed 999", "fixed 2250", "fixed 0", "fixed", "fixed 1500 x", "auto",
				  "", "fixed -1000", "Fixed 1500" };
	char line[32];
	int m;
	for (unsigned i = 0; i < sizeof good / sizeof good[0]; i++) {
		snprintf(line, sizeof line, "fixed %d", good[i]);
		if (gclk_parse(line, &m) || m != good[i])
			bad("value", "'%s' read as %d", line, m);
	}
	for (unsigned i = 0; i < sizeof refused / sizeof refused[0]; i++)
		if (!gclk_parse(refused[i], &m) || m != 1000)
			bad("value", "'%s' accepted (%d)", refused[i], m);
	if (gclk_valid(1100) || gclk_valid(2001) || !gclk_valid(1750))
		bad("value", "gclk_valid");
	/* stepping, stopping at the ends */
	if (gclk_step(1000, -1) != 1000 || gclk_step(1000, 1) != 1250 || gclk_step(2000, 1) != 2000 ||
	    gclk_step(1750, -1) != 1500 || gclk_step(1500, 0) != 1500)
		bad("step", "gclk_step");
}

static void case_file(void)
{
	char d[PATH_MAX], why[PATH_MAX + 64];
	int m;
	snprintf(d, sizeof d, "%s%s", g_root, GCLK_DIR_REL);
	choose(NULL);
	if (gclk_choice_load(d, &m, why, sizeof why) != 1 || m != 1000)
		bad("missing", "a missing file read as %d", m);
	if (gclk_choice_save(d, 1750, why, sizeof why) || gclk_choice_load(d, &m, why, sizeof why) || m != 1750)
		bad("file", "saved 1750, read %d (%s)", m, why);
	if (!gclk_choice_save(d, 1100, why, sizeof why))
		bad("value", "1100 saved");
	if (gclk_choice_load(d, &m, why, sizeof why) || m != 1750)
		bad("file", "a refused save changed the file (%d)", m);
	choose("fixed 1500 MHz\n");
	if (gclk_choice_load(d, &m, why, sizeof why) != -1 || m != 1000)
		bad("file", "a corrupt file read as %d", m);
}

static bool one_call(const char *tag, const char *want)
{
	char c[8][48];
	const int n = calls(c, 8);
	if (n != 1 || strcmp(c[0], want)) {
		bad(tag, "%d call(s), first '%s', want one '%s'", n, n ? c[0] : "", want);
		return false;
	}
	return true;
}

static void no_call(const char *tag, const char *what)
{
	char c[8][48];
	const int n = calls(c, 8);
	if (n)
		bad(tag, "%s: %d call(s), first '%s'", what, n, c[0]);
}

/* The user's limit: 65..100, missing and refused read as 85, saved, stepped; the watcher
 * uses it (latch at 75000 with limit 75, recovery below 65000); the test file lowers only. */
static void case_limit(void)
{
	char d[PATH_MAX], why[PATH_MAX + 64], p[PATH_MAX];
	int c;
	snprintf(d, sizeof d, "%s%s", g_root, GCLK_DIR_REL);
	wgpf_path(p, sizeof p, d, GCLK_LIMIT_NAME);
	unlink(p);
	if (gclk_limit_load(d, &c, why, sizeof why) != 1 || c != 85)
		bad("limit", "a missing limit read as %d", c);
	const int good[] = { 65, 66, 75, 85, 86, 99, 100 };
	for (unsigned i = 0; i < sizeof good / sizeof good[0]; i++)
		if (gclk_limit_save(d, good[i], why, sizeof why) || gclk_limit_load(d, &c, why, sizeof why) || c != good[i])
			bad("limit", "saved %d, read %d (%s)", good[i], c, why);
	const char *refused[] = { "limit 101\n", "limit 64\n", "limit 150\n", "limit 0\n", "limit -80\n", "limit\n",
				  "limit 75 x\n", "75\n", "Limit 75\n" };
	for (unsigned i = 0; i < sizeof refused / sizeof refused[0]; i++) {
		put(p, refused[i]);
		if (gclk_limit_load(d, &c, why, sizeof why) != -1 || c != 85)
			bad("limit", "'%.12s' read as %d", refused[i], c);
	}
	if (!gclk_limit_save(d, 101, why, sizeof why) || !gclk_limit_save(d, 64, why, sizeof why))
		bad("limit", "101 or 64 saved");
	if (gclk_limit_step(85, 1) != 86 || gclk_limit_step(85, -1) != 84 || gclk_limit_step(65, -1) != 65 ||
	    gclk_limit_step(100, 1) != 100 || gclk_limit_step(99, 1) != 100 || gclk_limit_step(80, 0) != 80)
		bad("limit", "gclk_limit_step");
	unlink(p);
}

static void case_user_limit(void)
{
	struct gclk g;
	char d[PATH_MAX], why[PATH_MAX + 64], hot[PATH_MAX], test[PATH_MAX];
	snprintf(d, sizeof d, "%s%s", g_root, GCLK_DIR_REL);
	wgpf_path(hot, sizeof hot, g_run, GCLK_HOT_NAME);
	wgpf_path(test, sizeof test, g_run, GCLK_HOT_TEST);
	unlink(hot);
	unlink(test);
	choose("fixed 1750\n");
	put(g_temp, "45000\n");
	start(&g);
	if (gclk_hot_mc(&g) != 85000)
		bad("limit", "the default threshold %d", gclk_hot_mc(&g));
	gclk_limit_save(d, 75, why, sizeof why);
	if (gclk_hot_mc(&g) != 75000)
		bad("userlimit", "limit 75 read as threshold %d", gclk_hot_mc(&g));
	gclk_title_start(&g);
	put(g_temp, "74999\n");
	if (gclk_watch(&g) || g.latched)
		bad("userlimit", "limited at 74999 with limit 75");
	put(g_temp, "75000\n");
	if (gclk_watch(&g) != 1 || !g.latched)
		bad("userlimit", "not limited at 75000 with limit 75");
	put(g_temp, "65000\n");
	for (int i = 0; i < GCLK_COOL_READS; i++)
		if (gclk_watch(&g))
			bad("userlimit", "the limit ended at 65000 with limit 75");
	put(g_temp, "64999\n");
	reset_calls();
	for (int i = 0; i < GCLK_COOL_READS; i++)
		gclk_watch(&g);
	if (g.latched)
		bad("userlimit", "still limited after %d reads below 65000", GCLK_COOL_READS);
	/* a limit above 85 raises the threshold (the author's range) */
	gclk_limit_save(d, 95, why, sizeof why);
	if (gclk_hot_mc(&g) != 95000)
		bad("userlimit", "limit 95 read as threshold %d", gclk_hot_mc(&g));
	gclk_limit_save(d, 75, why, sizeof why);
	/* the test file lowers below the user's limit, never above it */
	put(test, "80\n");
	if (gclk_hot_mc(&g) != 75000)
		bad("raise", "a test file of 80 over limit 75: threshold %d", gclk_hot_mc(&g));
	gclk_limit_save(d, 95, why, sizeof why);
	put(test, "90\n");
	if (gclk_hot_mc(&g) != 90000)
		bad("limit", "a test file of 90 under limit 95: threshold %d", gclk_hot_mc(&g));
	gclk_limit_save(d, 75, why, sizeof why);
	put(test, "50\n");
	if (gclk_hot_mc(&g) != 50000)
		bad("limit", "a test file of 50 under limit 75: threshold %d", gclk_hot_mc(&g));
	unlink(test);
	gclk_title_end(&g, "the title ended");
	char p[PATH_MAX];
	wgpf_path(p, sizeof p, d, GCLK_LIMIT_NAME);
	unlink(p);
	unlink(hot);
	put(g_temp, "45000\n");
}

static void case_run(void)
{
	struct gclk g;
	char hot[PATH_MAX], test[PATH_MAX];
	wgpf_path(hot, sizeof hot, g_run, GCLK_HOT_NAME);
	wgpf_path(test, sizeof test, g_run, GCLK_HOT_TEST);

	/* the launcher's start: 1000 with the raised ceiling */
	choose("fixed 1750\n");
	reset_calls();
	start(&g);
	if (!g.managed)
		bad("start", "not managed with a setter");
	if (one_call("start", "1000 1000 ceil=2000") && (g.applied != 1000 || g.last_rc))
		bad("start", "applied %d, exit %d: %s", g.applied, g.last_rc, g.last);

	/* a title's start: the choice, written by the real tool under the raised ceiling */
	reset_calls();
	gclk_title_start(&g);
	if (g.last_rc || g.applied != 1750)
		bad("ceiling", "a title's start: exit %d, applied %d: %s", g.last_rc, g.applied, g.last);
	one_call("start", "1750 1000 ceil=2000");
	/* the watch below 85 C, and at 84999 */
	put(g_temp, "84999\n");
	if (gclk_watch(&g) || g.latched)
		bad("latch", "latched at 84999");
	/* the reap */
	reset_calls();
	gclk_title_end(&g, "the title ended");
	one_call("reap", "1000 1000 ceil=2000");
	if (g.applied != 1000)
		bad("reap", "applied %d after the reap", g.applied);
	/* no watch at 1000 */
	put(g_temp, "90000\n");
	if (gclk_watch(&g) || g.latched)
		bad("latch", "latched at 1000 MHz");

	/* a failed start: 1000 again */
	put(g_temp, "45000\n");
	gclk_title_start(&g);
	reset_calls();
	gclk_title_end(&g, "the title did not start");
	one_call("failstart", "1000 1000 ceil=2000");

	/* the latch at 85000 */
	gclk_title_start(&g);
	put(g_temp, "85000\n");
	reset_calls();
	if (gclk_watch(&g) != 1 || !g.latched)
		bad("latch", "not latched at 85000");
	one_call("latch", "1000 1000 ceil=2000");
	if (access(hot, F_OK))
		bad("latch", "no %s", hot);
	/* the reap at 1000 writes nothing; the next start holds 1000 */
	reset_calls();
	gclk_title_end(&g, "the title ended");
	gclk_title_start(&g);
	no_call("latched", "a start after the latch");
	if (g.applied != 1000)
		bad("latched", "applied %d", g.applied);
	/* a new launcher start keeps it */
	put(g_temp, "45000\n");
	start(&g);
	if (!g.latched)
		bad("keep", "the latch forgotten by a new start");
	reset_calls();
	gclk_title_start(&g);
	no_call("keep", "a start after the launcher's restart");
	unlink(hot);
	gclk_title_end(&g, "the title ended");

	/* the recovery (the 2026-12-18 amendment): limited at 85000; 75000 is not below the point */
	start(&g);
	gclk_title_start(&g);
	put(g_temp, "85000\n");
	if (gclk_watch(&g) != 1 || !g.latched)
		bad("latch", "not limited at 85000 before the recovery");
	put(g_temp, "75000\n");
	for (int i = 0; i < 2 * GCLK_COOL_READS; i++)
		if (gclk_watch(&g) || !g.latched)
			bad("hyster", "the limit ended at 75000 (read %d)", i + 1);
	/* an unreadable read restarts the count */
	put(g_temp, "74999\n");
	for (int i = 0; i < GCLK_COOL_READS - 1; i++)
		gclk_watch(&g);
	put(g_temp, "x\n");
	gclk_watch(&g);
	put(g_temp, "74999\n");
	for (int i = 0; i < GCLK_COOL_READS - 1; i++)
		if (gclk_watch(&g) || !g.latched)
			bad("hold", "an unreadable read did not restart the count (%d)", i + 1);
	put(g_temp, "80000\n");
	gclk_watch(&g);
	/* four cool reads, a warm one, four more: still limited */
	put(g_temp, "74999\n");
	for (int i = 0; i < GCLK_COOL_READS - 1; i++)
		if (gclk_watch(&g) || !g.latched)
			bad("hold", "the limit ended after %d cool read(s)", i + 1);
	put(g_temp, "80000\n");
	gclk_watch(&g);
	put(g_temp, "74999\n");
	for (int i = 0; i < GCLK_COOL_READS - 1; i++)
		if (gclk_watch(&g) || !g.latched)
			bad("hold", "a warm read did not restart the count (%d)", i + 1);
	/* the fifth in a row: the limit ends, the file goes, the title's clock is written back */
	reset_calls();
	if (gclk_watch(&g) != 2 || g.latched)
		bad("back", "the limit did not end after %d cool reads in a row", GCLK_COOL_READS);
	if (!access(hot, F_OK))
		bad("back", "%s kept after the recovery", hot);
	if (one_call("back", "1750 1000 ceil=2000") && g.applied != 1750)
		bad("back", "applied %d after the recovery", g.applied);
	/* the limit again after a recovery */
	put(g_temp, "85000\n");
	if (gclk_watch(&g) != 1 || !g.latched)
		bad("latch", "not limited again at 85000 after a recovery");
	/* with no title: the limit ends, nothing is written; the next start writes the choice */
	gclk_title_end(&g, "the title ended");
	put(g_temp, "60000\n");
	reset_calls();
	for (int i = 0; i < GCLK_COOL_READS; i++)
		gclk_watch(&g);
	if (g.latched)
		bad("hold", "the limit kept with no title after %d cool reads", GCLK_COOL_READS);
	no_call("back", "the recovery with no title");
	gclk_title_start(&g);
	one_call("back", "1750 1000 ceil=2000");
	gclk_title_end(&g, "the title ended");

	/* a launcher restarted while limited, then cool with no title: the file goes, nothing written */
	put(g_temp, "85000\n");
	gclk_title_start(&g);
	gclk_watch(&g);
	start(&g);
	if (!g.latched)
		bad("keep", "the limit forgotten by a restart before the recovery");
	put(g_temp, "60000\n");
	reset_calls();
	for (int i = 0; i < GCLK_COOL_READS; i++)
		gclk_watch(&g);
	if (g.latched || !access(hot, F_OK))
		bad("hold", "the limit kept after a restart and %d cool reads", GCLK_COOL_READS);
	no_call("back", "the recovery after a restart with no title");

	/* the write of 1000 refused while hot: tried again each second until it takes */
	{
		char other[PATH_MAX], cmd[PATH_MAX * 2], good[PATH_MAX];
		snprintf(other, sizeof other, "%s/other", g_work);
		snprintf(cmd, sizeof cmd, "mkdir -p '%s/sys/bus/pci/devices/0000:00:02.0' && echo 0x1234 > "
			 "'%s/sys/bus/pci/devices/0000:00:02.0/vendor' && echo 0x030000 > '%s/sys/bus/pci/devices/0000:00:02.0/class'",
			 other, other, other);
		sh(cmd);
		snprintf(good, sizeof good, "%s", g.sysroot);
		gclk_title_start(&g);
		snprintf(g.sysroot, sizeof g.sysroot, "%s", other);
		put(g_temp, "85000\n");
		gclk_watch(&g);
		if (!g.latched || g.applied != 0)
			bad("retry", "a refused 1000: latched %d, applied %d", g.latched, g.applied);
		snprintf(g.sysroot, sizeof g.sysroot, "%s", good);
		reset_calls();
		gclk_watch(&g);
		if (one_call("retry", "1000 1000 ceil=2000") && g.applied != 1000)
			bad("retry", "applied %d after the second try", g.applied);
		gclk_title_end(&g, "the title ended");
		unlink(hot);
	}
	put(g_temp, "45000\n");

	/* the test threshold: 40 lowers it; 90 cannot raise it; text is ignored */
	start(&g);
	put(test, "40\n");
	gclk_title_start(&g);
	put(g_temp, "41000\n");
	if (gclk_watch(&g) != 1)
		bad("testc", "40 C test threshold: not latched at 41000");
	unlink(hot);
	start(&g);
	put(test, "90\n");
	gclk_title_start(&g);
	put(g_temp, "85000\n");
	if (gclk_watch(&g) != 1)
		bad("raise", "a test file of 90 kept 85000 from latching");
	unlink(hot);
	start(&g);
	put(test, "hot\n");
	if (gclk_hot_mc(&g) != 85000)
		bad("raise", "text in the test file read as %d", gclk_hot_mc(&g));
	unlink(test);
	put(g_temp, "45000\n");

	/* the setter refuses (a tree with no AMD device: the real script's "skipped", exit 2): the
	 * clock unknown, one call, nothing tried again; the next reap tries 1000 once */
	{
		char other[PATH_MAX], cmd[PATH_MAX * 2];
		snprintf(other, sizeof other, "%s/other", g_work);
		snprintf(cmd, sizeof cmd, "mkdir -p '%s/sys/bus/pci/devices/0000:00:02.0' && echo 0x1234 > "
			 "'%s/sys/bus/pci/devices/0000:00:02.0/vendor' && echo 0x030000 > '%s/sys/bus/pci/devices/0000:00:02.0/class'",
			 other, other, other);
		sh(cmd);
		start(&g);
		snprintf(g.sysroot, sizeof g.sysroot, "%s", other);
		reset_calls();
		gclk_title_start(&g);
		if (g.last_rc != 2 || g.applied != 0)
			bad("refused", "a refused write: exit %d, applied %d (%s)", g.last_rc, g.applied, g.last);
		one_call("refused", "1750 1000 ceil=2000");
		reset_calls();
		gclk_title_end(&g, "the title ended");
		one_call("refused", "1000 1000 ceil=2000");
	}

	/* not managed: no setter; ARIEL_GPU_CLOCK=off */
	reset_calls();
	gclk_init(&g, g_root, g_run, "/nonexistent/gpu-clock-set", g_sys);
	gclk_title_start(&g);
	gclk_title_end(&g, "the title ended");
	if (g.managed)
		bad("managed", "managed with no setter");
	no_call("managed", "no setter");
	setenv("ARIEL_GPU_CLOCK", "off", 1);
	start(&g);
	gclk_title_start(&g);
	unsetenv("ARIEL_GPU_CLOCK");
	if (g.managed)
		bad("managed", "managed with ARIEL_GPU_CLOCK=off");
	no_call("managed", "ARIEL_GPU_CLOCK=off");
}

int main(void)
{
	char cmd[PATH_MAX + 16];
	setup();
	case_values();
	case_file();
	case_run();
	case_limit();
	case_user_limit();
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_work);
	if (system(cmd))
		printf("  (could not remove %s)\n", g_work);
	printf("[gpu_clock] %s: %d bad\n", g_bad ? "FAIL" : "PASS", g_bad);
	return g_bad ? 1 : 0;
}
