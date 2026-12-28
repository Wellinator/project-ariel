/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - which entry of a title's option file is for the title on the disk, found off the menu thread
 * (slow_io.h), and the stored choices brought to it. Header-only, CPU only; used by launcher.c and
 * shell/title_tune_test.c. The rows and rules: launcher/title_tune.h.
 *
 * Asked (title_tune_ask) when the library is read, when a title's page opens and when a title starts; looked at one
 * title at a time by title_tune_turn, once a turn. A job reads <files>/<title id>.json. Without one that is all: no
 * file of the title is touched. With one it takes the SHA-256 of every module the file names and picks the entry as
 * the runtime does (system/loader/option_load.c), which hashes again at the start and has the last word: what is found
 * here decides what is shown, never what is written into a title.
 *
 * The hashes are kept by path, size, mtime and ctime in "ariel-title-hashes" beside the choices' file, on the console's
 * storage: a title's own disk may be read only or belong to another system. One line "<sha256> <size> <mtime ns>
 * <ctime ns> <path>" for each module; a changed or replaced file has another time or size and is hashed again when
 * next asked for. ctime catches a copy that kept its old mtime, on a file system that has one. The menu thread owns the list: a
 * job gets a copy of its title's lines and gives new ones back, so there is no lock.
 *
 * A storage that does not answer, a title whose files are gone, or a file that changes under the read: the state stays as it
 * was (TUNE_LOOKING the first time) and it is tried again every TUNE_AGAIN_NS. While a title is open only its own look may
 * start; over one with no id (a titles.conf program, a library title without one) none does.
 *
 * What became of the options at a start is read here too (title_tune_answer_fd, title_tune_turn): a memory file, so no
 * drive is waited for; a look at its size once a turn until it is whole, and a last one when the title has ended.
 */
#ifndef ARIEL_LAUNCHER_TITLE_TUNE_LOOK_H
#define ARIEL_LAUNCHER_TITLE_TUNE_LOOK_H

#include <fcntl.h>
#include <inttypes.h>
#include <openssl/evp.h>
#include <sys/mman.h>
#ifndef MFD_CLOEXEC
#include <linux/memfd.h>        /* without _GNU_SOURCE */
#include <sys/syscall.h>
#endif
#include "slow_io.h"
#include "title_tune.h"
#include "../../system/libs/title_id_rule.h"

#define TUNE_HASHES     "ariel-title-hashes"
#define TUNE_HASHES_MAX (1u << 20)              /* its text at most: a guard, some thousand modules */
#define TUNE_AGAIN_NS   5000000000ull
#define TUNE_PART       (1u << 20)              /* read at once; the job may end between two */

struct tune_job {
	struct slow_job j;
	char id[TUNE_ID], dir[512], files[4096];
	struct tune_hash *hash;         /* what was known of its modules, then what was made too */
	unsigned nhash, nmade, nkept;
	uint64_t bytes;
	/* what it found */
	enum tune_state state;
	bool again;                     /* nothing: to be looked at later */
	struct tune_stat file;
	char version[TUNE_SHA], is[TUNE_IS];
	struct tune_data *d;            /* TUNE_KNOWN */
	unsigned revision;
	double ms;
	char why[400];
};
struct tune_look { struct slow_io *io; struct slow_task task; };

static inline void tune_data_free(struct tune_data *d)
{
	if (!d)
		return;
	title_options_free(&d->f);
	free(d->of);
	free(d->row);
	free(d);
}
static inline void tune_gone_free(struct title_tune *t)
{
	for (struct tune_data *d = t->gone, *next; d; d = next) {
		next = d->next;
		tune_data_free(d);
	}
	t->gone = NULL;
}
static inline void tune_hashes_free(struct tune_hash *h, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		free(h[i].path);
	free(h);
}
static inline void tune_job_drop(struct slow_job *j)
{
	struct tune_job *p = (struct tune_job *)j;
	tune_data_free(p->d);
	tune_hashes_free(p->hash, p->nhash);
	free(p);
}

/* ---- the job's side ---- */

static inline struct tune_stat tune_stat_of(const struct stat *s)
{
	return (struct tune_stat){ s->st_size, s->st_mtim.tv_sec * 1000000000ll + s->st_mtim.tv_nsec,
	                           s->st_ctim.tv_sec * 1000000000ll + s->st_ctim.tv_nsec };
}
static inline bool tune_stat_same(const struct tune_stat *a, const struct tune_stat *b)
{
	return a->size == b->size && (TUNE_BROKEN(3) || (a->mtime == b->mtime && a->ctime == b->ctime));
}

