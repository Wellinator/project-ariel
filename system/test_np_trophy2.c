// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/np_trophy2.c (contexts, the trophy data of a package
 * built here, the four queries, unlocks, statistics and the user's records) and libs/json_read.c
 * against research/clean-room/np.md (rewritten clean-room 2026-12-21; the record checks follow its
 * T1 format). Run by `make -C system check`, which also runs it against the NP_TROPHY2_MUTATION
 * builds (libs/np_trophy2.c, its header) and requires each to fail. Exit 0 = every expectation held
 * and the control failed as it must.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "json_read.h"
#include "np_trophy2.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceNpTrophy2CreateContext(int *context, int32_t user_id, uint32_t service_label, uint64_t options);
int sceNpTrophy2DestroyContext(int context);
int sceNpTrophy2RegisterContext(int context, int handle, uint64_t options);
int sceNpTrophy2CreateHandle(int *handle);
int sceNpTrophy2DestroyHandle(int handle);
int sceNpTrophy2RegisterUnlockCallback(void *callback, void *user);
int sceNpTrophy2UnregisterUnlockCallback(void);
int sceNpTrophy2ShowTrophyList(int context);
int sceNpTrophy2GetRewardIcon(int context, int handle, int reward, void *buffer, uint64_t *size);

/* SceNpTrophy2Details (1312 bytes) and SceNpTrophy2Data (32), research/clean-room/np.md 3.1 */
struct progress { int32_t type; uint8_t reserved[4]; uint64_t value; };
struct details {
	int32_t trophy_id, trophy_grade, group_id;
	bool hidden, has_reward;
	uint8_t reserved2[2];
	struct progress target;
	char name[128], description[1024], reward[128];
};
struct data { int32_t trophy_id; bool unlocked; uint8_t reserved[3]; struct progress progress; uint64_t tick; };
int sceNpTrophy2GetTrophyInfo(int context, int handle, int trophy_id, struct details *d, struct data *t);
typedef int (*info_array_fn)(int context, int handle, uint32_t offset, uint32_t limit, struct details *d,
			     struct data *t, uint32_t *count);
int sceNpTrophy2GetTrophyInfoArray(int context, int handle, uint32_t offset, uint32_t limit, struct details *d,
				   struct data *t, uint32_t *count);
/* NpTrophy2GameDetails (152), GameData (24), GroupDetails (152), GroupData (32) */
struct game_details { uint32_t groups, trophies, platinum, gold, silver, bronze; char title[128]; };
struct game_data { uint32_t trophies, platinum, gold, silver, bronze, percent; };
struct group_details { int32_t id; uint32_t trophies, platinum, gold, silver, bronze; char title[128]; };
struct group_data { int32_t id; uint32_t trophies, platinum, gold, silver, bronze, percent; uint8_t reserved[4]; };
int sceNpTrophy2GetGameInfo(int context, int handle, struct game_details *d, struct game_data *t);
int sceNpTrophy2GetGroupInfo(int context, int handle, int group, struct group_details *d, struct group_data *t);

/* the title's /app0 is a directory made here; the system language is en-US (1) */
static char g_app0[64];
int ariel_app0_path(const char *path, char *out, size_t outsz)
{
	if (strncmp(path, "/app0/", 6))
		return -2;
	snprintf(out, outsz, "%s/%s", g_app0, path + 6);
	return access(out, F_OK) ? -2 : 0;
}
int sceSystemServiceParamGetInt(int id, int *value)
{
	*value = id == 1 ? 1 : 0;
	return 0;
}

/* the system root, the title and the clock (kernel_file.c, rtc.c), replaced: a folder made here,
 * one title id, a tick that counts 1000, 1001, ... per unlock */
static char g_root[64];
static uint64_t g_tick = 1000;
static bool g_no_title_id;      /* a dump with no param.json */
const char *ariel_title_id(void) { return g_no_title_id ? NULL : "TEST00000"; }
int ariel_root_path(char *out, size_t n, const char *console)
{
	int l = snprintf(out, n, "%s%s", g_root, console);
	return l < 0 || (size_t)l >= n ? -1 : 0;
}
void ariel_root_own_fd(int fd) { (void)fd; }
int ariel_mkdir_p(const char *path)
{
	char cmd[512];
	snprintf(cmd, sizeof cmd, "mkdir -p '%s'", path);
	return system(cmd) ? -1 : 0;
}
uint64_t ariel_rtc_current_tick(void) { return g_tick++; }

/* the library's fdopen, replaced: a stream that writes to fd through a 64-byte buffer and whose next
 * g_failing_writes writes fail, as on a disk that is full for a moment */
static int g_failing_writes;
static ssize_t stream_write(void *cookie, const char *bytes, size_t n)
{
	if (g_failing_writes) {
		g_failing_writes--;
		errno = ENOSPC;
		return 0;
	}
	ssize_t w = write((int)(intptr_t)cookie, bytes, n);
	return w < 0 ? 0 : w;
}
static int stream_close(void *cookie) { return close((int)(intptr_t)cookie); }
FILE *fdopen(int fd, const char *mode)
{
	static char buffer[64];
	FILE *f = fopencookie((void *)(intptr_t)fd, mode,
			      (cookie_io_functions_t){ .write = stream_write, .close = stream_close });
	if (f)
		setvbuf(f, buffer, _IOFBF, sizeof buffer);
	return f;
}

