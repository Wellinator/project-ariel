/* SPDX-License-Identifier: MIT */
/*
 * Part III, the system's app database (CPU, no device): launcher/appdb.h, the launcher's reader and writer of the
 * PS5's app.db and appinfo.db (sdk/PROPOSAL-appdb.md, step 1 and Amendment 1), on files under /tmp.
 *
 * Checks: the paths and the user table's name (A1: ten decimal digits); the date form (0 ms, a known value, the parse
 * back, texts not in the form); the JSON form of a name with a quote, a backslash, a slash, a control character and
 * non-ASCII; a created file (A2: its sqlite_master text exactly the console's listing, 60 and 88 columns, the key
 * titleId, no index of its own, the rollback journal; under root its folders and files owned by the given user); the
 * rebuild (rows made once with A6's values, names set again in the three places, other columns and other titles' rows
 * untouched, an AppInfoJson that is not JSON left alone); a console-shaped file (the 60 and 88 columns, another
 * user's table, tbl_version, tbl_group_<u>) opened with its sqlite_master text unchanged but for the user's new
 * table, the other user's rows and its own rows untouched; a title's start (A3: the index above every other, the
 * access time, a row made), the order by index (A4: whatever the dates say; NULL, a text and no row after), the end
 * (A5: both date columns, the clock's stamp also for two ends in one millisecond, lastAccessTime left alone, the
 * foreground seconds); the import of ariel-played (A8: a start and an end per entry, its line order kept with equal
 * and decreasing times, conf: entries dropped, the file renamed, no played time added).
 * Other firmware's tables, used as found: a foreign file (only lastPlayedDateOnConsole, an unknown column, an extra
 * table, WAL) read and written with its sqlite_master text and journal mode unchanged; a user table without
 * lastAccessIndex (the first form's) ordered by its date (two ends in one millisecond and a clock set back keep the
 * last end first, the stamp ahead said, playedTimeOnConsole added, a title with no row gets one), its never values
 * (NULL, '', not the form, 1970, no id) after the dated titles in index order, its import; a busy file (an error
 * after about APPDB_BUSY_MS, nothing changed); a user table with no date column (the end an error that says so, its
 * row and played seconds kept; the import refused, nothing written, the file not renamed); one with no
 * playedTimeOnConsole (the note says the seconds were not recorded); two and three date columns (the order read from
 * the first present, the end in lastPlayedDateOnConsole and lastPlayedDate, lastAccessTime untouched); a clock in
 * 1970 (stamped 1971-01-01 00:00:00.000, a date, said) and a 9999 date in the file (the stamp pinned there, said);
 * the import's failures, injected (APPDB_CTL_FAIL_*): the rename to .imported failing (nothing written, a later import
 * imports once), the transaction failing (renamed back, nothing written), the rename back failing too (the record in
 * .imported, not imported, never imported again), both files present (refused, both kept).
 * Controls (each must make a check fail, "seen"): APPDB_CTL_HEX_NAME (twice: the name and the console file),
 * _NO_KEY (twice: the created file and the console file), _BARE_ROW, _INDEX_KEPT, _ORDER_DATE, _ONE_DATE,
 * _END_ACCESS, _WITH_HOME, _AHEAD_ALWAYS, _IMPORT_NO_START, _ALTER, _JOURNAL, _NO_WAIT, _BY_CLOCK (twice: the end's
 * order and the import's, by date), _LOOSE_DATE, _NEVER_1970, _NO_MS, _PLAIN_SLASH, _OVERWRITE, _NO_DATE_OK,
 * _PLAYED_NOTE, _LAST_DATE, _NO_FLOOR, _COMMIT_FIRST (the old order: committed, then renamed).
 * Exit 0 = all right and every control seen; 3 otherwise.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "launcher/appdb.h"

static int fails, checks, controls;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
/* a check under a control: counted in *bad, not as a failure */
#define JUDGE(bad, c, ...) do { if (bad) { if (!(c)) (*(bad))++; } else CHECK(c, __VA_ARGS__); } while (0)

#define USER 0x10000000u                /* ARIEL_INITIAL_USER, system/libs/process.h */
#define UT   "tbl_iconinfo_0268435456"  /* its table (A1): 0x10000000 in ten decimal digits */
#define T0   1765370096789LL            /* 2025-12-10 12:34:56.789 UTC */
#define QN   8192                       /* a query's answer: a file's whole schema fits */

/* The console's two tables (research/appdb-schema.md 2.1 and 2.2): the text after "CREATE TABLE <name> ", generated
 * from the listing by the same script as launcher/appdb.h's column lists, kept here as the test's own copy. */
static const char CONTENT_DEF[] =
	"(titleId TEXT, contentId TEXT, titleName TEXT, metaDataPath TEXT, lastAccessTime DATETIME, "
	"contentStatus INT, contentLocation INT, ps4parentalLevel INT, sortPriority INT, pathInfo INT, "
	"lastAccessIndex INT, dispLocation INT, uninstallable INT, ps4contentType INT, pathInfo2 INT, size INT, "
	"promoteTime DATETIME, installTime DATETIME, viewCategory TEXT, ps4disableLiveDetail INT, "
	"ps4serviceIdAddCont1 TEXT, ps4serviceIdAddCont2 TEXT, ps4serviceIdAddCont3 TEXT, ps4serviceIdAddCont4 TEXT, "
	"ps4serviceIdAddCont5 TEXT, ps4serviceIdAddCont6 TEXT, ps4serviceIdAddCont7 TEXT, hddLocation INT, "
	"externalHddAppStatus INT, mTime DATETIME, sizeOtherHdd INT, appFormatType INT, categoryType INT, "
	"ps4Attribute INT, pprAttribute3 INT, pprAttribute4 INT, attributeInternal INT, conceptId INT, "
	"localConceptId TEXT, pprDeeplinkUri TEXT, pprHubAppUri TEXT, platform INT, installStatus INT, "
	"snd0Info TEXT, icon0Info TEXT, pic0Info TEXT, pic1Info TEXT, discStatus INT, isTitleDiscInserted INT, "
	"pprAgeLevel TEXT, appType INT, primaryTitleSort INT, bgMatteType TEXT, bgImageId TEXT, "
	"appinfoContentType INT, contentBadgeType INT, is3rdPartyVideoApp INT, upgradePs5TitleIdList TEXT, "
	"packageLocation INT, AppInfoJson TEXT, PRIMARY KEY (titleId))";
static const char ICON_DEF[] =
	"(titleId TEXT, titleName TEXT, localConceptId TEXT, conceptId INT, lastAccessTime DATETIME, "
	"lastAccessIndex INT, lastPlayedDate DATETIME, lastPlayedIndex INT, lastPlayedDateOnConsole DATETIME, "
	"playedTimeOnConsole INT, recentActivityDatePlayedOrPurchased DATETIME, "
	"recentActivityDatePlayedOrInstalled DATETIME, installedDate DATETIME, installStatus INT, pinnedStatus INT, "
	"dispLocation INT, visible INT, externalLaunchFlag INT, psNowFlag INT, deeplinkUri TEXT, hubAppUri TEXT, "
	"platform INT, appDrmType INT, betaFlag INT, contentBadgeType INT, isVr INT, primaryTitleSort INT, "
	"discStatus INT, lastLaunchMethod INT, contentId TEXT, utmLocalConceptId TEXT, utmConceptId INT, "
	"utmCatalogConceptId INT, utmTitleName TEXT, utmPlatform INT, utmEstimatedSize INT, utmIconUrl TEXT, "
	"utmBgImageUrl TEXT, utmAgeLevel TEXT, utmType TEXT, utmSpaceType INT, utmDrmType INT, "
	"utmContentBadgeType INT, utmAttribute INT, utmRevisionId TEXT, utmScpDataStored INT, entEntitlement INT, "
	"entConceptId INT, entLastUpdateTime TEXT, entPlayabilityDate DATETIME, entContentType TEXT, entSkuId TEXT, "
	"entPrimaryParentStatus INT, entRelatedTitles1 TEXT, entRelatedTitles2 TEXT, entRelatedTitles3 TEXT, "
	"entRelatedTitles4 TEXT, entRelatedTitles5 TEXT, entRelatedTitles6 TEXT, entRelatedTitles7 TEXT, "
	"entActiveDate DATETIME, entId TEXT, entFreePsPlusContent INT, entActiveFlag INT, entHidden INT, "
	"entPurchasedDate DATETIME, entStatusType INT, entFilTypeEnt INT, entUniId TEXT, entUniActiveFlag INT, "
	"entUniRewardMembershipType TEXT, entUniFeatureType INT, entStrId TEXT, entStrActiveFlag INT, "
	"entStrStatusType INT, entStrRewardMembershipType TEXT, entStrFeatureType INT, entStrSkuId TEXT, "
	"entStrFreePsPlusContent INT, entPreorderPlaceholderFlag INT, entGatingEntitlementJson TEXT, "
	"gltlastPlayedDate DATETIME, gltTotalPlayedTime INT, gltConceptId INT, gltPlayCount INT, gltCategory TEXT, "
	"emsPushedFlag INT, emsDeletedFlag INT, PRIMARY KEY (titleId))";
/* The first form's user table (before Amendment 1): no lastAccessIndex, one date column. A table of another firmware
 * for this code: used as found, ordered by its date. */
#define OLD_UT "CREATE TABLE " UT " (titleId TEXT, titleName TEXT, visible INTEGER, playedTimeOnConsole INTEGER, " \
               "gltTotalPlayedTime INTEGER, lastPlayedDate TEXT)"

static char roots[128][64];
static unsigned nroots;

static const char *new_root(void)
{
	char *r = roots[nroots++ % 128];
	snprintf(r, 64, "/tmp/appdb_test.XXXXXX");
	if (!mkdtemp(r)) {
		perror("mkdtemp");
		exit(3);
	}
	return r;
}

/* The first column of the first row of sql on the file db, as text ("(null)" for NULL, "(none)" for no row,
 * "(error)"); a rotating static buffer. */
