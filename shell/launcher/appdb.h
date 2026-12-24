/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's reader and writer of the PS5's system app database: app.db and appinfo.db, SQLite
 * files in <root>/system_data/priv/mms (sdk/PROPOSAL-appdb.md, approved 2026-12-10, options 1A to 7A, and its
 * Amendment 1 of 2026-12-11, A1 to A8: the console's own schema. The facts and their sources: research/appdb-schema.md,
 * round 3, sections in brackets below; the date and JSON forms: research/appdb-spec.md). Header-only, used by the
 * launcher and shell/appdb_test.c; linked with -lsqlite3. It knows nothing of struct title: the caller gives each
 * title's id and name. Nothing is printed: every function returns 0 or -1 and says what it did, or why it failed,
 * in a caller-given note (the launcher prints it on an "[appdb]" line).
 *
 * The files: /system_data/priv/mms/app.db and /system_data/priv/mms/appinfo.db ([2], [5]).
 * The tables (no other is read, written or made):
 *   app.db tbl_contentinfo [2.1]: 60 columns, primary key titleId.
 *   app.db tbl_iconinfo_<u> [2.2], one per user, <u> the user's id in decimal, ten digits, zero padded (A1, [1]):
 *     88 columns, primary key titleId. Used here: titleId, titleName, visible, localConceptId, installStatus,
 *     dispLocation, lastAccessIndex (the Home row's order, [4]), lastAccessTime, lastPlayedDate,
 *     lastPlayedDateOnConsole, playedTimeOnConsole (foreground seconds, [4]).
 *   appinfo.db tbl_appinfo [5]: titleId, metaDataId, key, val; a title's name under key 'TITLE' (no console listing
 *     of its types: as 3A made it).
 * The forms: a date is text "YYYY-MM-DD HH:MM:SS.fff" (one space, three fractional digits, no zone; [3]'s
 * lastAccessTime), in UTC ([4]); never played is NULL ([3], A7), and '', a text not in that form and a year 1970 are
 * read as never too (research/appdb-spec.md). The JSON columns are compact, '/' written "\/", non-ASCII kept
 * (research/appdb-spec.md).
 *
 * A file that exists (2A) is opened as it is: the columns of each table are read from the file (PRAGMA table_info),
 * only columns present are read or written; no ALTER, no DROP, its journal mode and page size left as found (so a
 * table of another firmware, or of this code's first form, is used as found). A missing table is created (A2) with
 * the console's columns, in its order, with its declared types and its primary key (the CREATE TABLE text is Ariel's,
 * composed from the listing of [2.1] and [2.2]: the console's NOT NULL and DEFAULT clauses are not known); tbl_appinfo
 * as before (titleId TEXT, metaDataId, key TEXT, val TEXT, no key). One row per title is still kept by this code
 * (look up, then update or insert, in one transaction). SQLite's defaults otherwise (rollback journal, [2]).
 *
 * What is written:
 *   appdb_rebuild (4A, A6), from the library: per title with an id, the missing rows. tbl_contentinfo: titleId,
 *     titleName, AppInfoJson {"TITLE":"<name>"}, localConceptId "cid:local:<title id>", installStatus 0,
 *     dispLocation 138, viewCategory "game". The user's table: titleId, titleName, visible 1, localConceptId,
 *     installStatus 2, dispLocation 138 ([3]). tbl_appinfo: TITLE = the name. Every other column NULL. An existing
 *     row's name set again only when it differs, its other columns never touched; rows of titles not in the library
 *     kept.
 *   appdb_start (A3), when a title starts: in the user's table its row made when missing (as above),
 *     lastAccessIndex = the table's largest + 1 (1 on a table with none) and lastAccessTime = now ([4]).
 *   appdb_end (A5), when a title that ran ends: the end's time in lastPlayedDateOnConsole and lastPlayedDate, each
 *     when present (lastAccessTime only when the table has neither), playedTimeOnConsole += the run's foreground
 *     seconds (appdb_fg_secs: the time behind Home left out, [4]; only when the column exists: the note says which).
 *     The stamp is the given clock, never a never-value (a clock in 1970 stamps APPDB_DATE_MIN_MS, 1971-01-01
 *     00:00:00.000) and at most APPDB_DATE_MAX_MS. Only in a user table without lastAccessIndex (ordered by its
 *     date, below) the stamp is max(now, the column's latest date + 1 ms): Ariel's rule of 5A, so the title that
 *     ended last is first even after two ends in one millisecond or a clock set back (a 9999 date in the file then
 *     pins every later stamp at the maximum: said in the end's info and note). A user table with none of the three
 *     date columns records no date: the end is an error (its row and played seconds still written), the import is
 *     refused.
 *   appdb_order (A4), the Home row: by lastAccessIndex, the largest first, NULL and titles without a row after in the
 *     library's order ([4]; the PS5's filter by visible and dispLocation is not applied: the library decides what is
 *     shown). A user table without that column: by the date in the first present of lastPlayedDateOnConsole,
 *     lastPlayedDate, lastAccessTime, the latest first (5A).
 *   appdb_import (6A, A8), once: the text record of before (launcher/played.h, ariel-played) renamed
 *     "<file>.imported" first, then each of its entries recorded from there as a start and an end at the entry's own
 *     time, in its line order (renamed back on a failure: never imported twice).
 *
 * Writing safely (7A): every change one transaction (BEGIN IMMEDIATE ... COMMIT, rolled back on an error); a busy
 * file waited for up to APPDB_BUSY_MS, then the change skipped and said; under sudo the folders made here, the files
 * and any journal left owned by the user (as played.h's played_save).
 */
#ifndef ARIEL_LAUNCHER_APPDB_H
#define ARIEL_LAUNCHER_APPDB_H

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <sqlite3.h>
#include "played.h"

#define APPDB_APP_FILE    "/system_data/priv/mms/app.db"
#define APPDB_INFO_FILE   "/system_data/priv/mms/appinfo.db"
#define APPDB_BUSY_MS     2000                  /* 7A: a busy file waited for up to 2 s */
#define APPDB_DATE_MAX_MS 253402300799999LL     /* 9999-12-31 23:59:59.999 UTC: the form's last date */
#define APPDB_DATE_MIN_MS 31536000000LL         /* 1971-01-01 00:00:00.000 UTC: the first date not read as never (a
                                                 * year 1970 is never, S4) */
#define APPDB_PATH        4096
#define APPDB_JSON        1024                  /* {"TITLE":"<name>"}: a 128-byte name escaped fits */

/* Controls of shell/appdb_test only (ctl of the _ functions); 0 in the launcher. */
enum {
	APPDB_CTL_NO_KEY      = 1u << 0,        /* open: a created table of app.db without its PRIMARY KEY (A2) */
	APPDB_CTL_ALTER       = 1u << 1,        /* open: a user table without lastPlayedDate gets it (ALTER TABLE), and
	                                         * the last play written there */
	APPDB_CTL_JOURNAL     = 1u << 2,        /* open: journal_mode=DELETE set on both files */
	APPDB_CTL_NO_WAIT     = 1u << 3,        /* open: a busy file not waited for */
	APPDB_CTL_BY_CLOCK    = 1u << 4,        /* end, import: stamped by the given time alone */
	APPDB_CTL_LOOSE_DATE  = 1u << 5,        /* date parse: 'T' or no fraction or a suffix accepted */
	APPDB_CTL_NEVER_1970  = 1u << 6,        /* date parse: a 1970 date taken as a date */
	APPDB_CTL_NO_MS       = 1u << 7,        /* date text: no fractional part */
	APPDB_CTL_PLAIN_SLASH = 1u << 8,        /* JSON: '/' not written "\/" */
	APPDB_CTL_OVERWRITE   = 1u << 9,        /* rebuild: an existing row's visible set to 1 */
	APPDB_CTL_NO_DATE_OK  = 1u << 10,       /* end, import: a user table without a last-play column a success */
	APPDB_CTL_PLAYED_NOTE = 1u << 11,       /* end: the note says "<n> s played" without playedTimeOnConsole */
	APPDB_CTL_LAST_DATE   = 1u << 12,       /* open: the last present of the three last-play columns chosen */
	APPDB_CTL_NO_FLOOR    = 1u << 13,       /* end: a stamp floored at 0 ms, not APPDB_DATE_MIN_MS */
	APPDB_CTL_COMMIT_FIRST = 1u << 14,      /* import: the old order, imported and committed, then renamed */
	APPDB_CTL_FAIL_RENAME = 1u << 15,       /* import, injected: the rename to .imported fails (EIO) */
	APPDB_CTL_FAIL_TX     = 1u << 16,       /* import, injected: the transaction fails */
	APPDB_CTL_FAIL_BACK   = 1u << 17,       /* import, injected: the rename back from .imported fails (EIO) */
	APPDB_CTL_HEX_NAME    = 1u << 18,       /* the user's table named by 8 hex digits (the first form, before A1) */
	APPDB_CTL_INDEX_KEPT  = 1u << 19,       /* start: lastAccessIndex = the table's largest, not + 1 */
	APPDB_CTL_ORDER_DATE  = 1u << 20,       /* order: by the date though the table has lastAccessIndex */
	APPDB_CTL_ONE_DATE    = 1u << 21,       /* open: the end writes one date column, the first present (before A5) */
	APPDB_CTL_WITH_HOME   = 1u << 22,       /* foreground seconds: the time behind Home counted */
	APPDB_CTL_BARE_ROW    = 1u << 23,       /* a new row without A6's values (the first form's) */
	APPDB_CTL_IMPORT_NO_START = 1u << 24,   /* import: ends only, no start (before A8) */
	APPDB_CTL_AHEAD_ALWAYS = 1u << 25,      /* end: the "latest + 1 ms" rule with lastAccessIndex present too */
	APPDB_CTL_END_ACCESS  = 1u << 26,       /* open: the end writes lastAccessTime too, beside the other two */
};

/* The columns this code knows (bit c of a table's column set). */
enum {
	APPDB_C_TITLEID, APPDB_C_TITLENAME, APPDB_C_APPINFOJSON, APPDB_C_ICON0INFO, APPDB_C_PPRDEEPLINKURI,
	APPDB_C_LOCALCONCEPTID, APPDB_C_INSTALLSTATUS, APPDB_C_DISPLOCATION, APPDB_C_CONTENTSTATUS, APPDB_C_VIEWCATEGORY,
	APPDB_C_CATEGORYTYPE, APPDB_C_LASTACCESSTIME, APPDB_C_VISIBLE, APPDB_C_PLAYEDTIMEONCONSOLE,
	APPDB_C_GLTTOTALPLAYEDTIME, APPDB_C_LASTPLAYEDDATEONCONSOLE, APPDB_C_LASTPLAYEDDATE, APPDB_C_METADATAID,
	APPDB_C_KEY, APPDB_C_VAL, APPDB_C_LASTACCESSINDEX, APPDB_C_N
};
#define APPDB_HAS(cols, c) ((((cols) >> (c)) & 1u) != 0)

static inline const char *appdb_col_name(int c)
{
	static const char *const n[APPDB_C_N] = {
		"titleId", "titleName", "AppInfoJson", "icon0Info", "pprDeeplinkUri", "localConceptId", "installStatus",
		"dispLocation", "contentStatus", "viewCategory", "categoryType", "lastAccessTime", "visible",
		"playedTimeOnConsole", "gltTotalPlayedTime", "lastPlayedDateOnConsole", "lastPlayedDate", "metaDataId",
		"key", "val", "lastAccessIndex",
	};
	return c >= 0 && c < APPDB_C_N ? n[c] : "(none)";
}

struct appdb {
	sqlite3 *app, *info;                    /* app.db, appinfo.db */
	char app_path[APPDB_PATH], info_path[APPDB_PATH];
	char icon[32];                          /* the user's table, tbl_iconinfo_<u> */
	unsigned content_cols, icon_cols, info_cols;    /* the columns present (APPDB_C_* bits) */
	int date_col;                           /* the user table's last-play column read (the fallback order of A4, the
	                                         * "latest + 1 ms" rule): the first present of lastPlayedDateOnConsole,
	                                         * lastPlayedDate, lastAccessTime (APPDB_C_*), -1: none */
	unsigned end_cols;                      /* the date columns an end writes (A5; APPDB_C_* bits), 0: none */
	bool by_index;                          /* the user's table has lastAccessIndex: the row's order (A4) */
	bool app_made, info_made;               /* the file created by this open */
	unsigned tables_made;                   /* tables created by this open */
	bool sudo;
	uid_t uid;
	gid_t gid;
};

struct appdb_title {                    /* one library title: NULL or "" id, not an app (a titles.conf line) */
	const char *id, *name;
};

static inline void appdb_note(char *note, size_t n, const char *fmt, ...)
{
	if (!note || !n)
		return;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(note, n, fmt, ap);
	va_end(ap);
}

/* The two files' paths under the runtime's root ("" for "/", as played_path). */
static inline void appdb_paths(char *app, char *info, size_t n, const char *root)
{
	snprintf(app, n, "%s" APPDB_APP_FILE, root);
	snprintf(info, n, "%s" APPDB_INFO_FILE, root);
}

/* The user's table: tbl_iconinfo_<user id in decimal, ten digits, zero padded> (A1, [1]; the launcher's user is
 * ARIEL_INITIAL_USER, system/libs/process.h: tbl_iconinfo_0268435456). */
static inline void appdb_icon_table_(char *out, size_t n, unsigned user, unsigned ctl)
{
	if (ctl & APPDB_CTL_HEX_NAME)
		snprintf(out, n, "tbl_iconinfo_%08x", user);
	else
		snprintf(out, n, "tbl_iconinfo_%010u", user);
}

static inline void appdb_icon_table(char *out, size_t n, unsigned user)
{
	appdb_icon_table_(out, n, user, 0);
}

/* The run's foreground seconds for playedTimeOnConsole (A5, [4]): ran_ns from the title's start to its end less
 * home_ns, the time it spent kept open behind Home, rounded to whole seconds. */
static inline long long appdb_fg_secs_(uint64_t ran_ns, uint64_t home_ns, unsigned ctl)
{
	if (ctl & APPDB_CTL_WITH_HOME)
		home_ns = 0;
	const uint64_t fg = ran_ns > home_ns ? ran_ns - home_ns : 0;
	return (long long)((fg + 500000000ull) / 1000000000ull);
}

static inline long long appdb_fg_secs(uint64_t ran_ns, uint64_t home_ns)
{
	return appdb_fg_secs_(ran_ns, home_ns, 0);
}

/* ---- the date form ---------------------------------------------------------------------------------------------- */

/* ms since the epoch -> "YYYY-MM-DD HH:MM:SS.fff" in UTC (clamped to the form's range). */
static inline void appdb_date_(char *out, size_t n, long long ms, unsigned ctl)
{
	if (ms < 0)
		ms = 0;
	if (ms > APPDB_DATE_MAX_MS)
		ms = APPDB_DATE_MAX_MS;
	const time_t s = (time_t)(ms / 1000);
	struct tm tm;
	gmtime_r(&s, &tm);
	if (ctl & APPDB_CTL_NO_MS)
		snprintf(out, n, "%04d-%02d-%02d %02d:%02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
		         tm.tm_min, tm.tm_sec);
	else
		snprintf(out, n, "%04d-%02d-%02d %02d:%02d:%02d.%03d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
		         tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(ms % 1000));
}

static inline void appdb_date(char *out, size_t n, long long ms)
{
	appdb_date_(out, n, ms, 0);
}

static inline int appdb_digits(const char *s, int a, int k)
{
	int v = 0;
	for (int i = 0; i < k; i++)
		v = v * 10 + (s[a + i] - '0');
	return v;
}

/* A date text -> ms (UTC). false: "never" (NULL, '', not exactly the form, a day that does not exist, a year 1970). */
static inline bool appdb_date_parse_(const char *s, long long *ms, unsigned ctl)
{
	static const char form[] = "dddd-dd-dd dd:dd:dd.ddd";
	if (!s)
		return false;
	const size_t len = strlen(s);
	size_t want = sizeof form - 1;
	if (ctl & APPDB_CTL_LOOSE_DATE) {               /* the control: 'T' for the space, no fraction, any suffix */
		if (len < 19)
			return false;
		want = len >= 23 && s[19] == '.' ? 23 : 19;
	} else if (len != want) {
		return false;
	}
	for (size_t i = 0; i < want; i++) {
		if (form[i] == 'd' ? (s[i] < '0' || s[i] > '9') : (s[i] != form[i] && !(i == 10 && (ctl & APPDB_CTL_LOOSE_DATE)
		                                                                            && s[i] == 'T')))
			return false;
	}
	const int Y = appdb_digits(s, 0, 4), M = appdb_digits(s, 5, 2), D = appdb_digits(s, 8, 2),
	          h = appdb_digits(s, 11, 2), m = appdb_digits(s, 14, 2), sec = appdb_digits(s, 17, 2),
	          f = want == 23 ? appdb_digits(s, 20, 3) : 0;
	if (Y == 1970 && !(ctl & APPDB_CTL_NEVER_1970))
		return false;
	struct tm tm = { .tm_year = Y - 1900, .tm_mon = M - 1, .tm_mday = D, .tm_hour = h, .tm_min = m, .tm_sec = sec };
	const time_t t = timegm(&tm);
	struct tm b;
	if (t == (time_t)-1 || !gmtime_r(&t, &b) || b.tm_year != Y - 1900 || b.tm_mon != M - 1 || b.tm_mday != D ||
	    b.tm_hour != h || b.tm_min != m || b.tm_sec != sec)
		return false;                           /* 2026-02-30, 25:00, ... */
	*ms = (long long)t * 1000 + f;
	return true;
}

static inline bool appdb_date_parse(const char *s, long long *ms)
{
	return appdb_date_parse_(s, ms, 0);
}

/* ---- the JSON form ---------------------------------------------------------------------------------------------- */

/* {"TITLE":"<name>"} (4A, S5's form): compact, the string escaped as JSON ('"', '\', control characters), '/' written
 * "\/", non-ASCII bytes kept. false (out "") when it does not fit. */
static inline bool appdb_json_title_(char *out, size_t n, const char *name, unsigned ctl)
{
	size_t k = 0;
#define APPDB_PUT(str) do { const char *p_ = (str); size_t l_ = strlen(p_); if (k + l_ >= n) goto full; \
	                        memcpy(out + k, p_, l_); k += l_; } while (0)
	APPDB_PUT("{\"TITLE\":\"");
	for (const unsigned char *c = (const unsigned char *)(name ? name : ""); *c; c++) {
		char e[8] = { (char)*c, 0 };
		switch (*c) {
		case '"':  strcpy(e, "\\\""); break;
		case '\\': strcpy(e, "\\\\"); break;
		case '/':  if (!(ctl & APPDB_CTL_PLAIN_SLASH)) strcpy(e, "\\/"); break;
		case '\b': strcpy(e, "\\b"); break;
		case '\f': strcpy(e, "\\f"); break;
		case '\n': strcpy(e, "\\n"); break;
		case '\r': strcpy(e, "\\r"); break;
		case '\t': strcpy(e, "\\t"); break;
		default:
			if (*c < 0x20)
				snprintf(e, sizeof e, "\\u%04x", *c);
		}
		APPDB_PUT(e);
	}
	APPDB_PUT("\"}");
#undef APPDB_PUT
	out[k] = 0;
	return true;
full:
	if (n)
		out[0] = 0;
	return false;
}

static inline bool appdb_json_title(char *out, size_t n, const char *name)
{
	return appdb_json_title_(out, n, name, 0);
}

/* ---- SQLite helpers --------------------------------------------------------------------------------------------- */

static inline int appdb_exec(sqlite3 *h, const char *sql, char *note, size_t n)
{
	if (sqlite3_exec(h, sql, NULL, NULL, NULL) == SQLITE_OK)
		return 0;
	appdb_note(note, n, "%s", sqlite3_errmsg(h));
	return -1;
}

/* sql prepared, its parameters ?1.. bound to p[] as text (NULL: SQL NULL). */
static inline int appdb_prep(sqlite3 *h, const char *sql, const char *const *p, int np, sqlite3_stmt **st, char *note,
                             size_t n)
{
	if (sqlite3_prepare_v2(h, sql, -1, st, NULL) != SQLITE_OK) {
		appdb_note(note, n, "%s", sqlite3_errmsg(h));
		*st = NULL;
		return -1;
	}
	const int k = sqlite3_bind_parameter_count(*st);
	for (int i = 0; i < np && i < k; i++) {
		const int r = p[i] ? sqlite3_bind_text(*st, i + 1, p[i], -1, SQLITE_TRANSIENT) : sqlite3_bind_null(*st, i + 1);
		if (r != SQLITE_OK) {
			appdb_note(note, n, "%s", sqlite3_errmsg(h));
			sqlite3_finalize(*st);
			*st = NULL;
			return -1;
		}
	}
	return 0;
}

/* A statement run to its end: the rows it changed, or -1. */
static inline int appdb_run(sqlite3 *h, const char *sql, const char *const *p, int np, char *note, size_t n)
{
	sqlite3_stmt *st;
	if (appdb_prep(h, sql, p, np, &st, note, n))
		return -1;
	int r;
	while ((r = sqlite3_step(st)) == SQLITE_ROW) {}
	sqlite3_finalize(st);
	if (r != SQLITE_DONE) {
		appdb_note(note, n, "%s", sqlite3_errmsg(h));
		return -1;
	}
	return sqlite3_changes(h);
}

/* SELECT count(*) ...: the count, or -1. */
static inline long long appdb_count(sqlite3 *h, const char *sql, const char *const *p, int np, char *note, size_t n)
{
	sqlite3_stmt *st;
	if (appdb_prep(h, sql, p, np, &st, note, n))
		return -1;
	long long v = -1;
	if (sqlite3_step(st) == SQLITE_ROW)
		v = sqlite3_column_int64(st, 0);
	else
		appdb_note(note, n, "%s", sqlite3_errmsg(h));
	sqlite3_finalize(st);
	return v;
}

/* Under sudo: the file and any journal beside it owned by the user. 0 or the first errno. */
static inline int appdb_own(const struct appdb *d, const char *path)
{
	static const char *const sfx[] = { "", "-journal", "-wal", "-shm" };
	char p[APPDB_PATH + 16];
	int err = 0;
	if (!d->sudo)
		return 0;
	for (unsigned i = 0; i < sizeof sfx / sizeof sfx[0]; i++) {
		snprintf(p, sizeof p, "%s%s", path, sfx[i]);
		if (!access(p, F_OK) && chown(p, d->uid, d->gid) && !err)
			err = errno;
	}
	return err;
}

static inline int appdb_begin(sqlite3 *h, char *note, size_t n)
{
	return appdb_exec(h, "BEGIN IMMEDIATE", note, n);
}

/* The transaction ended: committed when rc is 0, else (or when the commit fails) rolled back; the files owned. */
static inline int appdb_finish(const struct appdb *d, sqlite3 *h, const char *path, int rc, char *note, size_t n)
{
	if (!rc && appdb_exec(h, "COMMIT", note, n))
		rc = -1;
	if (rc && !sqlite3_get_autocommit(h))
		sqlite3_exec(h, "ROLLBACK", NULL, NULL, NULL);
	appdb_own(d, path);
	return rc;
}

/* A table's columns (2A): the known ones present as APPDB_C_* bits; *exists false when the table is missing. */
static inline int appdb_columns(sqlite3 *h, const char *table, unsigned *cols, bool *exists, char *note, size_t n)
{
	char sql[128];
	snprintf(sql, sizeof sql, "PRAGMA table_info(\"%s\")", table);
	sqlite3_stmt *st;
	*cols = 0;
	*exists = false;
	if (appdb_prep(h, sql, NULL, 0, &st, note, n))
		return -1;
	int r;
	while ((r = sqlite3_step(st)) == SQLITE_ROW) {
		*exists = true;
		const char *name = (const char *)sqlite3_column_text(st, 1);
		for (int c = 0; name && c < APPDB_C_N; c++)
			if (!strcasecmp(name, appdb_col_name(c)))
				*cols |= 1u << c;
	}
	sqlite3_finalize(st);
	if (r != SQLITE_DONE) {
		appdb_note(note, n, "%s", sqlite3_errmsg(h));
		return -1;
	}
	return 0;
}

/* ---- open and close --------------------------------------------------------------------------------------------- */

/* The console's columns (A2): name and declared type, in the file's order, generated from the listing of
 * research/appdb-schema.md [2.1] (tbl_contentinfo, 60 columns) and [2.2] (tbl_iconinfo_<u>, 88 columns); the primary
 * key of both is titleId. */
#define APPDB_CONTENT_COLS \
	"titleId TEXT, contentId TEXT, titleName TEXT, metaDataPath TEXT, lastAccessTime DATETIME, " \
	"contentStatus INT, contentLocation INT, ps4parentalLevel INT, sortPriority INT, pathInfo INT, " \
	"lastAccessIndex INT, dispLocation INT, uninstallable INT, ps4contentType INT, pathInfo2 INT, size INT, " \
	"promoteTime DATETIME, installTime DATETIME, viewCategory TEXT, ps4disableLiveDetail INT, " \
	"ps4serviceIdAddCont1 TEXT, ps4serviceIdAddCont2 TEXT, ps4serviceIdAddCont3 TEXT, " \
	"ps4serviceIdAddCont4 TEXT, ps4serviceIdAddCont5 TEXT, ps4serviceIdAddCont6 TEXT, " \
	"ps4serviceIdAddCont7 TEXT, hddLocation INT, externalHddAppStatus INT, mTime DATETIME, sizeOtherHdd INT, " \
	"appFormatType INT, categoryType INT, ps4Attribute INT, pprAttribute3 INT, pprAttribute4 INT, " \
	"attributeInternal INT, conceptId INT, localConceptId TEXT, pprDeeplinkUri TEXT, pprHubAppUri TEXT, " \
	"platform INT, installStatus INT, snd0Info TEXT, icon0Info TEXT, pic0Info TEXT, pic1Info TEXT, " \
	"discStatus INT, isTitleDiscInserted INT, pprAgeLevel TEXT, appType INT, primaryTitleSort INT, " \
	"bgMatteType TEXT, bgImageId TEXT, appinfoContentType INT, contentBadgeType INT, is3rdPartyVideoApp INT, " \
	"upgradePs5TitleIdList TEXT, packageLocation INT, AppInfoJson TEXT"
#define APPDB_ICON_COLS \
	"titleId TEXT, titleName TEXT, localConceptId TEXT, conceptId INT, lastAccessTime DATETIME, " \
	"lastAccessIndex INT, lastPlayedDate DATETIME, lastPlayedIndex INT, lastPlayedDateOnConsole DATETIME, " \
	"playedTimeOnConsole INT, recentActivityDatePlayedOrPurchased DATETIME, " \
	"recentActivityDatePlayedOrInstalled DATETIME, installedDate DATETIME, installStatus INT, " \
	"pinnedStatus INT, dispLocation INT, visible INT, externalLaunchFlag INT, psNowFlag INT, " \
	"deeplinkUri TEXT, hubAppUri TEXT, platform INT, appDrmType INT, betaFlag INT, contentBadgeType INT, " \
	"isVr INT, primaryTitleSort INT, discStatus INT, lastLaunchMethod INT, contentId TEXT, " \
	"utmLocalConceptId TEXT, utmConceptId INT, utmCatalogConceptId INT, utmTitleName TEXT, utmPlatform INT, " \
	"utmEstimatedSize INT, utmIconUrl TEXT, utmBgImageUrl TEXT, utmAgeLevel TEXT, utmType TEXT, " \
	"utmSpaceType INT, utmDrmType INT, utmContentBadgeType INT, utmAttribute INT, utmRevisionId TEXT, " \
	"utmScpDataStored INT, entEntitlement INT, entConceptId INT, entLastUpdateTime TEXT, " \
	"entPlayabilityDate DATETIME, entContentType TEXT, entSkuId TEXT, entPrimaryParentStatus INT, " \
	"entRelatedTitles1 TEXT, entRelatedTitles2 TEXT, entRelatedTitles3 TEXT, entRelatedTitles4 TEXT, " \
	"entRelatedTitles5 TEXT, entRelatedTitles6 TEXT, entRelatedTitles7 TEXT, entActiveDate DATETIME, " \
	"entId TEXT, entFreePsPlusContent INT, entActiveFlag INT, entHidden INT, entPurchasedDate DATETIME, " \
	"entStatusType INT, entFilTypeEnt INT, entUniId TEXT, entUniActiveFlag INT, " \
	"entUniRewardMembershipType TEXT, entUniFeatureType INT, entStrId TEXT, entStrActiveFlag INT, " \
	"entStrStatusType INT, entStrRewardMembershipType TEXT, entStrFeatureType INT, entStrSkuId TEXT, " \
	"entStrFreePsPlusContent INT, entPreorderPlaceholderFlag INT, entGatingEntitlementJson TEXT, " \
	"gltlastPlayedDate DATETIME, gltTotalPlayedTime INT, gltConceptId INT, gltPlayCount INT, " \
	"gltCategory TEXT, emsPushedFlag INT, emsDeletedFlag INT"
#define APPDB_DEF_MAX 2400              /* a CREATE TABLE text of appdb_def fits */

/* The tables as created (A2; tbl_appinfo as 3A's; the text SQLite keeps in sqlite_master is "CREATE TABLE <name>
 * (...)"). */
static inline void appdb_def(char *out, size_t n, int which, const char *icon, unsigned ctl)
{
	const char *key = (ctl & APPDB_CTL_NO_KEY) ? "" : ", PRIMARY KEY (titleId)";
	if (which == 0)
		snprintf(out, n, "CREATE TABLE IF NOT EXISTS tbl_contentinfo (" APPDB_CONTENT_COLS "%s)", key);
	else if (which == 1)
		snprintf(out, n, "CREATE TABLE IF NOT EXISTS %s (" APPDB_ICON_COLS "%s)", icon, key);
	else
		snprintf(out, n, "CREATE TABLE IF NOT EXISTS tbl_appinfo (titleId TEXT, metaDataId, key TEXT, val TEXT)");
}

/* The names of the date columns in set (an end's, A5), in the order written: "a, b"; "(none)" for none. */
static inline void appdb_date_cols(char *out, size_t n, unsigned set)
{
	static const int order[] = { APPDB_C_LASTPLAYEDDATEONCONSOLE, APPDB_C_LASTPLAYEDDATE, APPDB_C_LASTACCESSTIME };
	size_t k = 0;
	snprintf(out, n, "(none)");
	for (int i = 0; i < 3 && k < n; i++)
		if (APPDB_HAS(set, order[i]))
			k += (size_t)snprintf(out + k, n - k, "%s%s", k ? ", " : "", appdb_col_name(order[i]));
}

static inline int appdb_open_one(struct appdb *d, const char *path, sqlite3 **h, bool *made, unsigned ctl, char *note,
                                 size_t n)
{
	struct stat st;
	*made = stat(path, &st) != 0;
	if (sqlite3_open_v2(path, h, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL) != SQLITE_OK) {
		appdb_note(note, n, "%s: %s", path, *h ? sqlite3_errmsg(*h) : "out of memory");
		sqlite3_close(*h);
		*h = NULL;
		return -1;
	}
	sqlite3_busy_timeout(*h, (ctl & APPDB_CTL_NO_WAIT) ? 0 : APPDB_BUSY_MS);
	appdb_own(d, path);
	return 0;
}

static inline void appdb_close(struct appdb *d)
{
	if (d->app) {
		sqlite3_close(d->app);
		appdb_own(d, d->app_path);
	}
	if (d->info) {
		sqlite3_close(d->info);
		appdb_own(d, d->info_path);
	}
	d->app = d->info = NULL;
}

/* app.db and appinfo.db under root opened (created when missing, their folders made, owned by uid:gid under sudo),
 * their missing tables created (A2), the columns of each read (2A), the user table's order and date columns chosen
 * (A4, A5).
 * 0, or -1 and why in note (nothing left open). */
static inline int appdb_open_(struct appdb *d, const char *root, unsigned user, bool sudo, uid_t uid, gid_t gid,
                              char *note, size_t notesz, unsigned ctl)
{
	memset(d, 0, sizeof *d);
	d->date_col = -1;
	d->sudo = sudo;
	d->uid = uid;
	d->gid = gid;
	appdb_paths(d->app_path, d->info_path, sizeof d->app_path, root);
	if (strlen(d->info_path) >= sizeof d->info_path - 1) {
		appdb_note(note, notesz, "path too long");
		return -1;
	}
	appdb_icon_table_(d->icon, sizeof d->icon, user, ctl);
	char dir[APPDB_PATH];
	snprintf(dir, sizeof dir, "%s", d->app_path);
	for (char *s = dir + 1; (s = strchr(s, '/')); s++) {    /* mkdir -p of the files' folder */
		*s = 0;
		if (mkdir(dir, 0755) == 0 && sudo && chown(dir, uid, gid)) {}
		*s = '/';
	}
	if (appdb_open_one(d, d->app_path, &d->app, &d->app_made, ctl, note, notesz) ||
	    appdb_open_one(d, d->info_path, &d->info, &d->info_made, ctl, note, notesz)) {
		appdb_close(d);
		return -1;
	}
	struct { sqlite3 *h; const char *path, *name; unsigned *cols; bool exists; } t[3] = {
		{ d->app, d->app_path, "tbl_contentinfo", &d->content_cols, false },
		{ d->app, d->app_path, d->icon, &d->icon_cols, false },
		{ d->info, d->info_path, "tbl_appinfo", &d->info_cols, false },
	};
	char err[256] = "";
	for (int i = 0; i < 3; i++)
		if (appdb_columns(t[i].h, t[i].name, t[i].cols, &t[i].exists, err, sizeof err))
			goto fail;
	for (int f = 0; f < 2; f++) {               /* per file: its missing tables, in one transaction */
		sqlite3 *h = f ? d->info : d->app;
		const char *path = f ? d->info_path : d->app_path;
		const int a = f ? 2 : 0, b = f ? 3 : 2;
		bool missing = false;
		for (int i = a; i < b; i++)
			missing |= !t[i].exists;
		if (!missing)
			continue;
		int rc = appdb_begin(h, err, sizeof err);
		if (rc) {
			appdb_note(note, notesz, "%s: %s", path, err);
			appdb_close(d);
			return -1;
		}
		for (int i = a; i < b && !rc; i++) {
			if (t[i].exists)
				continue;
			char sql[APPDB_DEF_MAX];
			appdb_def(sql, sizeof sql, i, d->icon, ctl);
			rc = appdb_exec(h, sql, err, sizeof err);
			d->tables_made += !rc;
		}
		if (appdb_finish(d, h, path, rc, err, sizeof err))
			goto fail;
		for (int i = a; i < b; i++)
			if (appdb_columns(t[i].h, t[i].name, t[i].cols, &t[i].exists, err, sizeof err))
				goto fail;
	}
	if ((ctl & APPDB_CTL_ALTER) && !APPDB_HAS(d->icon_cols, APPDB_C_LASTPLAYEDDATE)) {     /* the control's writer */
		char sql[160];
		snprintf(sql, sizeof sql, "ALTER TABLE \"%s\" ADD COLUMN lastPlayedDate TEXT", d->icon);
		if (appdb_exec(d->app, sql, err, sizeof err))
			goto fail;
		d->icon_cols |= 1u << APPDB_C_LASTPLAYEDDATE;
	}
	if (ctl & APPDB_CTL_JOURNAL) {
		sqlite3_exec(d->app, "PRAGMA journal_mode=DELETE", NULL, NULL, NULL);
		sqlite3_exec(d->info, "PRAGMA journal_mode=DELETE", NULL, NULL, NULL);
	}
	static const int order[] = { APPDB_C_LASTPLAYEDDATEONCONSOLE, APPDB_C_LASTPLAYEDDATE, APPDB_C_LASTACCESSTIME };
	for (int i = 0; i < 3 && d->date_col < 0; i++) {
		const int c = order[(ctl & APPDB_CTL_LAST_DATE) ? 2 - i : i];
		if (APPDB_HAS(d->icon_cols, c))
			d->date_col = c;
	}
	if (ctl & APPDB_CTL_ALTER)
		d->date_col = APPDB_C_LASTPLAYEDDATE;
	/* A5: an end's date in lastPlayedDateOnConsole and lastPlayedDate, each present one; lastAccessTime only when the
	 * table has neither. A4: the order by lastAccessIndex when the table has it */
	d->end_cols = d->icon_cols & (1u << APPDB_C_LASTPLAYEDDATEONCONSOLE | 1u << APPDB_C_LASTPLAYEDDATE);
	if (!d->end_cols)
		d->end_cols = d->icon_cols & (1u << APPDB_C_LASTACCESSTIME);
	if ((ctl & (APPDB_CTL_ONE_DATE | APPDB_CTL_ALTER)) && d->date_col >= 0)
		d->end_cols = 1u << d->date_col;
	if (ctl & APPDB_CTL_END_ACCESS)
		d->end_cols |= d->icon_cols & (1u << APPDB_C_LASTACCESSTIME);
	d->by_index = APPDB_HAS(d->icon_cols, APPDB_C_LASTACCESSINDEX);
	char dates[96];
	appdb_date_cols(dates, sizeof dates, d->end_cols);
	appdb_note(note, notesz, "app.db %s, appinfo.db %s, %u tables made; %s: the order by %s, the last play in %s%s",
	           d->app_made ? "made" : "opened", d->info_made ? "made" : "opened", d->tables_made, d->icon,
	           appdb_col_name(d->by_index ? APPDB_C_LASTACCESSINDEX : d->date_col), dates,
	           APPDB_HAS(d->icon_cols, APPDB_C_TITLEID) && APPDB_HAS(d->content_cols, APPDB_C_TITLEID) &&
	           APPDB_HAS(d->info_cols, APPDB_C_TITLEID) ? "" : " (a table without titleId: left alone)");
	return 0;
fail:
	snprintf(note, notesz, "%s", err);
	appdb_close(d);
	return -1;
}

static inline int appdb_open(struct appdb *d, const char *root, unsigned user, bool sudo, uid_t uid, gid_t gid,
                             char *note, size_t notesz)
{
	return appdb_open_(d, root, user, sudo, uid, gid, note, notesz, 0);
}

/* ---- the rebuild from the library (4A) -------------------------------------------------------------------------- */

struct appdb_rebuild_info {
	unsigned titles;                        /* titles with an id */
	unsigned skipped;                       /* titles without an id (not apps) */
	unsigned added;                         /* rows inserted, the three tables together */
	unsigned renamed;                       /* rows whose name was set again */
};

/* A row inserted with the columns present among cols[0..nc) (values vals[], SQL text, "?1".. for parameters). */
static inline int appdb_insert(sqlite3 *h, const char *table, unsigned have, const int *cols, const char *const *vals,
                               int nc, const char *const *p, int np, char *note, size_t n)
{
	char a[512], b[256];
	size_t ka = 0, kb = 0;
	for (int i = 0; i < nc; i++) {
		if (!APPDB_HAS(have, cols[i]))
			continue;
		ka += (size_t)snprintf(a + ka, sizeof a - ka, "%s\"%s\"", ka ? ", " : "", appdb_col_name(cols[i]));
		kb += (size_t)snprintf(b + kb, sizeof b - kb, "%s%s", kb ? ", " : "", vals[i]);
	}
	char sql[900];
	snprintf(sql, sizeof sql, "INSERT INTO \"%s\" (%s) VALUES (%s)", table, a, b);
	return appdb_run(h, sql, p, np, note, n);
}

/* A title's new row in the user's table (A6, [3]): titleId ?1, titleName ?2 (p[0], p[1]; a NULL name: NULL),
 * visible 1, localConceptId "cid:local:<title id>", installStatus 2, dispLocation 138 (the Games row), each when the
 * column exists; every other column NULL (never played: A7). The rows inserted, or -1. */
static inline int appdb_icon_row(struct appdb *d, const char *const *p, char *note, size_t n, unsigned ctl)
{
	static const int cols[] = { APPDB_C_TITLEID, APPDB_C_TITLENAME, APPDB_C_VISIBLE, APPDB_C_LOCALCONCEPTID,
	                            APPDB_C_INSTALLSTATUS, APPDB_C_DISPLOCATION };
	static const char *const vals[] = { "?1", "?2", "1", "'cid:local:' || ?1", "2", "138" };
	return appdb_insert(d->app, d->icon, d->icon_cols, cols, vals, (ctl & APPDB_CTL_BARE_ROW) ? 3 : 6, p, 2, note, n);
}

/* Per title with an id: its rows made when missing (A6's values), its name set again when it differs; other columns
 * and other titles' rows untouched. One transaction per file. 0, or -1 and why in note (that file unchanged). */
static inline int appdb_rebuild_(struct appdb *d, const struct appdb_title *t, unsigned nt, struct appdb_rebuild_info *r,
                                 char *note, size_t notesz, unsigned ctl)
{
	struct appdb_rebuild_info z;
	if (!r)
		r = &z;
	memset(r, 0, sizeof *r);
	char err[256] = "", sql[512], json[APPDB_JSON], q[APPDB_JSON + 4];
	const bool ct = APPDB_HAS(d->content_cols, APPDB_C_TITLEID), it = APPDB_HAS(d->icon_cols, APPDB_C_TITLEID);
	const bool at = APPDB_HAS(d->info_cols, APPDB_C_TITLEID) && APPDB_HAS(d->info_cols, APPDB_C_KEY) &&
	                APPDB_HAS(d->info_cols, APPDB_C_VAL);
	for (unsigned i = 0; i < nt; i++)
		*(t[i].id && t[i].id[0] ? &r->titles : &r->skipped) += 1;
	int rc = appdb_begin(d->app, err, sizeof err);
	for (unsigned i = 0; i < nt && !rc; i++) {
		if (!t[i].id || !t[i].id[0])
			continue;
		const char *name = t[i].name ? t[i].name : "";
		if (!appdb_json_title_(json, sizeof json, name, ctl)) {
			snprintf(err, sizeof err, "%s: its name too long for AppInfoJson", t[i].id);
			rc = -1;
			break;
		}
		snprintf(q, sizeof q, "%.*s", (int)(strlen(json) - 10), json + 9);     /* the quoted string alone */
		const char *p[] = { t[i].id, name, json, q };
		long long c;
		int k;
		if (ct) {
			c = appdb_count(d->app, "SELECT count(*) FROM tbl_contentinfo WHERE titleId = ?1", p, 1, err, sizeof err);
			if (c < 0) {
				rc = -1;
			} else if (c == 0) {
				/* A6, [3]: installStatus 0 (installed), dispLocation 138 (the Games row), viewCategory game */
				static const int cols[] = { APPDB_C_TITLEID, APPDB_C_TITLENAME, APPDB_C_APPINFOJSON,
				                            APPDB_C_LOCALCONCEPTID, APPDB_C_INSTALLSTATUS, APPDB_C_DISPLOCATION,
				                            APPDB_C_VIEWCATEGORY };
				static const char *const vals[] = { "?1", "?2", "?3", "'cid:local:' || ?1", "0", "138", "'game'" };
				k = appdb_insert(d->app, "tbl_contentinfo", d->content_cols, cols, vals,
				                 (ctl & APPDB_CTL_BARE_ROW) ? 3 : 7, p, 3, err, sizeof err);
				rc = k < 0 ? -1 : 0;
				r->added += k > 0;
			} else {
				if (APPDB_HAS(d->content_cols, APPDB_C_TITLENAME)) {
					k = appdb_run(d->app, "UPDATE tbl_contentinfo SET titleName = ?2 WHERE titleId = ?1 AND "
					              "titleName IS NOT ?2", p, 2, err, sizeof err);
					rc |= k < 0 ? -1 : 0;
					r->renamed += k > 0 ? (unsigned)k : 0;
				}
				if (!rc && APPDB_HAS(d->content_cols, APPDB_C_APPINFOJSON)) {   /* TITLE in a valid object only */
					const char *pj[] = { t[i].id, name, q };
					k = appdb_run(d->app, "UPDATE tbl_contentinfo SET AppInfoJson = json_set(AppInfoJson, '$.TITLE', "
					              "json(?3)) WHERE titleId = ?1 AND json_valid(AppInfoJson) AND "
					              "json_type(AppInfoJson) = 'object' AND json_extract(AppInfoJson, '$.TITLE') IS NOT ?2",
					              pj, 3, err, sizeof err);
					rc |= k < 0 ? -1 : 0;
					r->renamed += k > 0 ? (unsigned)k : 0;
				}
			}
		}
		if (!rc && it) {
			snprintf(sql, sizeof sql, "SELECT count(*) FROM \"%s\" WHERE titleId = ?1", d->icon);
			c = appdb_count(d->app, sql, p, 1, err, sizeof err);
			if (c < 0) {
				rc = -1;
			} else if (c == 0) {
				k = appdb_icon_row(d, p, err, sizeof err, ctl);
				rc = k < 0 ? -1 : 0;
				r->added += k > 0;
			} else {
				if (APPDB_HAS(d->icon_cols, APPDB_C_TITLENAME)) {
					snprintf(sql, sizeof sql, "UPDATE \"%s\" SET titleName = ?2 WHERE titleId = ?1 AND "
					         "titleName IS NOT ?2", d->icon);
					k = appdb_run(d->app, sql, p, 2, err, sizeof err);
					rc |= k < 0 ? -1 : 0;
					r->renamed += k > 0 ? (unsigned)k : 0;
				}
				if (!rc && (ctl & APPDB_CTL_OVERWRITE) && APPDB_HAS(d->icon_cols, APPDB_C_VISIBLE)) {
					snprintf(sql, sizeof sql, "UPDATE \"%s\" SET visible = 1 WHERE titleId = ?1", d->icon);
					rc = appdb_run(d->app, sql, p, 1, err, sizeof err) < 0 ? -1 : 0;
				}
			}
		}
	}
	if (appdb_finish(d, d->app, d->app_path, rc, err, sizeof err)) {
		appdb_note(note, notesz, "app.db: %s", err);
		return -1;
	}
	if (at) {
		rc = appdb_begin(d->info, err, sizeof err);
		for (unsigned i = 0; i < nt && !rc; i++) {
			if (!t[i].id || !t[i].id[0])
				continue;
			const char *p[] = { t[i].id, t[i].name ? t[i].name : "" };
			const long long c = appdb_count(d->info, "SELECT count(*) FROM tbl_appinfo WHERE titleId = ?1 AND "
			                                "\"key\" = 'TITLE'", p, 1, err, sizeof err);
			int k;
			if (c < 0) {
				rc = -1;
			} else if (c == 0) {
				static const int cols[] = { APPDB_C_TITLEID, APPDB_C_KEY, APPDB_C_VAL };
				static const char *const vals[] = { "?1", "'TITLE'", "?2" };
				k = appdb_insert(d->info, "tbl_appinfo", d->info_cols, cols, vals, 3, p, 2, err, sizeof err);
				rc = k < 0 ? -1 : 0;
				r->added += k > 0;
			} else {
				k = appdb_run(d->info, "UPDATE tbl_appinfo SET val = ?2 WHERE titleId = ?1 AND \"key\" = 'TITLE' AND "
				              "val IS NOT ?2", p, 2, err, sizeof err);
				rc = k < 0 ? -1 : 0;
				r->renamed += k > 0 ? (unsigned)k : 0;
			}
		}
		if (appdb_finish(d, d->info, d->info_path, rc, err, sizeof err)) {
			appdb_note(note, notesz, "appinfo.db: %s (app.db written)", err);
			return -1;
		}
	}
	appdb_note(note, notesz, "%u titles, %u rows added, %u names set again, %u without a title id left out%s",
	           r->titles, r->added, r->renamed, r->skipped,
	           ct && it && at ? "" : " (a table without titleId, key or val left alone)");
	return 0;
}

static inline int appdb_rebuild(struct appdb *d, const struct appdb_title *t, unsigned nt, struct appdb_rebuild_info *r,
                                char *note, size_t notesz)
{
	return appdb_rebuild_(d, t, nt, r, note, notesz, 0);
}

/* ---- the dates written (5A, A5) --------------------------------------------------------------------------------- */

/* The latest parsable date in the user table's last-play column (ms), -1 when none. -2 on an error. */
static inline long long appdb_latest(const struct appdb *d, unsigned ctl, char *note, size_t n)
{
	if (d->date_col < 0)
		return -1;
	char sql[160];
	snprintf(sql, sizeof sql, "SELECT \"%s\" FROM \"%s\"", appdb_col_name(d->date_col), d->icon);
	sqlite3_stmt *st;
	if (appdb_prep(d->app, sql, NULL, 0, &st, note, n))
		return -2;
	long long best = -1, ms;
	int r;
	while ((r = sqlite3_step(st)) == SQLITE_ROW)
		if (appdb_date_parse_((const char *)sqlite3_column_text(st, 0), &ms, ctl) && ms > best)
			best = ms;
	sqlite3_finalize(st);
	if (r != SQLITE_DONE) {
		appdb_note(note, n, "%s", sqlite3_errmsg(d->app));
		return -2;
	}
	return best;
}

/* A written date is never a never-value and never past the form: ms floored at APPDB_DATE_MIN_MS, capped at
 * APPDB_DATE_MAX_MS (*at_max then set). */
static inline long long appdb_stamp(long long ms, bool *at_max, unsigned ctl)
{
	const long long floor = (ctl & APPDB_CTL_NO_FLOOR) ? 0 : APPDB_DATE_MIN_MS;
	if (ms < floor)
		ms = floor;
	if (ms >= APPDB_DATE_MAX_MS) {
		ms = APPDB_DATE_MAX_MS;
		if (at_max)
			*at_max = true;
	}
	return ms;
}

/* The user's row of title p[0] (named p[1]) made when missing (appdb_icon_row). 1: made, 0: it was there, -1. */
static inline int appdb_icon_have(struct appdb *d, const char *const *p, char *err, size_t n, unsigned ctl)
{
	char sql[160];
	if (!p[0] || !p[0][0]) {
		appdb_note(err, n, "no title id");
		return -1;
	}
	if (!APPDB_HAS(d->icon_cols, APPDB_C_TITLEID)) {
		appdb_note(err, n, "%s has no titleId column", d->icon);
		return -1;
	}
	snprintf(sql, sizeof sql, "SELECT count(*) FROM \"%s\" WHERE titleId = ?1", d->icon);
	const long long c = appdb_count(d->app, sql, p, 1, err, n);
	if (c < 0)
		return -1;
	if (c > 0)
		return 0;
	return appdb_icon_row(d, p, err, n, ctl) < 0 ? -1 : 1;
}

/* ---- a title's start (A3) --------------------------------------------------------------------------------------- */

struct appdb_start_info {
	bool indexed;                           /* lastAccessIndex written (the table has the column) */
	long long index;                        /* its value: the table's largest + 1 */
	bool timed;                             /* lastAccessTime written (the table has the column) */
	long long stamp_ms;                     /* its time */
	bool added;                             /* the title had no row: one made */
};

/* The start inside an open transaction of d->app (A3, [4]): the title's row made when missing, lastAccessIndex = the
 * table's largest integer value + 1 (1 when it has none; the PS5's repeated raises while the app stays open are not
 * copied) and lastAccessTime = now_ms in the date form (never a never-value: appdb_stamp), each when the column
 * exists. 0, or -1. */
static inline int appdb_start_in(struct appdb *d, const char *id, const char *name, long long now_ms,
                                 struct appdb_start_info *s, char *err, size_t n, unsigned ctl)
{
	memset(s, 0, sizeof *s);
	char sql[320], date[40];
	s->stamp_ms = appdb_stamp(now_ms, NULL, ctl);
	appdb_date_(date, sizeof date, s->stamp_ms, ctl);
	const char *p[] = { id, name, date };
	const int made = appdb_icon_have(d, p, err, n, ctl);
	if (made < 0)
		return -1;
	s->added = made > 0;
	s->indexed = APPDB_HAS(d->icon_cols, APPDB_C_LASTACCESSINDEX);
	s->timed = APPDB_HAS(d->icon_cols, APPDB_C_LASTACCESSTIME);
	if (!s->indexed && !s->timed)
		return 0;
	if (s->indexed) {
		snprintf(sql, sizeof sql, "SELECT max(lastAccessIndex) FROM \"%s\" WHERE typeof(lastAccessIndex) = 'integer'",
		         d->icon);
		sqlite3_stmt *st;
		if (appdb_prep(d->app, sql, NULL, 0, &st, err, n))
			return -1;
		long long largest = 0;
		const int r = sqlite3_step(st);
		if (r == SQLITE_ROW && sqlite3_column_type(st, 0) == SQLITE_INTEGER)
			largest = sqlite3_column_int64(st, 0);
		else if (r != SQLITE_ROW && r != SQLITE_DONE)
			appdb_note(err, n, "%s", sqlite3_errmsg(d->app));
		sqlite3_finalize(st);
		if (r != SQLITE_ROW && r != SQLITE_DONE)
			return -1;
		s->index = largest + ((ctl & APPDB_CTL_INDEX_KEPT) || largest == INT64_MAX ? 0 : 1);
	}
	size_t k = (size_t)snprintf(sql, sizeof sql, "UPDATE \"%s\" SET ", d->icon);
	if (s->indexed)
		k += (size_t)snprintf(sql + k, sizeof sql - k, "lastAccessIndex = %lld%s", s->index, s->timed ? ", " : "");
	if (s->timed)
		k += (size_t)snprintf(sql + k, sizeof sql - k, "lastAccessTime = ?3");
	snprintf(sql + k, sizeof sql - k, " WHERE titleId = ?1");
	return appdb_run(d->app, sql, p, 3, err, n) < 0 ? -1 : 0;
}

/* Title id (named name) started at now_ms (CLOCK_REALTIME, ms): one transaction (A3). 0, or -1 and why in note:
 * nothing changed (a busy file after APPDB_BUSY_MS, an error). */
static inline int appdb_start_(struct appdb *d, const char *id, const char *name, long long now_ms,
                               struct appdb_start_info *s, char *note, size_t notesz, unsigned ctl)
{
	struct appdb_start_info z;
	if (!s)
		s = &z;
	char err[256] = "", date[40], ix[64], tm[80];
	int rc = appdb_begin(d->app, err, sizeof err);
	if (!rc)
		rc = appdb_start_in(d, id, name, now_ms, s, err, sizeof err, ctl);
	if (appdb_finish(d, d->app, d->app_path, rc, err, sizeof err)) {
		appdb_note(note, notesz, "%s: the start not recorded: %s", id ? id : "", err);
		return -1;
	}
	appdb_date_(date, sizeof date, s->stamp_ms, ctl);
	if (s->indexed)
		snprintf(ix, sizeof ix, "lastAccessIndex = %lld", s->index);
	else
		snprintf(ix, sizeof ix, "no lastAccessIndex column");
	if (s->timed)
		snprintf(tm, sizeof tm, "lastAccessTime = %s", date);
	else
		snprintf(tm, sizeof tm, "no lastAccessTime column");
	appdb_note(note, notesz, "%s started: %s, %s%s", id, ix, tm, s->added ? ", its row made" : "");
	return 0;
}

static inline int appdb_start(struct appdb *d, const char *id, const char *name, long long now_ms,
                              struct appdb_start_info *s, char *note, size_t notesz)
{
	return appdb_start_(d, id, name, now_ms, s, note, notesz, 0);
}

/* ---- a title's end (A5) ----------------------------------------------------------------------------------------- */

struct appdb_end_info {
	int col;                                /* the first date column written (APPDB_C_*), -1: none in the table */
	unsigned cols;                          /* the date columns written (APPDB_C_* bits; A5) */
	long long stamp_ms;                     /* the time written */
	bool ahead;                             /* the stamp ran ahead of the given clock (a table ordered by its date:
	                                         * two ends in one ms, a clock set back) */
	bool added;                             /* the title had no row: one made */
	bool at_max;                            /* the stamp is APPDB_DATE_MAX_MS (a 9999 date in the column pins it) */
};

#define APPDB_DATE_COLS "lastPlayedDateOnConsole, lastPlayedDate, lastAccessTime"

/* The end inside an open transaction of d->app (A5). The stamp: now_ms (appdb_stamp); in a table without
 * lastAccessIndex, ordered by its date, at least the column's latest date + 1 ms (5A). secs > 0, the run's foreground
 * seconds, added to playedTimeOnConsole (NULL counts as 0). 0, -1 on an error, 1 when the user table has no date
 * column: no date written, its row and played seconds were. */
static inline int appdb_end_in(struct appdb *d, const char *id, const char *name, long long now_ms, long long secs,
                               struct appdb_end_info *e, char *err, size_t n, unsigned ctl)
{
	memset(e, 0, sizeof *e);
	e->col = d->date_col;
	e->cols = d->end_cols;
	if (!id || !id[0]) {
		appdb_note(err, n, "no title id");
		return -1;
	}
	if (!APPDB_HAS(d->icon_cols, APPDB_C_TITLEID)) {
		appdb_note(err, n, "%s has no titleId column", d->icon);
		return -1;
	}
	long long stamp = now_ms;
	if ((!d->by_index || (ctl & APPDB_CTL_AHEAD_ALWAYS)) && !(ctl & APPDB_CTL_BY_CLOCK)) {
		const long long latest = appdb_latest(d, ctl, err, n);
		if (latest == -2)
			return -1;
		if (latest >= 0 && latest + 1 > stamp)
			stamp = latest + 1;
	}
	stamp = appdb_stamp(stamp, &e->at_max, ctl);
	e->stamp_ms = stamp;
	e->ahead = stamp > now_ms;
	char sql[512], date[40], set[320];
	appdb_date_(date, sizeof date, stamp, ctl);
	const char *p[] = { id, name, date };
	const int made = appdb_icon_have(d, p, err, n, ctl);
	if (made < 0)
		return -1;
	e->added = made > 0;
	const bool played = secs > 0 && APPDB_HAS(d->icon_cols, APPDB_C_PLAYEDTIMEONCONSOLE);
	const int nodate = !d->end_cols ? ((ctl & APPDB_CTL_NO_DATE_OK) ? 0 : 1) : 0;
	if (!d->end_cols && !played)
		return nodate;
	static const int order[] = { APPDB_C_LASTPLAYEDDATEONCONSOLE, APPDB_C_LASTPLAYEDDATE, APPDB_C_LASTACCESSTIME };
	size_t k = 0;
	set[0] = 0;
	for (int i = 0; i < 3; i++)
		if (APPDB_HAS(d->end_cols, order[i]))
			k += (size_t)snprintf(set + k, sizeof set - k, "%s\"%s\" = ?3", k ? ", " : "", appdb_col_name(order[i]));
	if (played)
		snprintf(set + k, sizeof set - k, "%splayedTimeOnConsole = coalesce(playedTimeOnConsole, 0) + %lld",
		         k ? ", " : "", secs);
	snprintf(sql, sizeof sql, "UPDATE \"%s\" SET %s WHERE titleId = ?1", d->icon, set);
	return appdb_run(d->app, sql, p, 3, err, n) < 0 ? -1 : nodate;
}

/* Title id (named name) ended at now_ms (CLOCK_REALTIME, ms) after secs foreground seconds (appdb_fg_secs): one
 * transaction. 0, or -1 and why in note: nothing changed (a busy file after APPDB_BUSY_MS, an error), or the user
 * table has no date column (no date recorded; a row it had to add and the played seconds, when that column exists,
 * were written and kept). */
static inline int appdb_end_(struct appdb *d, const char *id, const char *name, long long now_ms, long long secs,
                             struct appdb_end_info *e, char *note, size_t notesz, unsigned ctl)
{
	struct appdb_end_info z;
	if (!e)
		e = &z;
	char err[256] = "", date[40];
	int rc = appdb_begin(d->app, err, sizeof err);
	if (!rc)
		rc = appdb_end_in(d, id, name, now_ms, secs, e, err, sizeof err, ctl);
	if (appdb_finish(d, d->app, d->app_path, rc < 0 ? -1 : 0, err, sizeof err)) {
		appdb_note(note, notesz, "%s: not recorded: %s", id ? id : "", err);
		return -1;
	}
	char pl[96];
	if (APPDB_HAS(d->icon_cols, APPDB_C_PLAYEDTIMEONCONSOLE) || (ctl & APPDB_CTL_PLAYED_NOTE))
		snprintf(pl, sizeof pl, "%lld s played", secs > 0 ? secs : 0);
	else
		snprintf(pl, sizeof pl, "no playedTimeOnConsole column: %lld s not recorded", secs > 0 ? secs : 0);
	if (rc == 1) {
		appdb_note(note, notesz, "%s ended: the date not recorded: %s has no last-play column (none of " APPDB_DATE_COLS
		           "); %s%s", id, d->icon, pl, e->added ? ", its row made (kept)" : "");
		return -1;
	}
	appdb_date_(date, sizeof date, e->stamp_ms, ctl);
	const char *why = "";
	if (e->at_max)
		why = " (at the maximum, the form's last date: a later end is no longer ordered after it)";
	else if (now_ms < APPDB_DATE_MIN_MS && e->stamp_ms == APPDB_DATE_MIN_MS)
		why = " (the clock before 1971: stamped at the first date not read as never)";
	else if (e->ahead)
		why = " (ahead of the clock: an earlier end is later)";
	char cols[96];
	appdb_date_cols(cols, sizeof cols, e->cols);
	appdb_note(note, notesz, "%s ended: %s = %s%s, %s%s", id, cols, e->cols ? date : "-", why, pl,
	           e->added ? ", its row made" : "");
	return 0;
}

static inline int appdb_end(struct appdb *d, const char *id, const char *name, long long now_ms, long long secs,
                            struct appdb_end_info *e, char *note, size_t notesz)
{
	return appdb_end_(d, id, name, now_ms, secs, e, note, notesz, 0);
}

/* ---- the Home row's order (A4) ---------------------------------------------------------------------------------- */

/* ord[pos] = the title index at row position pos, for nt titles whose ids are keys[i] (NULL or "": none). By the user
 * table's lastAccessIndex, the largest first (A4, [4]); in a table without that column, by the date in its last-play
 * column, the latest first (5A). Equal values, NULL (never started, or never played), a value of another type and
 * titles without a row or an id after, in index order (stable). 0, or -1 and why in note (ord the index order). */
static inline int appdb_order_(const struct appdb *d, const char *const *keys, unsigned nt, unsigned *ord, char *note,
                               size_t notesz, unsigned ctl)
{
	for (unsigned i = 0; i < nt; i++)
		ord[i] = i;
	const bool by_index = d->by_index && !(ctl & APPDB_CTL_ORDER_DATE);
	if ((!by_index && d->date_col < 0) || !APPDB_HAS(d->icon_cols, APPDB_C_TITLEID) || !nt)
		return 0;
	long long tk[nt];
	bool has[nt];                               /* the title has a value: an index, or a date */
	char sql[160];
	snprintf(sql, sizeof sql, "SELECT \"%s\" FROM \"%s\" WHERE titleId = ?1",
	         appdb_col_name(by_index ? APPDB_C_LASTACCESSINDEX : d->date_col), d->icon);
	sqlite3_stmt *st;
	if (appdb_prep(d->app, sql, NULL, 0, &st, note, notesz))
		return -1;
	for (unsigned i = 0; i < nt; i++) {
		tk[i] = 0;
		has[i] = false;
		if (!keys[i] || !keys[i][0])
			continue;
		sqlite3_reset(st);
		sqlite3_bind_text(st, 1, keys[i], -1, SQLITE_TRANSIENT);
		int r;
		long long v;
		while ((r = sqlite3_step(st)) == SQLITE_ROW) {
			if (by_index) {
				if (sqlite3_column_type(st, 0) != SQLITE_INTEGER)
					continue;
				v = sqlite3_column_int64(st, 0);
			} else if (!appdb_date_parse_((const char *)sqlite3_column_text(st, 0), &v, ctl)) {
				continue;
			}
			if (!has[i] || v > tk[i])
				tk[i] = v;
			has[i] = true;
		}
		if (r != SQLITE_DONE) {
			appdb_note(note, notesz, "%s", sqlite3_errmsg(d->app));
			sqlite3_finalize(st);
			for (unsigned j = 0; j < nt; j++)
				ord[j] = j;
			return -1;
		}
	}
	sqlite3_finalize(st);
	for (unsigned i = 1; i < nt; i++) {         /* insertion sort, stable; no value below every value */
		const unsigned v = ord[i];
		unsigned j = i;
		for (; j > 0 && has[v] && (!has[ord[j - 1]] || tk[v] > tk[ord[j - 1]]); j--)
			ord[j] = ord[j - 1];
		ord[j] = v;
	}
	return 0;
}

static inline int appdb_order(const struct appdb *d, const char *const *keys, unsigned nt, unsigned *ord, char *note,
                              size_t notesz)
{
	return appdb_order_(d, keys, nt, ord, note, notesz, 0);
}

/* ---- the text record of before (6A) ----------------------------------------------------------------------------- */

struct appdb_import_info {
	bool found;                             /* the file existed */
	unsigned titles;                        /* title-id entries recorded (a start and an end each, A8) */
	unsigned conf;                          /* "conf:" entries counted and dropped */
	unsigned bad;                           /* malformed lines skipped (played_parse) */
};

/* rename() with the test's injected failure (EIO). */
static inline int appdb_rename(const char *from, const char *to, bool fail)
{
	if (fail) {
		errno = EIO;
		return -1;
	}
	return rename(from, to);
}

/* path (ariel-played, launcher/played.h's form) imported once when it exists. First renamed "<path>.imported"
 * (atomic), then read from there and each title-id entry recorded as a start then an end at the entry's own time
 * (its seconds * 1000), in the file's line order (A8: lastAccessIndex keeps the order whatever the times; in a table
 * without it the ends' "latest + 1 ms" rule does; no played seconds added), "conf:" entries counted and dropped, in
 * one transaction. A failure to read or write renames it back (the next call
 * tries again; nothing was written). So no failure or crash imports it twice: a crash between the rename and the
 * commit leaves the record in .imported, not imported, and the next call finds no file. Refused, nothing done, when
 * "<path>.imported" already exists or the user table has no last-play column. 0 (also when there is no file), or -1
 * and why in note (where the record is). */
static inline int appdb_import_(struct appdb *d, const char *path, struct appdb_import_info *im, char *note,
                                size_t notesz, unsigned ctl)
{
	struct appdb_import_info z;
	if (!im)
		im = &z;
	memset(im, 0, sizeof *im);
	char to[APPDB_PATH + 16];
	snprintf(to, sizeof to, "%s.imported", path);
	struct stat sb;
	if (stat(path, &sb)) {
		if (errno == ENOENT) {
			appdb_note(note, notesz, "%s: none", path);
			return 0;
		}
		appdb_note(note, notesz, "%s: %s", path, strerror(errno));
		return -1;
	}
	im->found = true;
	if (!stat(to, &sb)) {
		appdb_note(note, notesz, "%s: not imported, left in place: %s exists too (both kept as they are)", path, to);
		return -1;
	}
	if (d->date_col < 0 && !(ctl & APPDB_CTL_NO_DATE_OK)) {
		appdb_note(note, notesz, "%s: not imported, left in place: %s has no last-play column (none of "
		           APPDB_DATE_COLS ")", path, d->icon);
		return -1;
	}
	const bool first = !(ctl & APPDB_CTL_COMMIT_FIRST);
	if (first && appdb_rename(path, to, ctl & APPDB_CTL_FAIL_RENAME)) {
		appdb_note(note, notesz, "%s: not imported, left in place: not renamed .imported: %s", path, strerror(errno));
		return -1;
	}
	const char *src = first ? to : path;
	char why[300] = "";
	enum { CAP = PLAYED_MAX * (PLAYED_KEY + 24) * 2 };
	char *buf = malloc(CAP);
	struct played *p = malloc(sizeof *p);
	FILE *f = fopen(src, "rb");
	size_t len = buf && f ? fread(buf, 1, CAP, f) : 0;
	if (!f)
		snprintf(why, sizeof why, "not read: %s", strerror(errno));
	else if (!buf || !p || ferror(f))
		snprintf(why, sizeof why, "not read");
	if (f)
		fclose(f);
	char err[256] = "";
	if (!why[0]) {
		if (len == CAP)                     /* larger than played_load reads: cut at its last whole line too */
			while (len && buf[len - 1] != '\n')
				len--;
		played_parse(p, buf, len);
		im->bad = p->bad;
		int rc = appdb_begin(d->app, err, sizeof err);
		for (unsigned i = 0; i < p->n && !rc; i++) {
			if (!strncmp(p->e[i].key, "conf:", 5)) {
				im->conf++;
				continue;
			}
			struct appdb_start_info s;
			struct appdb_end_info e;
			if (!(ctl & APPDB_CTL_IMPORT_NO_START) &&
			    appdb_start_in(d, p->e[i].key, NULL, p->e[i].t * 1000, &s, err, sizeof err, ctl)) {
				rc = -1;
				break;
			}
			rc = appdb_end_in(d, p->e[i].key, NULL, p->e[i].t * 1000, 0, &e, err, sizeof err, ctl);
			if (rc == 1) {                  /* refused above; kept as an error should the table change */
				snprintf(err, sizeof err, "%s has no last-play column", d->icon);
				rc = -1;
			}
			im->titles += !rc;
		}
		if (!rc && (ctl & APPDB_CTL_FAIL_TX)) {
			snprintf(err, sizeof err, "injected failure");
			rc = -1;
		}
		if (appdb_finish(d, d->app, d->app_path, rc, err, sizeof err))
			snprintf(why, sizeof why, "not imported: %s", err);
	}
	free(buf);
	free(p);
	if (why[0]) {
		im->titles = 0;
		if (!first)
			appdb_note(note, notesz, "%s: %s; left in place", path, why);
		else if (appdb_rename(to, path, ctl & APPDB_CTL_FAIL_BACK))
			appdb_note(note, notesz, "%s: %s; the record is in %s and was not imported (not renamed back: %s)", path,
			           why, to, strerror(errno));
		else
			appdb_note(note, notesz, "%s: %s; renamed back, left in place", path, why);
		return -1;
	}
	if (!first && appdb_rename(path, to, ctl & APPDB_CTL_FAIL_RENAME)) {
		appdb_note(note, notesz, "%s: %u titles imported, but not renamed: %s", path, im->titles, strerror(errno));
		return -1;
	}
	appdb_note(note, notesz, "%s: %u titles imported in its order, %u conf: entries dropped, %u malformed lines; "
	           "renamed .imported", path, im->titles, im->conf, im->bad);
	return 0;
}

static inline int appdb_import(struct appdb *d, const char *path, struct appdb_import_info *im, char *note,
                               size_t notesz)
{
	return appdb_import_(d, path, im, note, notesz, 0);
}

#endif /* ARIEL_LAUNCHER_APPDB_H */
