/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, the system UI (CPU, no device): launcher/title_tune.h and title_tune_look.h, a title's Patches: made-up
 * titles, their option files, the choices' file and the hashes' file under /tmp, and the look on its real job.
 *
 * Controls: builds with TITLE_TUNE_MUTATION 1..12 and 14..43 (the list in title_tune.h) and one with TOPTS_CAP at the old 64
 * KiB (13), each of which must fail the check of its own key (`make check-title-tune`). Exit 0 = all right; 3 otherwise.
 *
 *   title_tune_test --start [--early] ROOT TITLE_ID 'COMMAND'   (tools/title_option_answer_test.py)
 * the launcher's own code over ROOT: the title looked at (--early: only after the start), started as COMMAND, its words and
 * its folder, and a line "row <id> stored=<value> last=<code's name, or unknown>" for each patch once it has ended.
 * Exit 3: a row's last_value is not the value it was started with.
 */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#include "launcher/title_tune_look.h"
#include "launcher/title.h"

static int fails, checks;
#define CHECK(key, c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL [%s]: ", key); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define A "PPSA00001"           /* three options, a fourth for another version, a fifth for a later contentVersion */
#define MANY "PPSA00002"        /* 5000 options */
#define NEW "PPSA00003"         /* a version its file does not know */
#define NOFILE "PPSA00004"
#define BAD "PPSA00005"         /* a file that is refused */
#define LARGE "PPSA00006"       /* an executable that takes a while to hash */
#define N_MANY 5000u

static char root[128], opts_path[512], hashes_path[512], prog[512];
static struct title_opts o;
static struct title_tune t;
static struct slow_io io;
static struct tune_look look = { .io = &io };
static char note[9000];

/* the program's fsync: libc's, and what it was asked to bring to the disk. What a disk does with it no test here can see */
static unsigned syncs;
static char synced[600];
static off_t synced_size;
int fsync(int fd)
{
	char l[64];
	struct stat s;
	snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
	const ssize_t n = readlink(l, synced, sizeof synced - 1);
	synced[n > 0 ? n : 0] = 0;
	synced_size = fstat(fd, &s) ? -1 : s.st_size;
	syncs++;
	return (int)syscall(SYS_fsync, fd);
}

static void put(const char *path, const char *text, size_t n)
{
	char dir[600];
	snprintf(dir, sizeof dir, "%s", path);
	for (char *s = dir + 1; (s = strchr(s, '/')); s++) {
		*s = 0;
		mkdir(dir, 0755);
		*s = '/';
	}
	FILE *f = fopen(path, "wb");
	if (!f || fwrite(text, 1, n, f) != n || fclose(f)) {
		perror(path);
		exit(2);
	}
}
static char *get(const char *path)
{
	size_t n = 0;
	char *s = tune_slurp(path, SIZE_MAX / 2, &n, NULL);
	return s ? s : strdup("");
}
/* the file without the lines that say what a title was (TUNE_FOR) */
static bool file_is(const char *path, const char *want)
{
	char *s = get(path);
	for (char *l = s; *l;) {
		char *next = strchr(l, '\n');
		next = next ? next + 1 : l + strlen(l);
		const char *f = strstr(l, " " TUNE_FOR " ");
		if (f && f < next)
			memmove(l, next, strlen(next) + 1);
		else
			l = next;
	}
	const bool ok = !strcmp(s, want);
	if (!ok)
		printf("  the file: [%.600s]\n", s);
	free(s);
	return ok;
}
__attribute__((format(printf, 1, 2))) static const char *in_root(const char *fmt, ...)
{
	static char b[4][700];
	static unsigned i;
	char *p = b[i++ % 4];
	va_list ap;
	va_start(ap, fmt);
	const int n = snprintf(p, 700, "%s/", root);
	vsnprintf(p + n, 700 - (size_t)n, fmt, ap);
	va_end(ap);
	return p;
}
static void sha_of(const char *s, size_t n, char out[TUNE_SHA])
{
	unsigned char md[EVP_MAX_MD_SIZE];
	EVP_Digest(s, n, md, NULL, EVP_sha256(), NULL);
	tune_hex(md, out);
}

static void title(const char *id, const char *eboot, const char *version)
{
	char p[200];
	put(in_root("user/app/%s/eboot.bin", id), eboot, strlen(eboot));
	snprintf(p, sizeof p, "{\"titleId\":\"%s\",\"contentVersion\":\"%s\"}", id, version);
	put(in_root("user/app/%s/sce_sys/param.json", id), p, strlen(p));
}

#define OPT(id, name, more, values, at, val) "{\"id\":\"" id "\",\"name\":\"" name "\",\"about\":\"About " name ".\",\"kind\":\"speed\"," \
	"\"applies\":\"start\"," more values ",\"writes\":[{\"module\":\"eboot.bin\",\"at\":\"" at "\"," val "}]}"
#define ONOFF "\"default\":\"off\",\"choices\":[{\"id\":\"off\",\"name\":\"Off\",\"set\":null},{\"id\":\"on\",\"name\":\"On\",\"set\":{}}]"

static void option_files(const char *eboot_a, const char *eboot_a2, const char *eboot_many)
{
	char a[TUNE_SHA], a2[TUNE_SHA], many[TUNE_SHA];
	struct topts_buf b = { 0 };
	char s[6000];
	sha_of(eboot_a, strlen(eboot_a), a);
	sha_of(eboot_a2, strlen(eboot_a2), a2);
	sha_of(eboot_many, strlen(eboot_many), many);
	const int n = snprintf(s, sizeof s, "{\"format\":1,\"revision\":7,\"title\":\"" A "\",\"versions\":["
	        "{\"modules\":{\"eboot.bin\":\"%s\"},\"options\":["
	        OPT("render-size", "Render resolution", "\"category\":\"Picture size\",", "\"default\":\"original\",\"choices\":["
	            "{\"id\":\"original\",\"name\":\"Original\",\"set\":null},{\"id\":\"1440p\",\"name\":\"1440p\",\"set\":{\"w\":2560}},"
	            "{\"id\":\"1080p\",\"was\":[\"fullhd\"],\"name\":\"1080p\",\"set\":{\"w\":1920}}]", "0x100", "\"value\":\"w\",\"as\":\"u32\"") ","
	        OPT("late", "Late", "\"game\":[\"2.0\"],", ONOFF, "0x180", "\"bytes\":\"00\"") ","
	        OPT("blur", "Blur", "\"was\":[\"motion-blur\"],", ONOFF, "0x200", "\"bytes\":\"00\"") ","
	        OPT("scale", "Scale", "", "\"default\":100,\"range\":{\"min\":50,\"max\":100,\"step\":5}", "0x300",
	            "\"value\":{\"of\":3840,\"percent\":true,\"multiple\":8},\"as\":\"u32\"") "]},"
	        "{\"modules\":{\"eboot.bin\":\"%s\"},\"options\":[" OPT("elsewhere", "Elsewhere", "", ONOFF, "0x100", "\"bytes\":\"00\"") "]}]}",
	        a, a2);
	put(in_root("sys/title-options/" A ".json"), s, (size_t)n);
	const int m = snprintf(s, sizeof s, "{\"format\":1,\"revision\":1,\"title\":\"" MANY "\",\"versions\":[{\"modules\":{\"eboot.bin\":\"%s\"},"
	                       "\"options\":[", many);
	topts_put(&b, s, (size_t)m);
	for (unsigned i = 0; i < N_MANY; i++) {
		const int k = snprintf(s, sizeof s, "%s{\"id\":\"p%u\",\"name\":\"Patch %u\",\"about\":\"One of many.\",\"kind\":\"picture\",\"applies\":\"start\","
		                       ONOFF ",\"writes\":[{\"module\":\"eboot.bin\",\"at\":\"0x%x\",\"bytes\":\"00\"}]}", i ? "," : "", i, i, 0x1000 + 16 * i);
		topts_put(&b, s, (size_t)k);
	}
	topts_put(&b, "]}]}", 4);
	put(in_root("sys/title-options/" MANY ".json"), b.p, b.n);
	free(b.p);
	const int k = snprintf(s, sizeof s, "{\"format\":1,\"revision\":1,\"title\":\"" NEW "\",\"versions\":[{\"modules\":{\"eboot.bin\":\"%064d\"},"
	                       "\"options\":[" OPT("blur", "Blur", "", ONOFF, "0x10", "\"bytes\":\"00\"") "]}]}", 0);
	put(in_root("sys/title-options/" NEW ".json"), s, (size_t)k);
	put(in_root("sys/title-options/" BAD ".json"), "{\"format\":1,", 12);
}