static const char *q1(const char *db, const char *sql)
{
	static char out[8][QN];
	static unsigned k;
	char *o = out[k++ % 8];
	sqlite3 *h;
	sqlite3_stmt *st;
	snprintf(o, QN, "(error)");
	if (sqlite3_open_v2(db, &h, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
		sqlite3_close(h);
		return o;
	}
	if (sqlite3_prepare_v2(h, sql, -1, &st, NULL) == SQLITE_OK) {
		const int r = sqlite3_step(st);
		if (r == SQLITE_ROW) {
			const unsigned char *t = sqlite3_column_text(st, 0);
			snprintf(o, QN, "%s", t ? (const char *)t : "(null)");
		} else if (r == SQLITE_DONE) {
			snprintf(o, QN, "(none)");
		}
		sqlite3_finalize(st);
	}
	sqlite3_close(h);
	return o;
}

static int qx(const char *db, const char *sql)
{
	sqlite3 *h;
	int r = sqlite3_open_v2(db, &h, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
	if (r == SQLITE_OK)
		r = sqlite3_exec(h, sql, NULL, NULL, NULL);
	if (r != SQLITE_OK)
		printf("note: %s: %s\n", sql, sqlite3_errmsg(h));
	sqlite3_close(h);
	return r == SQLITE_OK ? 0 : -1;
}

/* The schema of a file, every object's type, name and sql, in name order (a table's key shows as its automatic
 * index, without sql). */
#define MASTER_OF(where) "SELECT group_concat(type || ' ' || name || ': ' || coalesce(sql, ''), char(10)) FROM " \
                         "(SELECT * FROM sqlite_master " where " ORDER BY name)"
static const char *master(const char *db)
{
	return q1(db, MASTER_OF(""));
}

static bool ord_is(const unsigned *ord, const unsigned *want, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		if (ord[i] != want[i])
			return false;
	return true;
}

static void ord_str(char *out, size_t n, const unsigned *ord, unsigned nt)
{
	size_t k = 0;
	out[0] = 0;
	for (unsigned i = 0; i < nt && k < n; i++)
		k += (size_t)snprintf(out + k, n - k, "%s%u", i ? " " : "", ord[i]);
}

static long long now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* A new root with app.db made by sql (its folders made); app the file's path. */
static const char *foreign_app(const char *sql, char *app, size_t n)
{
	const char *root = new_root();
	char p[280];
	snprintf(p, sizeof p, "%s/system_data", root);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/system_data/priv", root);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/system_data/priv/mms", root);
	mkdir(p, 0755);
	snprintf(app, n, "%s/app.db", p);
	CHECK(!qx(app, sql), "foreign app.db made: %s", sql);
	return root;
}

/* app.db with the first form's user table (OLD_UT: ordered by its date) opened. false: not opened (a failure). */
static bool open_old(struct appdb *d)
{
	char app[300], note[512];
	const char *root = foreign_app(OLD_UT, app, sizeof app);
	if (appdb_open(d, root, USER, false, 0, 0, note, sizeof note)) {
		CHECK(0, "open (the first form's user table): %s", note);
		return false;
	}
	CHECK(!d->by_index && d->date_col == APPDB_C_LASTPLAYEDDATE && d->tables_made == 2,
	      "the first form's user table: used as found, ordered by its date (%s)", note);
	return true;
}

/* ---- paths, the date form, the JSON form ---- */

static void path_checks(unsigned ctl, int *bad)
{
	char a[256], b[256], t[32];
	appdb_icon_table_(t, sizeof t, USER, ctl);
	JUDGE(bad, !strcmp(t, UT), "the user table: %s", t);
	appdb_icon_table_(t, sizeof t, 461557740u, ctl);        /* 0x1b82cfec, research/appdb-schema.md section 1 */
	JUDGE(bad, !strcmp(t, "tbl_iconinfo_0461557740"), "the user table of 0x1b82cfec: %s", t);
	appdb_icon_table_(t, sizeof t, 7, ctl);
	JUDGE(bad, !strcmp(t, "tbl_iconinfo_0000000007"), "the user table, zero padded to ten digits: %s", t);
	appdb_icon_table_(t, sizeof t, 0xffffffffu, ctl);
	JUDGE(bad, !strcmp(t, "tbl_iconinfo_4294967295"), "the user table of the largest id: %s", t);
	if (bad)
		return;
	appdb_paths(a, b, sizeof a, "");
	CHECK(!strcmp(a, "/system_data/priv/mms/app.db") && !strcmp(b, "/system_data/priv/mms/appinfo.db"),
	      "paths under \"/\": %s %s", a, b);
	appdb_paths(a, b, sizeof a, "/r");
	CHECK(!strcmp(a, "/r/system_data/priv/mms/app.db") && !strcmp(b, "/r/system_data/priv/mms/appinfo.db"),
	      "paths under /r: %s %s", a, b);
}

static void date_checks(unsigned ctl, int *bad)
{
	char s[40];
	long long ms = -1;
	appdb_date_(s, sizeof s, 0, ctl);
	JUDGE(bad, !strcmp(s, "1970-01-01 00:00:00.000"), "date of 0 ms: \"%s\"", s);
	appdb_date_(s, sizeof s, T0, ctl);
	JUDGE(bad, !strcmp(s, "2025-12-10 12:34:56.789"), "date of %lld ms: \"%s\"", T0, s);
	appdb_date_(s, sizeof s, T0 - 789, ctl);
	JUDGE(bad, !strcmp(s, "2025-12-10 12:34:56.000"), "date of a whole second: \"%s\"", s);
	JUDGE(bad, appdb_date_parse_("2025-12-10 12:34:56.789", &ms, ctl) && ms == T0, "parse back: %lld", ms);
	if (bad)
		return;
	CHECK(appdb_date_parse("2024-02-29 23:59:59.999", &ms) && ms == 1709251199999LL, "parse: a leap day (%lld)", ms);
	static const char *const never[] = {
		"", "garbage", "2026-02-30 00:00:00.000", "2026-12-10 24:00:00.000", "2026-12-10 10:00:00",
		"2026-12-10 10:00:00.000Z", "2026-12-10T10:00:00.000", " 2026-12-10 10:00:00.000", "2026-12-10  10:00:00.00",
		"1970-01-01 00:00:00.000", "1970-06-01 12:00:00.000", "+026-12-10 10:00:00.000",
	};
	for (unsigned i = 0; i < sizeof never / sizeof never[0]; i++)
		CHECK(!appdb_date_parse(never[i], &ms), "parse: \"%s\" is never", never[i]);
	CHECK(!appdb_date_parse(NULL, &ms), "parse: NULL is never");
}

static void json_checks(unsigned ctl, int *bad)
{
	char j[APPDB_JSON];
	/* name: A "q" \ b/c <e acute in UTF-8> and a tab */
	JUDGE(bad, appdb_json_title_(j, sizeof j, "A \"q\" \\ b/c \xc3\xa9\t", ctl) &&
	      !strcmp(j, "{\"TITLE\":\"A \\\"q\\\" \\\\ b\\/c \xc3\xa9\\t\"}"), "JSON: %s", j);
	JUDGE(bad, appdb_json_title_(j, sizeof j, "x\x01y", ctl) && !strcmp(j, "{\"TITLE\":\"x\\u0001y\"}"),
	      "JSON of a control character: %s", j);
	if (bad)
		return;
	CHECK(!appdb_json_title(j, 12, "a long name") && !j[0], "JSON: a name that does not fit");
}

/* ---- a created file (A2) ---- */

static void created_checks(unsigned ctl, int *bad)
{
	const char *root = new_root();
	struct appdb d;
	char note[512], want[QN];
	int r = appdb_open_(&d, root, USER, false, 0, 0, note, sizeof note, ctl);
	CHECK(!r, "open (created): %s", note);
	if (r)
		return;
	JUDGE(bad, d.app_made && d.info_made && d.tables_made == 3, "created: made %d %d, %u tables", d.app_made,
	      d.info_made, d.tables_made);
	appdb_close(&d);
	/* the two tables as the console lists them, each with its key's automatic index and nothing else */
	snprintf(want, sizeof want, "index sqlite_autoindex_tbl_contentinfo_1: \nindex sqlite_autoindex_" UT "_1: \n"
	         "table tbl_contentinfo: CREATE TABLE tbl_contentinfo %s\ntable " UT ": CREATE TABLE " UT " %s", CONTENT_DEF,
	         ICON_DEF);
	const char *m = master(d.app_path);
	JUDGE(bad, !strcmp(m, want), "created app.db's schema:\n%s\n--- not\n%s", m, want);
	m = q1(d.app_path, "SELECT (SELECT count(*) FROM pragma_table_info('tbl_contentinfo')) || ' ' || "
	                   "(SELECT group_concat(name) FROM pragma_table_info('tbl_contentinfo') WHERE pk) || ' ' || "
	                   "(SELECT count(*) FROM pragma_table_info('" UT "')) || ' ' || "
	                   "(SELECT group_concat(name) FROM pragma_table_info('" UT "') WHERE pk)");
	JUDGE(bad, !strcmp(m, "60 titleId 88 titleId"), "created app.db: the columns and keys: %s", m);
	m = master(d.info_path);
	JUDGE(bad, !strcmp(m, "table tbl_appinfo: CREATE TABLE tbl_appinfo (titleId TEXT, metaDataId, key TEXT, val TEXT)"),
	      "created appinfo.db's schema:\n%s", m);
	const char *jm = q1(d.app_path, "PRAGMA journal_mode");
	JUDGE(bad, !strcmp(jm, "delete"), "created app.db's journal mode: %s", jm);
	if (bad)
		return;
	/* opened again: nothing made, the same order and date columns */
	r = appdb_open(&d, root, USER, false, 0, 0, note, sizeof note);
	CHECK(!r && !d.app_made && !d.info_made && !d.tables_made && d.by_index &&
	      d.date_col == APPDB_C_LASTPLAYEDDATEONCONSOLE &&
	      d.end_cols == (1u << APPDB_C_LASTPLAYEDDATEONCONSOLE | 1u << APPDB_C_LASTPLAYEDDATE) &&
	      strstr(note, UT ": the order by lastAccessIndex, the last play in lastPlayedDateOnConsole, lastPlayedDate"),
	      "open again: %s", note);
	appdb_close(&d);
	/* another user: its table (and its key) added to the same app.db, nothing else */
	r = appdb_open(&d, root, 0x10000001u, false, 0, 0, note, sizeof note);
	CHECK(!r && d.tables_made == 1 && !strcmp(d.icon, "tbl_iconinfo_0268435457") &&
	      !strcmp(q1(d.app_path, "SELECT count(*) FROM sqlite_master WHERE type = 'table'"), "3") &&
	      !strcmp(q1(d.app_path, "SELECT count(*) FROM sqlite_master"), "6"), "a second user's table: %s", note);
	appdb_close(&d);
	if (geteuid() != 0) {
		printf("note: not root: the owner under sudo not checked\n");
		return;
	}
	const char *r2 = new_root();
	r = appdb_open(&d, r2, USER, true, 4321, 4322, note, sizeof note);
	struct appdb_title t[] = { { "PPSA00001", "One" } };
	r |= appdb_rebuild(&d, t, 1, NULL, note, sizeof note);
	appdb_close(&d);
	char p[4200];
	struct stat s1, s2, s3;
	snprintf(p, sizeof p, "%s/system_data", r2);
	CHECK(!r && !stat(p, &s1) && !stat(d.app_path, &s2) && !stat(d.info_path, &s3) && s1.st_uid == 4321 &&
	      s1.st_gid == 4322 && s2.st_uid == 4321 && s2.st_gid == 4322 && s3.st_uid == 4321,
	      "under sudo: the folders and files owned by the user");
	snprintf(p, sizeof p, "%s-journal", d.app_path);
	CHECK(access(p, F_OK) != 0, "no journal left");
}

/* ---- the rebuild (4A, A6) ---- */

static void rebuild_checks(unsigned ctl, int *bad)
{
	const char *root = new_root();
	struct appdb d;
	char note[512];
	struct appdb_rebuild_info ri;
	if (appdb_open(&d, root, USER, false, 0, 0, note, sizeof note)) {
		CHECK(0, "open: %s", note);
		return;
	}
	const char *A = d.app_path, *I = d.info_path, *v;
	struct appdb_title t[] = { { "PPSA00001", "One" }, { "PPSA00002", "Two/2" }, { NULL, "Cube" }, { "", "Tri" } };
	int r = appdb_rebuild_(&d, t, 4, &ri, note, sizeof note, ctl);
	JUDGE(bad, !r && ri.titles == 2 && ri.skipped == 2 && ri.added == 6 && ri.renamed == 0, "rebuild: %s", note);
	JUDGE(bad, !strcmp(q1(A, "SELECT AppInfoJson FROM tbl_contentinfo WHERE titleId = 'PPSA00002'"),
	                   "{\"TITLE\":\"Two\\/2\"}"), "rebuild: AppInfoJson %s",
	      q1(A, "SELECT AppInfoJson FROM tbl_contentinfo WHERE titleId = 'PPSA00002'"));
	/* A6's values of a new row; never played is NULL (A7), every other column NULL */
	v = q1(A, "SELECT titleName || '|' || localConceptId || '|' || installStatus || '|' || dispLocation || '|' || "
	          "viewCategory || '|' || typeof(contentId) || typeof(categoryType) || typeof(lastAccessTime) || "
	          "typeof(icon0Info) FROM tbl_contentinfo WHERE titleId = 'PPSA00002'");
	JUDGE(bad, !strcmp(v, "Two/2|cid:local:PPSA00002|0|138|game|nullnullnullnull"),
	      "rebuild: the new tbl_contentinfo row: %s", v);
	v = q1(A, "SELECT titleName || '|' || visible || '|' || localConceptId || '|' || installStatus || '|' || "
	          "dispLocation || '|' || typeof(playedTimeOnConsole) || typeof(lastPlayedDate) || "
	          "typeof(lastPlayedDateOnConsole) || typeof(lastAccessIndex) || typeof(lastAccessTime) || "
	          "typeof(pinnedStatus) FROM " UT " WHERE titleId = 'PPSA00001'");
	JUDGE(bad, !strcmp(v, "One|1|cid:local:PPSA00001|2|138|nullnullnullnullnullnull"), "rebuild: the new user row: %s",
	      v);
	v = q1(A, "SELECT (SELECT count(*) FROM tbl_contentinfo WHERE typeof(installStatus) = 'integer' AND "
	          "typeof(dispLocation) = 'integer') || ' ' || (SELECT count(*) FROM " UT " WHERE typeof(installStatus) = "
	          "'integer' AND typeof(dispLocation) = 'integer' AND typeof(visible) = 'integer')");
	JUDGE(bad, !strcmp(v, "2 2"), "rebuild: the codes written as integers: %s", v);
	JUDGE(bad, !strcmp(q1(I, "SELECT titleId || '|' || typeof(metaDataId) || '|' || key || '|' || val FROM "
	                         "tbl_appinfo WHERE titleId = 'PPSA00002'"), "PPSA00002|null|TITLE|Two/2"),
	      "rebuild: the appinfo row");
	JUDGE(bad, !strcmp(q1(A, "SELECT count(*) FROM tbl_contentinfo WHERE titleId IS NULL OR titleId = '' OR "
	                         "titleName IN ('Cube', 'Tri')"), "0"), "rebuild: titles without an id written");
	/* the author's changes and a title not in the library: an existing row is not touched beyond its name */
	qx(A, "UPDATE " UT " SET visible = 0, playedTimeOnConsole = 77, installStatus = 5, dispLocation = 188, "
	      "localConceptId = 'cid:scp:0123456789abcdef' WHERE titleId = 'PPSA00001';"
	      "UPDATE tbl_contentinfo SET installStatus = 7, dispLocation = 146, viewCategory = NULL, localConceptId = NULL "
	      "WHERE titleId = 'PPSA00001';"
	      "UPDATE tbl_contentinfo SET AppInfoJson = 'not json' WHERE titleId = 'PPSA00002';"
	      "INSERT INTO " UT " (titleId, titleName, visible) VALUES ('PPSA00009', 'Gone', 1);");
	qx(I, "INSERT INTO tbl_appinfo (titleId, key, val) VALUES ('PPSA00001', 'TITLE_01', 'Un');");
	t[0].name = "Uno/1 \"x\"";
	t[1].name = "Two/2 renamed";
	r = appdb_rebuild_(&d, t, 4, &ri, note, sizeof note, ctl);
	/* renamed: One's 4 places (titleName, AppInfoJson, the user row, TITLE), Two's 3 (its AppInfoJson not JSON) */
	JUDGE(bad, !r && ri.added == 0 && ri.renamed == 7, "rebuild with new names: %s", note);
	r |= appdb_rebuild_(&d, t, 4, &ri, note, sizeof note, ctl);         /* the same again: nothing */
	JUDGE(bad, !r && ri.added == 0 && ri.renamed == 0, "rebuild again: %s", note);
	v = q1(A, "SELECT titleName || '|' || AppInfoJson || '|' || installStatus || '|' || dispLocation || '|' || "
	          "typeof(viewCategory) || typeof(localConceptId) FROM tbl_contentinfo WHERE titleId = 'PPSA00001'");
	JUDGE(bad, !strcmp(v, "Uno/1 \"x\"|{\"TITLE\":\"Uno\\/1 \\\"x\\\"\"}|7|146|nullnull"),
	      "rebuild: renamed in tbl_contentinfo, its other columns kept: %s", v);
	v = q1(A, "SELECT titleName || '|' || visible || '|' || playedTimeOnConsole || '|' || installStatus || '|' || "
	          "dispLocation || '|' || localConceptId FROM " UT " WHERE titleId = 'PPSA00001'");
	JUDGE(bad, !strcmp(v, "Uno/1 \"x\"|0|77|5|188|cid:scp:0123456789abcdef"),
	      "rebuild: the user row renamed, its other columns kept: %s", v);
	JUDGE(bad, !strcmp(q1(A, "SELECT titleName || '|' || AppInfoJson FROM tbl_contentinfo WHERE titleId = 'PPSA00002'"),
	                   "Two/2 renamed|not json"), "rebuild: an AppInfoJson that is not JSON left alone");
	JUDGE(bad, !strcmp(q1(I, "SELECT group_concat(key || '=' || val, ',') FROM (SELECT * FROM tbl_appinfo WHERE "
	                         "titleId = 'PPSA00001' ORDER BY key)"), "TITLE=Uno/1 \"x\",TITLE_01=Un"),
	      "rebuild: appinfo TITLE renamed, TITLE_01 kept");
	JUDGE(bad, !strcmp(q1(A, "SELECT count(*) || '|' || count(DISTINCT titleId) FROM " UT), "3|3") &&
	      !strcmp(q1(A, "SELECT count(*) FROM tbl_contentinfo"), "2") &&
	      !strcmp(q1(I, "SELECT count(*) FROM tbl_appinfo"), "3"), "rebuild: one row per title, the gone title kept");
	v = q1(A, "SELECT typeof(localConceptId) || typeof(installStatus) || typeof(dispLocation) FROM " UT " WHERE "
	          "titleId = 'PPSA00009'");
	JUDGE(bad, !strcmp(v, "nullnullnull"), "rebuild: the gone title's row left as it was: %s", v);
	appdb_close(&d);
}

/* ---- a console-shaped file (2A, A2) ---- */

/* app.db as a console's (research/appdb-schema.md section 2): tbl_contentinfo and another user's tbl_iconinfo with
 * the listing's columns and key, its tbl_group_<u> (2.4) and a tbl_version (no console listing: the column types here
 * are this fixture's), with rows. Opened for Ariel's user: only that user's table is added, with the same listing. */
static void console_checks(unsigned ctl, int *bad)
{
	static const char theirs[] = "SELECT group_concat(titleId || '|' || lastAccessIndex || '|' || lastAccessTime || '|' "
	                             "|| visible || '|' || installStatus, ' ') FROM (SELECT * FROM tbl_iconinfo_0461557740 "
	                             "ORDER BY titleId)";
	static const char sys_row[] = "SELECT titleName || '|' || installStatus || '|' || dispLocation || '|' || AppInfoJson "
	                              "|| '|' || typeof(localConceptId) || typeof(viewCategory) FROM tbl_contentinfo WHERE "
	                              "titleId = 'NPXS40047'";
	char sql[QN], app[300], note[512], before[QN], want[QN];
	snprintf(sql, sizeof sql,
	         "CREATE TABLE tbl_contentinfo %s;"
	         "CREATE TABLE tbl_iconinfo_0461557740 %s;"
	         "CREATE TABLE tbl_version (category TEXT, status INT);"
	         "CREATE TABLE tbl_group_0461557740 (itemId TEXT, groupName TEXT, type TEXT, idx INT, lastModifiedDate TEXT, "
	         "PRIMARY KEY (itemId, groupName));"
	         "INSERT INTO tbl_contentinfo (titleId, titleName, installStatus, dispLocation, AppInfoJson) VALUES "
	         "('NPXS40047', 'A system app', 0, 146, '{\"#_access_index\":579}');"
	         "INSERT INTO tbl_iconinfo_0461557740 (titleId, titleName, lastAccessIndex, lastAccessTime, visible, "
	         "installStatus) VALUES ('NPXS40047', 'A system app', 579, '2026-11-11 00:20:47.842', 1, 2), "
	         "('PPSA00002', 'Two', 580, '2026-11-12 00:00:00.000', 1, 2);"
	         "INSERT INTO tbl_group_0461557740 VALUES ('NPXS40047', 'MyHome', 'title', 1, NULL);"
	         "INSERT INTO tbl_version VALUES ('app', 1);", CONTENT_DEF, ICON_DEF);
	const char *root = foreign_app(sql, app, sizeof app);
	snprintf(before, sizeof before, "%s", master(app));
	struct appdb d;
	int r = appdb_open_(&d, root, USER, false, 0, 0, note, sizeof note, ctl);
	CHECK(!r, "console file: open: %s", note);
	if (r)
		return;
	/* made: the user's table in app.db, tbl_appinfo in the new appinfo.db */
	JUDGE(bad, !d.app_made && d.info_made && d.tables_made == 2 && d.by_index &&
	      d.date_col == APPDB_C_LASTPLAYEDDATEONCONSOLE, "console file: %s", note);
	struct appdb_title t[] = { { "PPSA00001", "One" }, { "PPSA00002", "Two" } };
	r = appdb_rebuild(&d, t, 2, NULL, note, sizeof note);
	CHECK(!r, "console file: rebuild: %s", note);
	struct appdb_start_info s;
	r = appdb_start(&d, "PPSA00001", "One", T0, &s, note, sizeof note);
	r |= appdb_end(&d, "PPSA00001", "One", T0 + 90000, 60, NULL, note, sizeof note);
	CHECK(!r, "console file: a start and an end: %s", note);
	JUDGE(bad, s.indexed && s.index == 1, "console file: the index from the user's own table: %lld", s.index);
	appdb_close(&d);
	/* every object but the user's new table and its key: as before */
	const char *after = q1(app, MASTER_OF("WHERE name NOT LIKE '%0268435456%'"));
	JUDGE(bad, !strcmp(before, after), "console file: sqlite_master changed:\n%s\n---\n%s", before, after);
	snprintf(want, sizeof want, "index sqlite_autoindex_" UT "_1: \ntable " UT ": CREATE TABLE " UT " %s", ICON_DEF);
	after = q1(app, MASTER_OF("WHERE name LIKE '%0268435456%'"));
	JUDGE(bad, !strcmp(after, want), "console file: the user's new table:\n%s\n--- not\n%s", after, want);
	const char *jm = q1(app, "PRAGMA journal_mode");
	JUDGE(bad, !strcmp(jm, "delete"), "console file: the journal mode %s", jm);
	if (bad)
		return;
	const char *v = q1(app, theirs);
	CHECK(!strcmp(v, "NPXS40047|579|2026-11-11 00:20:47.842|1|2 PPSA00002|580|2026-11-12 00:00:00.000|1|2"),
	      "console file: the other user's rows untouched: %s", v);
	v = q1(app, sys_row);
	CHECK(!strcmp(v, "A system app|0|146|{\"#_access_index\":579}|nullnull"), "console file: its own row untouched: %s",
	      v);
	v = q1(app, "SELECT count(*) || ' ' || (SELECT count(*) FROM tbl_group_0461557740) || ' ' || (SELECT count(*) FROM "
	            "tbl_version) || ' ' || (SELECT count(*) FROM " UT ") FROM tbl_contentinfo");
	CHECK(!strcmp(v, "3 1 1 2"), "console file: the rows of each table: %s", v);
	v = q1(app, "SELECT lastAccessIndex || '|' || lastAccessTime || '|' || lastPlayedDateOnConsole || '|' || "
	            "lastPlayedDate || '|' || playedTimeOnConsole || '|' || installStatus FROM " UT " WHERE titleId = "
	            "'PPSA00001'");
	CHECK(!strcmp(v, "1|2025-12-10 12:34:56.789|2025-12-10 12:36:26.789|2025-12-10 12:36:26.789|60|2"),
	      "console file: the user's row: %s", v);
}

/* ---- a foreign file of another firmware (2A) ---- */

static void foreign_checks(unsigned ctl, int *bad)
{
	const char *root = new_root();
	char mms[256], app[300], note[512];
	snprintf(mms, sizeof mms, "%s/system_data/priv/mms", root);
	snprintf(app, sizeof app, "%s/app.db", mms);
	char cmd[300];
	snprintf(cmd, sizeof cmd, "%s/system_data", root);
	mkdir(cmd, 0755);
	snprintf(cmd, sizeof cmd, "%s/system_data/priv", root);
	mkdir(cmd, 0755);
	mkdir(mms, 0755);
	CHECK(!qx(app, "PRAGMA journal_mode=WAL;"
	               "CREATE TABLE tbl_contentinfo (titleId TEXT, titleName TEXT, AppInfoJson TEXT, futureFlag INTEGER);"
	               "CREATE TABLE " UT " (titleId TEXT, titleName TEXT, visible INTEGER, "
	               "lastPlayedDateOnConsole TEXT, someNewColumn BLOB);"
	               "CREATE TABLE tbl_other (a, b);"
	               "INSERT INTO tbl_contentinfo VALUES ('PPSA00001', 'One', '{\"TITLE\":\"One\"}', 42);"
	               "INSERT INTO " UT " VALUES ('PPSA00001', 'One', 1, '2026-12-01 10:00:00.000', x'01');"
	               "INSERT INTO tbl_other VALUES (1, 2);"), "foreign: made");
	char before[QN];
	snprintf(before, sizeof before, "%s", master(app));
	struct appdb d;
	int r = appdb_open_(&d, root, USER, false, 0, 0, note, sizeof note, ctl);
	CHECK(!r, "foreign: open: %s", note);
	if (r)
		return;
	JUDGE(bad, d.date_col == APPDB_C_LASTPLAYEDDATEONCONSOLE && !d.by_index && !d.app_made && d.tables_made == 1,
	      "foreign: the last play in %s, %u tables made", appdb_col_name(d.date_col), d.tables_made);
	struct appdb_title t[] = { { "PPSA00001", "One" }, { "PPSA00002", "Two" } };
	r = appdb_rebuild(&d, t, 2, NULL, note, sizeof note);
	CHECK(!r, "foreign: rebuild: %s", note);
	struct appdb_start_info s;
	struct appdb_end_info e;
	r = appdb_start(&d, "PPSA00002", "Two", T0, &s, note, sizeof note);     /* neither column: nothing to write */
	CHECK(!r && !s.indexed && !s.timed && strstr(note, "no lastAccessIndex column, no lastAccessTime column"),
	      "foreign: start: %s", note);
	r = appdb_end(&d, "PPSA00002", "Two", T0, 60, &e, note, sizeof note);
	CHECK(!r, "foreign: end: %s", note);
	const char *keys[] = { "PPSA00001", "PPSA00002" };
	unsigned ord[2];
	appdb_order(&d, keys, 2, ord, note, sizeof note);
	JUDGE(bad, ord[0] == 1 && ord[1] == 0, "foreign: the order %u %u", ord[0], ord[1]);
	appdb_close(&d);
	const char *after = master(app);
	JUDGE(bad, !strcmp(before, after), "foreign: sqlite_master changed:\n%s\n---\n%s", before, after);
	const char *jm = q1(app, "PRAGMA journal_mode");
	JUDGE(bad, !strcmp(jm, "wal"), "foreign: the journal mode %s", jm);
	const char *v = q1(app, "SELECT lastPlayedDateOnConsole FROM " UT " WHERE titleId = 'PPSA00002'");
	JUDGE(bad, !strcmp(v, "2026-12-01 10:00:00.001"),          /* after the file's own latest date */
	      "foreign: the date in lastPlayedDateOnConsole: %s", v);
	if (bad)
		return;
	CHECK(e.ahead && e.col == APPDB_C_LASTPLAYEDDATEONCONSOLE && e.cols == 1u << APPDB_C_LASTPLAYEDDATEONCONSOLE,
	      "foreign: the end's report");
	CHECK(!strcmp(q1(app, "SELECT futureFlag || '|' || hex(someNewColumn) FROM tbl_contentinfo, " UT " "
	                      "USING (titleId) WHERE titleId = 'PPSA00001'"), "42|01"), "foreign: unknown columns kept");
	CHECK(!strcmp(q1(app, "SELECT titleName || '|' || visible || '|' || typeof(someNewColumn) FROM "
	                      UT " WHERE titleId = 'PPSA00002'"), "Two|1|null"), "foreign: the new row");
	CHECK(!strcmp(q1(app, "SELECT count(*) FROM tbl_other"), "1"), "foreign: the extra table kept");
	CHECK(!strcmp(q1(d.info_path, "SELECT count(*) FROM tbl_appinfo"), "2"), "foreign: appinfo.db made beside it");
}

/* ---- a title's start, the order by index, its end (A3, A4, A5) ---- */

static void launch_checks(unsigned ctl, int *bad)
{
	static const char rows[] =
		"SELECT group_concat(titleId || '=' || coalesce(playedTimeOnConsole, 'null') || '@' || "
		"coalesce(lastPlayedDateOnConsole, 'null') || '/' || coalesce(lastPlayedDate, 'null') || '~' || "
		"coalesce(lastAccessTime, 'null') || '#' || coalesce(lastAccessIndex, 'null'), ' ') FROM (SELECT * FROM " UT
		" WHERE titleId IN ('PPSA0000A', 'PPSA0000B') ORDER BY titleId)";
	const char *root = new_root();
	struct appdb d;
	char note[512], o[64];
	if (appdb_open_(&d, root, USER, false, 0, 0, note, sizeof note, ctl)) {
		CHECK(0, "open: %s", note);
		return;
	}
	const char *A = d.app_path, *v;
	struct appdb_title t[] = { { "PPSA0000A", "A" }, { "PPSA0000B", "B" }, { "PPSA0000C", "C" } };
	appdb_rebuild(&d, t, 3, NULL, note, sizeof note);
	const char *keys[] = { "PPSA0000A", "PPSA0000B", "PPSA0000C", "PPSA0000D" };
	unsigned ord[4];
	appdb_order_(&d, keys, 4, ord, note, sizeof note, ctl);
	ord_str(o, sizeof o, ord, 4);
	CHECK(ord_is(ord, (const unsigned[]){ 0, 1, 2, 3 }, 4), "nothing started: the library's order: %s", o);
	/* A starts, then B with the clock set back 5 s: B has the larger index and is first */
	struct appdb_start_info sa, sb, sc, sd;
	struct appdb_end_info ea, eb;
	int r = appdb_start_(&d, "PPSA0000A", "A", T0 + 5000, &sa, note, sizeof note, ctl);
	r |= appdb_start_(&d, "PPSA0000B", "B", T0, &sb, note, sizeof note, ctl);
	CHECK(!r, "start: %s", note);
	JUDGE(bad, sa.indexed && sa.index == 1 && sb.index == 2 && !sa.added && !sb.added,
	      "start: the index above every other: %lld then %lld", sa.index, sb.index);
	JUDGE(bad, sb.timed && sb.stamp_ms == T0 && strstr(note, "PPSA0000B started: lastAccessIndex = 2, lastAccessTime = "
	                                                          "2025-12-10 12:34:56.789"), "start: the note: %s", note);
	appdb_order_(&d, keys, 4, ord, note, sizeof note, ctl);
	ord_str(o, sizeof o, ord, 4);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 1, 0, 2, 3 }, 4), "after two starts: the order by index: %s", o);
	/* both end in one millisecond, A after 100.4 s of which 40 s behind Home: the clock's stamp in both date columns,
	 * lastAccessTime and the index left alone, so the order stays the starts' */
	r = appdb_end_(&d, "PPSA0000A", "A", T0 + 6000, appdb_fg_secs_(100400000000ull, 40000000000ull, ctl), &ea, note,
	               sizeof note, ctl);
	r |= appdb_end_(&d, "PPSA0000B", "B", T0 + 6000, appdb_fg_secs_(5400000000ull, 0, ctl), &eb, note, sizeof note,
	                ctl);
	CHECK(!r, "end: %s", note);
	JUDGE(bad, ea.stamp_ms == T0 + 6000 && eb.stamp_ms == T0 + 6000 && !ea.ahead && !eb.ahead,
	      "two ends in one ms: the clock's stamp: %lld %lld", ea.stamp_ms, eb.stamp_ms);
	v = q1(A, rows);
	JUDGE(bad, !strcmp(v, "PPSA0000A=60@2025-12-10 12:35:02.789/2025-12-10 12:35:02.789~2025-12-10 12:35:01.789#1 "
	                      "PPSA0000B=5@2025-12-10 12:35:02.789/2025-12-10 12:35:02.789~2025-12-10 12:34:56.789#2"),
	      "the rows after the ends: %s", v);
	JUDGE(bad, strstr(note, "PPSA0000B ended: lastPlayedDateOnConsole, lastPlayedDate = 2025-12-10 12:35:02.789, 5 s "
	                        "played") != NULL, "the end's note: %s", note);
	appdb_order_(&d, keys, 4, ord, note, sizeof note, ctl);
	ord_str(o, sizeof o, ord, 4);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 1, 0, 2, 3 }, 4), "after the ends: still the order by index: %s", o);
	if (bad) {
		appdb_close(&d);
		return;
	}
	CHECK(appdb_fg_secs(1499999999ull, 0) == 1 && appdb_fg_secs(1500000000ull, 0) == 2 &&
	      appdb_fg_secs(5000000000ull, 9000000000ull) == 0, "foreground seconds: rounded, never negative");
	/* a title with no row starts: its row made as a new row of A6, first in the order */
	r = appdb_start(&d, "PPSA0000D", "D", T0 + 7000, &sd, note, sizeof note);
	v = q1(A, "SELECT titleName || '|' || visible || '|' || localConceptId || '|' || installStatus || '|' || "
	          "dispLocation || '|' || lastAccessIndex || '|' || typeof(lastPlayedDate) FROM " UT " WHERE titleId = "
	          "'PPSA0000D'");
	CHECK(!r && sd.added && sd.index == 3 && strstr(note, "its row made") &&
	      !strcmp(v, "D|1|cid:local:PPSA0000D|2|138|3|null"), "start without a row: %s (%s)", v, note);
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	CHECK(ord_is(ord, (const unsigned[]){ 3, 1, 0, 2 }, 4), "after D's start: %s", o);
	r = appdb_start(&d, "PPSA0000A", "A", T0 + 8000, &sa, note, sizeof note);       /* A again: above D */
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	CHECK(!r && sa.index == 4 && ord_is(ord, (const unsigned[]){ 0, 3, 1, 2 }, 4), "after A's second start: %s", o);
	/* C ends without a start (its index NULL): a date, but no place in the order */
	r = appdb_end(&d, "PPSA0000C", "C", T0 + 99000, 1, NULL, note, sizeof note);
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	CHECK(!r && ord_is(ord, (const unsigned[]){ 0, 3, 1, 2 }, 4), "an end without a start: not in the order: %s", o);
	/* an index that is not an integer: after, and not the table's largest */
	qx(A, "UPDATE " UT " SET lastAccessIndex = 'x' WHERE titleId = 'PPSA0000D'");
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	CHECK(ord_is(ord, (const unsigned[]){ 0, 1, 2, 3 }, 4), "a text index: after: %s", o);
	r = appdb_start(&d, "PPSA0000C", "C", T0 + 9000, &sc, note, sizeof note);
	CHECK(!r && sc.index == 5, "a text index: not the largest: %lld (%s)", sc.index, note);
	CHECK(appdb_start(&d, "", "x", T0, NULL, note, sizeof note) == -1 &&
	      appdb_start(&d, NULL, "x", T0, NULL, note, sizeof note) == -1, "start without an id: an error");
	/* a clock in 1970: the first date not read as never, in the start's and the end's columns; no "latest + 1 ms" */
	r = appdb_start(&d, "PPSA0000A", "A", 1000, &sa, note, sizeof note);
	r |= appdb_end(&d, "PPSA0000A", "A", 1000, 0, &ea, note, sizeof note);
	CHECK(!r && strstr(note, "before 1971"), "a clock in 1970: the note: %s", note);
	r = appdb_end(&d, "PPSA0000A", "A", 0, 0, &eb, note, sizeof note);
	v = q1(A, "SELECT lastAccessTime || '|' || lastPlayedDateOnConsole || '|' || lastPlayedDate FROM " UT " WHERE "
	          "titleId = 'PPSA0000A'");
	CHECK(!r && sa.stamp_ms == APPDB_DATE_MIN_MS && ea.stamp_ms == APPDB_DATE_MIN_MS &&
	      eb.stamp_ms == APPDB_DATE_MIN_MS &&
	      !strcmp(v, "1971-01-01 00:00:00.000|1971-01-01 00:00:00.000|1971-01-01 00:00:00.000"),
	      "a clock in 1970: the stamps %s", v);
	appdb_close(&d);
}

