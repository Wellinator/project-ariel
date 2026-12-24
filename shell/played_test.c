/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, the system UI (CPU, no device): launcher/played.h, the record of the last time each
 * title was played and the Home row's order made from it (DESIGN.md "a row of titles with the
 * last played first"; shell/design/home.html "ordered by the last time played (never played
 * last)").
 *
 * Checks: the parse (good lines, a key with spaces after "conf:", malformed lines skipped and
 * counted: no digits, no space, an empty key, a key too long, a time too large, a CRLF line; empty
 * lines not counted; a last line without '\n'; a key twice keeps its later line); the order
 * (recorded titles first in the record's line order, the latest end first; never played in the
 * library's order; ends in the same second and a clock set back still latest first; keys of titles
 * not in the library kept but not shown); the keys
 * (a library title its id, a titles.conf line "conf:<name>", no id: none); save and load on a tree
 * under /tmp (folders made, the text back the same, no .tmp left, a missing file an empty record,
 * a save over a file atomically replaced); the cap (PLAYED_MAX entries, the oldest dropped first,
 * a parse past it keeps the latest); the Home focus after the order changes stays on its title.
 * Controls (each must make a check fail, "seen"): PLAYED_CTL_ASCENDING (the oldest first),
 * PLAYED_CTL_IGNORE (the record not used), PLAYED_CTL_NO_CAP (nothing dropped past the cap, the new
 * entry lost), PLAYED_CTL_LOOSE (a line without its space taken as a key).
 * Exit 0 = all right and every control seen; 3 otherwise.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "launcher/played.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
/* a check under a control: counted in *bad, not as a failure */
#define JUDGE(bad, c, ...) do { if (bad) { if (!(c)) (*(bad))++; } else CHECK(c, __VA_ARGS__); } while (0)

static long long time_of(const struct played *p, const char *key)
{
	const int i = played_find(p, key);
	return i >= 0 ? p->e[i].t : -1;
}

/* the parse; bad: NULL (judged), or the count of checks a control made fail */
static void parse_checks(unsigned ctl, int *bad)
{
	static const char text[] =
		"1700000000 PPSA01234\n"
		"1700000500 conf:Cube with spaces  \n"   /* the name keeps its spaces, the trailing ones too */
		"\n"                                    /* empty: nothing, not counted */
		"garbage\n"                             /* no digits */
		"1700000100\n"                          /* no space */
		"1700000200 \n"                         /* an empty key */
		"-5 PPSA00001\n"                        /* no digits first */
		"99999999999999999999 PPSA00002\n"      /* past PLAYED_TIME_MAX */
		"1700000300 PPSA00003\r\n"              /* CRLF */
		"1699999000 PPSA01234\n"                /* again, an earlier time: the later line kept (time and place) */
		"1700000900 PPSA09999";                 /* no '\n' at the end: counts */
	struct played p;
	played_parse_(&p, text, sizeof text - 1, ctl);
	JUDGE(bad, p.n == 3, "parse: %u entries, expected 3", p.n);
	JUDGE(bad, p.bad == 6, "parse: %u malformed lines counted, expected 6", p.bad);
	JUDGE(bad, time_of(&p, "PPSA01234") == 1699999000LL && played_find(&p, "PPSA01234") == 1,
	      "parse: the key twice keeps the later line (%lld, place %d)", time_of(&p, "PPSA01234"),
	      played_find(&p, "PPSA01234"));
	JUDGE(bad, time_of(&p, "conf:Cube with spaces  ") == 1700000500LL, "parse: a conf name with spaces");
	JUDGE(bad, time_of(&p, "PPSA09999") == 1700000900LL, "parse: the last line without its newline");
	JUDGE(bad, played_find(&p, "garbage") < 0 && played_find(&p, "") < 0, "parse: a malformed line taken as a key");
	/* a key too long: skipped */
	char longl[PLAYED_KEY + 40];
	memset(longl, 'k', sizeof longl);
	memcpy(longl, "12 ", 3);
	played_parse_(&p, longl, sizeof longl, ctl);
	JUDGE(bad, p.n == 0 && p.bad == 1, "parse: a key of %zu bytes taken (%u entries)", sizeof longl - 3, p.n);
}

