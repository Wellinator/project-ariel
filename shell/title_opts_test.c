/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, the system UI (CPU, no device): launcher/title_options.h, the per-title options the user chooses (the
 * frame-rate cap, sdk/PROPOSAL-frame-rate-cap.md 2A, 3A; "Checks" 7), on files under /tmp.
 *
 * Checks: a missing file reads as every cap 0 and a first set makes the file and its folders; the round trip (set,
 * then a fresh load reads the same); lines of other options and lines this launcher does not know kept as they are
 * on a rewrite, two lines of one title and option the later counting and one left after a set; values not exactly
 * 0, 1 or 2 read as 0, a set above 2 stored as 0; ids NULL, "" or with a space give 0 and are not stored; the safe
 * write (the file replaced by a rename, no .tmp left, a .tmp that cannot be made leaves the file as it was and
 * says so; memory only with no root); the publish into the status page's rate_cap (and a value above 2 as 0); the
 * game = command (cap 1 and 2 put "--flip-rate-cap N" before the folder, 0 nothing, a titles.conf line nothing even
 * with a value stored under its name, an empty command refused, any number of words); check 7's launcher side (the status page's
 * layout: rate_cap right after the records, the reader refuses a block whose size word is another layout's).
 * Controls: each mutation of the header run once by hand and reverted (the step's report lists them).
 * Exit 0 = all right; 3 otherwise.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "launcher/title_options.h"
#include "launcher/title.h"     /* title_argv: the launcher's split of the command */

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

#define WORDS 16                /* the checks' tables */
static char g_root[256];
static struct title_opts g_o, g_o2;

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "wb");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static char *get(const char *path)
{
	static char buf[TOPTS_CAP + 1];
	FILE *f = fopen(path, "rb");
	size_t n = f ? fread(buf, 1, TOPTS_CAP, f) : 0;
	if (f)
		fclose(f);
	buf[n] = 0;
	return f ? buf : NULL;
}