/* ---- the end and the order of a table without lastAccessIndex (5A, A4's fallback) ---- */

static void end_checks(unsigned ctl, int *bad)
{
	struct appdb d;
	char note[512], o[64];
	if (!open_old(&d))
		return;
	struct appdb_title t[] = { { "PPSA0000A", "A" }, { "PPSA0000B", "B" }, { "PPSA0000C", "C" } };
	appdb_rebuild(&d, t, 3, NULL, note, sizeof note);
	const char *keys[] = { "PPSA0000A", "PPSA0000B", "PPSA0000C", "PPSA0000D" };
	unsigned ord[4];
	struct appdb_end_info ea, eb, ec, ed;
	int r = appdb_end_(&d, "PPSA0000A", "A", T0, 30, &ea, note, sizeof note, ctl);
	r |= appdb_end_(&d, "PPSA0000B", "B", T0, 5, &eb, note, sizeof note, ctl);        /* the same millisecond */
	CHECK(!r, "end: %s", note);
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 1, 0, 2, 3 }, 4), "by date, two ends in one ms: the order %s", o);
	r = appdb_end_(&d, "PPSA0000C", "C", T0 - 10000, 1, &ec, note, sizeof note, ctl);  /* the clock set back */
	CHECK(!r, "end: %s", note);
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 2, 1, 0, 3 }, 4), "by date, a clock set back: the order %s", o);
	JUDGE(bad, !ea.ahead && eb.ahead && ec.ahead && eb.stamp_ms == T0 + 1 && ec.stamp_ms == T0 + 2,
	      "the stamps: %lld %lld %lld, ahead %d %d %d", ea.stamp_ms, eb.stamp_ms, ec.stamp_ms, ea.ahead, eb.ahead,
	      ec.ahead);
	if (bad) {
		appdb_close(&d);
		return;
	}
	CHECK(ea.col == APPDB_C_LASTPLAYEDDATE && strstr(note, "lastPlayedDate = 2025-12-10 12:34:56.791") &&
	      strstr(note, "ahead"), "the end's note: %s", note);
	/* a start in this table: its row, nothing else to write; the order stays the ends' */
	struct appdb_start_info s;
	r = appdb_start(&d, "PPSA0000A", "A", T0 + 50000, &s, note, sizeof note);
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	CHECK(!r && !s.indexed && !s.timed && !s.added && ord_is(ord, (const unsigned[]){ 2, 1, 0, 3 }, 4),
	      "by date: a start changes nothing: %s", note);
	r = appdb_end(&d, "PPSA0000A", "A", T0 + 60000, 12, &ea, note, sizeof note);
	r |= appdb_end(&d, "PPSA0000D", "D", T0 + 70000, 0, &ed, note, sizeof note);       /* no row yet */
	CHECK(!r && !ea.ahead && ed.added, "end: %s", note);
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	CHECK(ord_is(ord, (const unsigned[]){ 3, 0, 2, 1 }, 4), "later ends by the clock: the order %s", o);
	const char *A = d.app_path;
	CHECK(!strcmp(q1(A, "SELECT group_concat(titleId || '=' || coalesce(playedTimeOnConsole, 'null') || '@' || "
	                    "lastPlayedDate || '/' || visible || titleName, ' ') FROM (SELECT * FROM " UT " "
	                    "ORDER BY titleId)"),
	              "PPSA0000A=42@2025-12-10 12:35:56.789/1A PPSA0000B=5@2025-12-10 12:34:56.790/1B "
	              "PPSA0000C=1@2025-12-10 12:34:56.791/1C PPSA0000D=null@2025-12-10 12:36:06.789/1D"),
	      "the rows after the ends: %s",
	      q1(A, "SELECT group_concat(titleId || '=' || coalesce(playedTimeOnConsole, 'null') || '@' || lastPlayedDate || "
	            "'/' || visible || titleName, ' ') FROM (SELECT * FROM " UT " ORDER BY titleId)"));
	CHECK(appdb_end(&d, "", "x", T0, 1, NULL, note, sizeof note) == -1, "end without an id: an error");
	appdb_close(&d);
}