/* A small regular file whole, with a NUL; NULL and errno. */
static inline char *tune_slurp(const char *path, size_t max, size_t *n, struct tune_stat *st)
{
	struct stat s;
	char *b = NULL;
	size_t got = 0;
	const int fd = slow_at(path) ? open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK) : -1;
	if (fd < 0)
		return NULL;
	int e = fstat(fd, &s) ? errno : !S_ISREG(s.st_mode) ? EINVAL : (uint64_t)s.st_size > max ? EFBIG : 0;
	if (!e && !(b = malloc((size_t)s.st_size + 1)))
		e = ENOMEM;
	while (!e && got < (size_t)s.st_size) {
		const ssize_t r = read(fd, b + got, (size_t)s.st_size - got);
		if (r > 0)
			got += (size_t)r;
		else if (!r || errno != EINTR)
			e = r ? errno : EIO;
	}
	close(fd);
	if (e) {
		free(b);
		errno = e;
		return NULL;
	}
	b[got] = 0;
	*n = got;
	if (st)
		*st = tune_stat_of(&s);
	return b;
}

static inline void tune_hex(const unsigned char md[32], char out[TUNE_SHA])
{
	for (int i = 0; i < 32; i++)
		snprintf(out + 2 * i, 3, "%02x", md[i]);
}

/* A module's SHA-256, a kept one or made now. 1: in *sha; 0: there is no such file; -1: not known now. */
static inline int tune_hash_of(struct tune_job *p, const char *path, const char **sha)
{
	struct stat s, s2;
	unsigned char md[EVP_MAX_MD_SIZE];
	if (!slow_at(path))
		return -1;
	const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0 || fstat(fd, &s)) {
		const int e = errno;
		if (fd >= 0)
			close(fd);
		return slow_failed(e) || !slow_absent(e) ? -1 : 0;
	}
	if (!S_ISREG(s.st_mode)) {
		close(fd);
		return 0;
	}
	const struct tune_stat st = tune_stat_of(&s);
	struct tune_hash *h = NULL;
	for (unsigned i = 0; i < p->nhash; i++)
		if (!strcmp(p->hash[i].path, path))
			h = &p->hash[i];
	if (h && tune_stat_same(&h->st, &st) && !TUNE_BROKEN(4)) {
		close(fd);
		p->nkept++;
		*sha = h->sha;
		return 1;
	}
	unsigned char *part = malloc(TUNE_PART);
	EVP_MD_CTX *c = EVP_MD_CTX_new();
	bool ok = part && c && EVP_DigestInit_ex(c, EVP_sha256(), NULL);
	int64_t got = 0;
	for (ssize_t r = 1; ok && r;) {
		ok = slow_at(path);
		r = ok ? read(fd, part, TUNE_PART) : 0;
		if (r < 0 && errno == EINTR)
			continue;
		if (r < 0)
			slow_failed(errno);
		ok = ok && r >= 0 && EVP_DigestUpdate(c, part, (size_t)r);
		got += r > 0 ? r : 0;
	}
	/* a file that is being written: not this one's hash */
	if (ok) {
		ok = !fstat(fd, &s2) && got == st.size && EVP_DigestFinal_ex(c, md, NULL);
		const struct tune_stat st2 = tune_stat_of(&s2);
		ok = ok && (!memcmp(&st, &st2, sizeof st) || TUNE_BROKEN(20));
	}
	EVP_MD_CTX_free(c);
	free(part);
	close(fd);
	if (!ok)
		return -1;
	if (!h) {
		struct tune_hash *t = realloc(p->hash, (p->nhash + 1) * sizeof *t);
		if (!t)
			return -1;
		p->hash = t;
		h = &t[p->nhash];
		if (!(h->path = strdup(path)))
			return -1;
		p->nhash++;
	}
	h->st = st;
	tune_hex(md, h->sha);
	p->nmade++;
	p->bytes += (uint64_t)got;
	*sha = h->sha;
	return 1;
}

/* param.json's contentVersion for the file's "game", as option_load.c read_game has it (option_file.h
 * title_options_param). A file that cannot be read has none, as there, unless its drive failed. false: not known now. */
static inline bool tune_game(const char *dir, uint32_t *game)
{
	char path[600], why[128];
	size_t n = 0;
	*game = OPTF_NO_GAME;
	snprintf(path, sizeof path, "%s/sce_sys/param.json", dir);
	errno = 0;
	char *text = tune_slurp(path, ARIEL_PARAM_JSON_MAX - 1, &n, NULL);
	if (!text)
		return slow_absent(errno) || errno == EFBIG || errno == EINVAL;
	*game = title_options_param(text, n, why, sizeof why);
	free(text);
	return true;
}