/* NEW's option file: for the executable with this SHA-256 (NULL: one nobody has), and with "b.prx" named too; n options */
static void new_file(const char *eboot, bool b, unsigned n)
{
	char sha[TUNE_SHA], s[3000], more[100] = "";
	snprintf(sha, sizeof sha, "%064d", 0);
	if (b)
		snprintf(more, sizeof more, ",\"b.prx\":\"%s\"", sha);
	if (eboot)
		sha_of(eboot, strlen(eboot), sha);
	const int k = snprintf(s, sizeof s, "{\"format\":1,\"revision\":1,\"title\":\"" NEW "\",\"versions\":[{\"modules\":{\"eboot.bin\":\"%s\"%s},"
	                       "\"options\":[" OPT("blur", "Blur", "", ONOFF, "0x10", "\"bytes\":\"00\"") "%s]}]}", sha, more,
	                       n > 1 ? "," OPT("other", "Other", "", ONOFF, "0x20", "\"bytes\":\"00\"") : "");
	put(in_root("sys/title-options/" NEW ".json"), s, (size_t)k);
}

static void turns(void)
{
	for (unsigned i = 0; i < 20000; i++) {
		title_tune_turn(&t, &look, slow_now());
		bool want = look.task.j != NULL;
		for (unsigned k = 0; k < t.n; k++)
			want |= t.at[k].want && !t.run.open;
		if (!want)
			return;
		usleep(1000);
	}
	printf("  the looks did not end\n");
}
static void ask(const char *id)
{
	title_tune_ask(&t, id, in_root("user/app/%s", id));
}
static void drop(struct title_tune *x)
{
	title_tune_ended(x);
	for (unsigned i = 0; i < x->n; i++) {
		tune_data_free(x->at[i].d);
		free(x->at[i].answer);
		free(x->at[i].tried);
	}
	free(x->at);
	tune_gone_free(x);
	tune_answer_close(x);
	tune_hashes_free(x->hash, x->nhash);
}
/* the launcher starts again: the files are all it has */
static void again(const char *choices)
{
	if (choices)
		put(opts_path, choices, strlen(choices));
	drop(&t);
	title_opts_load(&o, root, false, 0, 0, note, sizeof note);
	title_tune_open(&t, &o, prog);
}

static unsigned stored(const char *id, unsigned i)
{
	struct title_tune_row r;
	return title_tune_row(&t, id, i, &r) ? r.stored : 999;
}
static bool words(const char *want)
{
	char got[600] = "";
	for (unsigned i = 0; i < t.run.nword; i++)
		snprintf(got + strlen(got), sizeof got - strlen(got), "%s%s", i ? " " : "", t.run.word[i]);
	if (strcmp(got, want))
		printf("  the words: [%s]\n", got);
	return !strcmp(got, want);
}

static void rows(void)
{
	struct title_tune_row r;
	char v[OPTF_MAX_NAME + 1];
	again("# not a line of this launcher\n" A " flip_rate_cap 2\nPPSA99999 blur on\n");
	CHECK("rows", title_tune_state(&t, A) == TUNE_NONE, "a title never asked for");
	ask(A);
	const unsigned g = title_tune_gen(&t);
	CHECK("rows", title_tune_state(&t, A) == TUNE_LOOKING && !title_tune_count(&t, A) && !title_tune_row(&t, A, 0, &r), "asked: not known yet, no row");
	title_tune_turn(&t, &look, slow_now());
	CHECK("thread", title_tune_state(&t, A) == TUNE_LOOKING && look.task.j, "the turn that starts a look does not wait for it");
	turns();
	CHECK("rows", title_tune_state(&t, A) == TUNE_KNOWN && title_tune_gen(&t) != g, "known, another gen (state %d)", title_tune_state(&t, A));
	CHECK("game", title_tune_count(&t, A) == 3, "3 rows, not the one for 2.0 (%u)", title_tune_count(&t, A));
	CHECK("rows", title_tune_row(&t, A, 0, &r) && !strcmp(r.id, "render-size") && !strcmp(r.name, "Render resolution") &&
	      !strcmp(r.about, "About Render resolution.") && !strcmp(r.category, "Picture size") && !r.picture && !r.live && r.nvalues == 3 &&
	      r.def == 0 && r.stored == 0 && r.running == -1 && r.last == TUNE_LAST_UNKNOWN && !r.unsaved, "row 0's fields");
	CHECK("rows", title_tune_value(&t, A, 0, 2, v) && !strcmp(v, "1080p") && !title_tune_value(&t, A, 0, 3, v) && !v[0], "row 0's values");
	const unsigned s = title_tune_count(&t, A) - 1;
	CHECK("rows", title_tune_row(&t, A, s, &r) && r.nvalues == 11 && r.def == 10 && !strcmp(r.category, "") && title_tune_value(&t, A, s, 0, v) &&
	      !strcmp(v, "50") && title_tune_value(&t, A, s, 10, v) && !strcmp(v, "100"), "a range's row: 11 values, 50..100");
	CHECK("range", r.range && r.low == 50 && r.high == 100 && r.step == 5, "said to be a range: %d, %u to %u by %u", r.range, r.low, r.high, r.step);
	CHECK("range", tune_row_at(&t, A, s)->o->range && title_tune_row(&t, A, 0, &r) && !r.range && !r.low && !r.high && !r.step, "choices are not");
	CHECK("rows", !title_tune_row(&t, A, s + 1, &r), "no row past the last");

	/* steps: the ends, the wrap, stored at once */
	CHECK("step", title_tune_step(&t, A, 0, -1, false) == 0, "back at the first value: nothing");
	CHECK("step", title_tune_step(&t, A, 0, 1, false) == 1 && stored(A, 0) == 1, "one on");
	title_tune_flush(&t);
	CHECK("other", file_is(opts_path, "# not a line of this launcher\n" A " flip_rate_cap 2\nPPSA99999 blur on\n" A " render-size 1440p\n"),
	      "stored, the other lines as they were");
	CHECK("step", title_tune_step(&t, A, 0, -1, true) == 1 && title_tune_step(&t, A, 0, -1, true) == 1 &&
	      stored(A, 0) == 2, "back twice with wrap: the last value (%u)", stored(A, 0));
	CHECK("step", title_tune_step(&t, A, 0, 1, false) == 0 && title_tune_step(&t, A, 0, 1, true) == 1 &&
	      stored(A, 0) == 0, "on at the last value: nothing, or the first with wrap");
	title_tune_flush(&t);
	CHECK("default", file_is(opts_path, "# not a line of this launcher\n" A " flip_rate_cap 2\nPPSA99999 blur on\n"), "the default has no line");
	CHECK("step", title_tune_set(&t, A, s, 5) == 1 && title_tune_set(&t, A, s, 11) == 0 && stored(A, s) == 5,
	      "a range set to its 6th value; no 12th");
	CHECK("step", title_opts_rate_cap(&o, A) == 2, "the frame-rate cap beside them");

	/* held on a range: one save, when it rests; the last value is the one saved */
	struct stat s0, s1;
	title_tune_flush(&t);
	stat(opts_path, &s0);
	uint64_t now = slow_now();
	for (unsigned i = 0; i < 24; i++, now += 120000000ull) {
		title_tune_step(&t, A, s, i < 12 ? -1 : 1, false);
		title_tune_turn(&t, &look, now);
	}
	title_tune_step(&t, A, s, -1, false);
	title_tune_turn(&t, &look, now);
	title_tune_turn(&t, &look, now + TUNE_REST_NS - 1);
	stat(opts_path, &s1);
	CHECK("held", s0.st_ino == s1.st_ino && s0.st_mtim.tv_nsec == s1.st_mtim.tv_nsec && o.pending, "a held step: nothing written yet");
	title_tune_turn(&t, &look, now + TUNE_REST_NS);
	char *text = get(opts_path);
	CHECK("held", !o.pending && strstr(text, A " scale 95\n"), "at rest: the last value is in the file");
	free(text);
	title_tune_set(&t, A, s, 5);

	/* the round trip, and the words of a start */
	title_tune_flush(&t);
	again(NULL);
	ask(A);
	turns();
	CHECK("trip", stored(A, s) == 5 && stored(A, 0) == 0, "a fresh launcher reads the same");
	title_tune_start(&t, A);
	CHECK("words", words("--title-option scale=75"), "a start: one option not at its default");
	title_tune_set(&t, A, 0, 2);
	CHECK("running", title_tune_row(&t, A, 0, &r) && r.stored == 2 && r.running == 0, "changed over the open title: runs with %d, stored %u", r.running, r.stored);
	CHECK("running", title_tune_row(&t, A, s, &r) && r.running == 5, "the scale runs with its value (%d)", r.running);
	title_tune_ended(&t);
	CHECK("running", title_tune_row(&t, A, 0, &r) && r.running == -1, "ended: -1");
	title_tune_default(&t, A, 0);
	title_tune_default(&t, A, s);
	CHECK("words", title_tune_start(&t, A) == 0 && words(""), "every option at its default: no word");
	CHECK("words", title_tune_start(&t, NOFILE) == 0 && title_tune_start(&t, "") == 0, "no choice, no id: no word");
	title_tune_ended(&t);

	/* a start before the rows are known: the stored lines, the later of two; the rows then say what it runs with */
	again(A " scale 60\n" A " flip_rate_cap 1\n" A " render-size 1440p\n" A " scale 75\n" A " blur ON\n");
	ask(A);
	title_tune_start(&t, A);
	CHECK("words", words("--title-option render-size=1440p --title-option scale=75"), "not known yet: the lines as stored");
	turns();
	CHECK("running", title_tune_row(&t, A, 0, &r) && r.running == 1 && title_tune_row(&t, A, s, &r) && r.running == 5, "known while it is open");
	title_tune_ended(&t);

	/* a save that fails: said, held, and tried again by the next one */
	mkdir(in_root("system_data/priv/mms/ariel-title-options.tmp"), 0755);
	CHECK("save", title_tune_set(&t, A, 0, 2) == 1 && (title_tune_flush(&t), title_tune_save_failed(&t, note, sizeof note)) && strstr(note, ".tmp") &&
	      !title_tune_save_failed(&t, v, sizeof v) && title_tune_row(&t, A, 0, &r) && r.stored == 2 && r.unsaved,
	      "a failed save: held, said (%s)", note);
	title_tune_flush(&t);
	CHECK("retry", title_tune_save_failed(&t, note, sizeof note) && o.unsaved, "tried again by the next flush, with no new change: said again");
	rmdir(in_root("system_data/priv/mms/ariel-title-options.tmp"));
	title_tune_flush(&t);
	CHECK("retry", title_tune_row(&t, A, 0, &r) && !r.unsaved && !title_tune_save_failed(&t, note, sizeof note), "the disk is back: saved, with no new change");
	/* the bytes reach the disk before the new name does: asked for on the whole .tmp */
	syncs = 0;
	title_tune_set(&t, A, 0, 0);
	title_tune_flush(&t);
	char tmp[600];
	snprintf(tmp, sizeof tmp, "%s.tmp", opts_path);
	CHECK("fsync", syncs == 1 && !strcmp(synced, tmp) && synced_size == (off_t)o.len, "a save: %u fsync, of %s with %lld of %zu bytes", syncs, synced,
	      (long long)synced_size, o.len);
	title_tune_set(&t, A, 0, 2);
	CHECK("save", title_tune_set(&t, A, 0, 1) == 1 && title_tune_start(&t, A) >= 0 && title_tune_row(&t, A, 0, &r) && !r.unsaved &&
	      file_is(opts_path, A " scale 75\n" A " flip_rate_cap 1\n" A " blur ON\n" A " render-size 1440p\n"), "a title's start saves");

	/* --games: in memory only, which is no failure; no hashes' file */
	title_tune_ended(&t);
	struct title_opts mem;
	struct title_tune m;
	memset(&mem, 0, sizeof mem);
	title_opts_load(&mem, NULL, false, 0, 0, note, sizeof note);
	title_tune_open(&m, &mem, prog);
	title_tune_ask(&m, A, in_root("user/app/" A));
	for (unsigned i = 0; i < 5000 && title_tune_state(&m, A) == TUNE_LOOKING; i++, usleep(1000))
		title_tune_turn(&m, &look, slow_now());
	CHECK("save", !m.hashes[0] && title_tune_set(&m, A, 0, 1) == 1 && title_tune_row(&m, A, 0, &r) && r.stored == 1 && !r.unsaved,
	      "memory only");
	CHECK("memory", !title_tune_save_failed(&m, note, sizeof note), "in memory only on purpose: no failed save (%s)", note);
	drop(&m);
	free(mem.text);
}