/* a UCP container (big-endian; header 0x40, table header 0x20, 0x40 per file) of named files */
static void put_be(uint8_t *p, uint64_t v, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		p[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
}
static void write_ucp(const char *path, const char *const *names, const char *const *texts, unsigned n, uint32_t magic)
{
	size_t toc = 0x40, data = toc + 0x20 + 0x40 * n, size = data;
	for (unsigned i = 0; i < n; i++)
		size += strlen(texts[i]);
	uint8_t *b = calloc(1, size);
	put_be(b, magic, 4);
	put_be(b + 4, 1, 4);
	put_be(b + 8, size, 8);
	put_be(b + 0x10, n, 4);
	put_be(b + 0x14, toc, 4);
	size_t at = data;
	for (unsigned i = 0; i < n; i++) {
		uint8_t *e = b + toc + 0x20 + 0x40 * i;
		memcpy(e, names[i], strlen(names[i]));
		put_be(e + 0x20, at, 8);
		put_be(e + 0x28, strlen(texts[i]), 8);
		memcpy(b + at, texts[i], strlen(texts[i]));
		at += strlen(texts[i]);
	}
	FILE *f = fopen(path, "wb");
	fwrite(b, 1, size, f);
	fclose(f);
	free(b);
}

/* the exit status of a GetTrophyInfo in a child: 7 when it stops the run */
static int info_status(int context, int id, bool outputs)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		static struct details d;
		static struct data t;
		_exit(sceNpTrophy2GetTrophyInfo(context, 1, id, outputs ? &d : NULL, outputs ? &t : NULL) == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the exit status of a GetTrophyInfoArray in a child: 7 when it stops the run */
static int array_status(int context, bool count)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		static struct data t[8];
		uint32_t n = 0;
		_exit(sceNpTrophy2GetTrophyInfoArray(context, 1, 0, 8, NULL, t, count ? &n : NULL) == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* GetTrophyInfoArray's faults against research/clean-room/np.md 3.1 on the test's package (ids
 * 0, 3, 4, 6, 5 in the file): ascending id from the offset, at most limit, each entry exactly
 * GetTrophyInfo's, nothing past the count; 0 for a correct implementation */
static int array_faults(info_array_fn fn, int ctx)
{
	static const int32_t ids[5] = { 0, 3, 4, 5, 6 };
	static struct details d[8], d1;
	static struct data t[8], t1;
	uint32_t n = 99;
	int faults = 0;
	memset(d, 0x5a, sizeof d);
	memset(t, 0x5a, sizeof t);
	faults += fn(ctx, 1, 0, 8, d, t, &n) != 0 || n != 5;
	for (int i = 0; i < 5; i++) {
		sceNpTrophy2GetTrophyInfo(ctx, 1, ids[i], &d1, &t1);
		faults += memcmp(&d[i], &d1, sizeof d1) != 0 || memcmp(&t[i], &t1, sizeof t1) != 0;
	}
	faults += ((uint8_t *)&d[5])[0] != 0x5a || ((uint8_t *)&t[5])[31] != 0x5a;
	memset(d, 0x5a, sizeof d);
	memset(t, 0x5a, sizeof t);
	n = 99;
	faults += fn(ctx, 1, 1, 2, d, t, &n) != 0 || n != 2 || d[0].trophy_id != 3 || t[0].trophy_id != 3 ||
		  d[1].trophy_id != 4 || t[1].trophy_id != 4 || ((uint8_t *)&t[2])[0] != 0x5a;
	n = 99;
	faults += fn(ctx, 1, 3, 8, NULL, t, &n) != 0 || n != 2 || t[0].trophy_id != 5 || t[1].trophy_id != 6;
	memset(t, 0x5a, sizeof t);
	n = 99;
	faults += fn(ctx, 1, 5, 8, NULL, t, &n) != 0 || n != 0 || ((uint8_t *)t)[0] != 0x5a;
	n = 99;
	faults += fn(ctx, 1, 0, 0, NULL, t, &n) != 0 || n != 0 || ((uint8_t *)t)[0] != 0x5a;
	n = 99;
	faults += fn(ctx, 1, 0, 8, NULL, NULL, &n) != 0 || n != 5;
	return faults;
}

/* two defective stand-ins the control runs, both built on GetTrophyInfo: the file's order instead
 * of ascending id, and the count of every trophy past the offset instead of those written */
static int array_file_order(int context, int handle, uint32_t offset, uint32_t limit, struct details *d,
			    struct data *t, uint32_t *count)
{
	static const int32_t file[5] = { 0, 3, 4, 6, 5 };
	uint32_t w = 0;
	for (uint32_t i = offset; i < 5 && w < limit; i++, w++)
		sceNpTrophy2GetTrophyInfo(context, handle, file[i], d ? &d[w] : NULL, t ? &t[w] : &(struct data){ 0 });
	*count = w;
	return 0;
}
static int array_count_all(int context, int handle, uint32_t offset, uint32_t limit, struct details *d,
			   struct data *t, uint32_t *count)
{
	int r = sceNpTrophy2GetTrophyInfoArray(context, handle, offset, limit, d, t, count);
	*count = offset < 5 ? 5 - offset : 0;
	return r;
}

static int json_fails(const char *text)
{
	struct jr_doc d;
	char err[160];
	int r = jr_parse(&d, text, strlen(text), err, sizeof err);
	if (!r)
		jr_free(&d);
	return r ? 1 : 0;
}

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* a user's record for a label, one JSON document (research/clean-room/np.md 7, T1):
 * <root>/user/trophy2/nobackup/<title id>/<user %08x>_<label>.json; "" when there is none */
static const char *record_text(int32_t user, uint32_t label)
{
	static char text[1024];
	char path[256];
	snprintf(path, sizeof path, "%s/user/trophy2/nobackup/TEST00000/%08x_%u.json", g_root, (unsigned)user, label);
	FILE *f = fopen(path, "r");
	size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
	text[n] = 0;
	if (f)
		fclose(f);
	return text;
}
/* the record a test expects: its unlocked and statistics arrays' members */
static const char *record_of(const char *unlocked, const char *statistics)
{
	static char text[1024];
	snprintf(text, sizeof text,
		 "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":[%s],\"statistics\":[%s]}\n", unlocked,
		 statistics);
	return text;
}
/* the statistics array of a user's label-0 record, "" when there is no record */
static const char *stats_text(int32_t user)
{
	const char *at = strstr(record_text(user, 0), "\"statistics\":[");
	static char text[256];
	text[0] = 0;
	if (at) {
		snprintf(text, sizeof text, "%s", at + strlen("\"statistics\":["));
		char *end = strstr(text, "]}");
		if (end)
			*end = 0;
	}
	return text;
}
static void record_write(int32_t user, const char *text)
{
	char path[256];
	snprintf(path, sizeof path, "%s/user/trophy2/nobackup/TEST00000", g_root);
	ariel_mkdir_p(path);
	snprintf(path, sizeof path, "%s/user/trophy2/nobackup/TEST00000/%08x_0.json", g_root, (unsigned)user);
	FILE *f = fopen(path, "w");
	fputs(text, f);
	fclose(f);
}
/* trophy 'id' of a new context of 'user' (label 0): 1 unlocked, 0 locked; *tick, *progress */
static int unlocked(int32_t user, int id, uint64_t *tick, uint64_t *progress)
{
	int c = 0;
	struct data t;
	sceNpTrophy2CreateContext(&c, user, 0, 0);
	memset(&t, 0x5a, sizeof t);
	int r = sceNpTrophy2GetTrophyInfo(c, 1, id, NULL, &t);
	sceNpTrophy2DestroyContext(c);
	if (tick)
		*tick = t.tick;
	if (progress)
		*progress = t.progress.value;
	return r ? -1 : t.unlocked;
}

/* an event's flattened property (np_uds.c): unsigned, a string, or another value */
static struct trophy2_property U(const char *path, uint64_t v)
{
	return (struct trophy2_property){ .path = path, .kind = TROPHY2_PROP_UNSIGNED, .value = v, .text = "n" };
}
static struct trophy2_property S(const char *path, const char *s)
{
	return (struct trophy2_property){ .path = path, .kind = TROPHY2_PROP_STRING, .str = s, .text = "\"s\"" };
}
static struct trophy2_property O(const char *path)
{
	return (struct trophy2_property){ .path = path, .kind = TROPHY2_PROP_OTHER, .text = "-1 (Int32)" };
}
#define POST(user, name, ...)                                                                        \
	do {                                                                                         \
		struct trophy2_property props_[] = { __VA_ARGS__ };                                  \
		ariel_trophy2_post_event(user, 0, name, props_, sizeof props_ / sizeof props_[0]);   \
	} while (0)

/* statistics (research/clean-room/np.md 3.3): label 0's rules, uds00.ucp: stat 63 max int32
 * (initialValue 2) from updateTrophyStat $.value when $.statName is "toolCount" and from
 * _UpdateTrophyProgress $._trophy_progress when $._trophy_id is 3; stat 64 latest uint32 up to 100
 * from "level" $.sub.n; stat 65 (count) and the rules with ">" or a convert not supported. Trophy
 * 3 (progressive) unlocks at 63 >= 6, trophy 6 at 64 <= 3. */
static void stats_checks(void)
{
	uint64_t progress = 9;
	expect("stats control: trophy 3 of user 0x1007 locked, progress 0 before any event",
	       unlocked(0x1007, 3, NULL, &progress) == 0 && progress == 0, 1);
	POST(0x1007, "updateTrophyStat", S("statName", "other"), U("value", 5));
	POST(0x1007, "updateTrophyStat", U("statName", 5), U("value", 5));
	expect("a filter on another text, or on a number, applies no rule", stats_text(0x1007)[0], 0);
	POST(0x1007, "updateTrophyStat", S("statName", "toolCount"), U("value", 1));
	expect("toolCount 1: stat 63 is max(1, initialValue 2)", !strcmp(stats_text(0x1007), "{\"statId\":63,\"value\":2}"), 1);
	expect("... trophy 3's progress 2", unlocked(0x1007, 3, NULL, &progress) == 0 && progress == 2, 1);
	POST(0x1007, "updateTrophyStat", S("statName", "toolCount"), U("value", 4));
	POST(0x1007, "updateTrophyStat", S("statName", "toolCount"), U("value", 3));
	expect("4 then 3: a max statistic keeps 4", !strcmp(stats_text(0x1007), "{\"statId\":63,\"value\":4}"), 1);
	POST(0x1007, "updateTrophyStat", S("statName", "toolCount"), O("value"));
	POST(0x1007, "updateTrophyStat", S("statName", "toolCount"));
	POST(0x1007, "updateTrophyStat", S("statName", "toolCount"), U("value", 0x80000000u));
	POST(0x1007, "_UpdateTrophyProgress", U("_trophy_id", 4), U("_trophy_progress", 9));
	POST(0x1007, "y", U("v", 9));
	expect("a negative, missing or out-of-range value, another trophy id, a convert rule: no change",
	       !strcmp(stats_text(0x1007), "{\"statId\":63,\"value\":4}"), 1);
	POST(0x1007, "_UpdateTrophyProgress", U("_trophy_id", 3), U("_trophy_progress", 7));
	expect("_UpdateTrophyProgress of trophy 3 with 7: stat 63 is 7", !strcmp(stats_text(0x1007), "{\"statId\":63,\"value\":7}"), 1);
	expect("... progressive trophy 3 unlocked through it, progress = its target 6",
	       unlocked(0x1007, 3, NULL, &progress) == 1 && progress == 6, 1);
	POST(0x1007, "level", U("sub.n", 50));
	POST(0x1007, "level", U("sub.n", 101));
	expect("level 50 then 101 (past maxValue 100): stat 64 is 50", !strcmp(stats_text(0x1007), "{\"statId\":63,\"value\":7},{\"statId\":64,\"value\":50}"), 1);
	expect("... trophy 6 (64 le 3) still locked", unlocked(0x1007, 6, NULL, NULL), 0);
	POST(0x1007, "level", U("sub.n", 2));
	expect("level 2: a latest statistic goes down to 2", !strcmp(stats_text(0x1007), "{\"statId\":63,\"value\":7},{\"statId\":64,\"value\":2}"), 1);
	expect("... trophy 6 unlocked", unlocked(0x1007, 6, NULL, NULL), 1);
	POST(0x1007, "x", U("v", 1));
	expect("stat 65 (count, not supported) is never written", !strcmp(stats_text(0x1007), "{\"statId\":63,\"value\":7},{\"statId\":64,\"value\":2}"), 1);
	expect("another user's statistics apart", stats_text(0x1008)[0], 0);

	/* a filter value that is a digit string is a number: a String property of the same digits fails */
	POST(0x100a, "_UpdateTrophyProgress", S("_trophy_id", "3"), U("_trophy_progress", 7));
	expect("a digit-string filter against a String property of the same digits applies no rule",
	       stats_text(0x100a)[0], 0);
	POST(0x100a, "_UpdateTrophyProgress", U("_trophy_id", 3), U("_trophy_progress", 1));
	expect("... control: the same filter against the number 3 applies, max(1, initialValue 2)",
	       !strcmp(stats_text(0x100a), "{\"statId\":63,\"value\":2}"), 1);
	expect("... the whole record", !strcmp(record_text(0x100a, 0), record_of("", "{\"statId\":63,\"value\":2}")), 1);

	record_write(0x1008, "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":[],"
		     "\"statistics\":[{\"statId\":63,\"value\":5}]}");
	expect("a statistic in a record read back (no last line feed): trophy 3 locked, progress 5",
	       unlocked(0x1008, 3, NULL, &progress) == 0 && progress == 5, 1);
	int c = 0;
	record_write(0x1009, "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":[],"
		     "\"statistics\":[{\"statId\":63,\"value\":1},{\"statId\":63,\"value\":2}]}\n");
	sceNpTrophy2CreateContext(&c, 0x1009, 0, 0);
	expect("a record naming a statistic twice stops", info_status(c, 3, true), 7);
	sceNpTrophy2DestroyContext(c);
	sceNpTrophy2CreateContext(&c, 0x1008, 0, 0);
	expect("control: a good stat record in a child does not stop", info_status(c, 3, true), 0);
	sceNpTrophy2DestroyContext(c);
}

/* fn run in a child, its output in g_said; the child's exit status: 7 when the run stopped */
static char g_said[32768];
static int in_child(void (*fn)(void))
{
	int out[2];
	size_t n = 0;
	fflush(stdout);
	if (pipe(out))
		return -1;
	pid_t pid = fork();
	if (pid == 0) {
		dup2(out[1], STDOUT_FILENO);
		close(out[0]);
		close(out[1]);
		fn();
		fflush(stdout);
		_exit(0);
	}
	close(out[1]);
	for (ssize_t r; (r = read(out[0], g_said + n, sizeof g_said - 1 - n)) > 0;)
		n += (size_t)r;
	g_said[n] = 0;
	close(out[0]);
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static bool said(const char *text) { return strstr(g_said, text) != NULL; }
/* the run stopped, for this reason */
static void expect_stop(const char *what, void (*fn)(void), const char *reason)
{
	int status = in_child(fn);
	expect(what, status == 7 && said(reason), 1);
}

/* the files of a label made for one check: trophyNN.ucp of a tropconf.json (beside an icon nothing
 * reads) and, when defs is given, udsNN.ucp */
static const char *label_path(const char *kind, unsigned label)
{
	static char path[160];
	snprintf(path, sizeof path, "%s/sce_sys/%s/%s%02u.ucp", g_app0, kind, kind[0] == 't' ? "trophy" : "uds", label);
	return path;
}
#define META(members) "{\"metadata\":{" members "}}"
#define PLAIN_META META("\"titleMetadata\":{\"name\":\"L\"},\"trophyMetadata\":[]")
static const char *g_meta = PLAIN_META;         /* its tropmeta_en-US.json */
static void label_write(unsigned label, const char *conf, const char *defs, const char *rules)
{
	write_ucp(label_path("trophy2", label), (const char *[]){ "trop0001.png", "tropconf.json", "tropmeta_en-US.json" },
		  (const char *[]){ "\x89PNG", conf, g_meta }, 3, 0xB228C60Au);
	if (defs)
		write_ucp(label_path("uds", label), (const char *[]){ "stats_definition.json", "stats_extraction.json" },
			  (const char *[]){ defs, rules }, 2, 0xB228C60Au);
}

/* a statistic's kept value in a user's record of label 4, -1 when it has none */
static long long kept(int32_t user, unsigned id)
{
	char key[48];
	snprintf(key, sizeof key, "{\"statId\":%u,\"value\":", id);
	const char *at = strstr(record_text(user, 4), key);
	return at ? atoll(at + strlen(key)) : -1;
}
static void post4(const char *event, uint64_t v)
{
	struct trophy2_property p[] = { U("v", v), U("k", 1) };
	ariel_trophy2_post_event(0x1010, 4, event, p, 2);
}
static int open4(int id)
{
	int c = 0;
	struct data t = { 0 };
	sceNpTrophy2CreateContext(&c, 0x1010, 4, 0);
	int r = sceNpTrophy2GetTrophyInfo(c, 1, id, NULL, &t);
	sceNpTrophy2DestroyContext(c);
	return r ? -1 : t.unlocked;
}
static void load4(void) { ariel_trophy2_post_event(0x1010, 4, "nothing", NULL, 0); }

/* label 4: the definitions and rules the titles do not ship (np.md 3.3). Statistics: 70 and 71
 * latest; 72 max from minValue 10; 73 max, then defined again as latest; 74 count, then defined
 * again as max; 75 max, written by a rule whose filter has an unknown member
 * and by the same rule without it; 76 max, written by a rule whose condition has one */
static void rules_checks(void)
{
	label_write(4,
		"{\"defaultLanguage\":\"en-US\",\"trophies\":["
		"{\"id\":1,\"grade\":\"B\",\"unlockCondition\":{\"udsStatId\":70,\"comparator\":\"gt\",\"targetValue\":5}},"
		"{\"id\":2,\"grade\":\"B\",\"unlockCondition\":{\"udsStatId\":71,\"comparator\":\"lt\",\"targetValue\":5}},"
		"{\"id\":3,\"grade\":\"B\",\"unlockCondition\":{\"udsStatId\":70,\"comparator\":\"ge\",\"targetValue\":5}},"
		"{\"id\":4,\"grade\":\"B\",\"unlockCondition\":{\"udsStatId\":71,\"comparator\":\"le\",\"targetValue\":5}}]}",
		"{\"statDefinitionArray\":["
		"{\"statId\":70,\"aggregation\":\"latest\",\"dataType\":\"uint32\"},"
		"{\"statId\":71,\"aggregation\":\"latest\",\"dataType\":\"uint32\"},"
		"{\"statId\":72,\"aggregation\":\"max\",\"dataType\":\"uint64\",\"minValue\":10},"
		"{\"statId\":73,\"aggregation\":\"max\",\"dataType\":\"uint64\"},"
		"{\"statId\":73,\"aggregation\":\"latest\",\"dataType\":\"uint64\"},"
		"{\"statId\":74,\"aggregation\":\"count\",\"dataType\":\"uint64\"},"
		"{\"statId\":74,\"aggregation\":\"max\",\"dataType\":\"uint64\"},"
		"{\"statId\":75,\"aggregation\":\"max\",\"dataType\":\"uint64\"},"
		"{\"statId\":76,\"aggregation\":\"max\",\"dataType\":\"uint64\"}]}",
		"{\"statsExtractionRuleArray\":["
		"{\"condition\":{\"eventName\":\"gt\"},\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":70}}},"
		"{\"condition\":{\"eventName\":\"lt\"},\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":71}}},"
		"{\"condition\":{\"eventName\":\"min\"},\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":72}}},"
		"{\"condition\":{\"eventName\":\"twice\"},\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":73}}},"
		"{\"condition\":{\"eventName\":\"late\"},\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":74}}},"
		"{\"condition\":{\"eventName\":\"counted\"},\"action\":{\"output\":{\"statId\":74}}},"
		"{\"condition\":{\"eventName\":\"extra\",\"property\":{\"path\":\"$.k\",\"comparator\":\"==\",\"value\":1,"
		"\"unit\":\"m\"}},\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":75}}},"
		"{\"condition\":{\"eventName\":\"plain\",\"property\":{\"path\":\"$.k\",\"comparator\":\"==\",\"value\":1}},"
		"\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":75}}},"
		"{\"condition\":{\"eventName\":\"scoped\",\"scope\":\"x\"},\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":76}}}]}");

	expect("label 4 loads", in_child(load4), 0);
	expect("the two rules of the skipped statistic 74 share one counting line, the output-only one too",
	       said("2 statistics rules skipped"), 1);
	expect("the rule with an unknown filter member has its own line", said("statistics rule 6 skipped"), 1);
	expect("statistics 73 and 74 are reported as defined again",
	       said("statistic 73 defined again") && said("statistic 74 defined again"), 1);

	post4("gt", 4);
	expect("ge 5: the value 4 does not unlock", open4(3), 0);
	post4("gt", 5);
	expect("gt 5: the value 5 is kept and does not unlock", kept(0x1010, 70) == 5 && open4(1) == 0, 1);
	expect("ge 5: the value 5 unlocks", open4(3), 1);
	post4("gt", 6);
	expect("gt 5: 6 unlocks", open4(1), 1);
	post4("lt", 6);
	expect("le 5: the value 6 does not unlock", open4(4), 0);
	post4("lt", 5);
	expect("lt 5: the value 5 is kept and does not unlock", kept(0x1010, 71) == 5 && open4(2) == 0, 1);
	expect("le 5: the value 5 unlocks", open4(4), 1);
	post4("lt", 4);
	expect("lt 5: 4 unlocks", open4(2), 1);
	post4("min", 9);
	expect("minValue 10: a posted 9 is outside the range", kept(0x1010, 72), -1);
	post4("min", 10);
	expect("minValue 10: a posted 10 is kept", kept(0x1010, 72), 10);
	post4("twice", 9);
	post4("twice", 4);
	expect("a statistic defined twice: the first definition (max) holds", kept(0x1010, 73), 9);
	post4("late", 8);
	expect("a statistic first defined with count: the later max does not hold", kept(0x1010, 74), -1);
	post4("extra", 8);
	expect("a filter with an unknown member: its rule is not used", kept(0x1010, 75), -1);
	post4("plain", 7);
	expect("the same filter without that member: its rule is used", kept(0x1010, 75), 7);
	post4("scoped", 8);
	expect("a condition with an unknown member: its rule is not used", kept(0x1010, 76), -1);
	unlink(label_path("trophy2", 4));
	unlink(label_path("uds", 4));

	/* a locked progressive trophy whose kept statistic is already past its target */
	uint64_t progress = 0;
	record_write(0x100d, "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":[],"
		     "\"statistics\":[{\"statId\":63,\"value\":9}]}");
	expect("trophy 3 locked with its statistic at 9: progress capped at the target 6",
	       unlocked(0x100d, 3, NULL, &progress) == 0 && progress == 6, 1);
}