static void file_checks(void)
{
	char note[8192], path[512], tmp[600];
	snprintf(g_root, sizeof g_root, "/tmp/title_opts_test.%d", (int)getpid());
	mkdir(g_root, 0755);
	title_opts_path(path, sizeof path, g_root);
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	/* a missing file: every cap 0 */
	CHECK(title_opts_load(&g_o, g_root, false, 0, 0, note, sizeof note) == 0 && g_o.disk, "load, missing: %s", note);
	CHECK(title_opts_rate_cap(&g_o, "PPSA01234") == 0, "missing file: cap 0");
	/* the round trip: the folders made, the file written, a fresh load reads it */
	CHECK(title_opts_set_rate_cap(&g_o, "PPSA01234", 1, note, sizeof note) == 0, "set 1: %s", note);
	CHECK(title_opts_set_rate_cap(&g_o, "PPSA05678", 2, note, sizeof note) == 0, "set 2: %s", note);
	CHECK(title_opts_load(&g_o2, g_root, false, 0, 0, note, sizeof note) == 0, "reload: %s", note);
	CHECK(title_opts_rate_cap(&g_o2, "PPSA01234") == 1 && title_opts_rate_cap(&g_o2, "PPSA05678") == 2 &&
	      title_opts_rate_cap(&g_o2, "PPSA00000") == 0, "round trip: %u %u %u", title_opts_rate_cap(&g_o2, "PPSA01234"),
	      title_opts_rate_cap(&g_o2, "PPSA05678"), title_opts_rate_cap(&g_o2, "PPSA00000"));
	const char *t = get(path);
	CHECK(t && !strcmp(t, "PPSA01234 flip_rate_cap 1\nPPSA05678 flip_rate_cap 2\n"), "the file's text: [%s]",
	      t ? t : "(none)");
	CHECK(access(tmp, F_OK) != 0, "no .tmp left after a save");
	/* other options and unknown lines kept; two lines of one title: the later counts, a set leaves one */
	put(path, "PPSA00001 cu_choice 3\n"
	          "# a line this launcher does not know\n"
	          "PPSA01234 flip_rate_cap 1\n"
	          "PPSA00009\n"
	          "PPSA01234 flip_rate_cap 2\n"
	          "PPSA00002 flip_rate_cap 3\n"
	          "PPSA00003 flip_rate_cap 12\n"
	          "PPSA00004 flip_rate_cap -1\n"
	          "PPSA00005 flip_rate_cap 1 \n"
	          "PPSA00006 flip_rate_cap \n"
	          "PPSA00007  flip_rate_cap 1\n"
	          "PPSA00008 flip_rate_cap 2");                 /* the last line without its '\n' */
	CHECK(title_opts_load(&g_o, g_root, false, 0, 0, note, sizeof note) == 0, "load, mixed: %s", note);
	CHECK(title_opts_rate_cap(&g_o, "PPSA01234") == 2, "two lines: the later counts (%u)",
	      title_opts_rate_cap(&g_o, "PPSA01234"));
	unsigned bad = 0;
	static const char *const outside[] = { "PPSA00002", "PPSA00003", "PPSA00004", "PPSA00005", "PPSA00006",
	                                       "PPSA00007", "PPSA00001", "PPSA00009" };
	for (unsigned i = 0; i < sizeof outside / sizeof outside[0]; i++)
		bad += title_opts_rate_cap(&g_o, outside[i]) != 0;
	CHECK(bad == 0, "values not exactly 0..2 (3, 12, -1, a trailing space, none, two spaces, another option, no "
	      "option): %u read as other than 0", bad);
	CHECK(title_opts_rate_cap(&g_o, "PPSA00008") == 2, "the last line without its newline: 2");
	struct stat s0, s1;
	stat(path, &s0);
	CHECK(title_opts_set_rate_cap(&g_o, "PPSA01234", 0, note, sizeof note) == 0, "set 0: %s", note);
	stat(path, &s1);
	t = get(path);
	CHECK(t && !strcmp(t, "PPSA00001 cu_choice 3\n"
	                      "# a line this launcher does not know\n"
	                      "PPSA01234 flip_rate_cap 0\n"
	                      "PPSA00009\n"
	                      "PPSA00002 flip_rate_cap 3\n"
	                      "PPSA00003 flip_rate_cap 12\n"
	                      "PPSA00004 flip_rate_cap -1\n"
	                      "PPSA00005 flip_rate_cap 1 \n"
	                      "PPSA00006 flip_rate_cap \n"
	                      "PPSA00007  flip_rate_cap 1\n"
	                      "PPSA00008 flip_rate_cap 2\n"),
	      "a rewrite keeps every other line, one line for the title set: [%s]", t ? t : "(none)");
	CHECK(s0.st_ino != s1.st_ino, "the file replaced by a rename (a new inode), not written in place");
	/* a set above 2: stored as 0 */
	CHECK(title_opts_set_rate_cap(&g_o, "PPSA05678", 7, note, sizeof note) == 0 &&
	      title_opts_rate_cap(&g_o, "PPSA05678") == 0, "set 7: read as 0");
	t = get(path);
	CHECK(t && strstr(t, "PPSA05678 flip_rate_cap 0\n"), "set 7: written as 0 in the file");
	/* ids */
	CHECK(title_opts_rate_cap(&g_o, NULL) == 0 && title_opts_rate_cap(&g_o, "") == 0, "no id: 0");
	const size_t len = g_o.len;
	CHECK(title_opts_set_rate_cap(&g_o, "", 1, note, sizeof note) < 0 &&
	      title_opts_set_rate_cap(&g_o, "PPSA 1", 1, note, sizeof note) < 0 && g_o.len == len,
	      "ids \"\" and with a space: not stored");
	/* the safe write: a .tmp that cannot be made (a folder in its place) leaves the file as it was */
	t = get(path);
	char *before = t ? strdup(t) : NULL;
	mkdir(tmp, 0755);
	CHECK(title_opts_set_rate_cap(&g_o, "PPSA01234", 2, note, sizeof note) < 0 && strstr(note, ".tmp"),
	      "a .tmp that cannot be made: refused (%s)", note);
	t = get(path);
	CHECK(t && before && !strcmp(t, before), "a failed save leaves the file as it was");
	CHECK(title_opts_rate_cap(&g_o, "PPSA01234") == 2, "a failed save: the value holds in memory");
	rmdir(tmp);
	free(before);
	/* past the 64 KiB of before: read and written whole */
	FILE *f = fopen(path, "wb");
	for (unsigned i = 0; f && i < 5000; i++)
		fprintf(f, "PPSA%05u some-option on\n", i);
	if (f)
		fclose(f);
	CHECK(title_opts_load(&g_o, g_root, false, 0, 0, note, sizeof note) == 0 && !g_o.frozen && g_o.len == 5000 * 25, "a large file: %s", note);
	CHECK(title_opts_set_rate_cap(&g_o, "PPSA04999", 1, note, sizeof note) == 0 && !stat(path, &s1) && s1.st_size == 5000 * 25 + 26,
	      "written whole (%s, %ld bytes)", note, (long)s1.st_size);
	/* past the guard: read up to its last whole line, never written */
	CHECK(!truncate(path, (off_t)TOPTS_CAP + 10) && title_opts_load(&g_o, g_root, false, 0, 0, note, sizeof note) == 0 && g_o.frozen &&
	      g_o.len == 5000 * 25 + 26, "a damaged file: %s", note);
	CHECK(title_opts_set_rate_cap(&g_o, "PPSA04999", 2, note, sizeof note) < 0 && title_opts_rate_cap(&g_o, "PPSA04999") == 2 && g_o.unsaved &&
	      !stat(path, &s1) && s1.st_size == (off_t)TOPTS_CAP + 10, "never rewritten (%s)", note);
	/* memory only with no root (--games, --no-games) */
	CHECK(title_opts_load(&g_o2, NULL, false, 0, 0, note, sizeof note) == 0 && !g_o2.disk, "no root: memory only");
	CHECK(title_opts_set_rate_cap(&g_o2, "PPSA01234", 1, note, sizeof note) < 0 &&
	      title_opts_rate_cap(&g_o2, "PPSA01234") == 1, "no root: the set held in memory, no file (%s)", note);
	/* a file that is there and cannot be read (a folder in its place): the note says that, not that there is none on purpose */
	unlink(path);
	mkdir(path, 0755);
	CHECK(title_opts_load(&g_o2, g_root, false, 0, 0, note, sizeof note) < 0 && !g_o2.disk && !g_o2.unsaved, "not read: %s", note);
	CHECK(title_opts_set_rate_cap(&g_o2, "PPSA01234", 1, note, sizeof note) < 0 && title_opts_rate_cap(&g_o2, "PPSA01234") == 1 && g_o2.unsaved &&
	      strstr(note, path) && strstr(note, "could not be read") && !strstr(note, "default library"), "held in memory, and why (%s)", note);
	CHECK(!stat(path, &s1) && S_ISDIR(s1.st_mode), "never written over");
	rmdir(path);
	char cmd[700];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_root);
	if (system(cmd)) {}
}