/* the choices' file is there and cannot be read (a folder in its place: EISDIR, for root too): said at the first change, once */
static void unread(void)
{
	struct title_tune_row r;
	char v[OPTF_MAX_NAME + 1];
	unlink(opts_path);
	mkdir(opts_path, 0755);
	again(NULL);
	CHECK("unread", !o.disk && o.path[0] && strstr(note, "not read"), "not read: %s", note);
	ask(A);
	turns();
	CHECK("unread", title_tune_count(&t, A) == 3 && !title_tune_save_failed(&t, note, sizeof note) && title_tune_row(&t, A, 0, &r) && !r.unsaved,
	      "nothing changed yet: nothing to say (%s)", note);
	CHECK("unread", title_tune_set(&t, A, 0, 1) == 1 && title_tune_save_failed(&t, note, sizeof note) && strstr(note, opts_path) &&
	      strstr(note, "could not be read") && !strstr(note, "default library"), "the first change: said, with what is true (%s)", note);
	CHECK("unread", title_tune_row(&t, A, 0, &r) && r.stored == 1 && r.unsaved && !o.pending, "it holds, not saved");
	title_tune_set(&t, A, 0, 2);
	title_tune_flush(&t);
	title_tune_turn(&t, &look, slow_now() + 2 * TUNE_REST_NS);
	CHECK("unread", !title_tune_save_failed(&t, v, sizeof v) && stored(A, 0) == 2, "the next changes: not said again (%s)", v);
	CHECK("unread", title_tune_start(&t, A) == 2 && words("--title-option render-size=1080p"), "a start has it");
	title_tune_ended(&t);
	struct stat s;
	CHECK("unread", !stat(opts_path, &s) && S_ISDIR(s.st_mode), "what is in its place is left alone");
	rmdir(opts_path);
}

static void migration(void)
{
	again("# kept\n" A " motion-blur on\nPPSA99999 x y\n" A " render-size fullhd\n" A " elsewhere on\n" A " scale 73\n" A " unknown on\n");
	ask(A);
	turns();
	CHECK("migrate", stored(A, 0) == 2 && stored(A, title_tune_count(&t, A) - 2) == 1, "an option's and a choice's old names followed");
	CHECK("vanished", stored(A, title_tune_count(&t, A) - 1) == 10, "a value that is gone: the default");
	char *s = get(opts_path);
	CHECK("migrate", strstr(s, A " blur on\n") && strstr(s, A " render-size 1080p\n") && !strstr(s, "motion") && !strstr(s, "fullhd"), "written with the new names");
	CHECK("vanished", !strstr(s, "scale"), "its line is gone");
	CHECK("other", strstr(s, "# kept\n") && strstr(s, "PPSA99999 x y\n") && strstr(s, A " elsewhere on\n") && strstr(s, A " unknown on\n"),
	      "the other lines kept, another version's options too: [%s]", s);
	free(s);
	/* the new name wins over an old one, whatever the order */
	again(A " blur on\n" A " motion-blur off\n");
	ask(A);
	turns();
	CHECK("migrate", file_is(opts_path, A " blur on\n"), "both names stored: the new one's value");
}

