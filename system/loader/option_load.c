// SPDX-License-Identifier: MIT
/* Project Ariel - the title loader: the user's options written into the title's modules (option_load.h). */
#define _GNU_SOURCE
#include "option_load.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <openssl/sha.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "option_file.h"
#include "title_id_rule.h"
#include "trap.h"

/* tools/title_option_load_test.py's controls: 1 the relocations not looked at; 2 the hash ignored;
 * 3 writes made before the checks end; 4 modules relocated or protected taken; 5 any title id taken, and printed
 * raw; 6 the process parameters open; 7 "game" taken without the hash; 8 "game" ignored; 9 only the first set's
 * modules hashed; 10 contentVersion cut at a NUL (option_file.c's 22, built with it); 11 a param.json that cannot be read
 * said to have no version; 12 the launcher's descriptor left open; 13 the options of a file refused whole answered as
 * applied; 14 the answer written before the options are judged; 15 any open descriptor taken; 16 any file that has seals */
#ifndef OPTION_LOAD_MUTATION
#define OPTION_LOAD_MUTATION 0
#endif
#define BROKEN(n) (OPTION_LOAD_MUTATION == (n))

#define PROCPARAM_MIN 0x40u      /* module_check's least size (module.c PROCPARAM_MAGIC) */

enum asked { NO_OPTION, NO_VALUE, IS_DEFAULT, CHANGES };        /* in the order "nearest to a change" */

struct arg {
	const char *given;
	char id[OPTF_MAX_ID + 1];
	const char *value;              /* NULL: not <id>=<value> */
	const struct optf_option *o;
	uint32_t pick;
	char why[400];                  /* why it is not applied; "" */
	enum optf_code code;            /* the same for the launcher */
	unsigned writes;                /* made */
};
static struct arg *g_arg;
static unsigned g_nargs, g_room;

int option_load_arg(const char *given)
{
	if (g_nargs == g_room) {
		const unsigned room = g_room ? 2 * g_room : 16;
		struct arg *t = realloc(g_arg, room * sizeof *t);
		if (!t)
			return -1;
		g_arg = t, g_room = room;
	}
	struct arg *a = &g_arg[g_nargs++];
	memset(a, 0, sizeof *a);
	const char *eq = strchr(given, '=');
	a->given = given;
	if (eq && eq > given && (size_t)(eq - given) < sizeof a->id && eq[1]) {
		memcpy(a->id, given, (size_t)(eq - given));
		a->value = eq + 1;
	}
	return 0;
}

__attribute__((format(printf, 3, 4)))
static void refuse(struct arg *a, enum optf_code code, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	if (!a->why[0]) {       /* the first reason stays */
		vsnprintf(a->why, sizeof a->why, fmt, ap);
		a->code = code;
	}
	va_end(ap);
}

static void refuse_all(enum optf_code code, const char *why)
{
	for (unsigned i = 0; i < g_nargs; i++)
		refuse(&g_arg[i], code, "%s", why);
}

/* a whole regular file; NULL and errno */
static uint8_t *slurp(const char *path, size_t max, size_t *n)
{
	struct stat st;
	uint8_t *b = NULL;
	size_t got = 0;
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0)
		return NULL;
	int e = fstat(fd, &st) ? errno : !S_ISREG(st.st_mode) ? EINVAL : (uint64_t)st.st_size > max ? EFBIG : 0;
	if (!e && !(b = malloc((size_t)st.st_size + 1)))
		e = ENOMEM;
	while (!e && got < (size_t)st.st_size) {
		ssize_t r = read(fd, b + got, (size_t)st.st_size - got);
		if (r > 0)
			got += (size_t)r;
		else if (!r || errno != EINTR)
			e = r ? errno : EIO;    /* EIO: it became shorter */
	}
	close(fd);
	if (e) {
		free(b);
		errno = e;
		return NULL;
	}
	*n = got;
	return b;
}