/* Every module the file names, hashed once each; the entry they are, or NULL, and this version's own text: a SHA-256
 * of the modules' names and hashes and the contentVersion; and the title itself (tune_title.is). false: not known now. */
static inline bool tune_version_of(struct tune_job *p, const struct optf_file *f, uint32_t game,
                                   const struct optf_version **v)
{
	size_t named = 0;
	unsigned n = 0;
	*v = NULL;
	for (unsigned i = 0; i < f->nversions; i++)
		for (unsigned k = 0; k < f->version[i].nsets; k++)
			named += f->version[i].set[k].nmodules;
	struct optf_module *name = malloc(named * sizeof *name), *have = malloc(named * sizeof *have);
	char (*hex)[TUNE_SHA] = malloc(named * sizeof *hex);
	EVP_MD_CTX *c = EVP_MD_CTX_new();
	bool ok = name && have && hex && c && EVP_DigestInit_ex(c, EVP_sha256(), NULL);
	size_t il = 0;
	if (TUNE_BROKEN(24))
		game = OPTF_NO_GAME;
	if (game == OPTF_NO_GAME)
		il = (size_t)snprintf(p->is, sizeof p->is, "-");
	else
		il = (size_t)snprintf(p->is, sizeof p->is, "%" PRIu32, game);
	unsigned mods = 0;
	if (ok) {
		named = 0;
		for (unsigned i = 0; i < f->nversions; i++)
			for (unsigned k = 0; k < f->version[i].nsets; k++)
				for (unsigned j = 0; j < f->version[i].set[k].nmodules; j++)
					name[named++].name = f->version[i].set[k].module[j].name;
		title_options_sort(name, (unsigned)named);
	}
	for (size_t i = 0; ok && i < named; i++) {
		char path[512 + OPTF_MAX_PATH + 2];
		const char *sha = NULL;
		if (i && !strcmp(name[i - 1].name, name[i].name))
			continue;
		snprintf(path, sizeof path, "%s/%s", p->dir, name[i].name);
		const int r = tune_hash_of(p, path, &sha);
		ok = r >= 0;
		if (r > 0) {
			memcpy(hex[n], sha, TUNE_SHA);
			have[n] = (struct optf_module){ name[i].name, hex[n] };
			n++;
		}
		unsigned char nmd[EVP_MAX_MD_SIZE];
		char nhex[TUNE_SHA];
		if (ok && mods++ < TUNE_IS_MODS && (ok = EVP_Digest(name[i].name, strlen(name[i].name), nmd, NULL, EVP_sha256(), NULL))) {
			tune_hex(nmd, nhex);
			il += (size_t)snprintf(p->is + il, sizeof p->is - il, ",%.16s:%.32s", nhex, r > 0 ? sha : "-");
		}
		ok = ok && EVP_DigestUpdate(c, name[i].name, strlen(name[i].name) + 1) &&
		     EVP_DigestUpdate(c, r > 0 ? sha : "", r > 0 ? TUNE_SHA : 1);
	}
	unsigned char md[EVP_MAX_MD_SIZE];
	ok = ok && n;           /* none there: the title is gone, its drive removed; no version of it */
	ok = ok && EVP_DigestUpdate(c, &game, sizeof game) && EVP_DigestFinal_ex(c, md, NULL);
	if (ok) {
		tune_hex(md, p->version);
		*v = TUNE_BROKEN(5) ? &f->version[0] : title_options_version(f, have, n);
		if (*v && !title_options_for(*v, NULL, game) && !TUNE_BROKEN(12))
			*v = NULL;
	}
	EVP_MD_CTX_free(c);
	free(name);
	free(have);
	free(hex);
	return ok;
}