static void versions(const char *eboot_a, const char *eboot_a2)
{
	/* a title its file does not know, one with no file, one with a bad file */
	again(NEW " blur on\n");
	ask(NEW);
	ask(NOFILE);
	ask(BAD);
	CHECK("version", title_tune_updated(&t, NEW) == 0, "not known yet: nothing to say");
	turns();
	CHECK("version", title_tune_state(&t, NEW) == TUNE_OTHER && !title_tune_count(&t, NEW), "a version that was not tested: no row (state %d)",
	      title_tune_state(&t, NEW));
	CHECK("version", title_tune_state(&t, NOFILE) == TUNE_NONE && title_tune_state(&t, BAD) == TUNE_NONE, "no file, a bad file: none");
	CHECK("rows", !strstr(t.nhash ? t.hash[t.nhash - 1].path : "", NOFILE), "a title with no option file is not hashed");
	CHECK("version", title_tune_start(&t, NEW) == 2 && words("--title-option blur=on"), "its choice is given: the runtime says why it is not applied");
	title_tune_ended(&t);
	CHECK("title", title_tune_updated(&t, NEW) == 0, "choices and no entry, and nothing kept of what the title was: not known, not said");

	/* the option file alone changes: no update of the title, whatever it says */
	static const char third[] = "the third title";
	new_file(third, false, 1);
	ask(NEW);
	turns();
	CHECK("rows", title_tune_count(&t, NEW) == 1 && stored(NEW, 0) == 1, "its file has this version now: the row, with the choice");
	new_file(third, false, 2);
	ask(NEW);
	turns();
	CHECK("revised", title_tune_count(&t, NEW) == 2, "a revision with one more patch: %u rows", title_tune_count(&t, NEW));
	new_file(NULL, false, 1);
	ask(NEW);
	turns();
	CHECK("title", title_tune_state(&t, NEW) == TUNE_OTHER && title_tune_updated(&t, NEW) == 0, "a revision without this version: not an update of the title");
	new_file(third, true, 1);
	ask(NEW);
	turns();
	CHECK("title", title_tune_state(&t, NEW) == TUNE_OTHER && title_tune_updated(&t, NEW) == 0, "a revision that names one more module: the same");
	put(in_root("user/app/" NEW "/b.prx"), "b", 1);
	ask(NEW);
	turns();
	new_file(NULL, false, 1);
	again(NULL);
	ask(NEW);
	turns();
	CHECK("title", title_tune_state(&t, NEW) == TUNE_OTHER && title_tune_updated(&t, NEW) == 0, "the same after a restart");

	/* the title changes */
	title(NEW, "an update of the third title", "01.001.000");
	ask(NEW);
	turns();
	CHECK("told", title_tune_updated(&t, NEW) == 1, "the title's executable changed, with choices and no entry: to be said");
	CHECK("told", !title_tune_updated_said(&t, NEW, note, sizeof note) && title_tune_updated(&t, NEW) == 2, "said: %s", note);
	again(NULL);
	ask(NEW);
	turns();
	CHECK("told", title_tune_updated(&t, NEW) == 2, "said before, after a restart (%d)", title_tune_updated(&t, NEW));
	new_file(NULL, true, 1);
	ask(NEW);
	turns();
	CHECK("told", title_tune_updated(&t, NEW) == 2, "said before, and only the option file changed (%d)", title_tune_updated(&t, NEW));
	title(NEW, "another update of the third title", "01.001.000");
	ask(NEW);
	turns();
	CHECK("told", title_tune_updated(&t, NEW) == 1 && !title_tune_updated_said(&t, NEW, note, sizeof note), "another version: to be said again (%d)",
	      title_tune_updated(&t, NEW));
	title(NEW, "another update of the third title", "01.002.000");
	ask(NEW);
	turns();
	CHECK("content", title_tune_updated(&t, NEW) == 1, "another contentVersion with the same executable: another version (%d)", title_tune_updated(&t, NEW));
	title(NEW, third, "01.001.000");
	new_file(third, false, 1);
	ask(NEW);
	turns();
	title_tune_default(&t, NEW, 0);
	title(NEW, "an update of the third title", "01.003.000");
	ask(NEW);
	turns();
	CHECK("choices", title_tune_state(&t, NEW) == TUNE_OTHER && title_tune_updated(&t, NEW) == 0, "updated, but nothing is chosen for it: not said");
	/* chosen in this run, with no look after it */
	title(NEW, third, "01.001.000");
	again("");
	ask(NEW);
	turns();
	title_tune_set(&t, NEW, 0, 1);
	title(NEW, "an update of the third title", "-");
	ask(NEW);
	turns();
	CHECK("told", title_tune_updated(&t, NEW) == 1, "a choice made now counts; a title without a contentVersion is known by its modules");

	/* kept of a title nobody can compare with this one: another module, no contentVersion */
	static const char *const none[] = { "-,0123456789abcdef:0123456789abcdef0123456789abcdef", "1006000", "-", "" };
	for (unsigned i = 0; i < 4; i++) {
		char l[200];
		snprintf(l, sizeof l, NEW " blur on\n%s%s%s", *none[i] ? NEW " " TUNE_FOR " " : "", none[i], *none[i] ? "\n" : "");
		new_file(NULL, false, 1);
		again(l);
		ask(NEW);
		turns();
		CHECK("common", title_tune_state(&t, NEW) == TUNE_OTHER && t.at[0].choices && title_tune_updated(&t, NEW) == 0, "nothing in common with \"%s\": not known", none[i]);
	}
	static const char m1[] = "-,0123456789abcdef:0123456789abcdef0123456789abcdef", m2[] = "-,0123456789abcdef:1123456789abcdef0123456789abcdef",
	                  m3[] = "-,1123456789abcdef:0123456789abcdef0123456789abcdef";
	CHECK("common", tune_differs(m1, sizeof m1 - 1, m3) == -1 && tune_differs(m1, sizeof m1 - 1, m1) == 0 && tune_differs(m1, sizeof m1 - 1, m2) == 1,
	      "another module: nothing in common; the same one: the same, or changed");

	/* what the title was is kept while a choice applies, and not before or after */
	size_t vl = 0;
	const char *was;
	title(NEW, third, "01.001.000");
	new_file(third, false, 1);
	again(NEW " flip_rate_cap 1\n");
	ask(NEW);
	turns();
	CHECK("applies", title_tune_count(&t, NEW) == 1 && !topts_value(&o, NEW, TUNE_FOR, &vl), "no choice: nothing is kept of the title");
	title_tune_set(&t, NEW, 0, 1);
	was = topts_value(&o, NEW, TUNE_FOR, &vl);
	CHECK("applies", was && vl > 8 && !strncmp(was, "1001000,", 8), "a choice: kept");
	title_tune_default(&t, NEW, 0);
	title(NEW, third, "01.002.000");
	ask(NEW);
	turns();
	was = topts_value(&o, NEW, TUNE_FOR, &vl);
	CHECK("applies", title_tune_count(&t, NEW) == 1 && was && !strncmp(was, "1001000,", 8), "no choice any more, another version: not what it is now");
	title(NEW, "an update of the third title", "-");

	/* the hashes: kept, and made again for a file that changed */
	again(A " render-size 1080p\n");
	ask(A);
	turns();
	char sha[TUNE_SHA], *s = get(hashes_path), *at;
	sha_of(eboot_a, strlen(eboot_a), sha);
	CHECK("kept", (at = strstr(s, sha)) != NULL, "the hash is in its file");
	if (at) {               /* a wrong hash with the right size and times is believed: so the file was not read */
		memset(at, 'f', 64);
		put(hashes_path, s, strlen(s));
	}
	free(s);
	again(NULL);
	ask(A);
	turns();
	CHECK("kept", title_tune_state(&t, A) == TUNE_OTHER, "the kept hash is used (state %d)", title_tune_state(&t, A));
	unlink(hashes_path);
	again(NULL);
	ask(A);
	turns();
	CHECK("rows", title_tune_state(&t, A) == TUNE_KNOWN && title_tune_updated(&t, A) == 0, "no hashes' file: hashed again");
	/* replaced by a file of the same size with the old one's mtime (cp -p, an archive) */
	struct stat st;
	const char *e = in_root("user/app/" A "/eboot.bin");
	stat(e, &st);
	usleep(20000);
	put(e, eboot_a2, strlen(eboot_a2));
	utimensat(AT_FDCWD, e, (struct timespec[2]){ st.st_atim, st.st_mtim }, 0);
	ask(A);
	turns();
	struct title_tune_row r;
	CHECK("changed", title_tune_count(&t, A) == 1 && title_tune_row(&t, A, 0, &r) && !strcmp(r.id, "elsewhere"), "the other version's rows (%u)",
	      title_tune_count(&t, A));
	CHECK("changed", file_is(opts_path, A " render-size 1080p\n"), "the first version's choice is kept");
	title(A, "nobody knows this one", "01.000.000");
	ask(A);
	turns();
	CHECK("hash", title_tune_state(&t, A) == TUNE_OTHER && title_tune_updated(&t, A) == 1, "an executable nobody tested: no row, to be said");
	title(A, eboot_a, "01.000.000");
	ask(A);
	turns();
	CHECK("changed", stored(A, 0) == 2, "the first version back: its choice too");
	/* hashes' lines that are damaged */
	put(hashes_path, "zz\n12 3\n\n", 9);
	again(NULL);
	CHECK("kept", t.nhash == 0, "damaged lines are left out");
}