static enum asked look(const struct optf_version *v, const struct arg *a, const struct optf_option **o, uint32_t *pick)
{
	*o = title_options_option(v, a->id);
	if (!*o)
		return NO_OPTION;
	if (title_options_pick(*o, a->value, pick))
		return NO_VALUE;
	return *pick == (*o)->def ? IS_DEFAULT : CHANGES;
}

static void refuse_asked(struct arg *a, enum asked k)
{
	if (k != CHANGES)
		refuse(a, k == NO_OPTION ? OPTF_NO_OPTION : k == NO_VALUE ? OPTF_PICK : OPTF_IS_DEFAULT, "%s", k == NO_OPTION ? "this title has no such option" : k == NO_VALUE ? "the option has no such value" :
		       "it is the default, nothing to change");
}

/* a version's module among the ones in memory, or NULL (not there, or loaded by the title later) */
static struct module *loaded(const char *name, const char *exec_name, struct module *mods, unsigned n)
{
	if (!strcmp(name, exec_name))
		return &mods[0];
	for (unsigned i = 1; i < n; i++)
		if (!mods[i].serves && !strncmp(name, "sce_module/", 11) && !strcmp(name + 11, mods[i].name))
			return &mods[i];
	return NULL;
}

/* every module the file names, once, hashed: a loaded one from the file's bytes the loader read. have, hex: room
 * for a name of every set; have comes out sorted */
