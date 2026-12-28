/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, the system UI (CPU, no device): the Patches screen (launcher/patches.h) over the title track's real functions
 * (launcher/patches_tune.h, title_tune.h, title_tune_look.h): made-up titles and their option files under /tmp, the look
 * on its real job, the choices in their real file. The screen alone, on made-up rows: patches_test.
 *
 * Controls: builds with PATCHES_TUNE_MUTATION 1..10 (the list in patches_tune.h), each of which must fail the check of its
 * own key (`make check-patches-tune`). Exit 0 = all right; 3 otherwise. Run from shell/ (the font).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "launcher/title_tune_look.h"
#include "launcher/patches_tune.h"

static int fails, checks;
#define CHECK(key, c, what) do { checks++; if (!(c)) { fails++; printf("FAIL [%s]: %s\n", key, what); } } while (0)

#define A "PPSA00001"
#define NONE "PPSA00002"        /* no option file */
#define LONG63 "A choice whose name is as long as the file's format lets it be."

static char root[128], opts_path[512], note[9000];
static struct title_opts o;
static struct title_tune t;
static struct slow_io io;
static struct tune_look look = { .io = &io };
static struct ui_font font;

static void put(const char *name, const char *text, size_t n)
{
	char path[600];
	snprintf(path, sizeof path, "%s/%s", root, name);
	for (char *s = path + 1; (s = strchr(s, '/')); s++) {
		*s = 0;
		mkdir(path, 0755);
		*s = '/';
	}
	FILE *f = fopen(path, "wb");
	if (!f || fwrite(text, 1, n, f) != n || fclose(f)) {
		perror(path);
		exit(2);
	}
}
static void *load(const char *path, size_t *n)
{
	char *s = tune_slurp(path, SIZE_MAX / 2, n, NULL);
	if (!s) {
		printf("[FAIL] %s: run from shell/ after make\n", path);
		exit(1);
	}
	return s;
}
/* The choices of the file are want (Ariel's own lines of a title, "<title> patches_...", left out). */
static bool stored(const char *want)
{
	size_t n = 0;
	char *s = tune_slurp(opts_path, SIZE_MAX / 2, &n, NULL);
	char *own;
	while (s && (own = strstr(s, A " patches_"))) {
		const char *next = strchr(own, '\n') + 1;
		memmove(own, next, strlen(next) + 1);
	}
	const bool ok = !strcmp(s ? s : "", want);
	if (!ok)
		printf("  the file: [%.300s]\n", s ? s : "");
	free(s);
	return ok;
}
static void looked(const char *id)
{
	char dir[300];
	snprintf(dir, sizeof dir, "%s/user/app/%s", root, id);
	title_tune_ask(&t, id, dir);
	for (unsigned i = 0; i < 20000; i++) {
		title_tune_turn(&t, &look, slow_now());
		if (!look.task.j && !tune_find(&t, id)->want)
			return;
		usleep(1000);
	}
	printf("  the look did not end\n");
}
static const char *val(const struct patches *p)
{
	for (unsigned i = 0; i < p->v.nr; i++)
		if (p->v.r[i].on)
			return p->v.r[i].val;
	return "";
}
static bool fact(const struct patches *p, const char *key, const char *want)
{
	for (unsigned i = 0; i < p->v.nfact; i++)
		if (!strcmp(p->v.fact[i].key, key))
			return !strcmp(p->v.fact[i].val, want);
	return false;
}

#define OPT(id, name, more, values, at, val) "{\"id\":\"" id "\",\"name\":\"" name "\",\"about\":\"About " name ".\"," \
	"\"applies\":\"start\"," more values ",\"writes\":[{\"module\":\"eboot.bin\",\"at\":\"" at "\"," val "}]}"

/* The title runs and its runtime answers with this code for the one patch it was given. */
static void started(const char *opt, enum optf_code code)
{
	struct optf_answer a = { .code = code };
	snprintf(a.id, sizeof a.id, "%s", opt);
	unsigned lines = 0;
	size_t len = 0;
	CHECK("setup", title_tune_start(&t, A) == 2, "started with one patch");
	const int fd = title_tune_answer_fd(&t);
	char *text = title_options_answer_text(&a, 1, &lines, &len);
	CHECK("setup", fd >= 0 && text && write(fd, text, len) == (ssize_t)len, "the runtime's answer");
	free(text);
	title_tune_turn(&t, &look, slow_now());
}

