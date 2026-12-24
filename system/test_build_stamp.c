// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the commit line of ariel-run's log and stop.txt (libs/build_stamp.h; the board
 * only moves forward, docs/DECISIONS.md 2026-12-17, step A), on files of the test's own in a
 * temporary folder. Each judged line is compared whole. The cases with a stamp missing or
 * malformed are the controls: each must print "unknown (...)", never a value. The last case judges
 * ariel-run itself: `./test_build_stamp run LOG` reads the first line of an ariel-run log made by the
 * check (in the dev container no /etc/arielos-commit: the line must say so).
 */
#define _GNU_SOURCE
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "build_stamp.h"

static int g_bad, g_n;

static void check(const char *what, const char *got, const char *want)
{
	g_n++;
	if (!strcmp(got, want)) {
		printf("[ok] stamp: %s\n", what);
		return;
	}
	g_bad++;
	printf("[bad] stamp: %s\n      got:  %s\n      want: %s\n", what, got, want);
}

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

/* `run LOG`: the first line of ariel-run's log, made with no /etc/arielos-commit (the dev container) */
static int run_case(const char *log, const char *prog)
{
	char line[ARIEL_STAMP_LINE + 64] = "", want[ARIEL_STAMP_LINE + 64], abs[PATH_MAX];
	FILE *f = fopen(log, "r");
	if (!f || !fgets(line, sizeof line, f)) {
		printf("[bad] stamp: ariel-run's log %s has no first line\n", log);
		if (f)
			fclose(f);
		return 1;
	}
	fclose(f);
	line[strcspn(line, "\n")] = 0;
	struct stat st;
	if (!stat(ARIEL_STAMP_IMAGE, &st)) {
		printf("[bad] stamp: %s exists here; this case needs a host without it\n", ARIEL_STAMP_IMAGE);
		return 1;
	}
	if (!realpath(prog, abs)) {
		printf("[bad] stamp: %s: no path\n", prog);
		return 1;
	}
	snprintf(want, sizeof want, "[ariel] image unknown (no %s), ariel-run unknown (%.400s)", ARIEL_STAMP_IMAGE, abs);
	check("ariel-run's log, first line: no image stamp and no .ariel-commit beside its tree: unknown, said "
	      "(control: nothing invented)", line, want);
	return g_bad ? 1 : 0;
}