static inline void tune_job_run(struct slow_job *j)
{
	struct tune_job *p = (struct tune_job *)j;
	const uint64_t t0 = slow_now();
	char path[4200];
	struct optf_error e;
	size_t n = 0;
	p->state = TUNE_NONE;
	snprintf(path, sizeof path, "%s/%s.json", p->files, p->id);
	char *text = tune_slurp(path, OPTF_MAX_FILE, &n, &p->file);
	slow_off();
	if (!text) {
		if (errno != ENOENT && errno != ENOTDIR)
			snprintf(p->why, sizeof p->why, "its option file is not read: %s", strerror(errno));
		return;
	}
	struct tune_data *d = calloc(1, sizeof *d);
	if (!d || title_options_parse(&d->f, text, n, p->id, &e)) {
		snprintf(p->why, sizeof p->why, "its option file is refused: %s: %.250s",
		         d ? title_options_error_name(e.code) : "memory", d ? e.where : "");
		free(text);
		free(d);
		return;
	}
	free(text);
	p->d = d;
	p->revision = d->f.revision;
	/* the launcher makes no write: most of a large file's memory */
	for (unsigned i = 0; i < d->f.nversions; i++)
		for (unsigned k = 0; k < d->f.version[i].noptions; k++) {
			struct optf_option *o = &d->f.version[i].option[k];
			free(o->write);
			o->write = NULL;
			o->nwrites = 0;
		}
	p->again = !tune_game(p->dir, &d->game) || !tune_version_of(p, &d->f, d->game, &d->v);
	slow_off();
	p->state = d->v ? TUNE_KNOWN : TUNE_OTHER;
	for (unsigned i = 0; d->v && i < d->v->noptions; i++)
		d->nrows += TUNE_BROKEN(12) || title_options_for(d->v, &d->v->option[i], d->game);
	if (d->v && !d->nrows)
		p->state = TUNE_OTHER;
	if (p->state == TUNE_KNOWN) {
		d->of = malloc(d->v->noptions * sizeof *d->of);
		d->row = calloc(d->nrows, sizeof *d->row);
		p->again |= !d->of || !d->row;
		unsigned r = 0;
		for (unsigned i = 0; !p->again && i < d->v->noptions; i++) {
			const struct optf_option *o = &d->v->option[i];
			const bool in = TUNE_BROKEN(12) || title_options_for(d->v, o, d->game);
			d->of[i] = in ? (int)r : -1;
			if (in)
				d->row[r++] = (struct tune_row){ .o = o, .def = (uint16_t)tune_index(o, o->def) };
		}
	}
	p->ms = (double)(slow_now() - t0) / 1e6;
}

/* ---- the hashes' file ---- */

static inline void tune_hash_put(struct title_tune *t, const struct tune_hash *h)
{
	for (unsigned i = 0; i < t->nhash; i++)
		if (!strcmp(t->hash[i].path, h->path)) {        /* to the end: the oldest go first (tune_hashes_save) */
			struct tune_hash x = t->hash[i];
			x.st = h->st;
			memcpy(x.sha, h->sha, sizeof x.sha);
			memmove(&t->hash[i], &t->hash[i + 1], (t->nhash - i - 1) * sizeof x);
			t->hash[t->nhash - 1] = x;
			return;
		}
	struct tune_hash *l = realloc(t->hash, (t->nhash + 1) * sizeof *l);
	if (!l)
		return;
	t->hash = l;
	l[t->nhash] = *h;
	if ((l[t->nhash].path = strdup(h->path)))
		t->nhash++;
}

static inline void tune_hashes_load(struct title_tune *t)
{
	size_t n = 0;
	char *text = t->hashes[0] ? tune_slurp(t->hashes, TUNE_HASHES_MAX, &n, NULL) : NULL;
	for (char *l = text, *next; l && *l; l = next) {
		char *nl = strchr(l, '\n');
		next = nl ? nl + 1 : l + strlen(l);
		struct tune_hash h;
		int at = 0;
		if (!nl)                /* cut */
			break;
		*nl = 0;
		if (sscanf(l, "%64[0-9a-f] %" SCNd64 " %" SCNd64 " %" SCNd64 " %n", h.sha, &h.st.size, &h.st.mtime, &h.st.ctime,
		           &at) != 4 || !at || strlen(h.sha) != 64 || l[at] != '/' )
			continue;
		h.path = l + at;
		tune_hash_put(t, &h);
	}
	free(text);
}

static inline void tune_hashes_save(struct title_tune *t)
{
	char note[4400], line[TUNE_SHA + 80];
	size_t size = 0;
	if (!t->hashes[0])
		return;
	unsigned from = t->nhash;
	while (from && size + strlen(t->hash[from - 1].path) + sizeof line < TUNE_HASHES_MAX)
		size += strlen(t->hash[--from].path) + sizeof line;
	struct topts_buf b = { 0 };
	for (unsigned i = from; i < t->nhash; i++) {
		const struct tune_hash *h = &t->hash[i];
		if (h->path[0] != '/' || strchr(h->path, '\n'))
			continue;
		const int k = snprintf(line, sizeof line, "%s %" PRId64 " %" PRId64 " %" PRId64 " ", h->sha, h->st.size, h->st.mtime,
		                       h->st.ctime);
		topts_put(&b, line, (size_t)k);
		topts_put(&b, h->path, strlen(h->path));
		topts_put(&b, "\n", 1);
	}
	if (b.failed || topts_write(t->o, t->hashes, b.p, b.n, note, sizeof note))
		printf("[options] the titles' hashes not kept: %s\n", b.failed ? "out of memory" : note);
	free(b.p);
}