static unsigned hash_all(const struct optf_file *f, const char *title, const char *exec_name, struct module *mods,
			 unsigned n, struct optf_module *have, char (*hex)[2 * SHA256_DIGEST_LENGTH + 1])
{
	struct timespec t0, t1;
	uint64_t bytes = 0;
	unsigned named = 0, nh = 0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (unsigned i = 0; i < f->nversions; i++)
		for (unsigned k = 0; k < (BROKEN(9) ? 1 : f->version[i].nsets); k++)
			for (unsigned j = 0; j < f->version[i].set[k].nmodules; j++)
				have[named++].name = f->version[i].set[k].module[j].name;
	title_options_sort(have, named);
	const char *last = NULL;
	for (unsigned i = 0; i < named; i++) {
		const char *name = have[i].name;
		if (last && !strcmp(last, name))
			continue;
		last = name;
		const struct module *m = loaded(name, exec_name, mods, n);
		uint8_t *file = NULL;
		size_t size = m ? m->im.size : 0;
		if (!m) {
			char path[8192];
			snprintf(path, sizeof path, "%s/%s", title, name);
			if (!(file = slurp(path, SIZE_MAX / 2, &size))) {
				printf("[option] %s: %s: not hashed\n", name, strerror(errno));
				continue;
			}
		}
		unsigned char md[SHA256_DIGEST_LENGTH];
		SHA256(m ? m->im.data : file, size, md);
		free(file);
		for (int b = 0; b < SHA256_DIGEST_LENGTH; b++)
			snprintf(hex[nh] + 2 * b, 3, "%02x", md[b]);
		have[nh] = (struct optf_module){ name, hex[nh] };
		nh++;
		bytes += size;
	}
	clock_gettime(CLOCK_MONOTONIC, &t1);
	printf("[option] SHA-256 of %u module(s), %" PRIu64 " bytes, in %.1f ms\n", nh, bytes,
	       (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6);
	return nh;
}

struct ranges {
	struct optf_range *r;
	unsigned n, max;
	bool failed;            /* out of memory: nothing may be judged */
};

static void add(struct ranges *l, struct optf_range r)
{
	if (l->n == l->max) {
		unsigned max = l->max ? 2 * l->max : 64;
		struct optf_range *t = realloc(l->r, max * sizeof *t);
		if (!t) {
			l->failed = true;
			return;
		}
		l->r = t, l->max = max;
	}
	l->r[l->n++] = r;
}

static void add_closed(struct ranges *l, const char *name, uint64_t at, uint64_t size, enum optf_code why)
{
	if (size)
		add(l, (struct optf_range){ .module = name, .at = at, .size = size, .closed = why });
}

static int by_address(const void *a, const void *b)
{
	const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return (x > y) - (x < y);
}

/* the relocations a chosen option's write meets, one for each write (a title has too many to list them all) */
static void add_relocations(struct ranges *l, const char *name, const struct module *m, const struct optf_active *act, unsigned na)
{
	const size_t n = (size_t)m->nrela + m->njmprel;
	uint64_t *at = NULL;            /* sorted; made at the first write in this module */
	for (unsigned j = 0; j < na && n && !BROKEN(1); j++)
		for (unsigned k = 0; k < act[j].option->nwrites; k++) {
			const struct optf_write *w = &act[j].option->write[k];
			if (strcmp(w->module, name))
				continue;
			if (!at) {
				if (!(at = malloc(n * sizeof *at))) {
					l->failed = true;
					return;
				}
				for (size_t i = 0; i < n; i++)
					at[i] = i < m->nrela ? m->rela[i].r_offset : m->jmprel[i - m->nrela].r_offset;
				qsort(at, n, sizeof *at, by_address);
			}
			/* the first that ends after the write's start */
			const uint64_t from = w->at > 7 ? w->at - 7 : 0;
			size_t lo = 0, hi = n;
			while (lo < hi) {
				const size_t mid = lo + (hi - lo) / 2;
				if (at[mid] < from)
					lo = mid + 1;
				else
					hi = mid;
			}
			if (lo < n && at[lo] < w->at + w->len)
				add_closed(l, name, at[lo], 8, OPTF_RELOCATION);
		}
	free(at);
}

/* what may be written in one loaded module, and what may not */
static void add_module(struct ranges *l, const char *name, const struct module *m, const struct optf_active *act, unsigned na)
{
	const uint64_t base = (uint64_t)(uintptr_t)m->base;
	add_relocations(l, name, m, act, na);
	for (unsigned i = 0; i < m->im.phnum; i++) {
		const Elf64_Phdr *p = &m->im.ph[i];
		if (p->p_type == PT_DYNAMIC)
			add_closed(l, name, p->p_vaddr, p->p_memsz, OPTF_LOADER_TABLE);
		/* module_check refuses the title without their size and magic, and the libraries read the rest */
		if (p->p_type == PT_SCE_PROCPARAM && !BROKEN(6))
			add_closed(l, name, p->p_vaddr, p->p_memsz > PROCPARAM_MIN ? p->p_memsz : PROCPARAM_MIN, OPTF_LOADER_TABLE);
		if (p->p_type == PT_LOAD && p->p_filesz)
			add(l, (struct optf_range){ name, p->p_vaddr, p->p_filesz, p->p_flags & PF_W, p->p_flags & PF_X, OPTF_OK });
	}
	add_closed(l, name, (uint64_t)(uintptr_t)m->sym - base, (uint64_t)m->nsym * sizeof *m->sym, OPTF_LOADER_TABLE);
	add_closed(l, name, (uint64_t)(uintptr_t)m->strtab - base, m->strsz, OPTF_LOADER_TABLE);
	add_closed(l, name, (uint64_t)(uintptr_t)m->rela - base, (uint64_t)m->nrela * sizeof *m->rela, OPTF_LOADER_TABLE);
	add_closed(l, name, (uint64_t)(uintptr_t)m->jmprel - base, (uint64_t)m->njmprel * sizeof *m->jmprel, OPTF_LOADER_TABLE);
}

/* the title's own version, for "game" (option_file.h title_options_param; tools/title_options.py content_version) */
struct game {
	uint32_t number;                /* OPTF_NO_GAME: none, or bad text */
	char says[200];                 /* for the log */
};

static void read_game(const char *title, struct game *g)
{
	char path[8192];
	size_t n;
	g->number = OPTF_NO_GAME;
	snprintf(path, sizeof path, "%s/sce_sys/param.json", title);
	char *text = (char *)slurp(path, ARIEL_PARAM_JSON_MAX - 1, &n);
	if (!text) {
		if (errno == EFBIG)
			snprintf(g->says, sizeof g->says, "param.json is more than %d bytes", ARIEL_PARAM_JSON_MAX - 1);
		else
			snprintf(g->says, sizeof g->says, "param.json cannot be read: %s", strerror(errno));
	} else {
		g->number = title_options_param(text, n, g->says, sizeof g->says);
	}
	if (BROKEN(11) && !strncmp(g->says, "param.json ", 11))
		snprintf(g->says, sizeof g->says, "the title gives no version");
	free(text);
}

/* the version's options that change something: every check of every write, then every write */
static void write_options(const struct optf_version *v, const struct game *g, const char *exec_name, struct module *mods, unsigned n)
{
	struct optf_active *act = calloc(g_nargs, sizeof *act);
	struct arg **of = malloc(g_nargs * sizeof *of), **first = calloc(v->noptions, sizeof *first);
	struct ranges l = { 0 };
	struct optf_patch *p = NULL;
	unsigned na = 0;
	if (!act || !of || !first) {
		refuse_all(OPTF_MEMORY, "out of memory");
		goto end;
	}
	for (unsigned i = 0; i < g_nargs; i++) {
		struct arg *a = &g_arg[i];
		if (a->why[0])
			continue;
		const enum asked k = look(v, a, &a->o, &a->pick);
		struct arg **f = a->o ? &first[a->o - v->option] : NULL;
		if (f && *f) {
			refuse(a, OPTF_TWICE, "the option is given twice");
			(*f)->why[0] = 0;       /* this reason also for the first */
			refuse(*f, OPTF_TWICE, "the option is given twice");
		} else if (f) {
			*f = a;
		}
		refuse_asked(a, k);
		if (a->o && !title_options_for(v, a->o, g->number) && !BROKEN(8))
			refuse(a, OPTF_GAME_VERSION, "%s: option %s is for other versions of the title: %s",
			       title_options_error_name(OPTF_GAME_VERSION), a->o->id, g->says);
		if (a->o && a->o->live)
			refuse(a, OPTF_LIVE_LATER, "an option that changes while the title runs is not supported yet");
	}
	for (unsigned i = 0; i < g_nargs; i++)
		if (!g_arg[i].why[0]) {
			act[na] = (struct optf_active){ .option = g_arg[i].o, .pick = g_arg[i].pick };
			of[na++] = &g_arg[i];
		}
	if (!na)
		goto end;
	/* a write's module is in every set of the version: the first has them all */
	for (unsigned i = 0; i < v->set[0].nmodules; i++) {
		const char *name = v->set[0].module[i].name;
		const struct module *m = loaded(name, exec_name, mods, n);
		if (m)
			add_module(&l, name, m, act, na);
		else
			add_closed(&l, name, 0, UINT64_MAX, OPTF_LATE_MODULE);
	}
	for (unsigned i = 0; BROKEN(3) && i < na; i++)
		for (unsigned k = 0; k < act[i].option->nwrites; k++) {
			const struct optf_write *w = &act[i].option->write[k];
			struct module *m = loaded(w->module, exec_name, mods, n);
			if (m && w->at < m->span)
				m->base[w->at] ^= 0xff;
		}
	const int np = l.failed ? -1 : title_options_writes(act, na, l.r, l.n, &p);
	for (unsigned i = 0; i < na; i++)
		if (np < 0)
			refuse(of[i], OPTF_MEMORY, "out of memory");
		else if (act[i].refused.code)
			refuse(of[i], act[i].refused.code, "%s: %s", title_options_error_name(act[i].refused.code), act[i].refused.where);
	/* every write left is inside a segment of a loaded module: nothing below can fail */
	for (int i = 0; i < np; i++) {
		memcpy(loaded(p[i].module, exec_name, mods, n)->base + p[i].at, p[i].bytes, p[i].len);
		of[p[i].active]->writes++;
	}
end:
	free(p);
	free(l.r);
	free(act);
	free(of);
	free(first);
}

/* which module makes a version not this one */
static void not_tested(const struct optf_file *f, const struct optf_module *have, unsigned nh)
{
	const struct optf_version *v = &f->version[f->nversions - 1];
	const struct optf_set *t = &v->set[v->nsets - 1];
	const char *name = t->module[0].name, *sha = "not readable";
	for (unsigned j = 0; j < t->nmodules; j++) {
		const struct optf_module *m = title_options_module(have, nh, t->module[j].name);
		if (m && !strcmp(m->sha256, t->module[j].sha256))
			continue;
		name = t->module[j].name, sha = m ? m->sha256 : "not readable";
		break;
	}
	for (unsigned i = 0; i < g_nargs; i++)
		refuse(&g_arg[i], OPTF_NOT_TESTED, "this version of the title was not tested (SHA-256 of %s: %s)", name, sha);
}

static void apply(const struct optf_file *f, const char *title, const char *exec_name, struct module *mods, unsigned n)
{
	/* the file alone first: with nothing to change in any version, no module is hashed */
	bool change = false;
	enum asked *best = calloc(g_nargs, sizeof *best);       /* NO_OPTION */
	if (!best) {
		refuse_all(OPTF_MEMORY, "out of memory");
		return;
	}
	for (unsigned i = 0; i < g_nargs && !change; i++) {
		for (unsigned k = 0; g_arg[i].value && k < f->nversions; k++) {
			const struct optf_option *o;
			uint32_t pick;
			enum asked q = look(&f->version[k], &g_arg[i], &o, &pick);
			best[i] = q > best[i] ? q : best[i];
		}
		change |= best[i] == CHANGES;
	}
	for (unsigned i = 0; i < g_nargs && !change; i++)
		refuse_asked(&g_arg[i], best[i]);
	free(best);
	if (!change)
		return;
	size_t named = 0;
	for (unsigned i = 0; i < f->nversions; i++)
		for (unsigned k = 0; k < f->version[i].nsets; k++)
			named += f->version[i].set[k].nmodules;
	struct optf_module *have = malloc(named * sizeof *have);
	char (*hex)[2 * SHA256_DIGEST_LENGTH + 1] = malloc(named * sizeof *hex);
	if (!have || !hex) {
		refuse_all(OPTF_MEMORY, "out of memory");
		free(have);
		free(hex);
		return;
	}
	const unsigned nh = hash_all(f, title, exec_name, mods, n, have, hex);
	const struct optf_version *v = BROKEN(2) ? &f->version[0] : title_options_version(f, have, nh);
	struct game g;
	read_game(title, &g);
	for (unsigned i = 0; BROKEN(7) && !v && i < f->nversions; i++)
		if (f->version[i].ngame && title_options_for(&f->version[i], NULL, g.number))
			v = &f->version[i];
	if (v && !title_options_for(v, NULL, g.number) && !BROKEN(8)) {
		char why[320];
		snprintf(why, sizeof why, "%s: the file's version %u is for other versions of the title: %s",
			 title_options_error_name(OPTF_GAME_VERSION), (unsigned)(v - f->version) + 1, g.says);
		refuse_all(OPTF_GAME_VERSION, why);
	} else if (v) {
		write_options(v, &g, exec_name, mods, n);
	} else {
		not_tested(f, have, nh);
	}
	free(have);
	free(hex);
}

/* text from the command line or the title: it must not make a line of its own */
static void clean(char *s)
{
	for (; *s && !BROKEN(5); s++)
		if ((unsigned char)*s < 0x20 || (unsigned char)*s > 0x7e)
			*s = '?';
}

/* a line for each option given, in the log now and again at the run's end (trap_note) */
static void report(const struct optf_file *f, const char *id)
{
	char *note = NULL;
	size_t n;
	FILE *s = open_memstream(&note, &n);
	for (unsigned i = 0; s && i < g_nargs; i++) {
		struct arg *a = &g_arg[i];
		char given[120];
		const size_t len = strlen(a->given);
		if (len < 80)
			snprintf(given, sizeof given, "%s", a->given);
		else
			snprintf(given, sizeof given, "%.60s... (cut, %zu characters)", a->given, len);
		clean(given);
		clean(a->why);
		fprintf(s, "[option] %s: ", given);
		if (a->why[0])
			fprintf(s, "not applied: %s", a->why);
		else
			fprintf(s, "applied, %u write(s)", a->writes);
		if (f->title)
			fprintf(s, "; %s.json revision %" PRIu32, id, f->revision);
		fputc('\n', s);
	}
	if (!s || fclose(s) || !note) {
		printf("[option] out of memory: no line for each option\n");
		return;
	}
	fputs(note, stdout);
	trap_note(note);        /* kept for the life of the process */
}

/* fd is the launcher's memory file and nothing else: a variable left from another start may name a descriptor this process
 * opened since (its own output under --log), or another memory file it was given. The link /proc/self/fd/<fd> says what a
 * descriptor is: for a memfd "/memfd:<its name> (deleted)" (memfd_create(2), "name"; the kernel's fs/d_path.c simple_dname).
 * fcntl F_GET_SEALS is not enough: EINVAL for a file on a disk and for a pipe, but it succeeds for every file on a tmpfs,
 * a log under /tmp among them, and for every memfd (mm/memfd.c memfd_file_seals_ptr: shmem_file()). */
static bool answer_file(int fd)
{
	static const char want[] = "/memfd:" OPTF_ANSWER_NAME " (deleted)";
	char link[32], is[sizeof want];         /* a longer one is cut, and fills it */
	if (BROKEN(15) || BROKEN(16))
		return fcntl(fd, BROKEN(15) ? F_GETFD : F_GET_SEALS) >= 0;
	snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
	const ssize_t n = readlink(link, is, sizeof is);
	return n == (ssize_t)sizeof want - 1 && !memcmp(is, want, sizeof want - 1);
}

/* the launcher's descriptor, the variable taken away: the title is not to see it. -1: none. Another file is not touched */
static int answer_take(void)
{
	const char *v = getenv(ARIEL_OPTION_FD_ENV);
	char *e, was[24];
	if (!v)
		return -1;
	const long l = strtol(v, &e, 10);
	snprintf(was, sizeof was, "%s", v);
	const bool ok = *v && !*e && l > 2 && l <= 65535 && answer_file((int)l) && !fcntl((int)l, F_SETFD, FD_CLOEXEC);
	unsetenv(ARIEL_OPTION_FD_ENV);
	clean(was);
	if (!ok)
		printf("[option] %s=%s is not the launcher's memory file: the launcher is not told\n", ARIEL_OPTION_FD_ENV, was);
	return ok ? (int)l : -1;
}

/* what became of each option, for the launcher (option_file.h); the descriptor closed */
static void answer(int fd)
{
	if (fd < 0)
		return;
	struct optf_answer *a = g_nargs ? malloc(g_nargs * sizeof *a) : NULL;
	unsigned lines;
	size_t len = 0;
	for (unsigned i = 0; a && i < g_nargs; i++) {
		memcpy(a[i].id, g_arg[i].id, sizeof a[i].id);
		a[i].code = g_arg[i].code;
	}
	char *text = a ? title_options_answer_text(a, g_nargs, &lines, &len) : NULL;
	/* at a place of its own: the launcher's descriptor is the same open file and its place is not ours to move */
	for (size_t at = 0; at < len;) {
		const ssize_t k = pwrite(fd, text + at, len - at, (off_t)at);
		if (k > 0) {
			at += (size_t)k;
		} else if (!k || errno != EINTR) {      /* a text cut short says nothing: the launcher sees it */
			printf("[option] the launcher is not told: %s\n", k ? strerror(errno) : "nothing written");
			break;
		}
	}
	free(text);
	free(a);
	if (!BROKEN(12))
		close(fd);
}

void option_load_apply(const char *files, const char *title, const char *exec_name, struct module *mods, unsigned n)
{
	int fd = answer_take();
	if (!g_nargs) {
		answer(fd);
		return;
	}
	if (BROKEN(14)) {
		answer(fd);
		fd = -1;
	}
	struct optf_file f = { 0 };
	struct optf_error e;
	char id[ARIEL_TITLE_ID_MAX], dir[4096], path[4200], why[400] = "";
	uint8_t *text = NULL;
	size_t size = 0;
	enum optf_code code = OPTF_OK;
	enum mod_stage stage = MOD_COPIED;
	for (unsigned i = 0; i < n; i++)
		stage = mods[i].stage > stage ? mods[i].stage : stage;
	if (!files) {
		/* beside the program: so in the repository. The image does not install the folder yet and `ariel hot`
		 * does not send it (sdk/PROPOSAL-title-speed-options.md, "Step 3 as built") */
		const ssize_t k = readlink("/proc/self/exe", dir, sizeof dir - 1);
		dir[k > 0 ? k : 0] = 0;
		char *slash = strrchr(dir, '/');
		snprintf(slash ? slash : dir, sizeof dir - (size_t)(slash ? slash - dir : 0), "/title-options");
		files = dir;
	}
	if (stage != MOD_COPIED && !BROKEN(4))
		code = OPTF_TOO_LATE, snprintf(why, sizeof why, "the title's modules are already %s", stage == MOD_LINKED ? "relocated" : "protected");
	else if (ariel_title_id_dir(title, id) || !strcmp(id, ARIEL_TITLE_ID_UNKNOWN))
		code = OPTF_TITLE_ID, snprintf(why, sizeof why, "the title's folder gives no title id");
	else if (!title_options_id_ok(id) && !BROKEN(5))
		code = OPTF_TITLE_ID, snprintf(why, sizeof why, "\"%s\" is not a title id (four letters, five digits)", id);
	else if (snprintf(path, sizeof path, "%s/%s.json", files, id) >= (int)sizeof path)
		code = OPTF_FILE_READ, snprintf(why, sizeof why, "the option files' folder has too long a name");
	else if (!(text = slurp(path, OPTF_MAX_FILE, &size)) && errno == EFBIG)
		code = OPTF_SIZE, snprintf(why, sizeof why, "the option file of %s is refused: %s: more than %u bytes", id,
			 title_options_error_name(OPTF_SIZE), OPTF_MAX_FILE);
	else if (!text)
		code = errno == ENOENT ? OPTF_NO_FILE : OPTF_FILE_READ,
		snprintf(why, sizeof why, code == OPTF_NO_FILE ? "there is no option file for %s" : "the option file of %s cannot be read", id);
	else if (title_options_parse(&f, (const char *)text, size, id, &e))
		code = e.code, snprintf(why, sizeof why, "the option file of %s is refused: %s: %s", id, title_options_error_name(e.code), e.where);
	for (unsigned i = 0; i < g_nargs; i++) {
		if (!g_arg[i].value)
			refuse(&g_arg[i], OPTF_ID, "it is not <option id>=<value>");
		else if (why[0])
			refuse(&g_arg[i], BROKEN(13) ? OPTF_OK : code, "%s", why);
	}
	if (!why[0])
		apply(&f, title, exec_name, mods, n);
	report(&f, id);
	answer(fd);
	for (unsigned i = 0; i < g_nargs; i++)
		g_arg[i].o = NULL;      /* the file's text goes */
	title_options_free(&f);
	free(text);
}