int main(int argc, char **argv)
{
	if (argc == 4 && !strcmp(argv[1], "run"))
		return run_case(argv[2], argv[3]);
	char tmp[] = "/tmp/test_build_stamp_XXXXXX";
	if (!mkdtemp(tmp)) {
		printf("[bad] stamp: a temporary folder\n");
		return 1;
	}
	char img[256], hot[256], sysrun[256], tree[256], exe[300], dep[300], got[ARIEL_STAMP_LINE], want[ARIEL_STAMP_LINE];
	snprintf(img, sizeof img, "%s/arielos-commit", tmp);
	snprintf(hot, sizeof hot, "%s/ariel-hot-commit", tmp);
	snprintf(sysrun, sizeof sysrun, "%s/system/ariel/system/ariel-run", tmp);
	snprintf(tree, sizeof tree, "%s/ariel-lab/src", tmp);
	snprintf(exe, sizeof exe, "%s/system/ariel-run", tree);
	snprintf(dep, sizeof dep, "%s/.ariel-commit", tree);
	char lab[300];
	snprintf(lab, sizeof lab, "%s/ariel-lab", tmp);
	mkdir(lab, 0700);
	mkdir(tree, 0700);

	/* the image's stamp */
	put(img, "phase6-done-12-g0a1b2c3d-dirty\n");
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, sysrun);
	check("the image's ariel-run, its stamp: the image's commit, the program the image's", got,
	      "image phase6-done-12-g0a1b2c3d-dirty, ariel-run the image's");
	put(hot, "abc1234\n");
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, sysrun);
	snprintf(want, sizeof want, "image phase6-done-12-g0a1b2c3d-dirty, ariel-run abc1234 (hot swap, %s)", hot);
	check("the image's ariel-run swapped by ariel hot: the swap's commit", got, want);
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, exe);
	snprintf(want, sizeof want, "image phase6-done-12-g0a1b2c3d-dirty, ariel-run unknown (%s)", exe);
	check("another ariel-run with no .ariel-commit beside its tree: unknown, the hot stamp not taken (control)", got,
	      want);
	put(dep, "def5678 @ 2026-12-17T10:00:00 from PC\n");
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, exe);
	snprintf(want, sizeof want, "image phase6-done-12-g0a1b2c3d-dirty, ariel-run def5678 (%s)", dep);
	check("ariel test's ariel-run: the deployed tree's .ariel-commit, its first word", got, want);

	/* the controls: a stamp missing or malformed is said, never taken */
	unlink(img);
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, sysrun);
	snprintf(want, sizeof want, "image unknown (no %s), ariel-run abc1234 (hot swap, %s)", img, hot);
	check("no image stamp (an older image): unknown (no <path>) (control)", got, want);
	static const struct { const char *text, *what; } bad[] = {
		{ "", "an empty file" }, { "\n", "a newline only" }, { "abc1234 x\n", "two words" },
		{ "abc/def\n", "a slash" }, { "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n", "65 characters" },
		{ "abc\tdef\n", "a tab" } };
	for (unsigned k = 0; k < sizeof bad / sizeof bad[0]; k++) {
		put(img, bad[k].text);
		put(hot, bad[k].text);
		ariel_stamp_line(got, sizeof got, img, hot, sysrun, sysrun);
		snprintf(want, sizeof want, "image unknown (%s: not a commit name), ariel-run unknown (%s: not a commit name)",
			 img, hot);
		char what[160];
		snprintf(what, sizeof what, "stamps holding %s: not a commit name, said (control)", bad[k].what);
		check(what, got, want);
	}
	put(dep, "def5678 x\n");   /* .ariel-commit: its first word is the commit, the rest the time and PC */
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, exe);
	snprintf(want, sizeof want, "image unknown (%s: not a commit name), ariel-run def5678 (%s)", img, dep);
	check("two words in .ariel-commit: its first word taken (the same text refused in the stamps above)", got, want);
	put(img, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n");   /* 64: the longest name */
	unlink(hot);
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, sysrun);
	check("a 64-character name taken, no hot stamp: the image's", got,
	      "image aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa, ariel-run the image's");
	put(img, "0a1b2c3d");   /* no newline */
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, sysrun);
	check("a stamp with no newline taken", got, "image 0a1b2c3d, ariel-run the image's");

	/* the program's own path: /proc/self/exe (this test is not the image's ariel-run) */
	char self[PATH_MAX], tdir[PATH_MAX], tdep[PATH_MAX + 32];
	ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
	self[k > 0 ? k : 0] = 0;
	snprintf(tdir, sizeof tdir, "%s", self);
	for (int i = 0; i < 2 && strrchr(tdir, '/'); i++)
		*strrchr(tdir, '/') = 0;
	snprintf(tdep, sizeof tdep, "%s/.ariel-commit", tdir);
	struct stat st;
	ariel_stamp_line(got, sizeof got, img, hot, sysrun, NULL);
	if (!stat(tdep, &st))
		printf("[note] stamp: %s exists: the /proc/self/exe case not judged\n", tdep);
	else {
		snprintf(want, sizeof want, "image 0a1b2c3d, ariel-run unknown (%.400s)", self);
		check("the program's path read from /proc/self/exe", got, want);
	}

	unlink(img);
	unlink(dep);
	rmdir(tree);
	rmdir(lab);
	rmdir(tmp);
	printf("[%s] test_build_stamp: %d checks, %d bad\n", g_bad ? "bad" : "ok", g_n, g_bad);
	return g_bad ? 1 : 0;
}