/* one 64-, 32- or 8-bit big-endian field of label 6's container overwritten */
static void patch6(long at, uint64_t v, unsigned n)
{
	uint8_t b[8];
	put_be(b, v, n);
	FILE *f = fopen(label_path("trophy2", 6), "r+b");
	fseek(f, at, SEEK_SET);
	fwrite(b, 1, n, f);
	fclose(f);
}
static void query6(void)
{
	int c = 0;
	struct data t;
	sceNpTrophy2CreateContext(&c, 0x1001, 6, 0);
	_exit(sceNpTrophy2GetTrophyInfo(c, 1, 1, NULL, &t) ? 1 : 0);
}

/* label 6's trophies 1 and 2 as GetTrophyInfo describes them, one line each */
static void describe6(void)
{
	int c = 0;
	static struct details d;
	sceNpTrophy2CreateContext(&c, 0x1001, 6, 0);
	for (int id = 1; id <= 2; id++) {
		int r = sceNpTrophy2GetTrophyInfo(c, 1, id, &d, NULL);
		printf("<%d: %d hidden %d reward %d name %s detail %s>\n", id, r, d.hidden, d.has_reward, d.name, d.description);
	}
}

/* what one trophy's flags and texts come from (np.md 2, 3.1) */
static void describe_checks(void)
{
	static const char conf[] =
		"{\"defaultLanguage\":\"en-US\",\"trophies\":["
		"{\"id\":1,\"grade\":\"B\",\"hidden\":true,\"hasReward\":false},"
		"{\"id\":2,\"grade\":\"B\",\"hidden\":false,\"hasReward\":true}]}";
	g_meta = META("\"titleMetadata\":{\"name\":\"L\"},\"trophyMetadata\":["
		      "{\"id\":1,\"name\":\"first\"},{\"id\":1,\"name\":\"later\",\"detail\":\"later\"}]");
	label_write(6, conf, NULL, NULL);
	expect("describe: label 6 answers", in_child(describe6), 0);
	expect("trophy 1: hidden, no reward", said("<1: 0 hidden 1 reward 0 "), 1);
	expect("trophy 2: a reward, not hidden", said("<2: 0 hidden 0 reward 1 "), 1);
	expect("trophyMetadata naming trophy 1 twice: the first entry holds, its missing detail too",
	       said("name first detail >"), 1);
	g_meta = META("\"trophyMetadata\":[]");
	label_write(6, conf, NULL, NULL);
	expect_stop("a tropmeta file without titleMetadata stops", query6, "has no titleMetadata");
	g_meta = META("\"titleMetadata\":{\"name\":\"L\"}");
	label_write(6, conf, NULL, NULL);
	expect_stop("a tropmeta file without trophyMetadata stops", query6, "has no trophyMetadata");
	g_meta = PLAIN_META;
	label_write(6, conf, NULL, NULL);
	expect("a tropmeta file with both and no groupMetadata answers", in_child(query6), 0);
	unlink(label_path("trophy2", 6));
}