/* the order over 6 titles; keys of a library (by name) then two titles.conf lines */
static void order_checks(unsigned ctl, int *bad)
{
	const char *keys[6] = { "PPSA00010", "PPSA00020", "", "PPSA00040", "conf:Cube", "conf:Triangle" };
	struct played p = { 0 };
	played_note(&p, "PPSA00040", 1000);     /* ended first */
	played_note(&p, "PPSA00020", 2000);
	played_note(&p, "conf:Cube", 3000);     /* the latest end */
	played_note(&p, "PPSA99999", 5000);     /* not in the library now (a drive pulled): kept, not shown */
	unsigned ord[6];
	played_order_(&p, keys, 6, ord, ctl);
	static const unsigned want[6] = { 4, 1, 3, 0, 2, 5 };
	bool same = true;
	for (unsigned i = 0; i < 6; i++)
		same &= ord[i] == want[i];
	JUDGE(bad, same, "order: %u %u %u %u %u %u, expected 4 1 3 0 2 5", ord[0], ord[1], ord[2], ord[3], ord[4], ord[5]);
	JUDGE(bad, ord[0] == 4, "order: the last played (Cube) not first");
	/* two ends in the same second: the later end first (the review of 2026-12-10) */
	struct played q = { 0 };
	played_note(&q, "conf:Triangle", 700);
	played_note(&q, "PPSA00020", 700);
	played_note(&q, "PPSA00010", 700);
	played_order_(&q, keys, 6, ord, ctl);
	JUDGE(bad, ord[0] == 0 && ord[1] == 1 && ord[2] == 5 && ord[3] == 2 && ord[4] == 3 && ord[5] == 4,
	      "order: ends in one second not latest first (%u %u %u %u %u %u)", ord[0], ord[1], ord[2], ord[3], ord[4],
	      ord[5]);
	played_note(&q, "conf:Triangle", 700);  /* ends again in the same second: first now */
	played_order_(&q, keys, 6, ord, ctl);
	JUDGE(bad, ord[0] == 5 && ord[1] == 0 && ord[2] == 1, "order: a title that ended again in the same second not "
	      "first (%u %u %u)", ord[0], ord[1], ord[2]);
	/* the wall clock set back between two ends: the title that ended last is first all the same */
	played_note(&q, "PPSA00040", 100);
	played_order_(&q, keys, 6, ord, ctl);
	JUDGE(bad, ord[0] == 3 && ord[1] == 5, "order: the clock set back: the last end not first (%u %u)", ord[0],
	      ord[1]);
	struct played e = { 0 };
	played_order_(&e, keys, 6, ord, ctl);
	same = true;
	for (unsigned i = 0; i < 6; i++)
		same &= ord[i] == i;
	JUDGE(bad, same, "order: an empty record is not the library's order");
	/* the Home focus kept on its title when the order changes (launcher.c home_reorder: title, then its new place) */
	played_order_(&p, keys, 6, ord, ctl);
	const unsigned sel = 2, ti = ord[sel];          /* Home's focus on the third card: PPSA00040 */
	played_note(&p, "PPSA00010", 9000);             /* another title ends: first in the row */
	played_order_(&p, keys, 6, ord, ctl);
	const unsigned nsel = played_pos(ord, 6, ti);
	JUDGE(bad, ord[nsel] == ti && ti == 3, "remap: the focus left its title (%u -> %u)", ti, ord[nsel]);
	JUDGE(bad, ord[0] == 0 && played_pos(ord, 6, 0) == 0, "remap: the title that ended is not first");
}