/* param.json by the loader's rule (sdk/PROPOSAL-title-speed-options.md, "param.json is read by one rule") */
static void params(void)
{
	static const char v[] = "\"contentVersion\":\"01.006.000\"";
	static char big[ARIEL_PARAM_JSON_MAX + 1], deep[200];
	const struct { const char *what, *key, *text; size_t n; uint32_t want; } c[] = {
#define P(what, key, s, want) { what, key, s, sizeof s - 1, want }
		P("plain", "param", "{\"contentVersion\":\"01.006.000\"}", 1006000),
		P("a byte order mark first", "param", "\xef\xbb\xbf{\"contentVersion\":\"01.006.000\"}", 1006000),
		P("bytes that are not UTF-8", "param", "{\"x\":\"\xff\",\"contentVersion\":\"01.006.000\"}", 1006000),
		P("a NUL after it", "nul", "{\"contentVersion\":\"01.006.000\\u0000x\"}", OPTF_NO_GAME),
		P("a NUL in it", "param", "{\"contentVersion\":\"01.006\\u0000.000\"}", OPTF_NO_GAME),
		P("not at the top level", "param", "{\"x\":{\"contentVersion\":\"01.006.000\"}}", OPTF_NO_GAME),
		P("a number", "param", "{\"contentVersion\":1.6}", OPTF_NO_GAME),
		P("other text", "param", "{\"contentVersion\":\"1.6\"}", OPTF_NO_GAME),
		P("not JSON", "param", "{\"contentVersion\":\"01.006.000\",}", OPTF_NO_GAME),
#undef P
		{ "65535 bytes", "param", big, ARIEL_PARAM_JSON_MAX - 1, 1006000 },
		{ "65536 bytes", "param", big, ARIEL_PARAM_JSON_MAX, OPTF_NO_GAME },
		{ "33 levels", "param", deep, sizeof deep - 1, OPTF_NO_GAME },
	};
	memset(big, ' ', sizeof big);
	big[0] = '{';
	memcpy(big + 1, v, sizeof v - 1);
	big[sizeof v] = '}';
	memset(deep, ' ', sizeof deep);
	const int k = snprintf(deep, sizeof deep, "{%s,\"x\":", v);
	memset(deep + k, '[', 32);
	memset(deep + k + 32, ']', 32);
	deep[k + 64] = '}';
	for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
		uint32_t game = 1;
		put(in_root("user/app/param/sce_sys/param.json"), c[i].text, c[i].n);
		CHECK(c[i].key, tune_game(in_root("user/app/param"), &game) && game == c[i].want, "param.json, %s: %u", c[i].what, game);
	}
	uint32_t game = 1;
	CHECK("param", tune_game(in_root("user/app/none"), &game) && game == OPTF_NO_GAME, "no param.json: no version");
}

/* a storage that does not answer: nothing is known, nothing is lost, tried again later */
static void silent(void)
{
	again(NULL);
	put(in_root("mnt/usb0/" A "/eboot.bin"), "x", 1);
	title_tune_ask(&t, A, in_root("mnt/usb0/" A));
	atomic_fetch_or(&io.set.silent, 1u);
	for (unsigned i = 0; i < 200; i++, usleep(1000))
		title_tune_turn(&t, &look, slow_now());
	CHECK("rows", title_tune_state(&t, A) == TUNE_LOOKING && t.at[0].want && t.at[0].again, "on a silent drive: not known yet");
	atomic_fetch_and(&io.set.silent, ~1u);
	title_tune_turn(&t, &look, t.at[0].again);
	turns();
	CHECK("rows", title_tune_state(&t, A) != TUNE_LOOKING, "it answers: looked at");
	/* its drive removed: no word of an update */
	again(A " blur on\n");
	title_tune_ask(&t, A, in_root("user/app/gone"));
	for (unsigned i = 0; i < 50; i++, usleep(1000))
		title_tune_turn(&t, &look, slow_now());
	CHECK("rows", title_tune_state(&t, A) == TUNE_LOOKING && !title_tune_updated(&t, A), "a title that is gone: not known");
	/* a look that ends after its title was asked for in another folder */
	again(NULL);
	ask(A);
	title_tune_turn(&t, &look, slow_now());
	title_tune_ask(&t, A, in_root("user/app/gone"));
	for (unsigned i = 0; i < 5000 && look.task.j && atomic_load(&look.task.j->state) != SLOW_DONE; i++)
		usleep(1000);
	title_tune_turn(&t, &look, slow_now());
	CHECK("folder", title_tune_state(&t, A) == TUNE_LOOKING, "what was found in the old folder is not the new one's (state %d)", title_tune_state(&t, A));
	/* the texts of its rows meanwhile */
	again(NULL);
	ask(A);
	turns();
	struct title_tune_row r;
	const bool had = title_tune_row(&t, A, 0, &r);
	title_tune_ask(&t, A, in_root("user/app/gone"));
	title_tune_ask(&t, A, in_root("user/app/" A));
	CHECK("texts", had && !title_tune_count(&t, A) && t.gone && !strcmp(r.id, "render-size") && !strcmp(r.about, "About Render resolution."),
	      "asked for in another folder: no row, and the texts read before are still there");
	title_tune_turn(&t, &look, slow_now());
	CHECK("texts", !t.gone, "freed at the next turn");
	turns();
	again(NULL);
	/* over an open title only its own look starts */
	title_tune_start(&t, A);
	ask(NEW);
	for (unsigned i = 0; i < 50; i++, usleep(1000))
		title_tune_turn(&t, &look, slow_now());
	CHECK("rows", title_tune_state(&t, NEW) == TUNE_LOOKING && !look.task.j, "another title waits for the open one's end");
	title_tune_ended(&t);
	turns();
	CHECK("rows", title_tune_state(&t, NEW) == TUNE_OTHER, "then it is looked at");
	/* the same over one with no id: a titles.conf program, a library title without one */
	title_tune_start(&t, "");
	ask(NEW);
	for (unsigned i = 0; i < 50; i++, usleep(1000))
		title_tune_turn(&t, &look, slow_now());
	CHECK("open", t.at[0].want && !look.task.j, "over an open title with no id no look starts");
	title_tune_ended(&t);
	turns();
	CHECK("open", !t.at[0].want, "then it does");
}