static void never_checks(unsigned ctl, int *bad)
{
	struct appdb d;
	char note[512], o[64];
	if (!open_old(&d))
		return;
	CHECK(!qx(d.app_path, "INSERT INTO " UT " (titleId, lastPlayedDate) VALUES "
	                      "('K0', NULL), ('K1', ''), ('K2', 'garbage'), ('K3', '1970-01-01 00:00:05.000'), "
	                      "('K4', '2026-12-01T10:00:00Z'), ('K5', '2026-12-01 10:00:00.000'), "
	                      "('K6', '2026-11-01 10:00:00.000'), ('K7', 1765370096);"), "never: rows");
	const char *keys[] = { "K0", "K1", NULL, "K2", "K3", "", "K4", "K5", "K6", "K7", "KX" };
	unsigned ord[11];
	const int r = appdb_order_(&d, keys, 11, ord, note, sizeof note, ctl);
	ord_str(o, sizeof o, ord, 11);
	JUDGE(bad, !r && ord_is(ord, (const unsigned[]){ 7, 8, 0, 1, 2, 3, 4, 5, 6, 9, 10 }, 11),
	      "never values after the dated titles in index order: %s", o);
	appdb_close(&d);
}

/* ---- the import (6A, A8) ---- */

static const char import_text[] =
	"1765000000 PPSA00003\n"
	"1765000000 PPSA00001\n"                /* the same second */
	"1765000100 conf:Cube with spaces\n"
	"1764999000 PPSA00002\n"                /* an earlier time, a later end */
	"garbage\n";