/* the cap */
static void cap_checks(unsigned ctl, int *bad)
{
	struct played p = { 0 };
	char k[32];
	for (unsigned i = 0; i < PLAYED_MAX; i++) {
		snprintf(k, sizeof k, "T%04u", i);
		played_note_(&p, k, 1000 + (long long)((i * 37u) % PLAYED_MAX), ctl);     /* T0000 the oldest (1000) */
	}
	JUDGE(bad, p.n == PLAYED_MAX && !p.dropped, "cap: %u entries at the cap", p.n);
	played_note_(&p, "NEW", 99999, ctl);
	JUDGE(bad, p.n == PLAYED_MAX && p.dropped == 1, "cap: %u entries, %u dropped after one more", p.n, p.dropped);
	JUDGE(bad, played_find(&p, "NEW") >= 0, "cap: the new entry not kept");
	JUDGE(bad, played_find(&p, "T0000") < 0, "cap: the oldest entry not the one dropped");
	played_note_(&p, "T0001", 100000, ctl);         /* an entry there: its time moved, nothing dropped */
	JUDGE(bad, p.dropped == 1 && time_of(&p, "T0001") == 100000, "cap: a known key dropped another");
	/* a file past the cap: the latest PLAYED_MAX kept */
	size_t cap = (PLAYED_MAX + 10) * 32, len = 0;
	char *txt = malloc(cap);
	for (unsigned i = 0; i < PLAYED_MAX + 10; i++)
		len += (size_t)snprintf(txt + len, cap - len, "%u F%04u\n", 5000 + i, i);
	struct played q;
	played_parse_(&q, txt, len, ctl);
	free(txt);
	JUDGE(bad, q.n == PLAYED_MAX && q.dropped == 10 && played_find(&q, "F0009") < 0 && played_find(&q, "F0010") >= 0,
	      "cap: a file past the cap (%u kept, %u dropped)", q.n, q.dropped);
}

static unsigned files_in(const char *dir, const char *suffix)
{
	DIR *d = opendir(dir);
	unsigned n = 0;
	if (!d)
		return 0;
	for (struct dirent *e; (e = readdir(d));) {
		const size_t l = strlen(e->d_name), sl = strlen(suffix);
		n += e->d_name[0] != '.' && l >= sl && !strcmp(e->d_name + l - sl, suffix);
	}
	closedir(d);
	return n;
}