static void page_checks(void)
{
	static struct ariel_frame_ring ring;
	title_opts_publish_rate_cap(&ring, 2);
	CHECK(ring.rate_cap == 2, "publish 2: the word %u", ring.rate_cap);
	title_opts_publish_rate_cap(&ring, 5);
	CHECK(ring.rate_cap == 0, "publish 5: as 0 (the word %u)", ring.rate_cap);
	title_opts_publish_rate_cap(NULL, 1);       /* no page: nothing */
	/* 7, the launcher's side: one layout with the runtime (the same header's static asserts in both builds) */
	CHECK(offsetof(struct ariel_frame_ring, r) == 48 &&
	      offsetof(struct ariel_frame_ring, rate_cap) == 48u + 64u * ARIEL_FRAME_RING_N &&
	      sizeof ring == 48u + 64u * ARIEL_FRAME_RING_N + 8u, "the page's layout: %zu bytes", sizeof ring);
	ariel_frame_ring_init(&ring);
	CHECK(ariel_frame_ring_ready(&ring), "a block of this layout read");
	ring.size = (uint32_t)(sizeof ring - 8u);
	CHECK(!ariel_frame_ring_ready(&ring), "a block whose size word is the layout before rate_cap: refused");
}

/* the launcher's start of a title: the split, then the folder and the cap's words (launcher.c title_start) */
static int start_argv(const char *command, bool game, const char *id, char **argv, char *cmd, size_t cmdsz, char *dir)
{
	snprintf(cmd, cmdsz, "%s", command);
	const unsigned cap = title_opts_start_cap(&g_o, game, id);
	const int extra = game ? title_opts_game_words(cap) : 0;
	int argc = 0;
	char **v = title_argv(cmd, (size_t)extra, &argc);
	if (v && game)
		argc = title_opts_game_argv(v, argc, argc + extra + 1, cap, dir);
	const int n = v && argc < WORDS ? argc : -1;
	for (int i = 0; i <= n; i++)
		argv[i] = v[i];
	free(v);
	return n;
}