/* In a created file: each entry a start and an end at its own time; the index keeps the line order. */
static void import_checks(unsigned ctl, int *bad)
{
	const char *root = new_root();
	struct appdb d;
	char note[512], o[64], path[256], imp[300];
	if (appdb_open(&d, root, USER, false, 0, 0, note, sizeof note)) {
		CHECK(0, "open: %s", note);
		return;
	}
	played_path(path, sizeof path, root);
	snprintf(imp, sizeof imp, "%s.imported", path);
	FILE *f = fopen(path, "wb");
	CHECK(f && fwrite(import_text, 1, sizeof import_text - 1, f) == sizeof import_text - 1 && !fclose(f),
	      "import: the file written");
	struct appdb_import_info im;
	int r = appdb_import_(&d, path, &im, note, sizeof note, ctl);
	CHECK(!r && im.found && im.titles == 3 && im.conf == 1 && im.bad == 1, "import: %s", note);
	const char *keys[] = { "PPSA00001", "PPSA00002", "PPSA00003", "conf:Cube with spaces" };
	unsigned ord[4];
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 1, 0, 2, 3 }, 4), "import: the line order kept: %s", o);
	const char *v = q1(d.app_path,
	                   "SELECT group_concat(titleId || '|' || typeof(playedTimeOnConsole) || '|' || lastAccessIndex || "
	                   "'|' || lastAccessTime || '|' || lastPlayedDateOnConsole || '|' || lastPlayedDate || '|' || "
	                   "installStatus || typeof(titleName), ' ') FROM (SELECT * FROM " UT " ORDER BY titleId)");
	JUDGE(bad, !strcmp(v, "PPSA00001|null|2|2025-12-06 05:46:40.000|2025-12-06 05:46:40.000|2025-12-06 05:46:40.000|"
	                      "2null "
	                      "PPSA00002|null|3|2025-12-06 05:30:00.000|2025-12-06 05:30:00.000|2025-12-06 05:30:00.000|"
	                      "2null "
	                      "PPSA00003|null|1|2025-12-06 05:46:40.000|2025-12-06 05:46:40.000|2025-12-06 05:46:40.000|"
	                      "2null"), "import: a start and an end per entry at its own time, no played time: %s", v);
	if (bad) {
		appdb_close(&d);
		return;
	}
	CHECK(access(path, F_OK) != 0 && access(imp, F_OK) == 0, "import: the file renamed .imported");
	CHECK(!strcmp(q1(d.app_path, "SELECT count(*) FROM " UT " WHERE titleId LIKE 'conf:%'"), "0"),
	      "import: conf: entries not written");
	r = appdb_import(&d, path, &im, note, sizeof note);
	CHECK(!r && !im.found && im.titles == 0, "import again: nothing (%s)", note);
	appdb_close(&d);
}

