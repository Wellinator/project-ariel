/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, sdk/PROPOSAL-game-library.md step 1 (CPU, no device): a title's name from its
 * param.json (launcher/param.h), on documents written here in the shape of the PS5's
 * sce_sys/param.json (the keys of the titles in private/games/, no value of theirs).
 *
 * Checks: the default language's name; the en-US fallback when the default language has none;
 * no name at all (the caller then uses the folder's); \uXXXX escapes and a surrogate pair to
 * UTF-8; a name nested in an array or deeper is not taken; every JSON value kind skipped
 * (numbers with fraction and exponent, true / false / null, nested arrays, empty containers);
 * a UTF-8 byte order mark.
 * Controls (each must be refused, the reason printed): a missing closing brace, a trailing comma,
 * a bad escape, a lone surrogate, bytes after the object, a control character in a string,
 * nesting deeper than 64.
 * The title id's rule (system/libs/title_id_rule.h, the runtime's kernel_file.c and the launcher's
 * save data dialog): a normal id kept; missing, empty, holding a '/', starting with '.' (".", "..",
 * ".x"): "unknown-title"; a 70-byte id cut to 63 bytes, the same cut as the library's (launcher/library.h,
 * param.h's parse); no param.json (json ""): "unknown-title"; ariel_title_id_dir on a tree under
 * /tmp: neither file -1, param.sfo only "unknown-title", param.json its id. Control:
 * ARIEL_TID_CTL_DOT_KEPT (an id starting with '.' kept) seen.
 * Exit 0 = all right and every control seen; 3 otherwise.
 */
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "launcher/param.h"
#include "../system/libs/title_id_rule.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static const char *name_of(const char *js, char *err, size_t errsz, struct param_info *pi)
{
	if (param_parse(js, strlen(js), pi, err, errsz))
		return NULL;
	const char *n = param_name(pi);
	return n ? n : "";
}

static void want(const char *what, const char *js, const char *expect)
{
	struct param_info pi;
	char err[200] = "";
	const char *n = name_of(js, err, sizeof err, &pi);
	CHECK(n && !strcmp(n, expect), "%s: got \"%s\" (%s), expected \"%s\"", what, n ? n : "(refused)", err, expect);
}

static void refused(const char *what, const char *js)
{
	struct param_info pi;
	char err[200] = "";
	const int r = param_parse(js, strlen(js), &pi, err, sizeof err);
	CHECK(r, "control %s: NOT refused", what);
	if (r)
		printf("[ok] control %s: refused: %s\n", what, err);
}

static void tid_want(const char *what, const char *json, const char *expect)
{
	char id[ARIEL_TITLE_ID_MAX];
	ariel_title_id_json(json, id);
	CHECK(!strcmp(id, expect), "title id, %s: got \"%s\", expected \"%s\"", what, id, expect);
}