/* ---- the menu thread's side ---- */

/* o: loaded. program: what runs a library title (titles.conf "game =", the first word is used): its option files are in
 * title-options/ beside it, as the runtime finds them (option_load.c, /proc/self/exe). The one place that says so. */
static inline void title_tune_open(struct title_tune *t, struct title_opts *o, const char *program)
{
	char p[4096], real[PATH_MAX];
	memset(t, 0, sizeof *t);
	t->o = o;
	program += strspn(program, " ");
	snprintf(p, sizeof p, "%.*s", (int)strcspn(program, " "), program);
	if (p[0] && realpath(p, real)) {
		*strrchr(real, '/') = 0;
		snprintf(t->files, sizeof t->files, "%.4000s/title-options", real);
	}
	if (o->disk) {
		snprintf(t->hashes, sizeof t->hashes, "%s", o->path);
		char *s = strrchr(t->hashes, '/');
		snprintf(s + 1, sizeof t->hashes - (size_t)(s + 1 - t->hashes), TUNE_HASHES);
	}
	tune_hashes_load(t);
}

/* Library title id, its folder dir, is to be looked at (again): soon, never here. What was known stays meanwhile, unless
 * dir is another folder: then there is no row until it is looked at, the last start's answer is forgotten, and the texts of
 * the rows there were are freed at the next turn, not before. */
static inline void title_tune_ask(struct title_tune *t, const char *id, const char *dir)
{
	if (!t->files[0] || !id || !dir || !title_options_id_ok(id))
		return;
	struct tune_title *e = tune_find(t, id);
	if (!e) {
		e = realloc(t->at, (t->n + 1) * sizeof *e);
		if (!e)
			return;
		t->at = e;
		e = &t->at[t->n++];
		memset(e, 0, sizeof *e);
		snprintf(e->id, sizeof e->id, "%s", id);
	}
	if (strcmp(e->dir, dir)) {
		snprintf(e->dir, sizeof e->dir, "%s", dir);
		tune_answer_forget(e);
		if (e->d) {
			e->d->next = t->gone;
			t->gone = e->d;
		}
		if (TUNE_BROKEN(16))
			tune_gone_free(t);
		e->d = NULL;
		e->version[0] = e->is[0] = 0;
		e->state = TUNE_LOOKING;
		t->gen++;
	}
	e->want = true;
	e->again = 0;
}

/* The option and the value of a stored line in this version of the title: the row, or -1 (none: the line is not this
 * version's). *k: the value; *kept: it is still one of the option's. */
static inline int tune_line_row(const struct tune_data *d, const struct tune_line *l, unsigned *k, bool *kept)
{
	uint32_t pick;
	const struct optf_option *o = title_options_option(d->v, l->opt);
	const int r = o && !(TUNE_BROKEN(2) && strcmp(o->id, l->opt)) ? d->of[o - d->v->option] : -1;
	if (r < 0)
		return -1;
	*kept = !title_options_pick(o, l->val, &pick);
	*k = tune_index(o, pick);
	return r;
}

/* The stored choices into e's rows, and the file brought to this version: an option or a choice with a new name is
 * written with it, one line for each option, none for a default or for a value that is gone (said in the log). A line
 * for an option this version does not have stays: it may be another version's. true: the text changed. */