/* In a table without lastAccessIndex: the ends' "latest + 1 ms" rule keeps the line order. */
static void import_date_checks(unsigned ctl, int *bad)
{
	struct appdb d;
	char note[512], o[64], path[256];
	if (!open_old(&d))
		return;
	snprintf(path, sizeof path, "%.*s/ariel-played", (int)(strlen(d.app_path) - strlen("/app.db")), d.app_path);
	FILE *f = fopen(path, "wb");
	CHECK(f && fwrite(import_text, 1, sizeof import_text - 1, f) == sizeof import_text - 1 && !fclose(f),
	      "import by date: the file written");
	struct appdb_import_info im;
	const int r = appdb_import_(&d, path, &im, note, sizeof note, ctl);
	CHECK(!r && im.found && im.titles == 3 && im.conf == 1 && im.bad == 1, "import by date: %s", note);
	const char *keys[] = { "PPSA00001", "PPSA00002", "PPSA00003", "conf:Cube with spaces" };
	unsigned ord[4];
	appdb_order(&d, keys, 4, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 4);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 1, 0, 2, 3 }, 4), "import by date: the line order kept: %s", o);
	if (!bad)
		CHECK(!strcmp(q1(d.app_path, "SELECT group_concat(titleId || '|' || typeof(playedTimeOnConsole) || '|' || "
		                             "lastPlayedDate, ' ') FROM (SELECT * FROM " UT " ORDER BY titleId)"),
		              "PPSA00001|null|2025-12-06 05:46:40.001 PPSA00002|null|2025-12-06 05:46:40.002 "
		              "PPSA00003|null|2025-12-06 05:46:40.000"), "import by date: the stamps, no played time: %s",
		      q1(d.app_path, "SELECT group_concat(titleId || '|' || typeof(playedTimeOnConsole) || '|' || lastPlayedDate, "
		                     "' ') FROM (SELECT * FROM " UT " ORDER BY titleId)"));
	appdb_close(&d);
}

/* ---- the import's failures: never imported twice ---- */

static void import_fail_checks(unsigned ctl, int *bad)
{
	static const char text[] = "1765000000 PPSA00003\n1765000000 PPSA00001\n";
	static const char once[] = "PPSA00001=2@2025-12-06 05:46:40.000 PPSA00003=1@2025-12-06 05:46:40.000";
	static const char rows[] = "SELECT coalesce(group_concat(titleId || '=' || lastAccessIndex || '@' || lastPlayedDate, "
	                           "' '), '') FROM (SELECT * FROM " UT " ORDER BY titleId)";
	struct appdb d;
	struct appdb_import_info im;
	char note[1024], path[256], imp[300];
	for (int k = 0; k < 4; k++) {
		const char *root = new_root();
		if (appdb_open(&d, root, USER, false, 0, 0, note, sizeof note)) {
			CHECK(0, "open: %s", note);
			return;
		}
		played_path(path, sizeof path, root);
		snprintf(imp, sizeof imp, "%s.imported", path);
		FILE *f = fopen(path, "wb");
		CHECK(f && fputs(text, f) >= 0 && !fclose(f), "import failures: ariel-played written");
		int r;
		const char *v;
		if (k == 0) {           /* the rename to .imported fails, then a later import */
			r = appdb_import_(&d, path, &im, note, sizeof note, ctl | APPDB_CTL_FAIL_RENAME);
			v = q1(d.app_path, rows);
			JUDGE(bad, r == -1 && !v[0] && strstr(note, "not renamed"), "a failed rename: nothing written: %d %s (%s)",
			      r, note, v);
			r = appdb_import_(&d, path, &im, note, sizeof note, ctl);
			v = q1(d.app_path, rows);
			JUDGE(bad, !r && !strcmp(v, once), "a failed rename, then an import: imported once: %d %s (%s)", r, v,
			      note);
			JUDGE(bad, access(path, F_OK) != 0 && access(imp, F_OK) == 0, "a failed rename, then an import: renamed");
		} else if (k == 1) {    /* the transaction fails: renamed back */
			r = appdb_import_(&d, path, &im, note, sizeof note, ctl | APPDB_CTL_FAIL_TX);
			v = q1(d.app_path, rows);
			JUDGE(bad, r == -1 && !v[0] && strstr(note, "renamed back") && access(path, F_OK) == 0 &&
			      access(imp, F_OK) != 0, "a failed transaction: renamed back, nothing written: %d %s (%s)", r, note, v);
		} else if (k == 2) {    /* the transaction and the rename back fail: the record in .imported, never imported */
			r = appdb_import_(&d, path, &im, note, sizeof note, ctl | APPDB_CTL_FAIL_TX | APPDB_CTL_FAIL_BACK);
			JUDGE(bad, r == -1 && strstr(note, ".imported and was not imported") && access(path, F_OK) != 0 &&
			      access(imp, F_OK) == 0, "a failed transaction and rename back: said: %d %s", r, note);
			r = appdb_import_(&d, path, &im, note, sizeof note, ctl);
			v = q1(d.app_path, rows);
			JUDGE(bad, !r && !im.found && !v[0], "then: nothing imported: %d %s (%s)", r, note, v);
		} else {                /* both files present: refused */
			f = fopen(imp, "wb");
			CHECK(f && fputs(text, f) >= 0 && !fclose(f), "import failures: .imported written");
			r = appdb_import_(&d, path, &im, note, sizeof note, ctl);
			v = q1(d.app_path, rows);
			JUDGE(bad, r == -1 && !v[0] && strstr(note, "exists too") && access(path, F_OK) == 0 &&
			      access(imp, F_OK) == 0, "both files: refused, nothing written: %d %s (%s)", r, note, v);
		}
		appdb_close(&d);
	}
}

