// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpTrophy2. Trophies are local on a console (they unlock offline and sync
 * later), so this library works fully offline (the author, 2026-11-07): it reads the title's trophy
 * data and statistics rules from its own package, keeps each user's unlocks and statistics in a
 * record under the system root, and answers the four queries from them. Specification of
 * everything after the icon stops: research/clean-room/np.md (rewritten clean-room 2026-12-21).
 *
 * Sources, ranks as in docs/PS5-ALIGNMENT.md: the containers' format, what they hold and how the
 * titles' data ties trophies to statistics are read from the five titles' own files (rank 2); the
 * output layouts, the grades' numbers, the base game's group -1, the error codes and the platinum
 * rule are emulators' (rank 6); the record folder /user/trophy2/nobackup/ is the console's (rank 4),
 * the record's file name and format are Ariel's own (np.md 7, T1: one JSON document per user and
 * service label). Statistics: only latest and max, Ariel's reading of the titles' rules
 * (docs/PS5-ALIGNMENT.md records the deviation); an _UnlockTrophy unlocks directly and count
 * statistics are not modelled yet (T3). A case whose console answer is not known, or a title's
 * damaged data, stops the run with a named message: nothing is invented.
 *
 * NP_TROPHY2_MUTATION (0 in every real build) breaks one rule for the test's library controls
 * (system/Makefile builds 1..21): 1 a locked trophy's progress is not capped at its target; 2 a
 * statistic's minValue is ignored; 3 a statistic defined again takes the later definition; 4 a
 * trophy id listed twice is accepted; 5 gt answers as ge; 6 lt answers as le; 7 the container's size
 * field, 8 its table's place and 9 its files' places are not checked; 10 a title without an id gets a
 * record folder all the same; 11 a write error before the last flush is not seen; 12 a filter with
 * unknown members is used; 13 a rule that writes a skipped statistic gets a line of its own; 14 a
 * trophy's later texts replace its first; 15 ge answers as gt; 16 le answers as lt; 17 the
 * container's version is not checked; 18 a udsStatId that is not an id is accepted; 19 a rule whose
 * condition has unknown members is used; 20 hidden is read from hasReward; 21 a tropmeta file
 * without titleMetadata or trophyMetadata is accepted.
 */
#include <endian.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "json_read.h"
#include "np_trophy2.h"
#include "process.h"

#ifndef NP_TROPHY2_MUTATION
#define NP_TROPHY2_MUTATION 0
#endif

#define TROPHY2_ERROR_ICON_FILE_NOT_FOUND ((int)0x80553911)   /* NpTrophy2Constants.hpp, -2141898479 */
#define TROPHY2_ERROR_INVALID_TROPHY_ID   ((int)0x8055390A)   /* NpTrophy2Constants.hpp, -2141898486 */
#define TROPHY2_MAX_CONTEXTS 16

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_next = 1;   /* NP_TROPHY2_CONTEXT_DEFAULT */
static struct { int id; int32_t user_id; uint32_t service_label; } g_ctx[TROPHY2_MAX_CONTEXTS];
static void *g_unlock_callback, *g_unlock_user;

/* int sceNpTrophy2CreateContext(int *context, int userId, uint32_t serviceLabel, uint64_t options):
 * ids count up from 1 (AnyPS5); a null output stops the run (AnyPS5 throws: not known) */
int sceNpTrophy2CreateContext(int *context, int32_t user_id, uint32_t service_label, uint64_t options)
{
	ARIEL_CALL("%p, %d, %u, %#lx", (void *)context, user_id, service_label, (unsigned long)options);
	if (!context)
		ariel_stop("sceNpTrophy2CreateContext: a null output (AnyPS5 throws: the console's answer is not known)\n");
	pthread_mutex_lock(&g_lock);
	int slot = -1;
	for (int i = 0; i < TROPHY2_MAX_CONTEXTS && slot < 0; i++)
		if (!g_ctx[i].id)
			slot = i;
	if (slot >= 0) {
		g_ctx[slot].id = g_next++;
		g_ctx[slot].user_id = user_id;
		g_ctx[slot].service_label = service_label;
		*context = g_ctx[slot].id;
	}
	pthread_mutex_unlock(&g_lock);
	if (slot < 0)
		ariel_stop("sceNpTrophy2CreateContext: more than 16 contexts in Ariel (the console's limit is not known)\n");
	printf("[trophy2] context %d: user %#x, service label %u\n", *context, (unsigned)user_id, service_label);
	return 0;
}

int sceNpTrophy2DestroyContext(int context)
{
	ARIEL_CALL("%d", context);
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < TROPHY2_MAX_CONTEXTS; i++)
		if (g_ctx[i].id == context)
			g_ctx[i].id = 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* nothing is checked or recorded (AnyPS5) */
int sceNpTrophy2RegisterContext(int context, int handle, uint64_t options)
{
	ARIEL_CALL("%d, %d, %#lx", context, handle, (unsigned long)options);
	return 0;
}

/* a handle carries no state: always 1 (NP_TROPHY2_HANDLE_DEFAULT) */
int sceNpTrophy2CreateHandle(int *handle)
{
	ARIEL_CALL("%p", (void *)handle);
	if (!handle)
		ariel_stop("sceNpTrophy2CreateHandle: a null output (AnyPS5 throws: the console's answer is not known)\n");
	*handle = 1;
	return 0;
}

int sceNpTrophy2DestroyHandle(int handle)
{
	ARIEL_CALL("%d", handle);
	return 0;
}

/* the handle carries no state: aborting it answers 0 (AnyPS5 libSceNpTrophy2/src/Handle.cpp:26-29) */
int sceNpTrophy2AbortHandle(int handle)
{
	ARIEL_CALL("%d", handle);
	return 0;
}

/* the callback is kept and never called: neither its arguments nor the moment a console would call
 * it is known (AnyPS5's note) */