/* damaged data (np.md 2, 3.1), each load in a child: label 6's container damaged one field at a
 * time, and a trophy id listed twice */
static void damage_checks(void)
{
	static const char conf[] = "{\"defaultLanguage\":\"en-US\",\"trophies\":[{\"id\":1,\"grade\":\"B\"}]}";
	const long icon = 0x40 + 0x20;          /* the first entry: the icon nothing reads */
	struct stat st;
	label_write(6, conf, NULL, NULL);
	stat(label_path("trophy2", 6), &st);
	uint64_t size = (uint64_t)st.st_size;
	expect("container: the undamaged one answers", in_child(query6), 0);
	patch6(4, 2, 4);
	expect_stop("container: version 2 stops", query6, "version 2, not 1");
	patch6(4, 1, 4);
	patch6(8, size - 1, 8);
	expect_stop("container: a size field below the file's size stops", query6, "size field");
	patch6(8, size + 1, 8);
	expect_stop("container: a size field above the file's size stops", query6, "size field");
	patch6(8, size, 8);
	patch6(0x10, 1000, 4);
	expect_stop("container: a table past the end of the file stops", query6, "does not fit in the file");
	patch6(0x10, 3, 4);
	patch6(0x14, 0x20, 4);
	expect_stop("container: a table inside the header stops", query6, "does not fit in the file");
	patch6(0x14, 0x40, 4);
	patch6(icon + 0x28, size, 8);
	expect_stop("container: a file nothing reads that ends past the container stops", query6,
		    "trop0001.png lies outside the file");
	patch6(icon + 0x28, 4, 8);
	patch6(icon + 0x20, UINT64_MAX - 1, 8);
	expect_stop("container: an offset whose end wraps around stops", query6, "trop0001.png lies outside the file");
	label_write(6, "{\"defaultLanguage\":\"en-US\",\"trophies\":[{\"id\":1,\"grade\":\"B\"},{\"id\":2,\"grade\":\"S\"},"
		    "{\"id\":\"0001\",\"grade\":\"G\"}]}", NULL, NULL);
	expect_stop("a trophy id listed twice stops", query6, "trophy 1 is listed twice");
	label_write(6, "{\"defaultLanguage\":\"en-US\",\"trophies\":[{\"id\":1,\"grade\":\"X\"}]}", NULL, NULL);
	expect_stop("a grade letter that is none of the four stops", query6, "grade");
	label_write(6, "{\"defaultLanguage\":\"en-US\",\"trophies\":[{\"id\":1,\"grade\":\"B\",\"groupId\":\"x\"}]}", NULL, NULL);
	expect_stop("a groupId that is not an id stops", query6, "groupId");
	label_write(6, "{\"defaultLanguage\":\"en-US\",\"trophies\":[{\"id\":1,\"grade\":\"B\",\"unlockCondition\":{"
		    "\"udsStatId\":\"x\",\"comparator\":\"ge\",\"targetValue\":1}}]}", NULL, NULL);
	expect_stop("a udsStatId that is not an id stops", query6, "udsStatId");
	unlink(label_path("trophy2", 6));
}