/* ---- foreign user tables: no date column, no played time, two or three date columns ---- */

static void nodate_checks(unsigned ctl, int *bad)
{
	char app[300], note[512], path[256], imp[300];
	const char *root = foreign_app("CREATE TABLE " UT " (titleId TEXT, titleName TEXT, visible INTEGER, "
	                               "playedTimeOnConsole INTEGER)", app, sizeof app);
	struct appdb d;
	if (appdb_open_(&d, root, USER, false, 0, 0, note, sizeof note, ctl)) {
		CHECK(0, "no date column: open: %s", note);
		return;
	}
	CHECK(d.date_col < 0 && !d.end_cols, "no date column: none chosen (%s)", note);
	struct appdb_end_info e;
	int r = appdb_end_(&d, "PPSA00001", "One", T0, 30, &e, note, sizeof note, ctl);
	JUDGE(bad, r == -1 && strstr(note, "no last-play column") && strstr(note, "row made") &&
	      strstr(note, "30 s played"), "no date column: the end an error that says so: %d %s", r, note);
	const char *v = q1(app, "SELECT titleName || '|' || visible || '|' || playedTimeOnConsole FROM " UT " "
	                        "WHERE titleId = 'PPSA00001'");
	JUDGE(bad, !strcmp(v, "One|1|30"), "no date column: the row and the played seconds kept: %s", v);
	/* the import: refused before writing anything, the file left in place */
	played_path(path, sizeof path, root);
	snprintf(imp, sizeof imp, "%s.imported", path);
	FILE *f = fopen(path, "wb");
	CHECK(f && fputs("1765000000 PPSA00002\n", f) >= 0 && !fclose(f), "no date column: ariel-played written");
	struct appdb_import_info im;
	r = appdb_import_(&d, path, &im, note, sizeof note, ctl);
	JUDGE(bad, r == -1 && im.titles == 0 && strstr(note, "no last-play column") && strstr(note, "not imported"),
	      "no date column: the import refused: %d %s", r, note);
	JUDGE(bad, access(path, F_OK) == 0 && access(imp, F_OK) != 0, "no date column: ariel-played not renamed");
	v = q1(app, "SELECT count(*) FROM " UT " WHERE titleId = 'PPSA00002'");
	JUDGE(bad, !strcmp(v, "0"), "no date column: the import wrote nothing: %s", v);
	appdb_close(&d);
}

static void played_checks(unsigned ctl, int *bad)
{
	char app[300], note[512];
	const char *root = foreign_app("CREATE TABLE " UT " (titleId TEXT, titleName TEXT, visible INTEGER, "
	                               "lastPlayedDate TEXT)", app, sizeof app);
	struct appdb d;
	if (appdb_open(&d, root, USER, false, 0, 0, note, sizeof note)) {
		CHECK(0, "no played column: open: %s", note);
		return;
	}
	int r = appdb_end_(&d, "PPSA00001", "One", T0, 30, NULL, note, sizeof note, ctl);
	JUDGE(bad, !r && !strstr(note, "s played") && strstr(note, "no playedTimeOnConsole column: 30 s not recorded"),
	      "no played column: the note: %d %s", r, note);
	const char *v = q1(app, "SELECT lastPlayedDate FROM " UT " WHERE titleId = 'PPSA00001'");
	JUDGE(bad, !strcmp(v, "2025-12-10 12:34:56.789"), "no played column: the date written: %s", v);
	appdb_close(&d);
}

/* Two or three date columns and no lastAccessIndex: the order read from the first present of lastPlayedDateOnConsole,
 * lastPlayedDate, lastAccessTime; an end written to lastPlayedDateOnConsole and lastPlayedDate (A5), lastAccessTime
 * untouched. */
static void datecols_one(unsigned ctl, int *bad, bool three)
{
	char app[300], note[512], o[64], sql[1024];
	const char *dc = three ? "lastPlayedDateOnConsole" : "lastPlayedDate";
	/* K1: dated in the chosen column, an old lastAccessTime; K2: never in it, the latest lastAccessTime */
	snprintf(sql, sizeof sql, "CREATE TABLE " UT " (titleId TEXT, titleName TEXT, visible INTEGER, "
	         "lastAccessTime TEXT, %s lastPlayedDate TEXT);"
	         "INSERT INTO " UT " (titleId, %s, lastAccessTime) VALUES "
	         "('K1', '2026-12-01 10:00:00.000', '2026-01-01 10:00:00.000'), ('K2', NULL, '2026-12-05 10:00:00.000');",
	         three ? "lastPlayedDateOnConsole TEXT," : "", dc);
	if (three)
		snprintf(sql + strlen(sql), sizeof sql - strlen(sql), "UPDATE " UT " SET lastPlayedDate = "
		         "'2026-03-01 10:00:00.000';");
	const char *root = foreign_app(sql, app, sizeof app);
	struct appdb d;
	if (appdb_open_(&d, root, USER, false, 0, 0, note, sizeof note, ctl)) {
		CHECK(0, "date columns: open: %s", note);
		return;
	}
	const int want = three ? APPDB_C_LASTPLAYEDDATEONCONSOLE : APPDB_C_LASTPLAYEDDATE;
	JUDGE(bad, d.date_col == want, "%s date columns: chosen %s", three ? "three" : "two", appdb_col_name(d.date_col));
	const char *keys[] = { "K1", "K2", "K3" };
	unsigned ord[3];
	appdb_order(&d, keys, 3, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 3);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 0, 1, 2 }, 3), "%s date columns: the order from %s: %s",
	      three ? "three" : "two", dc, o);
	struct appdb_end_info e;
	int r = appdb_end(&d, "K3", "Three", T0, 0, &e, note, sizeof note);
	CHECK(!r, "date columns: end: %s", note);
	appdb_order(&d, keys, 3, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 3);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 2, 0, 1 }, 3), "%s date columns: the order after the end: %s",
	      three ? "three" : "two", o);
	snprintf(sql, sizeof sql, "SELECT group_concat(titleId || '|' || coalesce(%s, 'null') || '|' || "
	         "coalesce(lastPlayedDate, 'null') || '|' || coalesce(lastAccessTime, 'null'), ' ') FROM "
	         "(SELECT * FROM " UT " ORDER BY titleId)", three ? "lastPlayedDateOnConsole" : "'-'");
	const char *v = q1(app, sql);
	const char *exp = three ?
		"K1|2026-12-01 10:00:00.000|2026-03-01 10:00:00.000|2026-01-01 10:00:00.000 "
		"K2|null|2026-03-01 10:00:00.000|2026-12-05 10:00:00.000 "
		"K3|2026-12-01 10:00:00.001|2026-12-01 10:00:00.001|null" :
		"K1|-|2026-12-01 10:00:00.000|2026-01-01 10:00:00.000 "
		"K2|-|null|2026-12-05 10:00:00.000 "
		"K3|-|2026-12-01 10:00:00.001|null";
	JUDGE(bad, !strcmp(v, exp), "%s date columns: the end's date, lastAccessTime untouched: %s", three ? "three" : "two",
	      v);
	appdb_close(&d);
}

static void datecols_checks(unsigned ctl, int *bad)
{
	datecols_one(ctl, bad, false);
	datecols_one(ctl, bad, true);
	if (bad)
		return;
	/* lastAccessTime alone: the start's time, then the end's (A5: only when the table has neither of the others) */
	char app[300], note[512];
	const char *root = foreign_app("CREATE TABLE " UT " (titleId TEXT, titleName TEXT, lastAccessTime TEXT)", app,
	                               sizeof app);
	struct appdb d;
	if (appdb_open(&d, root, USER, false, 0, 0, note, sizeof note)) {
		CHECK(0, "lastAccessTime alone: open: %s", note);
		return;
	}
	struct appdb_start_info s;
	int r = appdb_start(&d, "K1", "One", T0, &s, note, sizeof note);
	const char *v = q1(app, "SELECT titleName || '|' || lastAccessTime FROM " UT " WHERE titleId = 'K1'");
	CHECK(!r && s.timed && !s.indexed && s.added && !strcmp(v, "One|2025-12-10 12:34:56.789") &&
	      strstr(note, "no lastAccessIndex column, lastAccessTime = 2025-12-10 12:34:56.789"),
	      "lastAccessTime alone: the start: %s (%s)", v, note);
	r = appdb_end(&d, "K1", "One", T0 + 1000, 0, NULL, note, sizeof note);
	v = q1(app, "SELECT lastAccessTime FROM " UT " WHERE titleId = 'K1'");
	CHECK(!r && d.end_cols == 1u << APPDB_C_LASTACCESSTIME && !strcmp(v, "2025-12-10 12:34:57.789"),
	      "lastAccessTime alone: the end: %s (%s)", v, note);
	appdb_close(&d);
}