static bool argv_is(char **argv, int argc, const char *const *want)
{
	int n = 0;
	while (want[n])
		n++;
	if (argc != n || argv[n])
		return false;
	for (int i = 0; i < n; i++)
		if (strcmp(argv[i], want[i]))
			return false;
	return true;
}

static void game_checks(void)
{
	static const char game[] = "./system/ariel-run --until-trap --display --names system/libs/nid_names.tsv";
	char cmd[256], dir[] = "/user/app/PPSA01234 dir";
	char *argv[WORDS];
	memset(&g_o, 0, sizeof g_o);                /* memory only: the caps set here */
	char note[4400];        /* a note may hold a whole title_opts.path */
	title_opts_set_rate_cap(&g_o, "PPSA00001", 1, note, sizeof note);
	title_opts_set_rate_cap(&g_o, "PPSA00002", 2, note, sizeof note);
	title_opts_set_rate_cap(&g_o, "Cube", 1, note, sizeof note);       /* a name as an id: never a titles.conf's */
	int n = start_argv(game, true, "PPSA00001", argv, cmd, sizeof cmd, dir);
	CHECK(argv_is(argv, n, (const char *const[]){ "./system/ariel-run", "--until-trap", "--display", "--names",
	                                              "system/libs/nid_names.tsv", "--flip-rate-cap", "1", dir, NULL }),
	      "game, cap 1: --flip-rate-cap 1 before the folder (%d words)", n);
	n = start_argv(game, true, "PPSA00002", argv, cmd, sizeof cmd, dir);
	CHECK(n == 8 && !strcmp(argv[5], "--flip-rate-cap") && !strcmp(argv[6], "2") && argv[7] == dir && !argv[8],
	      "game, cap 2: --flip-rate-cap 2 before the folder");
	n = start_argv(game, true, "PPSA00003", argv, cmd, sizeof cmd, dir);
	CHECK(argv_is(argv, n, (const char *const[]){ "./system/ariel-run", "--until-trap", "--display", "--names",
	                                              "system/libs/nid_names.tsv", dir, NULL }),
	      "game, cap 0: the command and the folder, as before (%d words)", n);
	n = start_argv(game, true, "", argv, cmd, sizeof cmd, dir);
	CHECK(n == 6 && argv[5] == dir, "game without an id: nothing added");
	n = start_argv("./tests/graphics/cube --kms", false, "Cube", argv, cmd, sizeof cmd, dir);
	CHECK(argv_is(argv, n, (const char *const[]){ "./tests/graphics/cube", "--kms", NULL }),
	      "a titles.conf line: its command unchanged (%d words)", n);
	/* the table is made for the words: no number of them is too many */
	n = start_argv("a b c d e f g h i j k l", true, "PPSA00001", argv, cmd, sizeof cmd, dir);
	CHECK(n == 15 && argv[14] == dir && !argv[15], "12 words with the cap (%d)", n);
	char many[192] = "";
	for (unsigned i = 0; i < 95; i++)
		strcat(many, "a ");
	strcat(many, "b");                          /* the most words a command of titles.conf can have */
	int argc = 0;
	char **v = title_argv(many, 3, &argc);
	CHECK(v && argc == 96 && title_opts_game_argv(v, argc, argc + 4, 1, dir) == 99 && v[98] == dir && !v[99], "96 words with the cap (%d)", argc);
	free(v);
	CHECK(start_argv("  ", true, "PPSA00001", argv, cmd, sizeof cmd, dir) < 0, "an empty command: refused");
	CHECK(title_opts_game_argv(argv, 14, WORDS, 1, dir) < 0, "title_opts_game_argv past max: refused");
}

int main(void)
{
	file_checks();
	page_checks();
	game_checks();
	printf("%s title_opts_test: %d checks, %d failed\n", fails ? "[FAIL]" : "[ok]", checks, fails);
	return fails ? 3 : 0;
}