static void untitled_unlock(void)
{
	g_no_title_id = true;
	ariel_trophy2_post_unlock(0x100e, 2, 1);
}
static void unlock_on_a_full_disk(void)
{
	g_failing_writes = 1;
	ariel_trophy2_post_unlock(0x100f, 0, 5);
}

/* where a record must not go (np.md 3.1, "The records") */
static void record_checks(void)
{
	expect_stop("a title with no title id: storing an unlock stops", untitled_unlock, "no title id");
	static const char good[] =
		"{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":["
		"{\"trophyId\":4,\"tick\":63000000000000001}],\"statistics\":[{\"statId\":63,\"value\":5},"
		"{\"statId\":64,\"value\":50}]}\n";
	record_write(0x100f, good);
	expect_stop("a write that fails before the last flush stops", unlock_on_a_full_disk, "cannot be written");
	expect("... and the good record is still there, whole", !strcmp(record_text(0x100f, 0), good), 1);
}

/* the exit status of a GetGameInfo (group INT32_MIN) or GetGroupInfo in a child: 7 when it stops */
static int game_status(int context, int group, bool outputs)
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		struct game_details gd;
		struct group_details pd;
		int r = group == INT32_MIN ? sceNpTrophy2GetGameInfo(context, 1, outputs ? &gd : NULL, NULL)
					   : sceNpTrophy2GetGroupInfo(context, 1, group, outputs ? &pd : NULL, NULL);
		_exit(r == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : 99;
}

/* the game and group queries (research/clean-room/np.md 3.1, 4.2): label 0's package has 5
 * trophies: the platinum 0, silver 4, bronze 5 and 6 in the base game (-1), bronze 3 in group 1.
 * The users of store_checks: 0x1003 has 4 and 3, 0x1001
 * has 4, 5 and the platinum 0, 0x1002 none */
static void game_checks(void)
{
	int c = 0, c8 = 0, c9 = 0, none = 0;
	sceNpTrophy2CreateContext(&c, 0x1003, 0, 0);
	struct game_details gd;
	struct game_data gt;
	memset(&gd, 0x5a, sizeof gd);
	memset(&gt, 0x5a, sizeof gt);
	expect("GetGameInfo", sceNpTrophy2GetGameInfo(c, 1, &gd, &gt), 0);
	expect("game: 2 groups (the base game counts), 5 trophies", gd.groups == 2 && gd.trophies == 5, 1);
	expect("game: platinum 1, gold 0, silver 1, bronze 3",
	       gd.platinum == 1 && gd.gold == 0 && gd.silver == 1 && gd.bronze == 3, 1);
	expect("game: the title's name, zero after it", !strcmp(gd.title, "Game") && gd.title[127] == 0, 1);
	expect("game data: 2 unlocked, silver 1, bronze 1",
	       gt.trophies == 2 && gt.platinum == 0 && gt.gold == 0 && gt.silver == 1 && gt.bronze == 1, 1);
	expect("game data: (2 + 1) of 5 points = 60 percent", gt.percent, 60);
	sceNpTrophy2CreateContext(&c8, 0x1001, 0, 0);
	memset(&gt, 0x5a, sizeof gt);
	expect("GetGameInfo, data only", sceNpTrophy2GetGameInfo(c8, 1, NULL, &gt), 0);
	expect("... the platinum unlocked too: 3 unlocked, still 60 percent (no points)",
	       gt.trophies == 3 && gt.platinum == 1 && gt.percent == 60, 1);
	sceNpTrophy2CreateContext(&c9, 0x1002, 0, 0);
	expect("GetGameInfo, no record", sceNpTrophy2GetGameInfo(c9, 1, NULL, &gt), 0);
	expect("... nothing unlocked, 0 percent", gt.trophies == 0 && gt.percent == 0, 1);

	struct group_details pd;
	struct group_data pt;
	memset(&pd, 0x5a, sizeof pd);
	memset(&pt, 0x5a, sizeof pt);
	expect("GetGroupInfo -1", sceNpTrophy2GetGroupInfo(c, 1, -1, &pd, &pt), 0);
	expect("group -1: 4 trophies, P1 G0 S1 B2", pd.id == -1 && pd.trophies == 4 && pd.platinum == 1 &&
	       pd.gold == 0 && pd.silver == 1 && pd.bronze == 2, 1);
	expect("group -1: named after the title", !strcmp(pd.title, "Game"), 1);
	expect("group -1 data: silver 4 unlocked, 2 of 4 points = 50 percent",
	       pt.id == -1 && pt.trophies == 1 && pt.silver == 1 && pt.percent == 50 && pt.reserved[0] == 0, 1);
	memset(&pd, 0x5a, sizeof pd);
	expect("GetGroupInfo 1", sceNpTrophy2GetGroupInfo(c, 1, 1, &pd, &pt), 0);
	expect("group 1: bronze 3 only", pd.id == 1 && pd.trophies == 1 && pd.bronze == 1, 1);
	expect("group 1: groupMetadata's later name for 001", !strcmp(pd.title, "Extra"), 1);
	expect("group 1 data: bronze 3 unlocked, 100 percent", pt.id == 1 && pt.trophies == 1 && pt.percent == 100, 1);

	sceNpTrophy2CreateContext(&none, 0x1001, 2, 0);
	expect("a group not in the package (9, named in groupMetadata only) stops", game_status(c, 9, true), 7);
	expect("GetGroupInfo, both outputs null stop", game_status(c, -1, false), 7);
	expect("GetGameInfo, both outputs null stop", game_status(c, INT32_MIN, false), 7);
	expect("GetGameInfo, a context not created stops", game_status(99, INT32_MIN, true), 7);
	expect("GetGameInfo, no package for the label stops", game_status(none, INT32_MIN, true), 7);
	expect("GetGroupInfo, no package for the label stops", game_status(none, -1, true), 7);
	expect("control: good game and group queries in a child do not stop",
	       game_status(c, INT32_MIN, true) + game_status(c, 1, true), 0);
}

/* the unlocks and their records (research/clean-room/np.md 3.3, 7 T1): label 0's package has the
 * platinum 0, named by 4 and 5; 3 progressive, target 6 */
static void store_checks(int ctx)
{
	snprintf(g_root, sizeof g_root, "/tmp/ariel-trophy2-root-%d", (int)getpid());
	uint64_t tick = 0, progress = 0;
	expect("store control: trophy 5 reads locked before any unlock", unlocked(0x1001, 5, &tick, NULL), 0);
	ariel_trophy2_post_unlock(0x1001, 0, 3);
	ariel_trophy2_post_unlock(0x1001, 0, 0);
	ariel_trophy2_post_unlock(0x1001, 0, 7);
	ariel_trophy2_post_unlock(0x1001, 0, -1);
	expect("a posted progressive, platinum, unknown or negative id is not stored", record_text(0x1001, 0)[0], 0);
	expect("... trophy 3 still locked", unlocked(0x1001, 3, NULL, NULL), 0);
	ariel_trophy2_post_unlock(0x1001, 0, 4);
	expect("trophy 4 unlocked, tick 1000", unlocked(0x1001, 4, &tick, NULL) == 1 && tick == 1000, 1);
	expect("... the record: trophy 4 at tick 1000",
	       !strcmp(record_text(0x1001, 0), record_of("{\"trophyId\":4,\"tick\":1000}", "")), 1);
	expect("... the platinum not yet (5 still locked)", unlocked(0x1001, 0, NULL, NULL), 0);
	ariel_trophy2_post_unlock(0x1001, 0, 5);
	const char *three = "{\"trophyId\":4,\"tick\":1000},{\"trophyId\":5,\"tick\":1001},{\"trophyId\":0,\"tick\":1002}";
	expect("trophy 5 then the platinum it completes, in unlock order",
	       !strcmp(record_text(0x1001, 0), record_of(three, "")), 1);
	expect("... the platinum reads unlocked, tick 1002", unlocked(0x1001, 0, &tick, NULL) == 1 && tick == 1002, 1);
	ariel_trophy2_post_unlock(0x1001, 0, 4);
	expect("an unlock again changes nothing", !strcmp(record_text(0x1001, 0), record_of(three, "")), 1);
	expect("another user's trophy 4 is locked", unlocked(0x1002, 4, NULL, NULL), 0);
	expect("... and has no record", record_text(0x1002, 0)[0], 0);
	struct data t;
	expect("the context's own query (user 0x1001)", sceNpTrophy2GetTrophyInfo(ctx, 1, 5, NULL, &t), 0);
	expect("... trophy 5 unlocked, tick 1001", t.unlocked && t.tick == 1001, 1);

	/* a record written before the run (no last line feed): read back at the user's first use */
	record_write(0x1003, "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":["
		     "{\"trophyId\":4,\"tick\":777},{\"trophyId\":3,\"tick\":778}],\"statistics\":[]}");
	expect("a record read back: trophy 4, tick 777", unlocked(0x1003, 4, &tick, NULL) == 1 && tick == 777, 1);
	expect("... progressive trophy 3 unlocked: progress = its target 6",
	       unlocked(0x1003, 3, &tick, &progress) == 1 && tick == 778 && progress == 6, 1);
	int c = 0;
	record_write(0x1004, "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":[{\"trophyId\":4,");
	sceNpTrophy2CreateContext(&c, 0x1004, 0, 0);
	expect("a record that is not JSON stops", info_status(c, 4, true), 7);
	sceNpTrophy2DestroyContext(c);
	record_write(0x1005, "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":["
		     "{\"trophyId\":4,\"tick\":1},{\"trophyId\":4,\"tick\":2}],\"statistics\":[]}");
	sceNpTrophy2CreateContext(&c, 0x1005, 0, 0);
	expect("a record naming a trophy twice stops", info_status(c, 4, true), 7);
	sceNpTrophy2DestroyContext(c);
	record_write(0x100b, "{\"format\":\"ariel-trophy2-record\",\"version\":2,\"unlocked\":[],\"statistics\":[]}");
	sceNpTrophy2CreateContext(&c, 0x100b, 0, 0);
	expect("a record of another version stops", info_status(c, 4, true), 7);
	sceNpTrophy2DestroyContext(c);
	record_write(0x100c, "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":[{\"trophyId\":-4,"
		     "\"tick\":1}],\"statistics\":[]}");
	sceNpTrophy2CreateContext(&c, 0x100c, 0, 0);
	expect("a record with a negative trophy id stops", info_status(c, 4, true), 7);
	sceNpTrophy2DestroyContext(c);
	record_write(0x1006, "{\"format\":\"ariel-trophy2-record\",\"version\":1,\"unlocked\":[{\"trophyId\":5,"
		     "\"tick\":9}],\"statistics\":[]}");
	sceNpTrophy2CreateContext(&c, 0x1006, 0, 0);
	expect("control: a good record in a child does not stop", info_status(c, 4, true), 0);
	sceNpTrophy2DestroyContext(c);

	/* a label with no trophy data: only a negative id is refused, the rest are stored */
	const char *nine = "{\"trophyId\":9,\"tick\":1003}";
	ariel_trophy2_post_unlock(0x1001, 2, 9);
	expect("no trophy data: trophy 9 stored", !strcmp(record_text(0x1001, 2), record_of(nine, "")), 1);
	ariel_trophy2_post_unlock(0x1001, 2, -2);
	expect("... a negative id is not", !strcmp(record_text(0x1001, 2), record_of(nine, "")), 1);
	stats_checks();
	game_checks();
	rules_checks();
	describe_checks();
	damage_checks();
	record_checks();

	char cmd[160];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", g_root);
	expect("the test's root removed", system(cmd), 0);
}

int main(void)
{
	int c1 = 0, c2 = 0, c3 = 0, h = 0;
	uint64_t size = 77;
	expect("CreateContext", sceNpTrophy2CreateContext(&c1, 0x1001, 0, 0), 0);
	expect("... first id 1", c1, 1);
	sceNpTrophy2CreateContext(&c2, 0x1002, 0, 0);
	expect("second id 2", c2, 2);
	expect("DestroyContext", sceNpTrophy2DestroyContext(c1), 0);
	sceNpTrophy2CreateContext(&c3, 0x1001, 0, 0);
	expect("ids are not reused", c3, 3);
	expect("CreateHandle", sceNpTrophy2CreateHandle(&h), 0);
	expect("... handle 1", h, 1);
	expect("RegisterContext", sceNpTrophy2RegisterContext(c2, h, 0), 0);
	expect("RegisterUnlockCallback", sceNpTrophy2RegisterUnlockCallback((void *)main, &h), 0);
	expect("UnregisterUnlockCallback", sceNpTrophy2UnregisterUnlockCallback(), 0);
	expect("ShowTrophyList", sceNpTrophy2ShowTrophyList(c2), 0);
	expect("GetRewardIcon: not found", sceNpTrophy2GetRewardIcon(c2, h, 0, NULL, &size), (int)0x80553911);
	expect("... size 0", size, 0);
	expect("DestroyHandle", sceNpTrophy2DestroyHandle(h), 0);

	/* the JSON reader: escapes decoded to UTF-8, members found by name, numbers as text */
	{
		struct jr_doc d;
		char err[160];
		const char *j = "\xEF\xBB\xBF{\"a\": [1, -2.5e3, \"x\\u00e9\\ud83c\\udfc6\\n\"], \"b\": {\"c\": true}, \"n\": null}";
		expect("json: a document with a BOM parses", jr_parse(&d, j, strlen(j), err, sizeof err), 0);
		uint32_t a = jr_get_type(&d, 1, "a", JR_ARRAY);
		uint32_t s = a ? d.node[d.node[d.node[a].first].next].next : 0;
		expect("json: \\u00e9 and a surrogate pair as UTF-8",
		       s && !strcmp(jr_text(&d, s), "x\xC3\xA9\xF0\x9F\x8F\x86\n"), 1);
		uint64_t v = 0;
		expect("json: 1 as unsigned", jr_unsigned(&d, d.node[a].first, &v) == 0 && v == 1, 1);
		expect("json: -2.5e3 is not unsigned", jr_unsigned(&d, d.node[d.node[a].first].next, &v), -1);
		expect("json: b.c true", jr_true(&d, jr_get(&d, jr_get(&d, 1, "b"), "c")), 1);
		expect("json control: a missing member is 0", jr_get(&d, 1, "z"), 0);
		jr_free(&d);
		expect("json: text after the document fails", json_fails("{} x"), 1);
		expect("json: a lone low surrogate fails", json_fails("\"\\udc00\""), 1);
		expect("json: 01 fails", json_fails("[01]"), 1);
		expect("json: an unterminated string fails", json_fails("[\"abc"), 1);
		char nest[160];
		for (int depth = 32; depth <= 33; depth++) {
			memset(nest, '[', (size_t)depth);
			memset(nest + depth, ']', (size_t)depth);
			nest[2 * depth] = 0;
			expect(depth == 32 ? "json control: 32 nested arrays parse" : "json: 33 nested arrays fail",
			       json_fails(nest), depth == 33);
		}
		expect("json: ... and the message says the limit",
		       jr_parse(&d, nest, strlen(nest), err, sizeof err) == -1 &&
		       !strncmp(err, "values nested deeper than 32 levels", 35), 1);
	}

	/* the trophy data: a package for service label 0 (texts in en-GB only, the defaultLanguage,
	 * since en-US is missing) and a damaged one for label 1 */
	snprintf(g_app0, sizeof g_app0, "/tmp/ariel-trophy2-%d", (int)getpid());
	char dir[128], path[160];
	snprintf(dir, sizeof dir, "%s/sce_sys", g_app0);
	mkdir(g_app0, 0700);
	mkdir(dir, 0700);
	snprintf(dir, sizeof dir, "%s/sce_sys/trophy2", g_app0);
	mkdir(dir, 0700);
	const char *conf =
		"{\"defaultLanguage\":\"en-GB\",\"trophies\":["
		"{\"id\":\"0000\",\"hidden\":false,\"grade\":\"P\",\"hasReward\":false},"
		"{\"id\":\"0003\",\"hidden\":true,\"grade\":\"B\",\"hasReward\":true,\"groupId\":\"001\","
		"\"unlockCondition\":{\"udsStatId\":\"63\",\"comparator\":\"ge\",\"targetValue\":\"6\",\"progressive\":true}},"
		"{\"id\":\"0004\",\"grade\":\"S\",\"platinumTrophyId\":\"0000\","
		"\"unlockCondition\":{\"udsStatId\":\"64\",\"targetValue\":\"1\"}},"
		"{\"id\":\"0006\",\"grade\":\"B\",\"unlockCondition\":{\"udsStatId\":64,\"comparator\":\"le\",\"targetValue\":3}},"
		"{\"id\":\"0005\",\"grade\":\"B\",\"platinumTrophyId\":\"0000\"}]}";
	char long_name[200];
	memset(long_name, 'a', 126);
	memcpy(long_name + 126, "\\u00e9\\u00e9", 12);       /* bytes 126-129: two 2-byte characters */
	long_name[138] = 0;
	char gb[1024], fr[512];
	snprintf(gb, sizeof gb,
		 "{\"metadata\":{\"titleMetadata\":{\"name\":\"Game\"},\"trophyMetadata\":["
		 "{\"id\":\"0000\",\"name\":\"All\",\"detail\":\"Every one\"},"
		 "{\"id\":\"0003\",\"name\":\"%s\",\"detail\":\"Six \\u00e9\",\"reward\":\"Hat\"},"
		 "{\"id\":\"0004\",\"name\":\"Once\",\"detail\":\"One\"}],"
		 "\"groupMetadata\":[{\"id\":\"001\",\"name\":\"First\"},{\"id\":\"009\",\"name\":\"Unused\"},"
		 "{\"id\":\"001\"},{\"id\":\"001\",\"name\":\"Extra\"}]}}", long_name);
	snprintf(fr, sizeof fr,
		 "{\"metadata\":{\"titleMetadata\":{\"name\":\"Jeu\"},\"trophyMetadata\":["
		 "{\"id\":\"0003\",\"name\":\"Six fois\",\"detail\":\"x\"}]}}");
	const char *names[] = { "trop0000.png", "tropconf.json", "tropmeta_en-GB.json", "tropmeta_fr-FR.json" };
	const char *texts[] = { "\x89PNG", conf, gb, fr };
	snprintf(path, sizeof path, "%s/trophy00.ucp", dir);
	write_ucp(path, names, texts, 4, 0xB228C60Au);
	snprintf(path, sizeof path, "%s/trophy01.ucp", dir);
	write_ucp(path, names, texts, 4, 0xB228C60Bu);
	/* label 0's statistics rules (the forms title A's uds00.ucp uses: numbers and digit strings) */
	const char *defs =
		"{\"statDefinitionArray\":["
		"{\"statId\":63,\"aggregation\":\"max\",\"dataType\":\"int32\",\"minValue\":0,\"initialValue\":2},"
		"{\"statId\":64,\"aggregation\":\"latest\",\"dataType\":\"uint32\",\"minValue\":0,\"maxValue\":100},"
		"{\"statId\":65,\"aggregation\":\"count\",\"dataType\":\"uint64\"},"
		"{\"statId\":66,\"aggregation\":\"max\",\"dataType\":\"enum\"},"
		"{\"statId\":63,\"aggregation\":\"latest\",\"dataType\":\"uint64\"}]}";
	const char *rules =
		"{\"statsExtractionRuleArray\":["
		"{\"condition\":{\"eventName\":\"updateTrophyStat\",\"property\":{\"path\":\"$.statName\","
		"\"comparator\":\"==\",\"value\":\"toolCount\"}},\"action\":{\"input\":\"$.value\",\"output\":{\"statId\":63}}},"
		"{\"condition\":{\"eventName\":\"_UpdateTrophyProgress\",\"property\":{\"path\":\"$._trophy_id\","
		"\"comparator\":\"==\",\"value\":\"3\"}},\"action\":{\"input\":\"$._trophy_progress\",\"output\":{\"statId\":63}}},"
		"{\"condition\":{\"eventName\":\"level\"},\"action\":{\"input\":\"$.sub.n\",\"output\":{\"statId\":\"64\"}}},"
		"{\"condition\":{\"eventName\":\"x\"},\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":65}}},"
		"{\"condition\":{\"eventName\":\"x\",\"property\":{\"path\":\"$.v\",\"comparator\":\">\",\"value\":\"1\"}},"
		"\"action\":{\"input\":\"$.v\",\"output\":{\"statId\":63}}},"
		"{\"condition\":{\"eventName\":\"y\"},\"action\":{\"input\":\"$.v\",\"convert\":\"z\",\"output\":{\"statId\":63}}},"
		"{\"condition\":{\"eventName\":\"y\"},\"action\":{\"input\":\"$..v\",\"output\":{\"statId\":63}}}]}";
	snprintf(dir, sizeof dir, "%s/sce_sys/uds", g_app0);
	mkdir(dir, 0700);
	const char *unames[] = { "events_definition.json", "stats_definition.json", "stats_extraction.json" };
	const char *utexts[] = { "{}", defs, rules };
	snprintf(path, sizeof path, "%s/uds00.ucp", dir);
	write_ucp(path, unames, utexts, 3, 0xB228C60Au);
	snprintf(dir, sizeof dir, "%s/sce_sys/trophy2", g_app0);

	/* label 3: every trophy in group 2 (no base game), en-US and en-GB texts (the system language
	 * en-US wins over the defaultLanguage en-GB); names that end on a 4-byte UTF-8 character */
	{
		const char *conf3 =
			"{\"defaultLanguage\":\"en-GB\",\"trophies\":["
			"{\"id\":10,\"grade\":\"G\",\"groupId\":2},{\"id\":11,\"grade\":\"B\",\"groupId\":\"2\"}]}";
		char us[1024], cup[8] = "\xF0\x9F\x8F\x86";
		char b127[160], c125[160];
		memset(b127, 'b', 127);
		strcpy(b127 + 127, cup);        /* the field's 127 bytes end exactly before the 4-byte character */
		memset(c125, 'c', 125);
		strcpy(c125 + 125, cup);        /* the character would need bytes 125-128 */
		snprintf(us, sizeof us,
			 "{\"metadata\":{\"titleMetadata\":{\"name\":\"US\"},\"trophyMetadata\":["
			 "{\"id\":\"10\",\"name\":\"%s\",\"detail\":\"us\",\"reward\":\"%s\"}],"
			 "\"groupMetadata\":[{\"id\":\"002\",\"name\":\"Two\"}]}}", b127, c125);
		const char *gb3 = "{\"metadata\":{\"titleMetadata\":{\"name\":\"GB\"},\"trophyMetadata\":["
				  "{\"id\":\"10\",\"name\":\"gb\",\"detail\":\"gb\"}]}}";
		const char *names3[] = { "tropconf.json", "tropmeta_en-GB.json", "tropmeta_en-US.json" };
		const char *texts3[] = { conf3, gb3, us };
		snprintf(path, sizeof path, "%s/trophy03.ucp", dir);
		write_ucp(path, names3, texts3, 3, 0xB228C60Au);
	}

	int ctx = 0, ctx1 = 0, ctx2 = 0;
	sceNpTrophy2CreateContext(&ctx, 0x1001, 0, 0);
	sceNpTrophy2CreateContext(&ctx1, 0x1001, 1, 0);
	sceNpTrophy2CreateContext(&ctx2, 0x1001, 2, 0);
	struct details d;
	struct data t;
	memset(&d, 0x5a, sizeof d);
	memset(&t, 0x5a, sizeof t);
	expect("trophy 3", sceNpTrophy2GetTrophyInfo(ctx, 1, 3, &d, &t), 0);
	expect("trophy 3: id, grade bronze 4, group 1", d.trophy_id == 3 && d.trophy_grade == 4 && d.group_id == 1, 1);
	expect("trophy 3: hidden, has a reward", d.hidden && d.has_reward, 1);
	expect("trophy 3: target VALUE 6", d.target.type == 1 && d.target.value == 6, 1);
	expect("trophy 3: the name cut at 126 bytes, before a 2-byte character",
	       strlen(d.name) == 126 && d.name[125] == 'a', 1);
	expect("trophy 3: the en-GB texts (the defaultLanguage; en-US missing)",
	       !strcmp(d.description, "Six \xC3\xA9") && !strcmp(d.reward, "Hat"), 1);
	expect("trophy 3: zero past the texts", d.name[127] == 0 && d.reserved2[0] == 0, 1);
	expect("trophy 3 data: id, locked, progress VALUE 0, no tick",
	       t.trophy_id == 3 && !t.unlocked && t.progress.type == 1 && t.progress.value == 0 && t.tick == 0, 1);
	memset(&d, 0x5a, sizeof d);
	expect("trophy 0", sceNpTrophy2GetTrophyInfo(ctx, 1, 0, &d, NULL), 0);
	expect("trophy 0: platinum 1, the base group -1, no target",
	       d.trophy_grade == 1 && d.group_id == -1 && d.target.type == 0 && d.target.value == 0, 1);
	expect("trophy 0: no reward text", d.reward[0], 0);
	memset(&d, 0x5a, sizeof d);
	expect("trophy 4", sceNpTrophy2GetTrophyInfo(ctx, 1, 4, &d, &t), 0);
	expect("trophy 4: silver 3; a target that is not progressive is no target",
	       d.trophy_grade == 3 && d.target.type == 0 && t.progress.type == 0, 1);
	memset(&d, 0x5a, sizeof d);
	expect("trophy 7 is not in the package", sceNpTrophy2GetTrophyInfo(ctx, 1, 7, &d, &t), (int)0x8055390A);
	expect("... and nothing is written", ((uint8_t *)&d)[0] == 0x5a && ((uint8_t *)&d)[1311] == 0x5a, 1);
	expect("both outputs null stop", info_status(ctx, 3, false), 7);
	expect("a context not created stops", info_status(99, 3, true), 7);
	expect("a damaged package (magic) stops", info_status(ctx1, 3, true), 7);
	expect("no package for the label stops", info_status(ctx2, 3, true), 7);
	expect("control: a good query in a child does not stop", info_status(ctx, 3, true), 0);
	store_checks(ctx);
	/* GetTrophyInfoArray (title E), after the store's unlocks: ascending id, each entry GetTrophyInfo's */
	{
		static struct data t[8];
		uint32_t n = 99;
		expect("info array: data only, as title E asks", sceNpTrophy2GetTrophyInfoArray(ctx, 1, 0, 8, NULL, t, &n), 0);
		expect("info array: 5 trophies", n, 5);
		expect("info array: ascending id although the file lists 6 before 5",
		       t[0].trophy_id == 0 && t[1].trophy_id == 3 && t[2].trophy_id == 4 && t[3].trophy_id == 5 &&
		       t[4].trophy_id == 6, 1);
		expect("info array: no fault", array_faults(sceNpTrophy2GetTrophyInfoArray, ctx), 0);
		expect("info array: a null count stops", array_status(ctx, false), 7);
		expect("info array: a context not created stops", array_status(99, true), 7);
		expect("info array: no package for the label stops", array_status(ctx2, true), 7);
		expect("info array control: a good query in a child does not stop", array_status(ctx, true), 0);
		/* control: the same checks run on two defective implementations must see them */
		g_checks++;
		int f1 = array_faults(array_file_order, ctx), f2 = array_faults(array_count_all, ctx);
		if (!f1 || !f2) {
			printf("[bad] control: a defective GetTrophyInfoArray went unseen (%d, %d faults)\n", f1, f2);
			g_bad++;
		} else {
			printf("[trophy2] control (must fail): info array in file order %d fault(s), counting all %d "
			       "fault(s): seen\n", f1, f2);
		}
	}
	/* label 3: the language choice, text cuts at a 4-byte character, a data with no base game */
	{
		int c3x = 0;
		sceNpTrophy2CreateContext(&c3x, 0x1001, 3, 0);
		struct details d3;
		memset(&d3, 0x5a, sizeof d3);
		expect("label 3: trophy 10", sceNpTrophy2GetTrophyInfo(c3x, 1, 10, &d3, NULL), 0);
		expect("... the en-US texts (the system language), not the defaultLanguage's", !strcmp(d3.description, "us"), 1);
		expect("... a name of 127 bytes then a 4-byte character: the 127 bytes kept",
		       strlen(d3.name) == 127 && d3.name[126] == 'b', 1);
		expect("... a reward whose 4-byte character would cross the end: cut before it, 125 bytes",
		       strlen(d3.reward) == 125 && d3.reward[124] == 'c' && d3.reward[126] == 0, 1);
		expect("... group 2, gold", d3.group_id == 2 && d3.trophy_grade == 2, 1);
		struct game_details g3;
		expect("label 3: GetGameInfo", sceNpTrophy2GetGameInfo(c3x, 1, &g3, NULL), 0);
		expect("... one group (no base game), two trophies, the en-US title", g3.groups == 1 && g3.trophies == 2 &&
		       !strcmp(g3.title, "US"), 1);
		expect("label 3: GetGroupInfo of the base game, which no trophy uses, stops", game_status(c3x, -1, true), 7);
		expect("label 3 control: GetGroupInfo of group 2 does not stop", game_status(c3x, 2, true), 0);
	}
	snprintf(path, sizeof path, "%s/trophy03.ucp", dir);
	unlink(path);
	for (unsigned i = 0; i < 2; i++) {
		snprintf(path, sizeof path, "%s/trophy0%u.ucp", dir, i);
		unlink(path);
	}
	rmdir(dir);
	snprintf(path, sizeof path, "%s/sce_sys/uds/uds00.ucp", g_app0);
	unlink(path);
	snprintf(dir, sizeof dir, "%s/sce_sys/uds", g_app0);
	rmdir(dir);
	snprintf(dir, sizeof dir, "%s/sce_sys", g_app0);
	rmdir(dir);
	rmdir(g_app0);

	/* control: the id check must see a reused id */
	g_checks++;
	if (c3 == c1) {
		printf("[bad] control: a destroyed id came back\n");
		g_bad++;
	} else {
		printf("[trophy2] control (must fail): context %d is not the destroyed %d: seen\n", c3, c1);
	}
	printf("[trophy2] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