static void titles(void)
{
	static const char exe[] = "the title's executable";
	unsigned char md[EVP_MAX_MD_SIZE];
	char sha[TUNE_SHA], s[3000];
	EVP_Digest(exe, strlen(exe), md, NULL, EVP_sha256(), NULL);
	tune_hex(md, sha);
	const int n = snprintf(s, sizeof s, "{\"format\":1,\"revision\":1,\"title\":\"" A "\",\"versions\":[{\"modules\":{\"eboot.bin\":\"%s\"},"
	        "\"options\":["
	        OPT("size", "Render size", "\"kind\":\"picture\",\"category\":\"Picture size\",", "\"default\":\"original\",\"choices\":["
	            "{\"id\":\"original\",\"name\":\"Original\",\"set\":null},{\"id\":\"1440p\",\"name\":\"1440p\",\"set\":{\"w\":2560}},"
	            "{\"id\":\"long\",\"name\":\"" LONG63 "\",\"set\":{\"w\":1920}}]", "0x100", "\"value\":\"w\",\"as\":\"u32\"") ","
	        OPT("scale", "Scale", "\"kind\":\"speed\",", "\"default\":100,\"range\":{\"min\":50,\"max\":100,\"step\":5}", "0x300",
	            "\"value\":{\"of\":3840,\"percent\":true,\"multiple\":8},\"as\":\"u32\"") "]}]}", sha);
	put("sys/title-options/" A ".json", s, (size_t)n);
	put("user/app/" A "/eboot.bin", exe, strlen(exe));
	put("user/app/" NONE "/eboot.bin", exe, strlen(exe));
	static const char pa[] = "{\"titleId\":\"" A "\",\"contentVersion\":\"01.000.000\"}", pn[] = "{\"titleId\":\"" NONE "\"}";
	put("user/app/" A "/sce_sys/param.json", pa, strlen(pa));
	put("user/app/" NONE "/sce_sys/param.json", pn, strlen(pn));
}