static inline bool tune_stored(struct title_tune *t, struct tune_title *e)
{
	struct tune_data *d = e->d;
	struct topts_buf b = { 0 };
	const char *a, *z;
	struct tune_line l;
	unsigned k;
	bool kept, same = true;
	uint8_t *seen = calloc(d->nrows, 1);    /* 1 by an old name, 2 by its name, 4 written */
	for (unsigned i = 0; i < d->nrows; i++)
		d->row[i].stored = d->row[i].def;
	if (!seen)
		return false;
	for (size_t at = 0; topts_line(t->o, &at, &a, &z);) {
		const int r = tune_choice(a, z, e->id, &l) ? tune_line_row(d, &l, &k, &kept) : -1;
		if (r < 0)
			continue;
		const uint8_t by = strcmp(l.opt, d->row[r].o->id) ? 1 : 2;
		if (!kept)
			printf("[options] %s: %s: the stored \"%s\" is no longer a value of it: back to the default\n", e->id,
			       d->row[r].o->id, l.val);
		else if (by == 1)
			printf("[options] %s: \"%s\" is \"%s\" now\n", e->id, l.opt, d->row[r].o->id);
		if (by >= seen[r]) {
			seen[r] = by;
			d->row[r].stored = (uint16_t)k;
		}
	}
	for (size_t at = 0; topts_line(t->o, &at, &a, &z);) {
		const int r = tune_choice(a, z, e->id, &l) ? tune_line_row(d, &l, &k, &kept) : -1;
		if (r < 0) {
			if (!TUNE_BROKEN(7))
				topts_put(&b, a, (size_t)(z + 1 - a));
			continue;
		}
		char v[OPTF_MAX_ID + 1], line[TUNE_ID + 2 * OPTF_MAX_ID + 8];
		const struct tune_row *w = &d->row[r];
		if (TUNE_BROKEN(8) && !kept) {
			topts_put(&b, a, (size_t)(z + 1 - a));
			continue;
		}
		const bool put = !(seen[r] & 4) && w->stored != w->def;
		const int n = put ? snprintf(line, sizeof line, "%s %s %s\n", e->id, w->o->id, tune_stored_text(w->o, w->stored, v)) : 0;
		seen[r] |= 4;
		same &= put && n == (int)(z + 1 - a) && !memcmp(line, a, (size_t)n);
		topts_put(&b, line, (size_t)n);
	}
	free(seen);
	if (same && !TUNE_BROKEN(7)) {
		free(b.p);
		return false;
	}
	return topts_adopt(t->o, &b);
}

/* A start's word "<id>=<value>" in its two parts. */
static inline void tune_word_line(const char *s, struct tune_line *l)
{
	const char *eq = strchr(s, '=');
	snprintf(l->opt, sizeof l->opt, "%.*s", (int)(eq - s), s);
	snprintf(l->val, sizeof l->val, "%s", eq + 1);
}

/* What the open title was started with, by this version's rows. */
static inline void tune_run_rows(const struct title_tune *t, struct tune_data *d)
{
	for (unsigned i = 0; i < d->nrows; i++)
		d->row[i].run = d->row[i].def;
	for (unsigned i = 1; i < t->run.nword; i += 2) {
		struct tune_line l;
		unsigned k;
		bool kept;
		tune_word_line(t->run.word[i], &l);
		const int r = tune_line_row(d, &l, &k, &kept);
		if (r >= 0)
			d->row[r].run = (uint16_t)k;
	}
}

/* ---- the answer to a start ---- */

/* A memory file for what becomes of the options of the start that title_tune_start made: its number for title_run.option_fd,
 * -1 for none (nothing asked for, or no file: every "last" stays unknown). It is this header's: the caller closes nothing. */
static inline int title_tune_answer_fd(struct title_tune *t)
{
	tune_answer_close(t);
	if (!t->run.nword)
		return -1;
	const unsigned n = t->run.nword / 2;
	struct tune_line *tried = calloc(n, sizeof *tried);
#ifdef _GNU_SOURCE
	const int fd = tried ? memfd_create(OPTF_ANSWER_NAME, MFD_CLOEXEC) : -1;
#else
	const int fd = tried ? (int)syscall(SYS_memfd_create, OPTF_ANSWER_NAME, MFD_CLOEXEC) : -1;
#endif
	if (fd < 0) {
		printf("[options] %s: no file for what becomes of its patches: %s\n", t->run.id, strerror(errno));
		free(tried);
		return -1;
	}
	for (unsigned i = 0; i < n; i++)
		tune_word_line(t->run.word[2 * i + 1], &tried[i]);
	t->answer.on = true;
	t->answer.fd = fd;
	t->answer.n = n;
	t->answer.tried = tried;
	snprintf(t->answer.id, sizeof t->answer.id, "%s", t->run.id);
	return fd;
}

/* The value that line i of e's answer is about, as it was asked for; NULL: its id was not. The runtime answers in the order
 * asked, so line i is looked at first. */
static inline const char *tune_tried(const struct tune_title *e, unsigned i)
{
	for (unsigned k = 0; k < e->nanswer; k++) {
		const struct tune_line *l = &e->tried[(i + k) % e->nanswer];
		if (!strcmp(l->opt, e->answer[i].id) || TUNE_BROKEN(43))
			return l->val;
	}
	return NULL;
}
/* 1 + the index of that value among o's now, by its id now or before or its number; 0: o has none such. */
static inline uint16_t tune_tried_index(const struct optf_option *o, const char *val)
{
	uint32_t pick;
	if (!val || (title_options_pick(o, val, &pick) && !TUNE_BROKEN(38)))
		return 0;
	return (uint16_t)(1 + tune_index(o, pick));
}