static void file_checks(void)
{
	char root[] = "/tmp/played_test.XXXXXX", path[512], mms[512], note[600];
	CHECK(mkdtemp(root), "mkdtemp");
	played_path(path, sizeof path, root);
	snprintf(mms, sizeof mms, "%s/system_data/priv/mms", root);
	CHECK(!strcmp(path + strlen(root), "/system_data/priv/mms/ariel-played"), "the path: %s", path);
	char rp[64];
	played_path(rp, sizeof rp, "");
	CHECK(!strcmp(rp, "/system_data/priv/mms/ariel-played"), "the path under the root \"/\": %s", rp);
	struct played p;
	CHECK(!played_load(&p, path) && p.n == 0, "a missing file: an empty record");
	played_note(&p, "PPSA01234", 1765400000);
	played_note(&p, "conf:Cube with spaces", 1765400100);
	const int r = played_save(&p, path, false, 0, 0, note, sizeof note);
	CHECK(!r, "save: %s", note);
	struct stat sb;
	CHECK(!stat(mms, &sb) && S_ISDIR(sb.st_mode), "save: the folders made");
	CHECK(files_in(mms, ".tmp") == 0, "save: a .tmp left");
	FILE *f = fopen(path, "r");
	char buf[256] = "";
	const size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
	if (f)
		fclose(f);
	buf[n] = 0;
	CHECK(!strcmp(buf, "1765400000 PPSA01234\n1765400100 conf:Cube with spaces\n"), "save: the text \"%s\"", buf);
	struct played q;
	CHECK(!played_load(&q, path) && q.n == 2 && q.bad == 0 && time_of(&q, "conf:Cube with spaces") == 1765400100,
	      "load: the record back (%u entries, %u bad)", q.n, q.bad);
	/* a save over the file: replaced whole (rename), its inode new, no .tmp */
	struct stat s0, s1;
	stat(path, &s0);
	played_note(&q, "PPSA05678", 1765400200);
	CHECK(!played_save(&q, path, false, 0, 0, note, sizeof note), "save again: %s", note);
	stat(path, &s1);
	CHECK(s0.st_ino != s1.st_ino, "save again: the file written in place, not renamed over");
	CHECK(files_in(mms, ".tmp") == 0, "save again: a .tmp left");
	CHECK(!played_load(&p, path) && p.n == 3, "load again: %u entries", p.n);
	/* a save that cannot write (its folder a file): refused, nothing left */
	char bad[600];
	snprintf(bad, sizeof bad, "%s/blocked", root);
	FILE *b = fopen(bad, "w");
	if (b)
		fclose(b);
	snprintf(bad, sizeof bad, "%s/blocked/system_data/priv/mms/ariel-played", root);
	CHECK(played_save(&q, bad, false, 0, 0, note, sizeof note) == -1, "save under a file: not refused");
	/* a file larger than the reader's buffer (only by hand): cut at its last whole line, the cut counted */
	{
		char big[4200];
		snprintf(big, sizeof big, "%s/big", root);
		FILE *f = fopen(big, "wb");
		unsigned lines = 0;
		long size = 0;
		while (f && size < (long)PLAYED_MAX * (PLAYED_KEY + 24) * 2 + 4000) {
			size += fprintf(f, "%u B%010u-%0120u\n", 1000 + lines, lines, 0u);
			lines++;
		}
		if (f)
			fclose(f);
		struct played c;
		CHECK(!played_load(&c, big) && c.cut > 0 && c.bad == 0 && c.n == PLAYED_MAX,
		      "load a file past the buffer: cut %zu, %u malformed, %u entries", c.cut, c.bad, c.n);
		char last[32];
		snprintf(last, sizeof last, "B%010u-", lines - 1);
		CHECK(c.n && strncmp(c.e[c.n - 1].key, last, strlen(last)), "load a file past the buffer: its cut tail read");
		unlink(big);
	}
	printf("[ok] save refused: %s\n", note);
	/* clean up */
	unlink(path);
	rmdir(mms);
	snprintf(mms, sizeof mms, "%s/system_data/priv", root);
	rmdir(mms);
	snprintf(mms, sizeof mms, "%s/system_data", root);
	rmdir(mms);
	snprintf(bad, sizeof bad, "%s/blocked", root);
	unlink(bad);
	CHECK(!rmdir(root), "the test's folder left with files in it");
}

static void key_checks(void)
{
	char k[PLAYED_KEY];
	CHECK(played_key(true, "PPSA01234", "Some Game", k, sizeof k) && !strcmp(k, "PPSA01234"), "key: a library title");
	CHECK(played_key(false, "", "Cube with spaces", k, sizeof k) && !strcmp(k, "conf:Cube with spaces"),
	      "key: a titles.conf line");
	CHECK(!played_key(true, "", "No id", k, sizeof k) && !k[0], "key: a library title without an id");
}

static void control(const char *name, unsigned ctl, void (*fn)(unsigned, int *))
{
	int bad = 0;
	fn(ctl, &bad);
	CHECK(bad > 0, "control %s: NOT seen", name);
	if (bad > 0)
		printf("[ok] control %s: seen (%d checks failed)\n", name, bad);
}

int main(void)
{
	parse_checks(0, NULL);
	order_checks(0, NULL);
	cap_checks(0, NULL);
	key_checks();
	file_checks();
	control("PLAYED_CTL_ASCENDING", PLAYED_CTL_ASCENDING, order_checks);
	control("PLAYED_CTL_IGNORE", PLAYED_CTL_IGNORE, order_checks);
	control("PLAYED_CTL_NO_CAP", PLAYED_CTL_NO_CAP, cap_checks);
	control("PLAYED_CTL_LOOSE", PLAYED_CTL_LOOSE, parse_checks);
	control("PLAYED_CTL_BY_TIME", PLAYED_CTL_BY_TIME, order_checks);
	printf("%s played_test: %d checks, %d failed\n", fails ? "[FAIL]" : "[ok]", checks, fails);
	return fails ? 3 : 0;
}