/* In a table ordered by its date: a clock in 1970 stamps the first date not read as never; a 9999 date pins the stamp
 * at the maximum, said. */
static void edge_checks(unsigned ctl, int *bad)
{
	struct appdb d;
	char note[512], o[64];
	if (!open_old(&d))
		return;
	struct appdb_title t[] = { { "PPSA0000A", "A" }, { "PPSA0000B", "B" } };
	appdb_rebuild(&d, t, 2, NULL, note, sizeof note);
	struct appdb_end_info e;
	int r = appdb_end_(&d, "PPSA0000A", "A", 1000, 1, &e, note, sizeof note, ctl);     /* 1970-01-01 00:00:01 */
	CHECK(!r, "a clock in 1970: end: %s", note);
	const char *v = q1(d.app_path, "SELECT lastPlayedDate FROM " UT " WHERE titleId = 'PPSA0000A'");
	long long ms;
	JUDGE(bad, !strcmp(v, "1971-01-01 00:00:00.000") && appdb_date_parse(v, &ms) && e.stamp_ms == APPDB_DATE_MIN_MS,
	      "a clock in 1970: the stamp %s, a date", v);
	JUDGE(bad, strstr(note, "before 1971") != NULL, "a clock in 1970: the note says it: %s", note);
	const char *keys[] = { "PPSA0000B", "PPSA0000A" };
	unsigned ord[2];
	appdb_order(&d, keys, 2, ord, note, sizeof note);
	ord_str(o, sizeof o, ord, 2);
	JUDGE(bad, ord_is(ord, (const unsigned[]){ 1, 0 }, 2), "a clock in 1970: the end first: %s", o);
	if (bad) {
		appdb_close(&d);
		return;
	}
	r = appdb_end(&d, "PPSA0000A", "A", 0, 1, &e, note, sizeof note);       /* the epoch again: after the first */
	CHECK(!r && e.stamp_ms == APPDB_DATE_MIN_MS + 1 && !e.at_max, "a clock at 0 again: the stamp %lld (%s)",
	      e.stamp_ms, note);
	/* a 9999 date in the file: the stamp pinned at the maximum, the info and the note say it */
	qx(d.app_path, "UPDATE " UT " SET lastPlayedDate = '9999-12-31 23:59:59.999' WHERE "
	               "titleId = 'PPSA0000B'");
	r = appdb_end(&d, "PPSA0000A", "A", T0, 1, &e, note, sizeof note);
	v = q1(d.app_path, "SELECT lastPlayedDate FROM " UT " WHERE titleId = 'PPSA0000A'");
	CHECK(!r && e.at_max && e.stamp_ms == APPDB_DATE_MAX_MS && !strcmp(v, "9999-12-31 23:59:59.999") &&
	      strstr(note, "at the maximum"), "a 9999 date: the stamp %s, at_max %d: %s", v, e.at_max, note);
	r = appdb_end(&d, "PPSA0000B", "B", T0 + 1000, 1, &e, note, sizeof note);   /* pinned: kept as it was */
	v = q1(d.app_path, "SELECT group_concat(lastPlayedDate, ',') FROM " UT);
	CHECK(!r && e.at_max && !strcmp(v, "9999-12-31 23:59:59.999,9999-12-31 23:59:59.999"),
	      "a 9999 date: a later end pinned too: %s", v);
	appdb_close(&d);
}

/* ---- a busy file (7A) ---- */

static void busy_checks(unsigned ctl, int *bad)
{
	const char *root = new_root();
	struct appdb d;
	char note[512];
	if (appdb_open_(&d, root, USER, false, 0, 0, note, sizeof note, ctl)) {
		CHECK(0, "open: %s", note);
		return;
	}
	struct appdb_title t[] = { { "PPSA00001", "One" } };
	appdb_rebuild(&d, t, 1, NULL, note, sizeof note);
	sqlite3 *h;
	CHECK(sqlite3_open(d.app_path, &h) == SQLITE_OK &&
	      sqlite3_exec(h, "BEGIN IMMEDIATE; INSERT INTO " UT " (titleId) VALUES ('LOCK')", NULL, NULL,
	                   NULL) == SQLITE_OK, "busy: the other writer's lock");
	const long long t0 = now_ms();
	const int r = appdb_end(&d, "PPSA00001", "One", T0, 10, NULL, note, sizeof note);
	const long long dt = now_ms() - t0;
	sqlite3_exec(h, "ROLLBACK", NULL, NULL, NULL);
	sqlite3_close(h);
	JUDGE(bad, r == -1 && dt >= APPDB_BUSY_MS - 100 && dt < APPDB_BUSY_MS + 1500,
	      "busy: %d after %lld ms (%s)", r, dt, note);
	if (!bad) {
		CHECK(strstr(note, "locked") != NULL, "busy: the note says it: %s", note);
		CHECK(!strcmp(q1(d.app_path, "SELECT count(*) || '|' || typeof(lastPlayedDate) || '|' || "
		                             "typeof(playedTimeOnConsole) FROM " UT), "1|null|null"),
		      "busy: nothing changed");
		CHECK(!appdb_start(&d, "PPSA00001", "One", T0, NULL, note, sizeof note) &&
		      !appdb_end(&d, "PPSA00001", "One", T0, 10, NULL, note, sizeof note), "busy: free again: %s", note);
	}
	appdb_close(&d);
}

static void control(const char *name, unsigned ctl, void (*fn)(unsigned, int *))
{
	int bad = 0;
	fn(ctl, &bad);
	CHECK(bad > 0, "control %s: NOT seen", name);
	if (bad > 0) {
		controls++;
		printf("[ok] control %s: seen (%d checks failed)\n", name, bad);
	}
}

int main(void)
{
	path_checks(0, NULL);
	date_checks(0, NULL);
	json_checks(0, NULL);
	created_checks(0, NULL);
	rebuild_checks(0, NULL);
	console_checks(0, NULL);
	foreign_checks(0, NULL);
	launch_checks(0, NULL);
	end_checks(0, NULL);
	never_checks(0, NULL);
	import_checks(0, NULL);
	import_date_checks(0, NULL);
	busy_checks(0, NULL);
	nodate_checks(0, NULL);
	played_checks(0, NULL);
	datecols_checks(0, NULL);
	edge_checks(0, NULL);
	import_fail_checks(0, NULL);
	control("APPDB_CTL_HEX_NAME", APPDB_CTL_HEX_NAME, path_checks);
	control("APPDB_CTL_NO_KEY", APPDB_CTL_NO_KEY, created_checks);
	control("APPDB_CTL_HEX_NAME (console file)", APPDB_CTL_HEX_NAME, console_checks);
	control("APPDB_CTL_NO_KEY (console file)", APPDB_CTL_NO_KEY, console_checks);
	control("APPDB_CTL_BARE_ROW", APPDB_CTL_BARE_ROW, rebuild_checks);
	control("APPDB_CTL_INDEX_KEPT", APPDB_CTL_INDEX_KEPT, launch_checks);
	control("APPDB_CTL_ORDER_DATE", APPDB_CTL_ORDER_DATE, launch_checks);
	control("APPDB_CTL_ONE_DATE", APPDB_CTL_ONE_DATE, launch_checks);
	control("APPDB_CTL_END_ACCESS", APPDB_CTL_END_ACCESS, launch_checks);
	control("APPDB_CTL_WITH_HOME", APPDB_CTL_WITH_HOME, launch_checks);
	control("APPDB_CTL_AHEAD_ALWAYS", APPDB_CTL_AHEAD_ALWAYS, launch_checks);
	control("APPDB_CTL_IMPORT_NO_START", APPDB_CTL_IMPORT_NO_START, import_checks);
	control("APPDB_CTL_COMMIT_FIRST", APPDB_CTL_COMMIT_FIRST, import_fail_checks);
	control("APPDB_CTL_NO_DATE_OK", APPDB_CTL_NO_DATE_OK, nodate_checks);
	control("APPDB_CTL_PLAYED_NOTE", APPDB_CTL_PLAYED_NOTE, played_checks);
	control("APPDB_CTL_LAST_DATE", APPDB_CTL_LAST_DATE, datecols_checks);
	control("APPDB_CTL_NO_FLOOR", APPDB_CTL_NO_FLOOR, edge_checks);
	control("APPDB_CTL_NO_MS", APPDB_CTL_NO_MS, date_checks);
	control("APPDB_CTL_PLAIN_SLASH", APPDB_CTL_PLAIN_SLASH, json_checks);
	control("APPDB_CTL_PLAIN_SLASH (rebuild)", APPDB_CTL_PLAIN_SLASH, rebuild_checks);
	control("APPDB_CTL_OVERWRITE", APPDB_CTL_OVERWRITE, rebuild_checks);
	control("APPDB_CTL_ALTER", APPDB_CTL_ALTER, foreign_checks);
	control("APPDB_CTL_JOURNAL", APPDB_CTL_JOURNAL, foreign_checks);
	control("APPDB_CTL_BY_CLOCK (end)", APPDB_CTL_BY_CLOCK, end_checks);
	control("APPDB_CTL_LOOSE_DATE", APPDB_CTL_LOOSE_DATE, never_checks);
	control("APPDB_CTL_NEVER_1970", APPDB_CTL_NEVER_1970, never_checks);
	control("APPDB_CTL_BY_CLOCK (import)", APPDB_CTL_BY_CLOCK, import_date_checks);
	control("APPDB_CTL_NO_WAIT", APPDB_CTL_NO_WAIT, busy_checks);
	for (unsigned i = 0; i < nroots && i < 128; i++) {
		char cmd[128];
		snprintf(cmd, sizeof cmd, "rm -rf '%.63s'", roots[i]);
		if (system(cmd)) {}
	}
	printf("%s appdb_test: %d checks, %d controls seen, %d failed\n", fails ? "[FAIL]" : "[ok]", checks, controls,
	       fails);
	return fails ? 3 : 0;
}