/* e's answer into its rows, by an option's id now or before. Of two for one row the refusal counts, with its value. An option asked for at
 * its default had nothing to change: unknown, as one that was not asked for. */
static inline void tune_answer_rows(struct tune_title *e)
{
	struct tune_data *d = e->d;
	for (unsigned i = 0; d && i < e->nanswer; i++) {
		const struct optf_option *o = title_options_option(d->v, e->answer[i].id);
		const int r = o ? d->of[o - d->v->option] : -1;
		const uint16_t told = (uint16_t)(1 + e->answer[i].code);
		if (r >= 0 && e->answer[i].code != OPTF_IS_DEFAULT && (TUNE_BROKEN(32) ? !d->row[r].told || told < d->row[r].told : told > d->row[r].told)) {
			d->row[r].told = told;
			if (!TUNE_BROKEN(39) || !d->row[r].tried)
				d->row[r].tried = tune_tried_index(o, tune_tried(e, i));
		} else if (r >= 0 && TUNE_BROKEN(42)) {
			d->row[r].tried = tune_tried_index(o, tune_tried(e, i));
		}
	}
}

/* The answer, once it is whole. The title has ended: what is there now is all there will be. */
static inline void tune_answer_turn(struct title_tune *t)
{
	struct stat s;
	const bool over = !t->run.open || TUNE_BROKEN(29);
	const unsigned n = t->answer.n;
	if (!t->answer.on)
		return;
	if (fstat(t->answer.fd, &s) || (s.st_size == t->answer.size && !over))
		return;
	t->answer.size = s.st_size;
	const size_t size = s.st_size > 0 && (uint64_t)s.st_size <= ((uint64_t)n + 1) * OPTF_ANSWER_LINE ? (size_t)s.st_size : 0;
	char *text = size ? malloc(size) : NULL;
	struct optf_answer *a = calloc(n, sizeof *a);
	const bool got = text && a && pread(t->answer.fd, text, size, 0) == (ssize_t)size;
	const bool whole = (got && title_options_answer_read(text, size, a, n)) || (a && got && TUNE_BROKEN(27));
	free(text);
	if (!whole && !over) {
		free(a);
		return;
	}
	struct tune_title *e = whole ? tune_find(t, t->answer.id) : NULL;
	if (e) {
		tune_answer_forget(e);
		e->answer = a;
		e->nanswer = n;
		e->tried = t->answer.tried;
		t->answer.tried = NULL;
		a = NULL;
		tune_answer_rows(e);
		unsigned off = 0;
		for (unsigned i = 0; i < n; i++)
			off += e->answer[i].code != OPTF_OK;
		printf("[options] %s: the runtime applied %u of %u patch(es)\n", e->id, n - off, n);
		t->gen++;
	} else if (!whole) {
		printf("[options] %s: the runtime did not say what became of its patches\n", t->answer.id);
	}
	fflush(stdout);
	free(a);
	tune_answer_close(t);
}

