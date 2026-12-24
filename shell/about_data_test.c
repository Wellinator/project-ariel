/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > System's About data read from the image (launcher/about.h; sdk/PROPOSAL-about-data.md
 * step 2), CPU only, on fake roots under /tmp (the image's files: etc/arielos-version, etc/arielos-commit,
 * usr/share/arielos/about/projects).
 *
 *   ./shell/about_data_test            (make -C shell check, with the controls below)
 *
 * Checks, each with a key (the controls name the key that must fail):
 *   version    "<version> (<commit>)" from both files; the version alone, the commit alone, "" with neither; a
 *              line end (CR LF) and trailing spaces dropped
 *   paren      a 64-character commit: "…", its LAST 50 bytes and ")" (63 bytes, the parentheses whole; a describe
 *              name keeps its -g<hash>-dirty); the commit alone: "…" and its last 60; two-byte characters: the kept
 *              end starts at a character; a 53-character one exactly 63 bytes, whole; a 60-byte version leaves no
 *              room: the version alone
 *   sample     sample false; repo "github.com/Wellinator/project-ariel"
 *   contrib    the contributors: one, "Wellinator" with the role "Creator" (ABOUT_DATA_CONTRIBUTORS, the author's
 *              answer of 2026-12-22), the same on every read
 *   list       three lines read in order, each field as written (a CR LF line end dropped)
 *   missing    no list file: no entries, one log line
 *   empty      an empty list: no entries, no log line
 *   cap        65 well-formed lines: 64 entries (the 64th the file's 64th), one log line saying 65 and 1 cut
 *   malformed  two fields, four fields, an empty name, an empty licence, a relative path, an empty line: each
 *              skipped with one log line, the well-formed lines around them read
 *   nul        a line with a NUL byte inside: skipped with one log line, its neighbours read
 *   licence    Buildroot's strings from the step-1 build's legal-info/manifest.csv (util-linux 2.40.4, 148 bytes;
 *              glibc; e2fsprogs) cut after the last whole ", " item that fits 31 bytes with "…": "GPL-2.0+,
 *              BSD-4-Clause…", "GPL-2.0+ (programs)…", "GPL-2.0…"; 31 bytes kept whole; 32 bytes cut; an item
 *              ending at 28 bytes kept (31 with "…"), one ending at 29 not
 *   one-item   a single item over 28 bytes cut to 28 + "…"; one of two-byte characters cut at a character's start
 *   utf8       a name of two-byte characters over 63 bytes cut at a character's start (62 bytes); a path "/x" and two-byte characters the same (254 bytes)
 *
 * Controls (built from this file with -DABOUT_DATA_CTL=<n>, launcher/about.h): 1 the licence cut at a byte, not an item
 * (licence); 2 no ellipsis (licence); 4 the 64 cap removed (cap); 8 sample left true (sample); 16 name and path cut
 * at a byte (utf8); 32 the joined version cut as a whole, ")" lost (paren); 64 a NUL inside a line not refused (nul);
 * 128 an item ending exactly at the room taken as not fitting, `<` for `<=` (licence); 256 the contributors' roles
 * not copied (contrib); 512 a read appending to the contributors already there, ncontrib kept across the reset (the
 * "read twice" check, contrib); 1024 the contributors' names not copied (contrib). `make check` requires each to exit 1
 * with its key failing.
 *
 * Exit: 0 every check passes, 1 otherwise.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "launcher/about.h"

static int fails;
static void expect(bool ok, const char *key, const char *what)
{
	printf("%s %s: %s\n", ok ? "[ok]  " : "[FAIL]", key, what);
	fails += !ok;
}

static char root[64];

static void put(const char *rel, const char *text)
{
	char p[256];
	snprintf(p, sizeof p, "%s/%s", root, rel);
	if (!text) {
		unlink(p);
		return;
	}
	FILE *f = fopen(p, "w");
	if (!f) {
		perror(p);
		exit(1);
	}
	fputs(text, f);
	fclose(f);
}

/* the same with n bytes (a NUL inside) */
static void put_bytes(const char *rel, const char *bytes, size_t n)
{
	char p[256];
	snprintf(p, sizeof p, "%s/%s", root, rel);
	FILE *f = fopen(p, "w");
	if (!f || fwrite(bytes, 1, n, f) != n) {
		perror(p);
		exit(1);
	}
	fclose(f);
}

/* read the root, the log's lines counted and kept */
static struct about_data D;
static char logtext[4096];
static unsigned read_root(void)
{
	FILE *log = tmpfile();
	if (!log) {
		perror("tmpfile");
		exit(1);
	}
	about_data_read_at(&D, root, log);
	rewind(log);
	size_t n = fread(logtext, 1, sizeof logtext - 1, log);
	logtext[n] = 0;
	fclose(log);
	unsigned lines = 0;
	for (size_t i = 0; i < n; i++)
		if (logtext[i] == '\n') {
			lines++;
			logtext[i] = i + 1 < n ? ' ' : 0;       /* one line in the test's own output */
		}
	return lines;
}

/* the licence cut alone: one list line with that licence */
static const char *licence_of(const char *lic)
{
	char line[1024];
	snprintf(line, sizeof line, "x 1.0\t%s\t/usr/share/licenses/x/COPYING\n", lic);
	put(ABOUT_DATA_LIST, line);
	read_root();
	return D.nproj == 1 ? D.proj[0].licence : "(no entry)";
}

static bool utf8_whole(const char *s)
{
	size_t n = strlen(s);
	/* no lead byte at the end without its continuation: the last character is complete */
	size_t i = n;
	while (i > 0 && ((unsigned char)s[i - 1] & 0xc0) == 0x80)
		i--;
	if (i == 0)
		return n == 0;
	unsigned char lead = (unsigned char)s[i - 1];
	size_t want = lead < 0x80 ? 0 : lead >= 0xf0 ? 3 : lead >= 0xe0 ? 2 : lead >= 0xc0 ? 1 : 99;
	return n - i == want;
}

int main(void)
{
	snprintf(root, sizeof root, "/tmp/about_data_test.XXXXXX");
	if (!mkdtemp(root)) {
		perror("mkdtemp");
		return 1;
	}
	char p[256];
	snprintf(p, sizeof p, "%s/etc", root);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/usr", root);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/usr/share", root);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/usr/share/arielos", root);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/usr/share/arielos/about", root);
	mkdir(p, 0755);
	char what[512];

	/* version */
	put("etc/arielos-version", "0.4-dev\n");
	put("etc/arielos-commit", "phase4-done-1956-g1a2b3c4d-dirty\n");
	read_root();
	snprintf(what, sizeof what, "both: \"%s\"", D.version);
	expect(!strcmp(D.version, "0.4-dev (phase4-done-1956-g1a2b3c4d-dirty)"), "version", what);
	put("etc/arielos-commit", NULL);
	read_root();
	snprintf(what, sizeof what, "the version alone: \"%s\"", D.version);
	expect(!strcmp(D.version, "0.4-dev"), "version", what);
	put("etc/arielos-version", "");
	put("etc/arielos-commit", "1a2b3c4d  \r\n");
	read_root();
	snprintf(what, sizeof what, "the commit alone (empty version file, CR LF and spaces): \"%s\"", D.version);
	expect(!strcmp(D.version, "1a2b3c4d"), "version", what);
	put("etc/arielos-version", NULL);
	put("etc/arielos-commit", NULL);
	read_root();
	snprintf(what, sizeof what, "neither: \"%s\"", D.version);
	expect(!strcmp(D.version, ""), "version", what);
	put("etc/arielos-version", "0.4-dev\n");
	put("etc/arielos-commit", "c234567890123456789012345678901234567890123456789012345678901234\n");
	read_root();
	{       /* paren: 7 + 3 + 64 bytes > 63: "…" (3), the commit's last 50 bytes, ")" whole: 63 bytes */
		static const char c64[] = "c234567890123456789012345678901234567890123456789012345678901234";
		char want[ABOUT_VERSION_MAX + 8];
		snprintf(want, sizeof want, "0.4-dev (" ABOUT_DATA_ELLIPSIS "%s)", c64 + 64 - 50);
		snprintf(what, sizeof what, "a 64-character commit: %zu bytes, \"%s\", want \"%s\"", strlen(D.version),
		         D.version, want);
		expect(!strcmp(D.version, want) && strlen(D.version) == ABOUT_VERSION_MAX - 1, "paren", what);
		put("etc/arielos-commit", "a-very-long-tag-name-for-a-test-phase4-done-1962-g2a3b4c5d-dirty\n");  /* 64 */
		read_root();
		snprintf(what, sizeof what, "a 64-character describe name: \"%s\" (the hash and -dirty kept)", D.version);
		expect(!strcmp(D.version, "0.4-dev (" ABOUT_DATA_ELLIPSIS
		                          "g-name-for-a-test-phase4-done-1962-g2a3b4c5d-dirty)"), "paren", what);
		put("etc/arielos-version", NULL);
		put("etc/arielos-commit", "c234567890123456789012345678901234567890123456789012345678901234\n");
		read_root();
		snprintf(what, sizeof what, "the 64-character commit alone: \"%s\"", D.version);
		expect(strlen(D.version) == ABOUT_VERSION_MAX - 1 && !strncmp(D.version, ABOUT_DATA_ELLIPSIS, 3) &&
		       !strcmp(D.version + 3, c64 + 4), "paren", what);
		put("etc/arielos-version", "0.4-de\n");         /* two-byte characters: the kept end starts at a character */
		{
			char cu[80] = "x";
			for (int k = 0; k < 31; k++)
				strcat(cu, "\xc3\xa9");
			strcat(cu, "\n");
			put("etc/arielos-commit", cu);
		}
		read_root();
		snprintf(what, sizeof what, "two-byte characters: %zu bytes, \"%s\"", strlen(D.version), D.version);
		{       /* x and 31 two-byte characters (63 bytes); 51 bytes of room after "…": from a character, 25 kept */
			char want[80] = "0.4-de (" ABOUT_DATA_ELLIPSIS;
			for (int k = 0; k < 25; k++)
				strcat(want, "\xc3\xa9");
			strcat(want, ")");
			expect(!strcmp(D.version, want) && strlen(D.version) == 62, "paren", what);
		}
		put("etc/arielos-version", "0.4-dev\n");
		put("etc/arielos-commit", "c234567890123456789012345678901234567890123456789012345678901234\n");
		put("etc/arielos-version", "vvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvv\n");       /* 60 bytes */
		read_root();
		snprintf(what, sizeof what, "a 60-byte version and a 64-character commit (no room for the commit): \"%s\"",
		         D.version);
		expect(!strcmp(D.version, "vvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvv"), "paren", what);
		put("etc/arielos-version", "0.4-dev\n");
		put("etc/arielos-commit", "c2345678901234567890123456789012345678901234567890123\n");    /* 7 + 3 + 53 = 63 */
		read_root();
		snprintf(what, sizeof what, "a 53-character commit, exactly 63 bytes: \"%s\"", D.version);
		expect(!strcmp(D.version, "0.4-dev (c2345678901234567890123456789012345678901234567890123)"), "paren", what);
	}
	put("etc/arielos-commit", "1a2b3c4d\n");

	/* sample and the constants */
	put(ABOUT_DATA_LIST, "");
	read_root();
	snprintf(what, sizeof what, "sample %d, repo \"%s\"", D.sample, D.repo);
	expect(!D.sample && !strcmp(D.repo, "github.com/Wellinator/project-ariel"), "sample", what);
	snprintf(what, sizeof what, "%u contributor(s), the first \"%s\" role \"%s\"", D.ncontrib,
	         D.ncontrib ? D.contrib[0].name : "", D.ncontrib ? D.contrib[0].role : "");
	expect(D.ncontrib == 1 && !strcmp(D.contrib[0].name, "Wellinator") && !strcmp(D.contrib[0].role, "Creator"),
	       "contrib", what);
	read_root();            /* read again: the same list, not appended to */
	snprintf(what, sizeof what, "read twice: %u contributor(s)", D.ncontrib);
	expect(D.ncontrib == 1 && !strcmp(D.contrib[0].name, "Wellinator") && !strcmp(D.contrib[0].role, "Creator"),
	       "contrib", what);

	/* list */
	put(ABOUT_DATA_LIST, "Ariel\tMIT\t/usr/share/licenses/ariel/LICENSE\n"
	                "busybox 1.37.0\tGPL-2.0, bzip2-1.0.6\t/usr/share/licenses/busybox/LICENSES.txt\n"
	                "linux 6.18.62\tGPL-2.0\t/usr/share/licenses/linux/COPYING\r\n");
	unsigned ll = read_root();
	snprintf(what, sizeof what, "%u entries, %u log lines: %s | %s | %s", D.nproj, ll, D.proj[0].name,
	         D.proj[1].licence, D.proj[2].path);
	expect(D.nproj == 3 && ll == 0 && !strcmp(D.proj[0].name, "Ariel") && !strcmp(D.proj[0].licence, "MIT") &&
	       !strcmp(D.proj[0].path, "/usr/share/licenses/ariel/LICENSE") && !strcmp(D.proj[1].name, "busybox 1.37.0") &&
	       !strcmp(D.proj[1].licence, "GPL-2.0, bzip2-1.0.6") &&
	       !strcmp(D.proj[1].path, "/usr/share/licenses/busybox/LICENSES.txt") &&
	       !strcmp(D.proj[2].name, "linux 6.18.62") && !strcmp(D.proj[2].path, "/usr/share/licenses/linux/COPYING"),
	       "list", what);

	/* missing */
	put(ABOUT_DATA_LIST, NULL);
	ll = read_root();
	snprintf(what, sizeof what, "%u entries, %u log lines (%s)", D.nproj, ll, logtext);
	expect(D.nproj == 0 && ll == 1 && strstr(logtext, "[about] "), "missing", what);

	/* empty */
	put(ABOUT_DATA_LIST, "");
	ll = read_root();
	snprintf(what, sizeof what, "%u entries, %u log lines", D.nproj, ll);
	expect(D.nproj == 0 && ll == 0, "empty", what);

	/* cap */
	{
		static char big[65 * 80];
		size_t o = 0;
		for (unsigned k = 1; k <= 65; k++)
			o += (size_t)snprintf(big + o, sizeof big - o, "pkg%u 1.0\tMIT\t/usr/share/licenses/pkg%u/COPYING\n", k, k);
		put(ABOUT_DATA_LIST, big);
		ll = read_root();
		snprintf(what, sizeof what, "65 lines: %u entries, the last \"%s\", %u log lines (%s)", D.nproj,
		         D.nproj ? D.proj[D.nproj < ABOUT_PROJECTS_MAX ? D.nproj - 1 : ABOUT_PROJECTS_MAX - 1].name : "",
		         ll, logtext);
		expect(D.nproj == ABOUT_PROJECTS_MAX && !strcmp(D.proj[63].name, "pkg64 1.0") && ll == 1 &&
		       strstr(logtext, "65 entries") && strstr(logtext, "1 cut"), "cap", what);
	}

	/* malformed */
	put(ABOUT_DATA_LIST, "good1\tMIT\t/a\n"
	                "two\tfields\n"
	                "four\tf\t/p\textra\n"
	                "\tMIT\t/noname\n"
	                "nolicence\t\t/p\n"
	                "relative\tMIT\tusr/share/licenses/x\n"
	                "\n"
	                "good2\tGPL-2.0\t/b\n");
	ll = read_root();
	snprintf(what, sizeof what, "%u entries (%s, %s), %u log lines", D.nproj, D.proj[0].name, D.proj[1].name, ll);
	expect(D.nproj == 2 && !strcmp(D.proj[0].name, "good1") && !strcmp(D.proj[1].name, "good2") &&
	       !strcmp(D.proj[1].path, "/b") && ll == 6, "malformed", what);

	/* nul: a NUL byte inside a line (after a well-formed start): skipped, one log line */
	{
		static const char nul[] = "good1\tMIT\t/a\nnul\tMIT\t/p\0junk\ngood2\tGPL-2.0\t/b\n";
		put_bytes(ABOUT_DATA_LIST, nul, sizeof nul - 1);
		ll = read_root();
		snprintf(what, sizeof what, "%u entries (%s, %s), %u log lines", D.nproj, D.proj[0].name, D.proj[1].name, ll);
		expect(D.nproj == 2 && !strcmp(D.proj[0].name, "good1") && !strcmp(D.proj[1].name, "good2") && ll == 1, "nul",
		       what);
	}

	/* licence: Buildroot's strings (the step-1 build's legal-info/manifest.csv, LICENSE column) */
	{
		static const char *const lic[][2] = {
			{ "GPL-2.0+, BSD-4-Clause, LGPL-2.1+ (libblkid, libfdisk, libmount), BSD-3-Clause (libuuid), "
			  "BSD-2-Clause (xxhash), ISC (rfkill), MIT (hardlink, flock)", "GPL-2.0+, BSD-4-Clause" ABOUT_DATA_ELLIPSIS },
			{ "GPL-2.0+ (programs), LGPL-2.1+, BSD-3-Clause, MIT (library)", "GPL-2.0+ (programs)" ABOUT_DATA_ELLIPSIS },
			{ "GPL-2.0, MIT-like with advertising clause (libss and libet)", "GPL-2.0" ABOUT_DATA_ELLIPSIS },
			{ "GPL-2.0, bzip2-1.0.6", "GPL-2.0, bzip2-1.0.6" },
			{ "AAAAAAAAAA, BBBBBBBBBB, CCCCCCC", "AAAAAAAAAA, BBBBBBBBBB, CCCCCCC" },       /* 31 bytes: whole */
			{ "AAAAAAAAAA, BBBBBBBBBB, CCCCCCCC", "AAAAAAAAAA, BBBBBBBBBB" ABOUT_DATA_ELLIPSIS }, /* 32: cut */
			/* an item ending at 28 bytes: with "…" exactly 31, kept; its neighbour ending at 29 does not fit */
			{ "AAAAAAAAAA, BBBBBBBBBBBBBBBB, CCCCC", "AAAAAAAAAA, BBBBBBBBBBBBBBBB" ABOUT_DATA_ELLIPSIS },
			{ "AAAAAAAAAA, BBBBBBBBBBBBBBBBB, CCCCC", "AAAAAAAAAA" ABOUT_DATA_ELLIPSIS },
		};
		for (unsigned i = 0; i < sizeof lic / sizeof lic[0]; i++) {
			const char *got = licence_of(lic[i][0]);
			snprintf(what, sizeof what, "%zu bytes -> \"%s\" (%zu bytes), want \"%s\"", strlen(lic[i][0]), got,
			         strlen(got), lic[i][1]);
			expect(!strcmp(got, lic[i][1]) && strlen(got) <= ABOUT_LICENCE_MAX - 1, "licence", what);
		}
		snprintf(what, sizeof what, "util-linux's string is %zu bytes", strlen(lic[0][0]));
		expect(strlen(lic[0][0]) == 148, "licence", what);
	}

	/* one-item */
	{
		const char *got = licence_of("LicenseRef-AVeryLongSingleItemNameWithoutCommas");
		snprintf(what, sizeof what, "\"%s\" (%zu bytes)", got, strlen(got));
		expect(!strcmp(got, "LicenseRef-AVeryLongSingleIt" ABOUT_DATA_ELLIPSIS) && strlen(got) == 31, "one-item", what);
		char two[64] = "x";
		for (int k = 0; k < 20; k++)
			strcat(two, "\xc3\xa9");        /* U+00E9, two bytes */
		got = licence_of(two);
		snprintf(what, sizeof what, "x and 20 two-byte characters: %zu bytes, whole characters %d", strlen(got),
		         utf8_whole(got));
		expect(strlen(got) == 27 + 3 && utf8_whole(got) && !strcmp(got + 27, ABOUT_DATA_ELLIPSIS) &&
		       !strncmp(got, two, 27), "one-item", what);
	}

	/* utf8: name and path */
	{
		char name[128] = "", path[400] = "/x";
		for (int k = 0; k < 40; k++)
			strcat(name, "\xc3\xa9");
		for (int k = 0; k < 150; k++)
			strcat(path, "\xc3\xa9");
		char line[600];
		snprintf(line, sizeof line, "%s\tMIT\t%s\n", name, path);
		put(ABOUT_DATA_LIST, line);
		read_root();
		snprintf(what, sizeof what, "name %zu bytes (whole %d), path %zu bytes (whole %d)", strlen(D.proj[0].name),
		         utf8_whole(D.proj[0].name), strlen(D.proj[0].path), utf8_whole(D.proj[0].path));
		expect(D.nproj == 1 && strlen(D.proj[0].name) == 62 && utf8_whole(D.proj[0].name) &&
		       strlen(D.proj[0].path) == 254 && utf8_whole(D.proj[0].path), "utf8", what);
	}

	put(ABOUT_DATA_LIST, NULL);
	put("etc/arielos-version", NULL);
	put("etc/arielos-commit", NULL);
	const char *dirs[] = { "usr/share/arielos/about", "usr/share/arielos", "usr/share", "usr", "etc", "" };
	for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
		snprintf(p, sizeof p, "%s/%s", root, dirs[i]);
		rmdir(p);
	}
	printf("about_data_test: %s (ABOUT_DATA_CTL %u)\n", fails ? "FAILED" : "all pass", (unsigned)ABOUT_DATA_CTL);
	return fails ? 1 : 0;
}