int main(void)
{
	char prog[300], err[128], apps[300], mounts[300], tmp[600];
	size_t an = 0, rn = 0;
	void *afn = load("font/ui.afn", &an), *raw = load("font/ui.r8", &rn);
	if (ui_font_parse(&font, afn, an, err, sizeof err))
		return 1;
	font.atlas = raw;
	setvbuf(stdout, NULL, _IONBF, 0);
	snprintf(root, sizeof root, "/tmp/patches_tune_test.%d", (int)getpid());
	put("sys/ariel-run", "", 0);
	put("mounts", "", 0);
	titles();
	snprintf(prog, sizeof prog, "%s/sys/ariel-run", root);
	snprintf(apps, sizeof apps, "%s/user/app", root);
	snprintf(mounts, sizeof mounts, "%s/mounts", root);
	title_opts_path(opts_path, sizeof opts_path, root);
	slow_open(&io, root, apps, mounts, 0);
	title_opts_load(&o, root, false, 0, 0, note, sizeof note);
	title_tune_open(&t, &o, prog);
	const struct patch_src src = patches_tune_src(&t);
	struct patches page = { .f = &font, .h = 1080, .from_page = true }, menu = { .f = &font, .h = 1080 };
	bool shown = false;

	/* not looked at, no file, then the rows */
	CHECK("rows", !patches_sync(&page, &src, A) || !page.n, "a title not looked at yet has no rows");
	looked(NONE);
	patches_sync(&page, &src, NONE);
	CHECK("rows", !page.n, "a title with no option file has no rows");
	looked(A);
	CHECK("rows", patches_sync(&page, &src, A) && page.n == 2 && page.ncat == 2, "the file's two patches, in two categories");
	patches_focus(&page, true, 1);
	CHECK("rows", page.v.nc == 2 && !strcmp(page.v.c[0].name, "Picture size") && !strcmp(page.v.c[1].name, "Speed"),
	      "the file's category, and the kind for a patch without one");
	patches_focus(&page, false, 1);
	CHECK("range", fact(&page, "Range", "50 to 100") && fact(&page, "Default", "100") && !strcmp(val(&page), "100"), "a range");
	patches_focus(&page, false, 0);
	CHECK("rows", fact(&page, "Choice", "1 of 3") && !strcmp(val(&page), "Original") && !strcmp(page.v.note[0], "About Render size."),
	      "named choices, the note");
	CHECK("last", !strncmp(page.v.say[0], "A change counts", 15), "a last start not known is not said to have failed");

	/* steps: stored, the default shown apart, wrapping only on confirm; written when the screen closes, not before */
	patches_closed(&t, &shown, true);
	patches_nav(&page, 1, 0, false, false);
	CHECK("value", !strcmp(val(&page), "1440p") && fact(&page, "Default", "Original"), "right: the next value, the default still its own");
	patches_nav(&page, 1, 0, false, false);
	CHECK("name", !strncmp(val(&page), "A choice", 8) && o.pending, "a name of 63 bytes");
	char v64[64];
	src.value(src.ctx, A, 0, 2, v64, sizeof v64);
	CHECK("name", !strcmp(v64, LONG63), "and it is whole");
	patches_nav(&page, 1, 0, false, false);
	CHECK("wrap", !strncmp(val(&page), "A choice", 8), "right stops at the last");
	patches_nav(&page, 0, 0, false, true);
	CHECK("wrap", !strcmp(val(&page), "Original"), "confirm goes round");
	patches_nav(&page, 1, 0, false, false);
	patches_closed(&t, &shown, true);
	CHECK("close", stored(""), "nothing is written while the screen is open and a step is fresh");
	patches_closed(&t, &shown, false);
	CHECK("close", stored(A " size 1440p\n") && !o.pending, "the screen closed: written");

	/* started with it, then changed in the Home menu: both screens */
	CHECK("run", title_tune_start(&t, A) == 2 && !strcmp(t.run.word[1], "size=1440p"), "the start is given it");
	patches_sync(&menu, &src, A);
	patches_focus(&menu, false, 0);
	CHECK("last", !strstr(val(&menu), "not applied") && !strncmp(menu.v.say[0], "A change counts", 15),
	      "started, the runtime's answer not there yet: nothing said to have failed");
	CHECK("run", fact(&menu, "Running now", "1440p") && !strcmp(val(&menu), "1440p"), "what the open title runs with");
	patches_nav(&menu, -1, 0, false, false);
	CHECK("run", !strcmp(val(&menu), "Original \xc2\xb7 next start") && patches_sync(&page, &src, A) && !strcmp(val(&page), val(&menu)),
	      "another value: from the next start, on both screens");
	title_tune_ended(&t);
	CHECK("run", patches_sync(&menu, &src, A) && !strcmp(val(&menu), "Original"), "the title ended: no mark");

	/* a save that fails, then one by another option of the file that does not */
	snprintf(tmp, sizeof tmp, "%s.tmp", opts_path);
	mkdir(tmp, 0755);
	patches_closed(&t, &shown, true);
	patches_closed(&t, &shown, false);
	bool told = false;
	CHECK("save", patches_told(&t, &told) && !patches_told(&t, &told), "a failed save, told once");
	unsigned again = 0;
	for (unsigned i = 0; i < 6; i++) {      /* each change, then each closing, fails again; back at the default */
		patches_nav(&page, 0, 0, false, true);
		title_tune_flush(&t);
		again += patches_told(&t, &told);
	}
	for (unsigned i = 0; i < 2; i++) {
		patches_closed(&t, &shown, true);
		patches_closed(&t, &shown, false);
		again += patches_told(&t, &told);
	}
	CHECK("told", !again, "the same trouble is not told of again");
	CHECK("save", patches_sync(&menu, &src, A) && !strncmp(menu.v.say[0], "The last changes", 16), "and said in the panel");
	rmdir(tmp);
	title_opts_save(&o, note, sizeof note);
	patches_told(&t, &told);
	CHECK("save", !told, "saved: the next failure is news");
	CHECK("gen", patches_sync(&menu, &src, A) && strncmp(menu.v.say[0], "The last changes", 16),
	      "saved by the frame-rate cap's own save: no longer said");
	CHECK("save", stored(""), "the default has no line");

	/* no memory: the text's cap reached stands for it */
	const size_t len = o.len;
	char *text = o.text;
	char *full = malloc(TOPTS_CAP + 1);
	if (!full)
		return 2;
	memset(full, '#', TOPTS_CAP);
	for (size_t i = 79; i < TOPTS_CAP; i += 80)
		full[i] = '\n';
	full[TOPTS_CAP - 1] = '\n';
	full[TOPTS_CAP] = 0;
	o.text = full;
	o.len = TOPTS_CAP;
	menu.log[0] = 0;
	patches_nav(&menu, 1, 0, false, false);
	CHECK("memory", !strcmp(val(&menu), "Original") && strstr(menu.log, "NOT changed: no memory") &&
	      !strncmp(menu.v.say[0], "The change could not", 20), "no room: unchanged, said in the panel and the log");
	free(o.text);
	o.text = text;
	o.len = len;

	/* the choices' file there but not readable when the launcher starts (a folder in its place), then --games */
	for (unsigned games = 0; games < 2; games++) {
		unlink(opts_path);
		mkdir(opts_path, 0755);
		CHECK("setup", title_opts_load(&o, games ? NULL : root, false, 0, 0, note, sizeof note) == (games ? 0 : -1), "the load");
		title_tune_open(&t, &o, prog);
		looked(A);
		patches_sync(&page, &src, A);
		patches_focus(&page, false, 0);
		CHECK("unread", !strncmp(page.v.say[0], "A change counts", 15), "nothing changed: nothing said");
		patches_nav(&page, 1, 0, false, false);
		bool said = false;
		const bool pop = patches_told(&t, &said);
		patches_nav(&page, -1, 0, false, false);
		patches_nav(&page, 1, 0, false, false);
		CHECK("told", !patches_told(&t, &said), "nor for each patch that leaves its default");
		CHECK("unread", pop == !games && !strncmp(page.v.say[0], "The last changes", 16) == !games,
		      games ? "--games: in memory on purpose, nothing said" : "a choice that a restart loses is said, in the pop-up and the panel");
	}

	/* what became of a patch at the last start: of the value it was started with, while the title runs and after */
	rmdir(opts_path);
	title_opts_load(&o, root, false, 0, 0, note, sizeof note);
	title_tune_open(&t, &o, prog);
	looked(A);
	patches_sync(&page, &src, A);
	patches_focus(&page, false, 0);
	patches_nav(&page, 1, 0, false, false);
	started("size", OPTF_OK);
	patches_sync(&page, &src, A);
	CHECK("last", !strcmp(val(&page), "1440p") && !strncmp(page.v.say[0], "A change counts", 15), "applied: nothing said");
	started("size", OPTF_NOT_TESTED);
	patches_sync(&page, &src, A);
	CHECK("last", !strcmp(val(&page), "1440p \xc2\xb7 not applied") && !strncmp(page.v.say[0], "Not applied at the last start: it", 20), "refused: said");
	title_tune_ended(&t);
	patches_sync(&page, &src, A);
	CHECK("last", !strcmp(val(&page), "1440p \xc2\xb7 not applied"), "and after the title's end");
	patches_nav(&page, 1, 0, false, false);
	CHECK("tried", !strstr(val(&page), "not applied"), "not of a value chosen since");
	patches_nav(&page, -1, 0, false, false);
	patches_nav(&page, -1, 0, false, false);
	CHECK("tried", !strcmp(val(&page), "Original"), "nor of the default");
	patches_nav(&page, 1, 0, false, false);
	title_tune_flush(&t);

	/* the rows read again after the title's end: a value it was not started with is not said to have been refused */
	patches_nav(&page, -1, 0, false, false);
	patches_focus(&page, false, 1);
	for (unsigned i = 0; i < 5; i++)
		patches_nav(&page, -1, 0, false, false);
	started("scale", OPTF_NOT_TESTED);
	patches_sync(&page, &src, A);
	CHECK("last", !strcmp(val(&page), "75 \xc2\xb7 not applied"), "a range's value refused: said");
	title_tune_ended(&t);
	char path[300];
	size_t fl = 0;
	snprintf(path, sizeof path, "%s/sys/title-options/" A ".json", root);
	char *file = load(path, &fl), *longer = malloc(fl + 2);
	if (!longer)
		return 2;
	memcpy(longer, file, fl);
	memcpy(longer + fl, "\n", 2);
	put("sys/title-options/" A ".json", longer, fl + 1);
	free(file);
	free(longer);
	const struct tune_data *const before = tune_find(&t, A)->d;
	looked(A);
	CHECK("setup", tune_find(&t, A)->d != before, "the rows read again");
	patches_sync(&page, &src, A);
	for (unsigned i = 0; i < 5; i++)
		patches_nav(&page, -1, 0, false, false);
	CHECK("tried", !strcmp(val(&page), "50"), "the first value, never started with: nothing said of it");
	for (unsigned i = 0; i < 10; i++)
		patches_nav(&page, 1, 0, false, false);
	patches_focus(&page, false, 0);
	patches_nav(&page, 1, 0, false, false);
	title_tune_flush(&t);

	/* the title updated: told of once, its patches gone */
	CHECK("updated", !patches_updated(&t, A) && !patches_updated(&t, NONE), "nothing changed: nothing to tell");
	put("user/app/" A "/eboot.bin", "a later executable of the title", 31);
	looked(A);
	patches_sync(&page, &src, A);
	CHECK("rows", !page.n, "no patch for this version: no rows");
	CHECK("updated", patches_updated(&t, A) && !patches_updated(&t, A), "told of once");
	title_opts_load(&o, root, false, 0, 0, note, sizeof note);
	title_tune_open(&t, &o, prog);
	looked(A);
	CHECK("updated", !patches_updated(&t, A), "nor again after a restart");

	char cmd[300];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (system(cmd)) {}
	patches_free(&page);
	patches_free(&menu);
	printf("%s patches_tune_test: %d checks, %d failed\n", fails ? "[FAIL]" : "[ok]", checks, fails);
	return fails ? 3 : 0;
}