int sceNpTrophy2RegisterUnlockCallback(void *callback, void *user)
{
	ARIEL_CALL("%p, %p", callback, user);
	pthread_mutex_lock(&g_lock);
	g_unlock_callback = callback;
	g_unlock_user = user;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceNpTrophy2UnregisterUnlockCallback(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	g_unlock_callback = g_unlock_user = NULL;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* the system's trophy list: Ariel has no system UI yet, so nothing is shown (AnyPS5 alike) */
int sceNpTrophy2ShowTrophyList(int context)
{
	ARIEL_CALL("%d", context);
	printf("[trophy2] the title asked for the trophy list (context %d): no system UI yet\n", context);
	return 0;
}

/* int sceNpTrophy2GetRewardIcon(int context, int handle, int rewardId, void *buffer, size_t *size):
 * no reward icon: size 0, icon not found (AnyPS5, from a title's PSNCore.prx and SharpProspero) */
int sceNpTrophy2GetRewardIcon(int context, int handle, int reward, void *buffer, uint64_t *size)
{
	ARIEL_CALL("%d, %d, %d, %p, %p", context, handle, reward, buffer, (void *)size);
	if (size)
		*size = 0;
	return TROPHY2_ERROR_ICON_FILE_NOT_FOUND;
}

/* the icons of the title's trophy data: the next step */
#define TROPHY2_NEEDS_PACKAGE(name)                                                                       \
	int name(void)                                                                                    \
	{                                                                                                 \
		ariel_stop(#name ": Ariel does not read the icons of the title's trophy data yet\n");     \
		return 0;                                                                                 \
	}
TROPHY2_NEEDS_PACKAGE(sceNpTrophy2GetGameIcon)
TROPHY2_NEEDS_PACKAGE(sceNpTrophy2GetGroupIcon)
TROPHY2_NEEDS_PACKAGE(sceNpTrophy2GetTrophyIcon)

/* ==== the title's trophy data, its statistics rules and the user's records ====
 * research/clean-room/np.md 2, 3.1, 3.3 and 7 (T1, T3, T5, T6) */

#define CONTAINER_MAGIC   0xB228C60Au
#define CONTAINER_VERSION 1u
#define TABLE_PREFACE     0x20u         /* the file table's own header, before its first entry */
#define TROPHY2_JSON_MAX (16u << 20)    /* one JSON file read whole (Ariel's bound, np.md 4.3) */
#define RECORD_FORMAT    "ariel-trophy2-record"
#define RECORD_VERSION   1

int ariel_app0_path(const char *path, char *out, size_t outsz);
int sceSystemServiceParamGetInt(int id, int32_t *value);
uint64_t ariel_rtc_current_tick(void);

enum { GRADE_PLATINUM = 1, GRADE_GOLD, GRADE_SILVER, GRADE_BRONZE };
/* how a statistic's value stands to a target; a comparator is the set of the orders it accepts */
enum { ORDER_BELOW = 1, ORDER_EQUAL = 2, ORDER_ABOVE = 4 };
enum { FILTER_NONE, FILTER_NUMBER, FILTER_TEXT };

static const struct { const char *name; unsigned accepts; } g_comparators[] = {
	{ "ge", ORDER_ABOVE | (NP_TROPHY2_MUTATION == 15 ? 0 : ORDER_EQUAL) },
	{ "gt", ORDER_ABOVE | (NP_TROPHY2_MUTATION == 5 ? ORDER_EQUAL : 0) },
	{ "le", ORDER_BELOW | (NP_TROPHY2_MUTATION == 16 ? 0 : ORDER_EQUAL) },
	{ "lt", ORDER_BELOW | (NP_TROPHY2_MUTATION == 6 ? ORDER_EQUAL : 0) },
};

/* the progress percentage's points per grade (np.md 4.2, T6): the ratio of PSN's published bronze
 * 15, silver 30, gold 90; the platinum left out (rank 6) */
static const unsigned g_points[5] = { 0, 0, 6, 2, 1 };

/* sceSystemServiceParamGetInt id 1's language numbers (the SDK's, as Kyty's LibSystemService.cpp and
 * another emulator agree, rank 5) as the tags the titles' own data spells (rank 2); 21, 26, 27 and
 * 28 have no tag a title showed yet; 30 as uk-UA is an assumption (np.md 4.1, T5) */
static const char *const g_lang_tags[] = {
	"ja-JP", "en-US", "fr-FR", "es-ES", "de-DE", "it-IT", "nl-NL", "pt-PT", "ru-RU", "ko-KR",
	"zh-Hant", "zh-Hans", "fi-FI", "sv-SE", "da-DK", "no-NO", "pl-PL", "pt-BR", "en-GB", "tr-TR",
	"es-419", NULL, "fr-CA", "cs-CZ", "hu-HU", "el-GR", NULL, NULL, NULL, "id-ID",
	"uk-UA",
};

struct trophy {
	int32_t id;
	int grade;
	int32_t group;                  /* -1: the base game */
	int32_t platinum;               /* the platinum it names, -1 none */
	bool hidden, has_reward, progressive;
	bool has_condition, has_stat, has_target;
	unsigned accepts;               /* its comparator's orders, 0 without a usable one */
	uint64_t stat, target;
	bool has_texts;                 /* its trophyMetadata entry was read (the first one holds) */
	char *name, *detail, *reward;   /* NULL: "" */
};

struct group { int32_t id; char *name; };

struct stat_def {
	uint64_t id;
	bool supported;                 /* its aggregation and data type are */
	bool used;                      /* else skipped: kept so that its id is known */
	bool max;                       /* else latest */
	uint64_t lo, hi, start;
};

struct rule {
	char *event;
	int filter;
	char *filter_path;
	uint64_t filter_number;
	char *filter_text;
	char *input;
	size_t stat;                    /* index in the label's statistics */
	bool logged;                    /* its first problem in the run was logged */
};

struct label_data {
	uint32_t label;
	bool has_trophies, has_rules;
	struct trophy *t;               /* ascending id */
	size_t nt;
	struct group *g;                /* ascending id */
	size_t ng;
	char *title;
	struct stat_def *s;             /* each id's first definition, the skipped ones included */
	size_t ns;
	struct rule *r;
	size_t nr;
	struct label_data *next;
};

struct unlock_rec { int32_t id; uint64_t tick; };
struct stat_rec { uint64_t id, value; };
struct record {
	int32_t user;
	uint32_t label;
	struct unlock_rec *u;           /* in unlock order */
	size_t nu, cu;
	struct stat_rec *v;             /* in first-write order */
	size_t nv, cv;
	struct record *next;
};

/* the data and the records; g_lock (the contexts) is never taken while this is held */
static pthread_mutex_t g_data_lock = PTHREAD_MUTEX_INITIALIZER;
static struct label_data *g_labels;
static struct record *g_records;

static void *t2_alloc(size_t n)
{
	void *p = calloc(1, n ? n : 1);
	if (!p)
		ariel_stop("libSceNpTrophy2: out of host memory\n");
	return p;
}

static void *t2_grow(void *p, size_t *cap, size_t need, size_t each)
{
	if (need <= *cap)
		return p;
	size_t cap2 = *cap ? *cap * 2 : 8;
	while (cap2 < need)
		cap2 *= 2;
	void *q = realloc(p, cap2 * each);
	if (!q)
		ariel_stop("libSceNpTrophy2: out of host memory\n");
	*cap = cap2;
	return q;
}

static char *t2_strdup(const char *s)
{
	size_t n = strlen(s);
	char *c = t2_alloc(n + 1);
	memcpy(c, s, n);
	return c;
}

/* the run stops: the title's data or a record is damaged (Ariel's rule: never guessed at) */
static void data_stop(const char *file, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void data_stop(const char *file, const char *fmt, ...)
{
	char why[1600];
	int at = snprintf(why, 1100, "libSceNpTrophy2: %s: ", file);
	if (at < 0 || at >= 1100)
		at = 1099;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(why + at, sizeof why - (size_t)at - 2, fmt, ap);
	va_end(ap);
	strcat(why, "\n");
	ariel_stop(why);
}

static int read_all(int fd, void *buf, size_t n, uint64_t off)
{
	for (size_t done = 0; done < n;) {
		ssize_t r = pread(fd, (uint8_t *)buf + done, n - done, (off_t)(off + done));
		if (r <= 0)
			return -1;
		done += (size_t)r;
	}
	return 0;
}

/* ---- the container (np.md 2): its records as they lie in the file, big-endian ---- */

struct container_head {
	uint32_t magic, version;
	uint64_t size;                  /* the whole container's */
	uint32_t files, table;          /* the file count, the table's offset */
	uint8_t unread[0x28];
};
struct container_file {
	char name[0x20];                /* NUL-padded */
	uint64_t offset, length;
	uint8_t unread[0x10];
};
_Static_assert(sizeof(struct container_head) == 0x40, "the container's header is 0x40 bytes");
_Static_assert(sizeof(struct container_file) == 0x40, "a file table entry is 0x40 bytes");

struct container {
	const char *path;               /* the console path, for messages */
	int fd;
	uint32_t files;
	struct container_file *file;    /* offset and length in host order, inside the file */
};

/* false when the title has no container at this path; true with it open and every place its header
 * and its table name checked against the file */
static bool container_open(struct container *c, const char *path)
{
	char host[4096];
	*c = (struct container){ .path = path, .fd = -1 };
	if (ariel_app0_path(path, host, sizeof host))
		return false;
	struct stat st;
	struct container_head head;
	c->fd = open(host, O_RDONLY | O_CLOEXEC);
	if (c->fd < 0 || fstat(c->fd, &st))
		data_stop(path, "cannot be read");
	uint64_t whole = (uint64_t)st.st_size;
	if (read_all(c->fd, &head, sizeof head, 0))
		data_stop(path, "shorter than its 0x40-byte header");
	if (be32toh(head.magic) != CONTAINER_MAGIC)
		data_stop(path, "magic %#x, not %#x", be32toh(head.magic), CONTAINER_MAGIC);
	if (be32toh(head.version) != CONTAINER_VERSION && NP_TROPHY2_MUTATION != 17)
		data_stop(path, "version %u, not %u", be32toh(head.version), CONTAINER_VERSION);
	if (be64toh(head.size) != whole && NP_TROPHY2_MUTATION != 7)
		data_stop(path, "its size field %llu is not the file's size %llu",
			  (unsigned long long)be64toh(head.size), (unsigned long long)whole);
	c->files = be32toh(head.files);
	uint64_t table = be32toh(head.table), entries = table + TABLE_PREFACE;
	uint64_t bytes = (uint64_t)c->files * sizeof *c->file;
	if ((table < sizeof head || entries + bytes > whole) && NP_TROPHY2_MUTATION != 8)
		data_stop(path, "its file table (at %#llx, %u files) does not fit in the file",
			  (unsigned long long)table, c->files);
	c->file = t2_alloc(bytes);
	if (read_all(c->fd, c->file, bytes, entries))
		data_stop(path, "its file table cannot be read");
	for (struct container_file *f = c->file; f < c->file + c->files; f++) {
		f->offset = be64toh(f->offset);
		f->length = be64toh(f->length);
		if ((f->offset > whole || f->length > whole - f->offset) && NP_TROPHY2_MUTATION != 9)
			data_stop(path, "%.*s lies outside the file", (int)sizeof f->name, f->name);
	}
	return true;
}

/* a file of the container read whole and NUL-terminated, NULL when the container has none */
static char *container_read(const struct container *c, const char *name, size_t *len)
{
	const struct container_file *f = c->file, *end = c->file + c->files;
	if (strlen(name) > sizeof f->name)
		return NULL;
	while (f < end && strncmp(f->name, name, sizeof f->name))
		f++;
	if (f == end)
		return NULL;
	if (f->length > TROPHY2_JSON_MAX)
		data_stop(c->path, "%s is larger than 16 MiB", name);
	*len = (size_t)f->length;
	char *text = t2_alloc(*len + 1);
	if (read_all(c->fd, text, *len, f->offset))
		data_stop(c->path, "%s cannot be read", name);
	return text;
}

static void container_close(struct container *c)
{
	close(c->fd);
	free(c->file);
}

static void json_load(struct jr_doc *d, const char *file, const char *member, const char *text, size_t n)
{
	char err[200];
	if (jr_parse(d, text, n, err, sizeof err))
		data_stop(file, "%s is not JSON (%s)", member, err);
}

/* a number or digit string that is a trophy or group id (0..2147483647) */
static bool id_of(const struct jr_doc *d, uint32_t n, int32_t *out)
{
	uint64_t v;
	if (jr_unsigned(d, n, &v) || v > INT32_MAX)
		return false;
	*out = (int32_t)v;
	return true;
}

static const char *string_of(const struct jr_doc *d, uint32_t object, const char *name)
{
	uint32_t n = jr_get_type(d, object, name, JR_STRING);
	return n ? jr_text(d, n) : NULL;
}

/* a member a reader knows by name, and its value's node (0: absent) */
struct field { const char *name; uint32_t node; };

/* finds every field of an object in one pass; the answer is how many of its members no field took
 * (a name given a second time included: the first one counts) */
static unsigned fields_take(const struct jr_doc *d, uint32_t object, struct field *f, size_t n)
{
	unsigned others = 0;
	if (!object || d->node[object].type != JR_OBJECT)
		return 0;
	for (uint32_t m = d->node[object].first; m; m = d->node[m].next) {
		size_t i = 0;
		while (i < n && (f[i].node || strcmp(d->arena + d->node[m].key, f[i].name)))
			i++;
		if (i < n)
			f[i].node = m;
		else
			others++;
	}
	return others;
}
#define FIELDS_TAKE(d, object, f) fields_take(d, object, f, sizeof(f) / sizeof((f)[0]))

#define EACH(d, parent, m) for (uint32_t m = (d)->node[parent].first; m; m = (d)->node[m].next)

/* ---- the trophy data of a label ---- */

static int by_trophy_id(const void *a, const void *b)
{
	int32_t x = ((const struct trophy *)a)->id, y = ((const struct trophy *)b)->id;
	return (x > y) - (x < y);
}

static int by_int32(const void *a, const void *b)
{
	int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
	return (x > y) - (x < y);
}

static struct trophy *trophy_find(const struct label_data *ld, int32_t id)
{
	struct trophy key = { .id = id };
	return ld->nt ? bsearch(&key, ld->t, ld->nt, sizeof *ld->t, by_trophy_id) : NULL;
}

static struct group *group_find(const struct label_data *ld, int32_t id)
{
	for (size_t i = 0; i < ld->ng; i++)
		if (ld->g[i].id == id)
			return &ld->g[i];
	return NULL;
}

/* an optional id: 'none' when absent, a stop when it is there and is not one */
static int32_t optional_id(const struct jr_doc *d, const struct field *f, int32_t none, const char *file, int32_t trophy)
{
	int32_t id = none;
	if (f->node && !id_of(d, f->node, &id))
		data_stop(file, "trophy %d: its %s is not an id", trophy, f->name);
	return id;
}

/* what unlocks a trophy through a statistic; a comparator or target that is not usable is left out
 * (the trophy then never unlocks this way: a load line says so), a bad statistic id stops */
static void condition_read(struct trophy *t, const struct jr_doc *d, uint32_t condition, const char *file)
{
	uint32_t stat = jr_get(d, condition, "udsStatId");
	const char *comparator = string_of(d, condition, "comparator");
	t->has_condition = true;
	t->progressive = jr_true(d, jr_get(d, condition, "progressive"));
	t->has_target = !jr_unsigned(d, jr_get(d, condition, "targetValue"), &t->target);
	for (size_t i = 0; comparator && i < sizeof g_comparators / sizeof g_comparators[0]; i++)
		if (!strcmp(comparator, g_comparators[i].name))
			t->accepts = g_comparators[i].accepts;
	t->has_stat = stat != 0;
	if (stat && jr_unsigned(d, stat, &t->stat) && NP_TROPHY2_MUTATION != 18)
		data_stop(file, "trophy %d: its udsStatId is not an id", t->id);
}

/* the trophy at place 'index' of tropconf.json's array */
static struct trophy trophy_read(const struct jr_doc *d, uint32_t node, size_t index, const char *file)
{
	static const char letters[] = "PGSB";   /* in the order of the grades' numbers */
	enum { ID, GRADE, HIDDEN, REWARD, GROUP, PLATINUM, CONDITION };
	struct field f[] = {
		[ID] = { "id", 0 }, [GRADE] = { "grade", 0 }, [HIDDEN] = { "hidden", 0 },
		[REWARD] = { "hasReward", 0 }, [GROUP] = { "groupId", 0 },
		[PLATINUM] = { "platinumTrophyId", 0 }, [CONDITION] = { "unlockCondition", 0 },
	};
	struct trophy t = { 0 };
	FIELDS_TAKE(d, node, f);
	if (!id_of(d, f[ID].node, &t.id))
		data_stop(file, "tropconf.json: trophies[%zu] has no valid id", index);
	const struct jr_node *grade = f[GRADE].node ? &d->node[f[GRADE].node] : NULL;
	const char *at = grade && grade->type == JR_STRING && grade->len == 1 ?
			 strchr(letters, jr_text(d, f[GRADE].node)[0]) : NULL;
	if (!at || !*at)
		data_stop(file, "trophy %d: its grade is not one of P, G, S, B", t.id);
	t.grade = GRADE_PLATINUM + (int)(at - letters);
	t.hidden = jr_true(d, f[NP_TROPHY2_MUTATION == 20 ? REWARD : HIDDEN].node);
	t.has_reward = jr_true(d, f[REWARD].node);
	t.group = optional_id(d, &f[GROUP], -1, file, t.id);
	t.platinum = optional_id(d, &f[PLATINUM], -1, file, t.id);
	if (f[CONDITION].node)
		condition_read(&t, d, f[CONDITION].node, file);
	return t;
}

/* the system language's tag, NULL when it has none (np.md 4.1) */
static const char *system_tag(void)
{
	int32_t lang = -1;
	if (sceSystemServiceParamGetInt(1, &lang) || lang < 0 ||
	    (size_t)lang >= sizeof g_lang_tags / sizeof g_lang_tags[0])
		return NULL;
	return g_lang_tags[lang];
}

/* the texts of a tropmeta file: titleMetadata and trophyMetadata are always there, groupMetadata is
 * optional (np.md 2) */
static void metadata_apply(struct label_data *ld, const struct jr_doc *d, uint32_t md, const char *file,
			   const char *member)
{
	uint32_t game = jr_get_type(d, md, "titleMetadata", JR_OBJECT);
	uint32_t list = jr_get_type(d, md, "trophyMetadata", JR_ARRAY);
	if ((!game || !list) && NP_TROPHY2_MUTATION != 21)
		data_stop(file, "%s has no %s", member, !game ? "titleMetadata object" : "trophyMetadata array");
	const char *title = string_of(d, game, "name");
	ld->title = t2_strdup(title ? title : "");
	if (list)
		EACH(d, list, m) {
			int32_t id;
			struct trophy *t = id_of(d, jr_get(d, m, "id"), &id) ? trophy_find(ld, id) : NULL;
			if (!t || (t->has_texts && NP_TROPHY2_MUTATION != 14))
				continue;
			const char *name = string_of(d, m, "name"), *detail = string_of(d, m, "detail"),
				   *reward = string_of(d, m, "reward");
			t->has_texts = true;
			t->name = name ? t2_strdup(name) : NULL;
			t->detail = detail ? t2_strdup(detail) : NULL;
			t->reward = reward ? t2_strdup(reward) : NULL;
		}
	struct group *base = group_find(ld, -1);
	if (base)
		base->name = t2_strdup(ld->title);
	list = jr_get_type(d, md, "groupMetadata", JR_ARRAY);
	if (list)
		EACH(d, list, m) {
			int32_t id;
			const char *name = string_of(d, m, "name");
			struct group *g = name && id_of(d, jr_get(d, m, "id"), &id) ? group_find(ld, id) : NULL;
			if (g && g->id != -1) {
				free(g->name);
				g->name = t2_strdup(name);
			}
		}
}

static void trophies_load(struct label_data *ld)
{
	char file[64];
	snprintf(file, sizeof file, "/app0/sce_sys/trophy2/trophy%02u.ucp", ld->label);
	struct container c;
	if (!container_open(&c, file)) {
		printf("[trophy2] label %u: no trophy data (%s)\n", ld->label, file);
		return;
	}
	ld->has_trophies = true;
	size_t n = 0;
	char *text = container_read(&c, "tropconf.json", &n);
	if (!text)
		data_stop(file, "no tropconf.json");
	struct jr_doc d;
	json_load(&d, file, "tropconf.json", text, n);
	free(text);
	uint32_t list = jr_get_type(&d, 1, "trophies", JR_ARRAY);
	const char *def = string_of(&d, 1, "defaultLanguage");
	if (!list)
		data_stop(file, "tropconf.json has no trophies array");
	if (!def)
		data_stop(file, "tropconf.json has no defaultLanguage");
	char *def_tag = t2_strdup(def);
	size_t cap = 0;
	EACH(&d, list, m) {
		ld->t = t2_grow(ld->t, &cap, ld->nt + 1, sizeof *ld->t);
		ld->t[ld->nt] = trophy_read(&d, m, ld->nt, file);
		ld->nt++;
	}
	jr_free(&d);
	if (ld->nt)
		qsort(ld->t, ld->nt, sizeof *ld->t, by_trophy_id);
	for (size_t i = 1; i < ld->nt; i++)
		if (ld->t[i].id == ld->t[i - 1].id && NP_TROPHY2_MUTATION != 4)
			data_stop(file, "trophy %d is listed twice", ld->t[i].id);

	/* the groups the trophies use, ascending */
	int32_t *ids = t2_alloc(ld->nt * sizeof *ids);
	for (size_t i = 0; i < ld->nt; i++)
		ids[i] = ld->t[i].group;
	qsort(ids, ld->nt, sizeof *ids, by_int32);
	ld->g = t2_alloc(ld->nt * sizeof *ld->g);
	for (size_t i = 0; i < ld->nt; i++)
		if (!i || ids[i] != ids[i - 1])
			ld->g[ld->ng++].id = ids[i];
	free(ids);

	/* the texts: the system language, else en-US, else the data's default language */
	const char *tags[3] = { system_tag(), "en-US", def_tag };
	char member[96] = "";
	text = NULL;
	for (int k = 0; k < 3 && !text; k++)
		if (tags[k]) {
			snprintf(member, sizeof member, "tropmeta_%s.json", tags[k]);
			text = container_read(&c, member, &n);
		}
	if (!text)
		data_stop(file, "no tropmeta file for the system language, en-US or %s", def_tag);
	json_load(&d, file, member, text, n);
	free(text);
	uint32_t md = jr_get_type(&d, 1, "metadata", JR_OBJECT);
	if (!md)
		data_stop(file, "%s has no metadata object", member);
	metadata_apply(ld, &d, md, file, member);
	jr_free(&d);
	container_close(&c);
	printf("[trophy2] label %u: %zu trophies in %zu groups, texts from %s\n", ld->label, ld->nt, ld->ng, member);
	for (size_t i = 0; i < ld->nt; i++) {
		const struct trophy *t = &ld->t[i];
		if (t->has_condition && t->grade != GRADE_PLATINUM && (!t->accepts || !t->has_target))
			printf("[trophy2] label %u: trophy %d never unlocks through its statistic (no usable %s)\n", ld->label,
			       t->id, !t->accepts ? "comparator" : "targetValue");
	}
	free(def_tag);
}

/* ---- the statistics rules of a label ---- */

/* the definition that holds for an id, used or skipped: its first */
static const struct stat_def *stat_def_find(const struct label_data *ld, uint64_t id)
{
	for (size_t i = 0; i < ld->ns; i++) {
		const struct stat_def *s = &ld->s[NP_TROPHY2_MUTATION == 3 ? ld->ns - 1 - i : i];
		if (s->id == id)
			return s;
	}
	return NULL;
}

/* the largest value of a supported data type, 0 when it is not supported */
static uint64_t type_max(const char *type)
{
	if (!type)
		return 0;
	if (!strcmp(type, "uint32"))
		return UINT32_MAX;
	if (!strcmp(type, "uint64"))
		return UINT64_MAX;
	if (!strcmp(type, "int32"))
		return INT32_MAX;
	return 0;
}

/* one optional bound or start of a definition: absent (true, *v unchanged) or in [lo, hi] */
static bool bound_of(const struct jr_doc *d, uint32_t m, const char *name, uint64_t lo, uint64_t hi, uint64_t *v)
{
	uint32_t n = jr_get(d, m, name);
	uint64_t x;
	if (!n)
		return true;
	if (jr_unsigned(d, n, &x) || x < lo || x > hi)
		return false;
	*v = x;
	return true;
}

/* one definition's aggregation, type, range and start; NULL when it is used, else why it is not */
static const char *stat_def_read(struct stat_def *s, const struct jr_doc *d, uint32_t m)
{
	const char *aggregation = string_of(d, m, "aggregation");
	uint64_t top = type_max(string_of(d, m, "dataType"));
	s->max = aggregation && !strcmp(aggregation, "max");
	s->supported = top && (s->max || (aggregation && !strcmp(aggregation, "latest")));
	if (!s->supported)
		return "its aggregation or data type is not supported";
	s->hi = top;
	if (!bound_of(d, m, "minValue", 0, top, &s->lo) || !bound_of(d, m, "maxValue", 0, top, &s->hi) || s->hi < s->lo)
		return "a minValue or maxValue outside its type, or maxValue below minValue";
	if (NP_TROPHY2_MUTATION == 2)
		s->lo = 0;
	s->start = s->lo;
	if (s->max && !bound_of(d, m, "initialValue", s->lo, s->hi, &s->start))
		return "an initialValue outside its range";
	return NULL;
}

/* the definitions, each id's first one kept whether it is used or skipped; the number used */
static size_t stats_parse(struct label_data *ld, const struct jr_doc *d, uint32_t list)
{
	size_t cap = 0, used = 0, unsupported = 0;
	EACH(d, list, m) {
		struct stat_def s = { 0 };
		if (jr_unsigned(d, jr_get(d, m, "statId"), &s.id)) {
			printf("[trophy2] label %u: a statistic definition without a valid statId skipped\n", ld->label);
			continue;
		}
		if (stat_def_find(ld, s.id) && NP_TROPHY2_MUTATION != 3) {
			printf("[trophy2] label %u: statistic %llu defined again: the first definition holds\n", ld->label,
			       (unsigned long long)s.id);
			continue;
		}
		const char *why = stat_def_read(&s, d, m);
		s.used = !why;
		used += s.used;
		unsupported += !s.supported;
		if (s.supported && why)
			printf("[trophy2] label %u: statistic %llu skipped: %s\n", ld->label, (unsigned long long)s.id, why);
		ld->s = t2_grow(ld->s, &cap, ld->ns + 1, sizeof *ld->s);
		ld->s[ld->ns++] = s;
	}
	if (unsupported) {
		printf("[trophy2] label %u: %zu statistics skipped (only latest and max of uint32, uint64, int32):",
		       ld->label, unsupported);
		for (size_t i = 0; i < ld->ns; i++)
			if (!ld->s[i].supported)
				printf(" %llu", (unsigned long long)ld->s[i].id);
		printf("\n");
	}
	return used;
}

/* "$." then names of letters, digits and '_' joined by single dots; the path without "$.", or NULL */
static const char *path_of(const char *s)
{
	if (!s || strncmp(s, "$.", 2))
		return NULL;
	const char *p = s + 2;
	bool name = false;
	for (const char *c = p; *c; c++) {
		bool word = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_';
		if (word)
			name = true;
		else if (*c == '.' && name)
			name = false;
		else
			return NULL;
	}
	return name ? p : NULL;
}

/* a field's text when it is a string, else NULL */
static const char *field_text(const struct jr_doc *d, const struct field *f)
{
	return f->node && d->node[f->node].type == JR_STRING ? jr_text(d, f->node) : NULL;
}

/* the filter of a rule's condition; NULL when it is usable, else why not */
static const char *filter_read(struct rule *r, const struct jr_doc *d, uint32_t property)
{
	enum { PATH, COMPARATOR, VALUE };
	struct field f[] = { [PATH] = { "path", 0 }, [COMPARATOR] = { "comparator", 0 }, [VALUE] = { "value", 0 } };
	unsigned others = FIELDS_TAKE(d, property, f);
	const char *path = path_of(field_text(d, &f[PATH])), *comparator = field_text(d, &f[COMPARATOR]);
	const char *text = field_text(d, &f[VALUE]);
	if (others && NP_TROPHY2_MUTATION != 12)
		return "a filter with members other than path, comparator and value";
	if (!comparator || strcmp(comparator, "=="))
		return "a filter comparator other than ==";
	if (!path)
		return "a filter path that is not a property path";
	if (!jr_unsigned(d, f[VALUE].node, &r->filter_number))
		r->filter = FILTER_NUMBER;
	else if (text)
		r->filter = FILTER_TEXT;
	else
		return "a filter value that is neither an unsigned integer nor a string";
	r->filter_path = t2_strdup(path);
	r->filter_text = r->filter == FILTER_TEXT ? t2_strdup(text) : NULL;
	return NULL;
}

/* the action's input and the condition of a rule whose statistic is used; NULL when the rule is
 * usable, else why not */
static const char *rule_read(struct rule *r, const struct jr_doc *d, uint32_t m)
{
	struct field action[] = { { "input", 0 }, { "output", 0 } };
	struct field condition[] = { { "eventName", 0 }, { "property", 0 } };
	unsigned action_others = FIELDS_TAKE(d, jr_get(d, m, "action"), action);
	unsigned condition_others = FIELDS_TAKE(d, jr_get(d, m, "condition"), condition);
	const char *input = path_of(field_text(d, &action[0])), *event = field_text(d, &condition[0]);
	if (!input || action_others)
		return "an action other than exactly an input property path and an output";
	if (!event || (condition_others && NP_TROPHY2_MUTATION != 19))
		return "a condition other than an eventName and at most one property";
	const char *why = condition[1].node ? filter_read(r, d, condition[1].node) : NULL;
	if (why)
		return why;
	r->event = t2_strdup(event);
	r->input = t2_strdup(input);
	return NULL;
}

static void rules_load(struct label_data *ld)
{
	char file[64];
	snprintf(file, sizeof file, "/app0/sce_sys/uds/uds%02u.ucp", ld->label);
	struct container c;
	if (!container_open(&c, file)) {
		printf("[trophy2] label %u: no statistics rules (%s): posted events change no statistic\n", ld->label, file);
		return;
	}
	ld->has_rules = true;
	size_t n = 0;
	char *defs = container_read(&c, "stats_definition.json", &n);
	if (!defs)
		data_stop(file, "no stats_definition.json");
	struct jr_doc d;
	json_load(&d, file, "stats_definition.json", defs, n);
	free(defs);
	uint32_t list = jr_get_type(&d, 1, "statDefinitionArray", JR_ARRAY);
	if (!list)
		data_stop(file, "stats_definition.json has no statDefinitionArray");
	size_t used = stats_parse(ld, &d, list);
	jr_free(&d);

	char *rules = container_read(&c, "stats_extraction.json", &n);
	if (!rules)
		data_stop(file, "no stats_extraction.json");
	json_load(&d, file, "stats_extraction.json", rules, n);
	free(rules);
	container_close(&c);
	list = jr_get_type(&d, 1, "statsExtractionRuleArray", JR_ARRAY);
	if (!list)
		data_stop(file, "stats_extraction.json has no statsExtractionRuleArray");
	/* the statistic a rule writes is looked at first: a rule of a skipped one is only counted,
	 * whatever its form (np.md 3.3) */
	size_t cap = 0;
	unsigned index = 0, to_skipped = 0;
	EACH(&d, list, m) {
		uint64_t id;
		uint32_t output = jr_get_type(&d, jr_get(&d, m, "action"), "output", JR_OBJECT);
		const struct stat_def *s = jr_unsigned(&d, jr_get(&d, output, "statId"), &id) ? NULL : stat_def_find(ld, id);
		struct rule r = { .stat = s ? (size_t)(s - ld->s) : 0 };
		const char *why = !s ? "its output names no defined statistic" :
				  !s->used ? "it writes a skipped statistic" : rule_read(&r, &d, m);
		if (!why) {
			ld->r = t2_grow(ld->r, &cap, ld->nr + 1, sizeof *ld->r);
			ld->r[ld->nr++] = r;
		} else if (s && !s->used && NP_TROPHY2_MUTATION != 13) {
			to_skipped++;
		} else {
			printf("[trophy2] label %u: statistics rule %u skipped: %s\n", ld->label, index, why);
		}
		index++;
	}
	jr_free(&d);
	if (to_skipped)
		printf("[trophy2] label %u: %u statistics rules skipped: they write a skipped statistic\n", ld->label,
		       to_skipped);
	printf("[trophy2] label %u: %zu statistics, %zu rules used\n", ld->label, used, ld->nr);
}

/* a progressive trophy whose statistic is skipped or written by no rule never unlocks */
static void progressive_check(const struct label_data *ld)
{
	for (size_t i = 0; i < ld->nt; i++) {
		const struct trophy *t = &ld->t[i];
		if (!t->progressive || t->grade == GRADE_PLATINUM)
			continue;
		const struct stat_def *s = t->has_stat ? stat_def_find(ld, t->stat) : NULL;
		bool written = false;
		if (s && !s->used)
			s = NULL;
		for (size_t k = 0; s && k < ld->nr; k++)
			written |= ld->r[k].stat == (size_t)(s - ld->s);
		if (!written)
			printf("[trophy2] label %u: progressive trophy %d never unlocks: its statistic is %s\n", ld->label,
			       t->id, !t->has_stat ? "not named" : !s ? "skipped or not defined" : "written by no rule");
	}
}

/* the data of a label, read at its first use and kept for the run; g_data_lock held */
static struct label_data *label_get(uint32_t label)
{
	for (struct label_data *ld = g_labels; ld; ld = ld->next)
		if (ld->label == label)
			return ld;
	struct label_data *ld = t2_alloc(sizeof *ld);
	ld->label = label;
	trophies_load(ld);
	rules_load(ld);
	progressive_check(ld);
	ld->next = g_labels;
	g_labels = ld;
	return ld;
}

/* ---- the records (np.md 7, T1): one JSON document per user and label,
 * <root>/user/trophy2/nobackup/<title id>/<user %08x>_<label>.json ---- */

static void record_path(const struct record *rec, char *path, size_t n, char *dir, size_t dn)
{
	char console[256];
	const char *title = ariel_title_id();
	if (!title && NP_TROPHY2_MUTATION != 10)
		ariel_stop("libSceNpTrophy2: the title has no title id (no param.json), so its trophy records have no "
			   "folder of their own\n");
	snprintf(console, sizeof console, "/user/trophy2/nobackup/%s", title ? title : "(null)");
	if (ariel_root_path(dir, dn, console))
		ariel_stop("libSceNpTrophy2: the trophy record folder's path is too long\n");
	snprintf(console + strlen(console), sizeof console - strlen(console), "/%08x_%u.json", (unsigned)rec->user,
		 rec->label);
	if (ariel_root_path(path, n, console))
		ariel_stop("libSceNpTrophy2: a trophy record's path is too long\n");
}

static struct unlock_rec *unlock_find(const struct record *rec, int32_t id)
{
	for (size_t i = 0; i < rec->nu; i++)
		if (rec->u[i].id == id)
			return &rec->u[i];
	return NULL;
}

static struct stat_rec *stat_find(const struct record *rec, uint64_t id)
{
	for (size_t i = 0; i < rec->nv; i++)
		if (rec->v[i].id == id)
			return &rec->v[i];
	return NULL;
}

static void unlock_add(struct record *rec, int32_t id, uint64_t tick)
{
	rec->u = t2_grow(rec->u, &rec->cu, rec->nu + 1, sizeof *rec->u);
	rec->u[rec->nu++] = (struct unlock_rec){ id, tick };
}

static void stat_set(struct record *rec, uint64_t id, uint64_t value)
{
	struct stat_rec *s = stat_find(rec, id);
	if (!s) {
		rec->v = t2_grow(rec->v, &rec->cv, rec->nv + 1, sizeof *rec->v);
		s = &rec->v[rec->nv++];
		s->id = id;
	}
	s->value = value;
}

static void record_load(struct record *rec)
{
	char path[1024], dir[1024];
	record_path(rec, path, sizeof path, dir, sizeof dir);
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		if (errno == ENOENT)
			return;
		data_stop(path, "cannot be read");
	}
	struct stat st;
	if (fstat(fd, &st) || st.st_size > TROPHY2_JSON_MAX)
		data_stop(path, "cannot be read, or is larger than 16 MiB");
	char *text = t2_alloc((size_t)st.st_size + 1);
	if (read_all(fd, text, (size_t)st.st_size, 0))
		data_stop(path, "cannot be read");
	close(fd);
	struct jr_doc d;
	char err[200];
	if (jr_parse(&d, text, (size_t)st.st_size, err, sizeof err))
		data_stop(path, "not a trophy record (%s)", err);
	free(text);
	const char *format = string_of(&d, 1, "format");
	uint64_t version = 0;
	uint32_t un = jr_get_type(&d, 1, "unlocked", JR_ARRAY), sv = jr_get_type(&d, 1, "statistics", JR_ARRAY);
	if (!format || strcmp(format, RECORD_FORMAT) || jr_unsigned(&d, jr_get(&d, 1, "version"), &version) ||
	    version != RECORD_VERSION || !un || !sv)
		data_stop(path, "not a trophy record of format \"%s\" version %d with unlocked and statistics arrays",
			  RECORD_FORMAT, RECORD_VERSION);
	EACH(&d, un, m) {
		int32_t id = 0;
		uint64_t tick;
		if (!id_of(&d, jr_get(&d, m, "trophyId"), &id) || jr_unsigned(&d, jr_get(&d, m, "tick"), &tick))
			data_stop(path, "an unlocked entry without a trophyId and a tick");
		if (unlock_find(rec, id))
			data_stop(path, "trophy %d is unlocked twice", id);
		unlock_add(rec, id, tick);
	}
	EACH(&d, sv, m) {
		uint64_t id, value;
		if (jr_unsigned(&d, jr_get(&d, m, "statId"), &id) || jr_unsigned(&d, jr_get(&d, m, "value"), &value))
			data_stop(path, "a statistics entry without a statId and a value");
		if (stat_find(rec, id))
			data_stop(path, "statistic %llu is listed twice", (unsigned long long)id);
		stat_set(rec, id, value);
	}
	jr_free(&d);
	printf("[trophy2] user %#x label %u: record read (%zu unlocked, %zu statistics)\n", (unsigned)rec->user,
	       rec->label, rec->nu, rec->nv);
}

/* the record written whole to a new file, flushed to disk and renamed over the old one */
static void record_save(const struct record *rec)
{
	char path[1024], dir[1024], tmp[1040];
	record_path(rec, path, sizeof path, dir, sizeof dir);
	if (ariel_mkdir_p(dir))
		data_stop(dir, "cannot be made");
	snprintf(tmp, sizeof tmp, "%s.new", path);
	int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	FILE *f = fd >= 0 ? fdopen(fd, "w") : NULL;
	if (!f)
		data_stop(tmp, "cannot be written");
	ariel_root_own_fd(fd);
	fprintf(f, "{\"format\":\"%s\",\"version\":%d,\"unlocked\":[", RECORD_FORMAT, RECORD_VERSION);
	for (size_t i = 0; i < rec->nu; i++)
		fprintf(f, "%s{\"trophyId\":%d,\"tick\":%llu}", i ? "," : "", rec->u[i].id,
			(unsigned long long)rec->u[i].tick);
	fprintf(f, "],\"statistics\":[");
	for (size_t i = 0; i < rec->nv; i++)
		fprintf(f, "%s{\"statId\":%llu,\"value\":%llu}", i ? "," : "", (unsigned long long)rec->v[i].id,
			(unsigned long long)rec->v[i].value);
	fprintf(f, "]}\n");
	/* the stream's error flag too: a write that failed before this flush can leave a short file although
	 * the flush succeeds, and that must not replace the good record */
	bool lost = fflush(f) || (ferror(f) && NP_TROPHY2_MUTATION != 11) || fsync(fd);
	if (fclose(f) || lost || rename(tmp, path))
		data_stop(path, "cannot be written");
}

/* the record of a user and label, read at its first use; g_data_lock held */
static struct record *record_get(int32_t user, uint32_t label)
{
	for (struct record *r = g_records; r; r = r->next)
		if (r->user == user && r->label == label)
			return r;
	struct record *r = t2_alloc(sizeof *r);
	r->user = user;
	r->label = label;
	record_load(r);
	r->next = g_records;
	g_records = r;
	return r;
}

/* ---- unlocks ---- */

/* Every unlock goes through here (the one place an unlock notice for the system UI would start:
 * np.md 7, T4). The trophy becomes unlocked now; the platinum it names follows when no other trophy
 * that names the same one is still locked. */
static void unlock(const struct label_data *ld, struct record *rec, int32_t id)
{
	unlock_add(rec, id, ariel_rtc_current_tick());
	printf("[trophy2] user %#x label %u: trophy %d unlocked\n", (unsigned)rec->user, rec->label, id);
	const struct trophy *t = ld->has_trophies ? trophy_find(ld, id) : NULL;
	const struct trophy *p = t && t->platinum >= 0 ? trophy_find(ld, t->platinum) : NULL;
	if (!p || p->grade != GRADE_PLATINUM || unlock_find(rec, p->id))
		return;
	for (size_t i = 0; i < ld->nt; i++)
		if (ld->t[i].platinum == p->id && !unlock_find(rec, ld->t[i].id))
			return;
	unlock(ld, rec, p->id);
}

static bool target_met(const struct trophy *t, uint64_t value)
{
	unsigned order = value < t->target ? ORDER_BELOW : value > t->target ? ORDER_ABOVE : ORDER_EQUAL;
	return t->accepts & order;
}

/* every locked trophy whose statistic's kept value now meets its target; true if any unlocked */
static bool unlock_by_stats(const struct label_data *ld, struct record *rec)
{
	bool any = false;
	for (size_t i = 0; i < ld->nt; i++) {
		const struct trophy *t = &ld->t[i];
		if (t->grade == GRADE_PLATINUM || !t->has_stat || !t->has_target || !t->accepts ||
		    unlock_find(rec, t->id))
			continue;
		const struct stat_rec *v = stat_find(rec, t->stat);
		if (v && target_met(t, v->value)) {
			unlock(ld, rec, t->id);
			any = true;
		}
	}
	return any;
}

void ariel_trophy2_post_unlock(int32_t user, uint32_t label, int32_t trophy_id)
{
	pthread_mutex_lock(&g_data_lock);
	const struct label_data *ld = label_get(label);
	struct record *rec = record_get(user, label);
	const struct trophy *t = ld->has_trophies && trophy_id >= 0 ? trophy_find(ld, trophy_id) : NULL;
	const char *why = trophy_id < 0 ? "a negative id" :
			  !ld->has_trophies ? NULL :
			  !t ? "not in the title's trophy data" :
			  t->grade == GRADE_PLATINUM ? "a platinum unlocks only through the trophies naming it" :
			  t->progressive ? "a progressive trophy moves only through its statistic" : NULL;
	if (why)
		printf("[trophy2] user %#x label %u: unlock of trophy %d not stored: %s\n", (unsigned)user, label,
		       trophy_id, why);
	else if (!unlock_find(rec, trophy_id)) {
		unlock(ld, rec, trophy_id);
		record_save(rec);
	}
	pthread_mutex_unlock(&g_data_lock);
}

/* the two properties a rule looks at, found in one pass over the event (NULL: not in it) */
struct rule_view { const struct trophy2_property *filter, *input; };
static struct rule_view rule_look(const struct rule *r, const struct trophy2_property *props, unsigned n)
{
	struct rule_view v = { NULL, NULL };
	for (const struct trophy2_property *p = props; p < props + n; p++) {
		if (!v.input && !strcmp(p->path, r->input))
			v.input = p;
		if (!v.filter && r->filter != FILTER_NONE && !strcmp(p->path, r->filter_path))
			v.filter = p;
	}
	return v;
}

static bool filter_passes(const struct rule *r, const struct trophy2_property *p)
{
	switch (r->filter) {
	case FILTER_NUMBER:
		return p && p->kind == TROPHY2_PROP_UNSIGNED && p->value == r->filter_number;
	case FILTER_TEXT:
		return p && p->kind == TROPHY2_PROP_STRING && !strcmp(p->str, r->filter_text);
	default:
		return true;
	}
}

void ariel_trophy2_post_event(int32_t user, uint32_t label, const char *name, const struct trophy2_property *props,
			      unsigned n)
{
	pthread_mutex_lock(&g_data_lock);
	struct label_data *ld = label_get(label);
	struct record *rec = ld->has_rules ? record_get(user, label) : NULL;
	bool accepted = false, changed = false;
	for (size_t i = 0; rec && i < ld->nr; i++) {
		struct rule *r = &ld->r[i];
		if (strcmp(r->event, name))
			continue;
		const struct rule_view view = rule_look(r, props, n);
		if (!filter_passes(r, view.filter))
			continue;
		const struct stat_def *s = &ld->s[r->stat];
		const struct trophy2_property *in = view.input;
		const char *problem = !in ? "missing" :
				      in->kind != TROPHY2_PROP_UNSIGNED ? "not an unsigned integer" :
				      in->value < s->lo || in->value > s->hi ? "outside the statistic's range" : NULL;
		if (problem) {
			if (!r->logged)
				printf("[trophy2] label %u: event %s: $.%s is %s (%s), statistic %llu unchanged "
				       "(this rule's first problem, not logged again)\n", label, name, r->input, problem,
				       in ? in->text : "absent", (unsigned long long)s->id);
			r->logged = true;
			continue;
		}
		accepted = true;
		const struct stat_rec *kept = stat_find(rec, s->id);
		uint64_t value = in->value;
		if (s->max) {
			if (value < s->start)
				value = s->start;
			if (kept && kept->value > value)
				value = kept->value;
		}
		if (!kept || kept->value != value) {
			stat_set(rec, s->id, value);
			changed = true;
			printf("[trophy2] user %#x label %u: statistic %llu = %llu (event %s)\n", (unsigned)user, label,
			       (unsigned long long)s->id, (unsigned long long)value, name);
		}
	}
	if (accepted && unlock_by_stats(ld, rec))
		changed = true;
	if (changed)
		record_save(rec);
	pthread_mutex_unlock(&g_data_lock);
}

/* ==== the four queries (np.md 3.1) ==== */

struct t2_progress { int32_t type; uint8_t reserved[4]; uint64_t value; };
struct t2_details {
	int32_t trophy_id, grade, group_id;
	bool hidden, has_reward;
	uint8_t reserved[2];
	struct t2_progress target;
	char name[128], description[1024], reward[128];
};
struct t2_data { int32_t trophy_id; bool unlocked; uint8_t reserved[3]; struct t2_progress progress; uint64_t tick; };
struct t2_game_details { uint32_t groups, trophies, platinum, gold, silver, bronze; char title[128]; };
struct t2_game_data { uint32_t unlocked, platinum, gold, silver, bronze, percent; };
struct t2_group_details { int32_t group_id; uint32_t trophies, platinum, gold, silver, bronze; char title[128]; };
struct t2_group_data { int32_t group_id; uint32_t unlocked, platinum, gold, silver, bronze, percent; uint8_t reserved[4]; };
_Static_assert(sizeof(struct t2_progress) == 16, "SceNpTrophy2Progress");
_Static_assert(sizeof(struct t2_details) == 1312, "SceNpTrophy2Details");
_Static_assert(offsetof(struct t2_details, target) == 16 && offsetof(struct t2_details, name) == 32 &&
	       offsetof(struct t2_details, description) == 160 && offsetof(struct t2_details, reward) == 1184,
	       "SceNpTrophy2Details offsets");
_Static_assert(sizeof(struct t2_data) == 32 && offsetof(struct t2_data, progress) == 8 &&
	       offsetof(struct t2_data, tick) == 24, "SceNpTrophy2Data");
_Static_assert(sizeof(struct t2_game_details) == 152 && offsetof(struct t2_game_details, title) == 24,
	       "SceNpTrophy2GameDetails");
_Static_assert(sizeof(struct t2_game_data) == 24, "SceNpTrophy2GameData");
_Static_assert(sizeof(struct t2_group_details) == 152 && offsetof(struct t2_group_details, title) == 24,
	       "SceNpTrophy2GroupDetails");
_Static_assert(sizeof(struct t2_group_data) == 32, "SceNpTrophy2GroupData");

/* a text into a field: cut so that it ends with a NUL and never splits a UTF-8 character */
static void text_copy(char *dst, size_t size, const char *src)
{
	size_t n = src ? strlen(src) : 0;
	if (n >= size) {
		n = size - 1;
		while (n && ((unsigned char)src[n] & 0xC0) == 0x80)
			n--;
	}
	memcpy(dst, src ? src : "", n);
	dst[n] = 0;
}

/* the shared stops, then the data and record of the context's owner; g_data_lock held on return */
struct query { struct label_data *ld; struct record *rec; };
static struct query query_begin(int context, const char *fn)
{
	int32_t user = 0;
	uint32_t label = 0;
	bool live = false;
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < TROPHY2_MAX_CONTEXTS; i++)
		if (g_ctx[i].id && g_ctx[i].id == context) {
			user = g_ctx[i].user_id;
			label = g_ctx[i].service_label;
			live = true;
		}
	pthread_mutex_unlock(&g_lock);
	char why[200];
	if (!live) {
		snprintf(why, sizeof why, "%s: context %d was never created or was destroyed (the console's answer is "
			 "not known)\n", fn, context);
		ariel_stop(why);
	}
	pthread_mutex_lock(&g_data_lock);
	struct query q = { label_get(label), NULL };
	if (!q.ld->has_trophies) {
		snprintf(why, sizeof why, "%s: the title has no trophy data for service label %u (the console's answer "
			 "is not known)\n", fn, label);
		ariel_stop(why);
	}
	q.rec = record_get(user, label);
	return q;
}

static void null_stop(const char *fn, const char *what)
{
	char why[160];
	snprintf(why, sizeof why, "%s: %s (the console's answer is not known)\n", fn, what);
	ariel_stop(why);
}

static void details_fill(struct t2_details *d, const struct trophy *t)
{
	memset(d, 0, sizeof *d);
	d->trophy_id = t->id;
	d->grade = t->grade;
	d->group_id = t->group;
	d->hidden = t->hidden;
	d->has_reward = t->has_reward;
	if (t->progressive && t->has_target)
		d->target = (struct t2_progress){ .type = 1, .value = t->target };
	text_copy(d->name, sizeof d->name, t->name);
	text_copy(d->description, sizeof d->description, t->detail);
	text_copy(d->reward, sizeof d->reward, t->reward);
}

static void data_fill(struct t2_data *x, const struct trophy *t, const struct record *rec)
{
	const struct unlock_rec *u = unlock_find(rec, t->id);
	memset(x, 0, sizeof *x);
	x->trophy_id = t->id;
	x->unlocked = u != NULL;
	x->tick = u ? u->tick : 0;
	if (t->progressive && t->has_target) {
		const struct stat_rec *v = t->has_stat ? stat_find(rec, t->stat) : NULL;
		uint64_t now = u ? t->target : v ? v->value : 0;
		if (now > t->target && NP_TROPHY2_MUTATION != 1)
			now = t->target;
		x->progress = (struct t2_progress){ .type = 1, .value = now };
	}
}

int sceNpTrophy2GetTrophyInfo(int context, int handle, int trophy_id, struct t2_details *details, struct t2_data *data)
{
	ARIEL_CALL("%d, %d, %d, %p, %p", context, handle, trophy_id, (void *)details, (void *)data);
	if (!details && !data)
		null_stop(__func__, "both outputs null");
	struct query q = query_begin(context, __func__);
	const struct trophy *t = trophy_find(q.ld, trophy_id);
	if (t) {
		if (details)
			details_fill(details, t);
		if (data)
			data_fill(data, t, q.rec);
	}
	pthread_mutex_unlock(&g_data_lock);
	return t ? 0 : TROPHY2_ERROR_INVALID_TROPHY_ID;
}

int sceNpTrophy2GetTrophyInfoArray(int context, int handle, uint32_t offset, uint32_t limit,
				   struct t2_details *details, struct t2_data *data, uint32_t *count)
{
	ARIEL_CALL("%d, %d, %u, %u, %p, %p, %p", context, handle, offset, limit, (void *)details, (void *)data,
		   (void *)count);
	if (!count)
		null_stop(__func__, "a null count");
	struct query q = query_begin(context, __func__);
	uint32_t taken = 0;
	for (size_t i = offset; i < q.ld->nt && taken < limit; i++, taken++) {
		if (details)
			details_fill(&details[taken], &q.ld->t[i]);
		if (data)
			data_fill(&data[taken], &q.ld->t[i], q.rec);
	}
	pthread_mutex_unlock(&g_data_lock);
	*count = taken;
	return 0;
}

/* the counts and the percentage over the trophies of one group, or all of them (group INT32_MIN) */
struct tally { uint32_t n[5], got[5], all, all_got; uint64_t points, points_got; };
static struct tally tally_of(const struct query *q, int32_t group)
{
	struct tally y = { 0 };
	for (size_t i = 0; i < q->ld->nt; i++) {
		const struct trophy *t = &q->ld->t[i];
		if (group != INT32_MIN && t->group != group)
			continue;
		bool got = unlock_find(q->rec, t->id) != NULL;
		y.n[t->grade]++;
		y.all++;
		y.points += g_points[t->grade];
		if (got) {
			y.got[t->grade]++;
			y.all_got++;
			y.points_got += g_points[t->grade];
		}
	}
	return y;
}

static uint32_t percent(const struct tally *y)
{
	return y->points ? (uint32_t)(y->points_got * 100 / y->points) : 0;
}

int sceNpTrophy2GetGameInfo(int context, int handle, struct t2_game_details *details, struct t2_game_data *data)
{
	ARIEL_CALL("%d, %d, %p, %p", context, handle, (void *)details, (void *)data);
	if (!details && !data)
		null_stop(__func__, "both outputs null");
	struct query q = query_begin(context, __func__);
	struct tally y = tally_of(&q, INT32_MIN);
	if (details) {
		memset(details, 0, sizeof *details);
		details->groups = (uint32_t)q.ld->ng;
		details->trophies = y.all;
		details->platinum = y.n[GRADE_PLATINUM];
		details->gold = y.n[GRADE_GOLD];
		details->silver = y.n[GRADE_SILVER];
		details->bronze = y.n[GRADE_BRONZE];
		text_copy(details->title, sizeof details->title, q.ld->title);
	}
	if (data) {
		memset(data, 0, sizeof *data);
		data->unlocked = y.all_got;
		data->platinum = y.got[GRADE_PLATINUM];
		data->gold = y.got[GRADE_GOLD];
		data->silver = y.got[GRADE_SILVER];
		data->bronze = y.got[GRADE_BRONZE];
		data->percent = percent(&y);
	}
	pthread_mutex_unlock(&g_data_lock);
	return 0;
}

int sceNpTrophy2GetGroupInfo(int context, int handle, int group, struct t2_group_details *details,
			     struct t2_group_data *data)
{
	ARIEL_CALL("%d, %d, %d, %p, %p", context, handle, group, (void *)details, (void *)data);
	if (!details && !data)
		null_stop(__func__, "both outputs null");
	struct query q = query_begin(context, __func__);
	const struct group *g = group_find(q.ld, group);
	if (!g) {
		char why[160];
		snprintf(why, sizeof why, "%s: group %d is not one of the title's groups (the console's answer is not "
			 "known)\n", __func__, group);
		ariel_stop(why);
	}
	struct tally y = tally_of(&q, group);
	if (details) {
		memset(details, 0, sizeof *details);
		details->group_id = group;
		details->trophies = y.all;
		details->platinum = y.n[GRADE_PLATINUM];
		details->gold = y.n[GRADE_GOLD];
		details->silver = y.n[GRADE_SILVER];
		details->bronze = y.n[GRADE_BRONZE];
		text_copy(details->title, sizeof details->title, g->name);
	}
	if (data) {
		memset(data, 0, sizeof *data);
		data->group_id = group;
		data->unlocked = y.all_got;
		data->platinum = y.got[GRADE_PLATINUM];
		data->gold = y.got[GRADE_GOLD];
		data->silver = y.got[GRADE_SILVER];
		data->bronze = y.got[GRADE_BRONZE];
		data->percent = percent(&y);
	}
	pthread_mutex_unlock(&g_data_lock);
	return 0;
}