static void put_file(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static void title_id_checks(void)
{
	const int before = fails;
	tid_want("normal", "{\"titleId\": \"PPSA01234\", \"contentVersion\": \"01.000.000\"}", "PPSA01234");
	tid_want("missing", "{\"contentVersion\": \"01.000.000\"}", "unknown-title");
	tid_want("empty", "{\"titleId\": \"\"}", "unknown-title");
	tid_want("holding a '/'", "{\"titleId\": \"PPSA/../x\"}", "unknown-title");
	tid_want("\"..\"", "{\"titleId\": \"..\"}", "unknown-title");
	tid_want("\".\"", "{\"titleId\": \".\"}", "unknown-title");
	tid_want("starting with '.'", "{\"titleId\": \".hidden\"}", "unknown-title");
	tid_want("no param.json (param.sfo only: json \"\")", "", "unknown-title");
	/* 70 bytes: the runtime keeps 63, as the library's cut (launcher/library.h, sizeof id - 1) */
	char js[160], longid[71], want63[64];
	memset(longid, 'A', 70);
	longid[70] = 0;
	snprintf(js, sizeof js, "{\"titleId\": \"%s\"}", longid);
	snprintf(want63, sizeof want63, "%.63s", longid);
	tid_want("70 bytes cut to 63", js, want63);
	{
		struct param_info pi;
		char err[200] = "", lib[ARIEL_TITLE_ID_MAX], rt[ARIEL_TITLE_ID_MAX];
		const int r = param_parse(js, strlen(js), &pi, err, sizeof err);
		snprintf(lib, sizeof lib, "%.*s", (int)sizeof lib - 1, pi.title_id);      /* library.h's cut */
		ariel_title_id_json(js, rt);
		CHECK(!r && !strcmp(lib, rt) && strlen(rt) == 63, "the library's cut of a 70-byte id equals the runtime's: "
		      "\"%s\" / \"%s\" (%s)", lib, rt, err);
	}
	/* the title's folder: neither file, param.sfo only, param.json */
	char dir[] = "/tmp/param_test_tid_XXXXXX", sys[64], f[96], id[ARIEL_TITLE_ID_MAX];
	if (mkdtemp(dir)) {
		snprintf(sys, sizeof sys, "%s/sce_sys", dir);
		mkdir(sys, 0755);
		const int r0 = ariel_title_id_dir(dir, id);
		CHECK(r0 == -1 && !id[0], "title id of a folder with neither file: none (%d, \"%s\")", r0, id);
		snprintf(f, sizeof f, "%s/param.sfo", sys);
		put_file(f, "PSF");
		const int r1 = ariel_title_id_dir(dir, id);
		CHECK(!r1 && !strcmp(id, "unknown-title"), "title id with param.sfo only: \"%s\"", id);
		char fj[96];
		snprintf(fj, sizeof fj, "%s/param.json", sys);
		put_file(fj, "{\n  \"titleId\": \"PPSA05678\"\n}\n");
		const int r2 = ariel_title_id_dir(dir, id);
		CHECK(!r2 && !strcmp(id, "PPSA05678"), "title id from param.json: \"%s\"", id);
		unlink(fj);
		unlink(f);
		rmdir(sys);
		rmdir(dir);
	} else {
		CHECK(false, "a folder under /tmp");
	}
	printf("[%s] the title id's rule (system/libs/title_id_rule.h)\n", fails == before ? "ok" : "FAIL");
	/* control: an id starting with '.' kept is seen */
	char c[ARIEL_TITLE_ID_MAX];
	ariel_title_id_json_("{\"titleId\": \"..\"}", c, ARIEL_TID_CTL_DOT_KEPT);
	checks++;
	if (strcmp(c, "unknown-title"))
		printf("[ok] control an id starting with '.' kept: seen (\"%s\" not \"unknown-title\")\n", c);
	else {
		fails++;
		printf("FAIL: control an id starting with '.' kept: NOT seen\n");
	}
}

int main(void)
{
	title_id_checks();
	want("default language",
	     "{\"ageLevel\": {\"default\": 12}, \"contentId\": \"XX0000-TEST00000_00-0000000000000000\","
	     " \"localizedParameters\": {\"defaultLanguage\": \"en-GB\", \"en-GB\": {\"titleName\": \"Sea Title\"},"
	     " \"en-US\": {\"titleName\": \"Ocean Title\"}}, \"titleId\": \"TEST00000\"}",
	     "Sea Title");
	want("the en-US fallback",
	     "{\"localizedParameters\": {\"defaultLanguage\": \"fr-FR\", \"en-US\": {\"titleName\": \"Ocean Title\"}}}",
	     "Ocean Title");
	want("the order of keys does not matter",
	     "{\"localizedParameters\": {\"pt-BR\": {\"titleName\": \"T\\u00edtulo\"}, \"defaultLanguage\": \"pt-BR\"}}",
	     "T\xc3\xadtulo");
	want("no name (the folder's is used)", "{\"titleId\": \"TEST00000\", \"localizedParameters\": {}}", "");
	want("escapes and a surrogate pair",
	     "{\"localizedParameters\": {\"defaultLanguage\": \"en-US\", \"en-US\": {\"titleName\":"
	     " \"A\\\"\\\\\\/\\u00e7\\u20ac\\ud83c\\udf0a\"}}}",
	     "A\"\\/\xc3\xa7\xe2\x82\xac\xf0\x9f\x8c\x8a");
	want("a titleName in an array or deeper is not taken",
	     "{\"localizedParameters\": {\"defaultLanguage\": \"en-US\", \"x\": [{\"titleName\": \"no\"}],"
	     " \"en-US\": {\"deep\": {\"titleName\": \"no\"}}}}",
	     "");
	want("every value kind skipped",
	     "{\"a\": -0.5e+3, \"b\": [true, false, null, [], {}, [1, [2, [3]]]], \"c\": 0, \"d\": 1E2, \"e\": {},"
	     " \"localizedParameters\": {\"defaultLanguage\": \"en-US\", \"en-US\": {\"titleName\": \"Kinds\"}}}",
	     "Kinds");
	want("a byte order mark", "\xef\xbb\xbf{\"localizedParameters\": {\"defaultLanguage\": \"en-US\","
	     " \"en-US\": {\"titleName\": \"BOM\"}}}", "BOM");
	{
		struct param_info pi;
		char err[200] = "";
		const int r = param_parse("{\"titleId\": \"TEST00000\"}", 24, &pi, err, sizeof err);
		CHECK(!r && !strcmp(pi.title_id, "TEST00000"), "titleId kept: %s", err);
	}
	{
		struct param_info pi;
		char err[200] = "";
		const char *js = "{\"contentId\": \"XX0000-TEST00000_00-0000000000000000\", \"x\": {\"contentId\": \"no\"}}";
		const int r = param_parse(js, strlen(js), &pi, err, sizeof err);
		CHECK(!r && !strcmp(pi.content_id, "XX0000-TEST00000_00-0000000000000000"),
		      "contentId kept, a nested one not: %s", r ? err : pi.content_id);
	}
	printf("[%s] %d names\n", fails ? "FAIL" : "ok", checks);

	const int before = fails;
	refused("missing closing brace", "{\"localizedParameters\": {\"defaultLanguage\": \"en-US\"}");
	refused("trailing comma", "{\"a\": 1,}");
	refused("bad escape", "{\"a\": \"\\x41\"}");
	refused("lone surrogate", "{\"a\": \"\\ud83c\"}");
	refused("bytes after the object", "{\"a\": 1} x");
	refused("control character in a string", "{\"a\": \"tab\there\"}");
	{
		char deep[256] = "{\"a\": ";
		for (int i = 0; i < 70; i++)
			strcat(deep, "[");
		for (int i = 0; i < 70; i++)
			strcat(deep, "]");
		strcat(deep, "}");
		refused("nesting deeper than 64", deep);
	}
	printf("%s %d checks, %d failed; every control %s\n", fails ? "[FAIL]" : "[ok]", checks, fails,
	       fails == before ? "seen" : "NOT seen");
	return fails ? 3 : 0;
}