static inline void tune_adopt(struct title_tune *t, struct tune_job *p, uint64_t now)
{
	struct tune_title *e = tune_find(t, p->id);
	if (p->nmade) {         /* true of the file whatever became of the look */
		for (unsigned i = 0; i < p->nhash; i++)
			tune_hash_put(t, &p->hash[i]);
		tune_hashes_save(t);
	}
	if (!e || (strcmp(e->dir, p->dir) && !TUNE_BROKEN(19)))
		return;
	if (p->again || p->j.refused) {
		e->want = true;
		e->again = now + TUNE_AGAIN_NS;
		return;
	}
	if (p->state != TUNE_NONE && e->state == p->state && (tune_stat_same(&e->file, &p->file) || TUNE_BROKEN(23)) && !strcmp(e->version, p->version))
		return;                 /* nothing changed */
	if (p->why[0])
		printf("[options] %s: %s\n", e->id, p->why);
	if (p->state == TUNE_NONE && e->state == TUNE_NONE)
		return;
	for (unsigned i = 0; TUNE_BROKEN(39) && e->d && p->d && i < e->d->nrows && i < p->d->nrows; i++)
		p->d->row[i].tried = e->d->row[i].tried;
	tune_data_free(e->d);
	e->d = NULL;
	e->state = p->state;
	e->file = p->file;
	memcpy(e->version, p->version, sizeof e->version);
	memcpy(e->is, p->is, sizeof e->is);
	e->choices = false;
	bool save = false;
	if (p->state == TUNE_KNOWN) {
		e->d = p->d;
		p->d = NULL;
		save = tune_stored(t, e);
		save |= tune_applies(t, e);
		tune_answer_rows(e);
		if (!strcmp(t->run.id, e->id))
			tune_run_rows(t, e->d);
	} else if (p->state == TUNE_OTHER) {
		const char *a, *z;
		struct tune_line l;
		for (size_t at = 0; !e->choices && topts_line(t->o, &at, &a, &z);)
			e->choices = tune_choice(a, z, e->id, &l);
	}
	if (p->state != TUNE_NONE) {
		size_t vl = 0;
		const char *v = topts_value(t->o, e->id, TUNE_TOLD, &vl);       /* told of another version: forgotten */
		if (v && tune_differs(v, vl, e->is) == 1 && !TUNE_BROKEN(10))
			save |= topts_set(t->o, e->id, TUNE_TOLD, NULL);
		printf("[options] %s: %s%u patch(es) (revision %u); %u module(s) hashed, %" PRIu64 " bytes, %u known, %.1f ms\n", e->id,
		       e->d ? "" : "not for this version of the title, ", e->d ? e->d->nrows : 0, p->revision, p->nmade, p->bytes,
		       p->nkept, p->ms);
	}
	if (save) {
		char note[4400];
		const int rc = title_opts_save(t->o, note, sizeof note);
		printf("[options] %s: the stored choices brought up to date%s%s\n", e->id, rc ? ", not saved: " : "", rc ? note : "");
	}
	fflush(stdout);
	t->gen++;
}

/* Once a turn of the menu's loop and of the open title's: a finished look taken, the next one started; the choices that
 * rest saved; the answer to a start read. */
static inline void title_tune_turn(struct title_tune *t, struct tune_look *l, uint64_t now)
{
	tune_gone_free(t);
	tune_answer_turn(t);
	if (t->touched)
		t->rest = now + TUNE_REST_NS;
	t->touched = false;
	if (t->o->pending && now >= t->rest)
		title_tune_flush(t);
	struct tune_job *p = (struct tune_job *)slow_take(&l->task);
	if (p) {
		slow_ask_all(l->io, p->j.failed);
		tune_adopt(t, p, now);
		tune_job_drop(&p->j);
	}
	if (slow_lost(&l->task) && !TUNE_BROKEN(22))    /* its storage stopped answering: looked at again later */
		for (unsigned i = 0; i < t->n; i++)
			if (t->at[i].state == TUNE_LOOKING && !t->at[i].want) {
				t->at[i].want = true;
				t->at[i].again = now + TUNE_AGAIN_NS;
			}
	if (l->task.j)
		return;
	for (unsigned i = 0; i < t->n; i++) {
		struct tune_title *e = &t->at[i];
		if (!e->want || now < e->again || ((TUNE_BROKEN(17) ? t->run.id[0] != 0 : t->run.open) && strcmp(t->run.id, e->id)))
			continue;
		if (!(p = calloc(1, sizeof *p)))
			return;
		e->want = false;
		p->j.run = tune_job_run;
		p->j.drop = tune_job_drop;
		snprintf(p->id, sizeof p->id, "%s", e->id);
		snprintf(p->dir, sizeof p->dir, "%s", e->dir);
		snprintf(p->files, sizeof p->files, "%s", t->files);
		const size_t dl = strlen(e->dir);
		for (unsigned k = 0; k < t->nhash; k++) {
			struct tune_hash *h;
			if (strncmp(t->hash[k].path, e->dir, dl) || t->hash[k].path[dl] != '/' ||
			    !(h = realloc(p->hash, (p->nhash + 1) * sizeof *h)))
				continue;
			p->hash = h;
			h[p->nhash] = t->hash[k];
			if ((h[p->nhash].path = strdup(t->hash[k].path)))
				p->nhash++;
		}
		if (TUNE_BROKEN(11)) {          /* on the menu thread */
			p->j.set = &l->io->set;
			tune_job_run(&p->j);
			tune_adopt(t, p, now);
			tune_job_drop(&p->j);
			return;
		}
		if (!slow_start(l->io, &l->task, &p->j)) {
			e->want = true;
			e->again = now + TUNE_AGAIN_NS;
		}
		return;
	}
}

#endif /* ARIEL_LAUNCHER_TITLE_TUNE_LOOK_H */