/* the look's thread has dir's eboot.bin open: it is being hashed */
static bool hashing(void)
{
	for (unsigned i = 0; i < 5000; i++, usleep(200))
		for (int fd = 3; fd < 64; fd++) {
			char l[64], to[600];
			snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
			const ssize_t n = readlink(l, to, sizeof to - 1);
			to[n > 0 ? n : 0] = 0;
			if (strstr(to, LARGE "/eboot.bin"))
				return true;
		}
	return false;
}
static void large(void)
{
	char s[2000];
	const int k = snprintf(s, sizeof s, "{\"format\":1,\"revision\":1,\"title\":\"" LARGE "\",\"versions\":[{\"modules\":{\"eboot.bin\":\"%064d\"},"
	                       "\"options\":[" OPT("blur", "Blur", "", ONOFF, "0x10", "\"bytes\":\"00\"") "]}]}", 0);
	put(in_root("sys/title-options/" LARGE ".json"), s, (size_t)k);
	put(in_root("mnt/usb0/" LARGE "/eboot.bin"), "x", 1);
	put(in_root("user/app/" LARGE "/eboot.bin"), "x", 1);
	char file[600];
	snprintf(file, sizeof file, "%s", in_root("user/app/" LARGE "/eboot.bin"));
	if (truncate(file, 256 << 20) || truncate(in_root("mnt/usb0/" LARGE "/eboot.bin"), 256 << 20))
		exit(2);
	usleep(20000);          /* another mtime for what follows */

	/* it is written while it is hashed */
	again("");
	ask(LARGE);
	title_tune_turn(&t, &look, slow_now());
	const bool in = hashing();
	const int fd = open(file, O_WRONLY | O_CLOEXEC);
	const bool wrote = fd >= 0 && pwrite(fd, "y", 1, 1000) == 1 && look.task.j && atomic_load(&look.task.j->state) == SLOW_RUN;
	close(fd);
	for (unsigned i = 0; i < 20000 && look.task.j; i++, usleep(1000))
		title_tune_turn(&t, &look, slow_now());
	bool kept = false;
	for (unsigned i = 0; i < t.nhash; i++)
		kept |= !strcmp(t.hash[i].path, file);
	CHECK("written", in && wrote && title_tune_state(&t, LARGE) == TUNE_LOOKING && t.at[0].want && t.at[0].again && !kept,
	      "a file that changed while it was hashed (%d %d): no hash of it, looked at again later (state %d, kept %d)", in, wrote,
	      title_tune_state(&t, LARGE), kept);

	/* its drive stops answering while it is hashed: the job is left behind */
	again("");
	title_tune_ask(&t, LARGE, in_root("mnt/usb0/" LARGE));
	title_tune_turn(&t, &look, slow_now());
	const bool in2 = hashing();
	slow_turn(&io, slow_now() + 2 * io.limit);
	const bool left = !look.task.j;
	title_tune_turn(&t, &look, slow_now());
	CHECK("lost", in2 && left && title_tune_state(&t, LARGE) == TUNE_LOOKING && t.at[0].want && t.at[0].again,
	      "a look lost to a drive that does not answer (%d %d): asked for again", in2, left);
	for (unsigned i = 0; i < 20000 && atomic_load(&io.set.left[0][0]) > 0; i++)
		usleep(1000);
	atomic_fetch_and(&io.set.silent, ~1u);
	unlink(file);
	unlink(in_root("mnt/usb0/" LARGE "/eboot.bin"));
}

/* ---- the last start (option_file.h, ARIEL_OPTION_FD) ---- */

static int last_of(const char *id, unsigned i)
{
	struct title_tune_row r;
	return title_tune_row(&t, id, i, &r) ? r.last : -99;
}
static int value_of(const char *id, unsigned i)
{
	struct title_tune_row r;
	return title_tune_row(&t, id, i, &r) ? r.last_value : -99;
}
/* A is started with its choices and a program writes text; what row 0 says after its end */
static int told(const char *text, size_t n)
{
	title_tune_start(&t, A);
	const int fd = title_tune_answer_fd(&t);
	if (fd < 0 || (n && write(fd, text, n) != (ssize_t)n))
		return -98;
	title_tune_turn(&t, &look, slow_now());
	title_tune_ended(&t);
	title_tune_turn(&t, &look, slow_now());
	const int l = last_of(A, 0);
	turns();
	return !t.answer.on && fcntl(fd, F_GETFD) < 0 && l == last_of(A, 0) ? l : -97;
}
/* A's option file: the choices of "render-size" (the first is the default) and the range of "scale" as given */
static void values_file(const char *eboot, const char *choices, const char *def, const char *range)
{
	char sha[TUNE_SHA], s[3000];
	sha_of(eboot, strlen(eboot), sha);
	const int k = snprintf(s, sizeof s, "{\"format\":1,\"revision\":8,\"title\":\"" A "\",\"versions\":[{\"modules\":{\"eboot.bin\":\"%s\"},\"options\":["
	                       OPT("render-size", "Render resolution", "", "\"default\":\"%s\",\"choices\":[%s]", "0x100", "\"value\":\"w\",\"as\":\"u32\"") ","
	                       OPT("scale", "Scale", "", "\"default\":100,\"range\":%s", "0x300", "\"value\":{\"of\":3840,\"percent\":true,\"multiple\":8},\"as\":\"u32\"")
	                       "]}]}", sha, def, choices, range);
	put(in_root("sys/title-options/" A ".json"), s, (size_t)k);
}
/* the value tried, when the option file changes after the start: found by its id or number */
static void tried(const char *eboot_a)
{
#define ORIGINAL "{\"id\":\"original\",\"name\":\"Original\",\"set\":null}"
#define SIZE(id, more, w) "{\"id\":\"" id "\"," more "\"name\":\"" id "\",\"set\":{\"w\":" w "}}"
	char s[200];
	char *file = get(in_root("sys/title-options/" A ".json"));
	again(A " render-size 1440p\n" A " scale 75\n");
	ask(A);
	turns();
	/* the answer's lines in another order than the options were given */
	const int n = snprintf(s, sizeof s, "scale %d\nrender-size 0\n# 2 %d\n", OPTF_RELOCATION, OPTF_CODES);
	CHECK("order", told(s, (size_t)n) == 0 && last_of(A, 2) == OPTF_RELOCATION && value_of(A, 0) == 1 && value_of(A, 2) == 5,
	      "an answer in another order: each line's own value (%d %d)", value_of(A, 0), value_of(A, 2));
	values_file(eboot_a, ORIGINAL "," SIZE("720p", "", "1280") "," SIZE("1080p", "", "1920") "," SIZE("1440p", "", "2560"), "original",
	            "{\"min\":70,\"max\":100,\"step\":5}");
	ask(A);
	turns();
	CHECK("index", last_of(A, 0) == 0 && value_of(A, 0) == 3 && value_of(A, 1) == 1, "other choices, another range: the same values (%d %d)",
	      value_of(A, 0), value_of(A, 1));
	values_file(eboot_a, SIZE("quad", "\"was\":[\"1440p\"],", "2560") "," ORIGINAL, "original", "{\"min\":70,\"max\":100,\"step\":10}");
	ask(A);
	turns();
	CHECK("index", value_of(A, 0) == 0, "a choice with a new name: found by the old one (%d)", value_of(A, 0));
	CHECK("gone", last_of(A, 1) == OPTF_RELOCATION && value_of(A, 1) == -1, "a number the range has no more: none, the answer stays (%d)", value_of(A, 1));
	values_file(eboot_a, ORIGINAL "," SIZE("720p", "", "1280"), "original", "{\"min\":50,\"max\":100,\"step\":5}");
	ask(A);
	turns();
	CHECK("gone", last_of(A, 0) == 0 && value_of(A, 0) == -1, "a choice that is gone: none, the answer stays (%d)", value_of(A, 0));
	CHECK("gone", value_of(A, 1) == 5, "a number the range has again: found (%d)", value_of(A, 1));
	put(in_root("sys/title-options/" A ".json"), file, strlen(file));
	free(file);
#undef ORIGINAL
#undef SIZE
}
static void answers(const char *eboot_a)
{
	char script[900], s[200];
	title(A, eboot_a, "01.000.000");
	again(A " render-size 1440p\n" A " scale 75\n");
	CHECK("answer", !strcmp(TITLE_OPTION_FD_ENV, ARIEL_OPTION_FD_ENV), "title.h names option_file.h's variable");
	ask(A);
	turns();
	CHECK("answer", last_of(A, 0) == TUNE_LAST_UNKNOWN && last_of(A, 1) == TUNE_LAST_UNKNOWN, "not started yet: not known");
	CHECK("value", value_of(A, 0) == -1 && value_of(A, 2) == -1, "not started yet: no value tried (%d %d)", value_of(A, 0), value_of(A, 2));

	/* a real child writes it in two parts; the launcher looks in between, and waits for nothing */
	unlink(in_root("go"));
	snprintf(script, sizeof script, "printf 'render-size 0\\n' >&$ARIEL_OPTION_FD; while ! test -e %s; do sleep 0.02; done; "
	         "printf 'scale %d\\n# 2 %d\\n' >&$ARIEL_OPTION_FD; exec sleep 30", in_root("go"), OPTF_RELOCATION, OPTF_CODES);
	char *argv[] = { "/bin/sh", "-c", script, NULL };
	struct title_run r;
	title_tune_start(&t, A);
	title_init(&r);
	r.option_fd = title_tune_answer_fd(&t);
	title_tune_turn(&t, &look, slow_now());
	CHECK("answer", r.option_fd >= 0 && fcntl(r.option_fd, F_GETFD) == FD_CLOEXEC && !title_spawn(&r, argv, -1), "started");
	struct stat st = { 0 };
	for (unsigned i = 0; i < 5000 && !st.st_size && t.answer.on; i++, usleep(1000))
		fstat(r.option_fd, &st);
	for (unsigned i = 0; i < 20; i++, usleep(1000))
		title_tune_turn(&t, &look, slow_now());
	CHECK("half", last_of(A, 0) == TUNE_LAST_UNKNOWN && last_of(A, 1) == TUNE_LAST_UNKNOWN, "half an answer: not known (%d)", last_of(A, 0));
	const unsigned g = title_tune_gen(&t);
	put(in_root("go"), "", 0);
	for (unsigned i = 0; i < 5000 && t.answer.on; i++, usleep(1000))
		title_tune_turn(&t, &look, slow_now());
	CHECK("late", t.run.open && last_of(A, 0) == 0 && last_of(A, 2) == OPTF_RELOCATION && title_tune_gen(&t) != g,
	      "whole, with the title still open: applied, and why not (%d %d)", last_of(A, 0), last_of(A, 2));
	CHECK("answer", last_of(A, 1) == TUNE_LAST_UNKNOWN, "one that was not asked for: not known");
	CHECK("value", value_of(A, 0) == 1 && value_of(A, 1) == -1 && value_of(A, 2) == 5, "the values tried, none for one not asked for (%d %d %d)",
	      value_of(A, 0), value_of(A, 1), value_of(A, 2));
	title_close(&r, slow_now());
	for (unsigned i = 0; i < 5000 && title_poll(&r, slow_now(), false) != TITLE_EV_DONE; i++)
		usleep(1000);
	title_tune_ended(&t);
	turns();
	CHECK("answer", last_of(A, 0) == 0 && last_of(A, 2) == OPTF_RELOCATION, "kept after its end");
	CHECK("value", value_of(A, 0) == 1 && value_of(A, 2) == 5, "the values tried kept after its end (%d %d)", value_of(A, 0), value_of(A, 2));

	/* kept: a new look, a new value, another title's start. Not kept: its next start, another folder */
	char *file = get(in_root("sys/title-options/" A ".json"));
	put(in_root("sys/title-options/" A ".json"), file, strlen(file));
	free(file);
	const struct tune_data *was = t.at[0].d;
	ask(A);
	turns();
	title_tune_set(&t, A, 0, 2);
	title_tune_start(&t, NEW);
	title_tune_turn(&t, &look, slow_now());
	title_tune_ended(&t);
	CHECK("answer", t.at[0].d != was && last_of(A, 0) == 0 && last_of(A, 2) == OPTF_RELOCATION, "its rows made again, another title started: kept");
	CHECK("value", stored(A, 0) == 2 && value_of(A, 0) == 1 && value_of(A, 2) == 5, "the values tried too, not the one chosen since (%d %d)",
	      value_of(A, 0), value_of(A, 2));
	title_tune_start(&t, A);
	CHECK("start", last_of(A, 0) == TUNE_LAST_UNKNOWN && last_of(A, 2) == TUNE_LAST_UNKNOWN, "its next start: the last one's answer is gone (%d)", last_of(A, 0));
	CHECK("value", value_of(A, 0) == -1 && value_of(A, 2) == -1, "its next start: the last one's values are gone (%d %d)", value_of(A, 0), value_of(A, 2));
	title_tune_ended(&t);

	/* what is not a whole answer says nothing */
	const int c = OPTF_CODES;
	const struct { const char *what, *form; int want; } forms[] = {
		{ "whole", "render-size 0\nscale 0\n# 2 %d\n", 0 },
		{ "a refusal", "render-size 1\nscale 0\n# 2 %d\n", 1 },
		{ "nothing", "", -1 },
		{ "no last line", "render-size 0\nscale 0\n", -1 },
		{ "the last line cut", "render-size 0\nscale 0\n# 2 %d", -1 },
		{ "one line for two", "render-size 0\n# 1 %d\n", -1 },
		{ "one line, said to be two", "render-size 0\n# 2 %d\n", -1 },
		{ "three lines", "render-size 0\nscale 0\nblur 0\n# 3 %d\n", -1 },
		{ "more after it", "render-size 0\nscale 0\n# 2 %d\n\n", -1 },
		{ "no code", "render-size \nscale 0\n# 2 %d\n", -1 },
		{ "a code with a 0 before", "render-size 00\nscale 0\n# 2 %d\n", -1 },
		{ "a code below 0", "render-size -1\nscale 0\n# 2 %d\n", -1 },
		{ "a code nobody has", "render-size 999\nscale 0\n# 2 %d\n", -1 },
		{ "an id with a capital", "Render-size 0\nscale 0\n# 2 %d\n", -1 },
		{ "an id too long", "abcdefghijabcdefghijabcdefghijab 0\nscale 0\n# 2 %d\n", -1 },
		{ "a runtime with other codes", "render-size 0\nscale 0\n# 2 1%d\n", -1 },
		{ "an option at its default", "render-size 49\nscale 0\n# 2 %d\n", -1 },
	};
	CHECK("answer", OPTF_IS_DEFAULT == 49, "the code of the last form is %d", OPTF_IS_DEFAULT);
	for (unsigned i = 0; i < sizeof forms / sizeof forms[0]; i++) {
		const int n = snprintf(s, sizeof s, forms[i].form, c);
		const int l = told(s, (size_t)n);
		CHECK("answer", l == forms[i].want, "an answer, %s: %d, wanted %d", forms[i].what, l, forms[i].want);
		CHECK("value", value_of(A, 0) == (l < 0 ? -1 : 2), "an answer, %s: the value tried is %d", forms[i].what, value_of(A, 0));
	}
	const int k = snprintf(s, sizeof s, "render-size 0\nscale 0?\n# 2 %d\n", c);
	char nul[200];
	memcpy(nul, s, sizeof nul);
	*strchr(nul, '?') = 0;
	CHECK("answer", told(nul, (size_t)k) == -1, "a NUL in it");
	static char huge[1 << 20];
	memset(huge, 'a', sizeof huge);
	CHECK("answer", told(huge, sizeof huge) == -1, "a file of 1 MiB");

	tried(eboot_a);

	/* an old name, given before the rows were known */
	again(A " motion-blur on\n");
	ask(A);
	title_tune_start(&t, A);
	const int fd = title_tune_answer_fd(&t);
	const int n = snprintf(s, sizeof s, "motion-blur 0\n# 1 %d\n", c);
	CHECK("answer", words("--title-option motion-blur=on") && fd >= 0 && write(fd, s, (size_t)n) == n, "started by its old name");
	title_tune_turn(&t, &look, slow_now());
	title_tune_ended(&t);
	turns();
	CHECK("answer", last_of(A, 1) == 0, "the answer finds the row by the old name (%d)", last_of(A, 1));
	CHECK("value", value_of(A, 1) == 1, "and its value (%d)", value_of(A, 1));
	title_tune_ask(&t, A, in_root("user/app/gone"));
	title_tune_ask(&t, A, in_root("user/app/" A));
	turns();
	CHECK("answer", title_tune_state(&t, A) == TUNE_KNOWN && last_of(A, 1) == TUNE_LAST_UNKNOWN, "another folder in between: not known");
	CHECK("value", value_of(A, 1) == -1, "another folder in between: no value tried (%d)", value_of(A, 1));

	/* two answers for one row, its name and its old one: a refusal is not hidden by the other, whatever the order */
	struct tune_title *e = tune_find(&t, A);
	for (unsigned i = 0; i < 2; i++) {
		tune_answer_forget(e);
		if (!(e->answer = calloc(2, sizeof *e->answer)) || !(e->tried = calloc(2, sizeof *e->tried)))
			exit(2);
		e->nanswer = 2;
		snprintf(e->answer[i].id, sizeof e->answer[i].id, "blur");
		snprintf(e->answer[!i].id, sizeof e->answer[!i].id, "motion-blur");
		e->answer[1].code = i ? OPTF_OK : OPTF_RELOCATION;
		e->answer[0].code = i ? OPTF_RELOCATION : OPTF_OK;
		for (unsigned j = 0; j < 2; j++) {
			snprintf(e->tried[j].opt, sizeof e->tried[j].opt, "%s", e->answer[j].id);
			snprintf(e->tried[j].val, sizeof e->tried[j].val, "%s", e->answer[j].code == OPTF_OK ? "off" : "on");
		}
		tune_answer_rows(e);
		CHECK("two", last_of(A, 1) == OPTF_RELOCATION, "two answers for one row, the refusal %s: %d", i ? "first" : "last", last_of(A, 1));
		CHECK("two", value_of(A, 1) == 1, "and the refused value, %s: %d", i ? "first" : "last", value_of(A, 1));
	}

	/* nothing asked for: no file */
	title_tune_default(&t, A, 1);
	title_tune_start(&t, A);
	CHECK("answer", title_tune_answer_fd(&t) == -1 && !t.answer.on, "every patch at its default: no file");
	title_tune_ended(&t);
}

/* --start: see the top */
static int start(int argc, char **argv)
{
	const bool early = argc > 2 && !strcmp(argv[2], "--early");
	argv += early;
	if (argc - early != 5)
		return 2;
	const char *id = argv[3];
	snprintf(root, sizeof root, "%s", argv[2]);
	char apps[300], dir[300], *cmd = argv[4];
	snprintf(apps, sizeof apps, "%s/user/app", root);
	snprintf(dir, sizeof dir, "%s/user/app/%s", root, id);
	slow_open(&io, root, apps, NULL, 0);
	title_opts_load(&o, root, false, 0, 0, note, sizeof note);
	title_tune_open(&t, &o, cmd);
	title_tune_ask(&t, id, dir);
	if (!early)
		turns();
	const int words = title_tune_start(&t, id);
	int n = 0;
	char **av = title_argv(cmd, (size_t)words + 3, &n);
	const int max = n + words + 3;
	for (int i = 0; i < words; i++)
		av[n++] = t.run.word[i];
	if (title_opts_game_argv(av, n, max, 0, dir) < 0)
		return 2;
	struct title_run r;
	title_init(&r);
	r.option_fd = title_tune_answer_fd(&t);
	if (title_spawn(&r, av, -1))
		return 2;
	uint64_t worst = 0;
	while (title_poll(&r, slow_now(), false) != TITLE_EV_DONE) {
		const uint64_t a = slow_now();
		title_tune_turn(&t, &look, a);
		const uint64_t d = slow_now() - a;
		worst = d > worst ? d : worst;
		usleep(1000);
	}
	title_tune_ended(&t);
	turns();
	char b[32];
	printf("%s; the longest turn %.2f ms\n", title_result(&r, b, sizeof b), (double)worst / 1e6);
	struct title_tune_row w;
	bool bad = false;
	for (unsigned i = 0; title_tune_row(&t, id, i, &w); i++) {
		char v[OPTF_MAX_NAME + 1];
		title_tune_value(&t, id, i, w.stored, v);
		printf("row %s stored=%s last=%s\n", w.id, v, w.last < 0 ? "unknown" : title_options_error_name((enum optf_code)w.last));
		if (w.last_value != (w.last < 0 ? -1 : (int)w.stored)) {        /* nothing was chosen since the start */
			printf("row %s: the value tried is %d, stored %u\n", w.id, w.last_value, w.stored);
			bad = true;
		}
	}
	free(av);
	return bad ? 3 : 0;
}

static void many(void)
{
	struct topts_buf b = { 0 };
	char l[64];
	topts_put(&b, "# first\n", 8);
	for (unsigned i = 0; i < N_MANY; i++)
		topts_put(&b, l, (size_t)snprintf(l, sizeof l, MANY " p%u on\n", i));
	topts_put(&b, A " blur on\n", strlen(A " blur on\n"));
	topts_put(&b, "", 1);
	again(b.p);
	CHECK("grow", b.n > 65536 && !o.frozen && o.len == b.n - 1, "%zu bytes read whole (%zu)", b.n - 1, o.len);
	free(b.p);
	ask(MANY);
	uint64_t t0 = slow_now(), worst = 0;
	while (title_tune_state(&t, MANY) == TUNE_LOOKING && slow_now() - t0 < 20000000000ull) {
		const uint64_t a = slow_now();
		title_tune_turn(&t, &look, a);
		const uint64_t d = slow_now() - a;
		worst = d > worst ? d : worst;
		usleep(1000);
	}
	CHECK("grow", title_tune_count(&t, MANY) == N_MANY && stored(MANY, N_MANY - 1) == 1, "5000 rows, the last one's choice");
	t0 = slow_now();
	unsigned on = 0;
	for (unsigned i = 0; i < N_MANY; i++)
		on += stored(MANY, i) == 1;
	const double all = (double)(slow_now() - t0) / 1e3;
	t0 = slow_now();
	CHECK("grow", title_tune_step(&t, MANY, 2500, 1, true) == 1, "a step in a file of %zu bytes", o.len);
	const double step = (double)(slow_now() - t0) / 1e6;
	t0 = slow_now();
	title_tune_flush(&t);
	printf("5000 options: worst turn %.2f ms (the rows made), all rows read %.0f us, one step %.2f ms, its save %.2f ms\n", (double)worst / 1e6, all, step,
	       (double)(slow_now() - t0) / 1e6);
	char *s = get(opts_path);
	CHECK("grow", on == N_MANY && strlen(s) > 65536 && !strstr(s, " p2500 on") && strstr(s, " p2501 on") && !strncmp(s, "# first\n", 8) &&
	      strstr(s, A " blur on\n"), "written whole past 64 KiB (%zu bytes)", strlen(s));
	free(s);

	/* the whole command line, through the launcher's own start */
	const int n = title_tune_start(&t, MANY);
	char cmd[] = "/bin/sh  sh/count.sh --display", dir[] = "/user/app/a title";
	put("sh/count.sh", "[ $# = 10002 ] && [ \"$2\" = --title-option ] && [ \"$3\" = p0=on ] && exit 7\nexit 1\n", 76);
	int argc = 0;
	char **argv = title_argv(cmd, (size_t)n + 3, &argc);
	const int max = argc + n + 4;
	CHECK("argv", n == 2 * (int)(N_MANY - 1) && argv && argc == 3, "%d words for 4999 choices", n);
	for (int i = 0; i < n; i++)
		argv[argc++] = t.run.word[i];
	argc = title_opts_game_argv(argv, argc, max, 1, dir);
	CHECK("argv", argc == n + 6 && !strcmp(argv[argc - 3], "--flip-rate-cap") && argv[argc - 1] == dir && !argv[argc], "the cap, then the folder, last (%d)", argc);
	struct title_run r;
	title_init(&r);
	CHECK("argv", !title_spawn(&r, argv, -1), "started");
	for (unsigned i = 0; i < 5000 && title_poll(&r, slow_now(), false) != TITLE_EV_DONE; i++)
		usleep(1000);
	/* $#: --display, the words, the cap's two, the folder */
	CHECK("argv", WIFEXITED(r.status) && WEXITSTATUS(r.status) == 7, "the child got %d words (status 0x%x)", n + 4, r.status);
	free(argv);
	title_tune_ended(&t);
}

int main(int argc, char **argv)
{
	static const char a[] = "the first title's executable, one", a2[] = "the first title's executable, two", m[] = "the second title";
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc > 1 && !strcmp(argv[1], "--start"))
		return start(argc, argv);
	snprintf(root, sizeof root, "/tmp/title_tune_test.%d", (int)getpid());
	snprintf(prog, sizeof prog, "%s/sys/ariel-run --until-trap", root);
	title_opts_path(opts_path, sizeof opts_path, root);
	snprintf(hashes_path, sizeof hashes_path, "%s/system_data/priv/mms/" TUNE_HASHES, root);
	put(in_root("sys/ariel-run"), "", 0);
	put(in_root("mounts"), "", 0);
	if (chdir(root))
		return 2;
	title(A, a, "01.000.000");
	title(MANY, m, "01.000.000");
	title(NEW, "the third title", "01.001.000");
	title(NOFILE, "the fourth title", "01.000.000");
	title(BAD, "the fifth title", "01.000.000");
	option_files(a, a2, m);
	char apps[300], mounts[300];
	snprintf(apps, sizeof apps, "%s/user/app", root);
	snprintf(mounts, sizeof mounts, "%s/mounts", root);
	slow_open(&io, root, apps, mounts, 0);
	rows();
	unread();
	migration();
	versions(a, a2);
	params();
	silent();
	large();
	answers(a);
	many();
	again("");
	char cmd[300];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (chdir("/") || system(cmd)) {}
	printf("%s title_tune_test: %d checks, %d failed\n", fails ? "[FAIL]" : "[ok]", checks, fails);
	return fails ? 3 : 0;
}
