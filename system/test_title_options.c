// SPDX-License-Identifier: MIT
/*
 * Project Ariel - loader/option_file.c on the CPU, driven by tools/title_options_test.py: reads option files and
 * prints what it makes of them, for the script to compare with tools/title_options.py and with the
 * bytes written by hand in its cases. Built again with TITLE_OPTIONS_MUTATION 1 to 21 as its controls.
 *
 *   test_title_options LIST     LIST: one case per line, "<file.json>[ <questions>]"
 * For each case "== <file>", then "refused <name>", or "ok ..." and a line per option and pick with its
 * writes. The questions, one per line:
 *   hash <module> <sha256>              a module the title has
 *   range <module> <at> <size> <wx->    a segment's file bytes
 *   closed <module> <at> <size> <why>   bytes no option may write; why: late-module, relocation, loader-table
 *   image <module> <path>               the segments of a module file, by loader/image.c
 *   game <contentVersion>               the title's version; without the line it has none
 *   use <option> <choice>               a stored choice
 *   raw <option> <pick>                 a pick as a number
 *   go                                  the version, each choice, each option left out, the writes
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "image.h"
#include "option_file.h"

/* room for one more in a list that grows */
#define ROOM(list, n) do { \
	if (!((n) & ((n) - 1)) && !((list) = realloc((list), ((n) ? 2 * (size_t)(n) : 1) * sizeof *(list)))) \
		exit(2); \
} while (0)

static char *slurp(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		exit(2);
	}
	fseek(f, 0, SEEK_END);
	const size_t size = (size_t)ftell(f);
	fseek(f, 0, SEEK_SET);
	char *b = malloc(size + 1);
	*n = b ? fread(b, 1, size, f) : 0;
	if (!b || *n != size)
		exit(2);
	b[*n] = 0;
	fclose(f);
	return b;
}

static void print_game(const struct optf_game *g, unsigned n)
{
	printf("game");
	for (unsigned i = 0; i < n; i++)
		printf(" %u-%u", g[i].from, g[i].to);
	printf("\n");
}

static void print_patches(const struct optf_patch *p, int n)
{
	for (int i = 0; i < n; i++) {
		printf(" %s@%" PRIx64 "=", p[i].module, p[i].at);
		for (unsigned j = 0; j < p[i].len; j++)
			printf("%02x", p[i].bytes[j]);
	}
	printf(n ? "\n" : " none\n");
}

/* every pick of every option, each module one endless writable segment */
static void print_all(const struct optf_file *f)
{
	printf("ok %s r%u\n", f->title, f->revision);
	for (unsigned i = 0; i < f->nversions; i++) {
		const struct optf_version *v = &f->version[i];
		const struct optf_set *t = &v->set[0];
		struct optf_range r[OPTF_MAX_MODULES];
		if (v->ngame) {
			printf("v%u ", i);
			print_game(v->game, v->ngame);
		}
		for (unsigned j = 0; j < t->nmodules; j++)
			r[j] = (struct optf_range){ t->module[j].name, 0, UINT64_MAX, true, false, OPTF_OK };
		for (unsigned j = 0; j < v->noptions; j++) {
			const struct optf_option *o = &v->option[j];
			const uint32_t lo = o->range ? o->min : 0, hi = o->range ? o->max : o->nchoices - 1;
			if (o->category)
				printf("v%u %s category %s\n", i, o->id, o->category);
			if (o->ngame) {
				printf("v%u %s ", i, o->id);
				print_game(o->game, o->ngame);
			}
			for (uint32_t k = lo; k <= hi; k += o->range ? o->step : 1) {
				struct optf_active a = { .option = o, .pick = k };
				struct optf_patch *p;
				int n = title_options_writes(&a, 1, r, t->nmodules, &p);
				printf("v%u %s %s %s ", i, o->id, o->picture ? "picture" : "speed", o->live ? "live" : "start");
				if (o->range)
					printf("%u:", k);
				else
					printf("%s:", o->choice[k].id);
				print_patches(p, n);
				free(p);
			}
		}
	}
}

static void ask(const struct optf_file *f, char *text)
{
	struct optf_module *have = NULL;
	struct optf_range *r = NULL;
	struct optf_active *act = NULL;
	char *(*use)[3] = NULL;
	struct optf_patch *p = NULL;
	unsigned nh = 0, nr = 0, nu = 0, na = 0;
	uint32_t game = title_options_game(NULL);
	struct ps5_image im;
	for (char *save, *l = strtok_r(text, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
		char *in, *w[5] = { 0 };
		for (unsigned i = 0; i < 5; i++)
			w[i] = strtok_r(i ? NULL : l, " ", &in);
		if (!strcmp(w[0], "hash")) {
			ROOM(have, nh);
			have[nh++] = (struct optf_module){ w[1], w[2] };
		} else if (!strcmp(w[0], "range")) {
			ROOM(r, nr);
			r[nr++] = (struct optf_range){ w[1], strtoull(w[2], NULL, 0), strtoull(w[3], NULL, 0),
						       strchr(w[4], 'w') != NULL, strchr(w[4], 'x') != NULL, OPTF_OK };
		} else if (!strcmp(w[0], "closed")) {
			enum optf_code c = OPTF_LATE_MODULE;
			while (c < OPTF_CODES && strcmp(title_options_error_name(c), w[4]))
				c++;
			ROOM(r, nr);
			r[nr++] = (struct optf_range){ w[1], strtoull(w[2], NULL, 0), strtoull(w[3], NULL, 0), false, false, c };
		} else if (!strcmp(w[0], "image")) {
			if (ps5_image_open(&im, w[2])) {
				printf("module refused\n");
				ps5_image_close(&im);   /* a refused one keeps its bytes */
				goto end;
			}
			for (unsigned i = 0; i < im.phnum; i++) {
				int bad;
				if (im.ph[i].p_type != PT_LOAD || !im.ph[i].p_filesz)
					continue;
				if (!ps5_image_seg(&im, i, &bad)) {
					printf("module refused\n");
					ps5_image_close(&im);
					goto end;
				}
				ROOM(r, nr);
				r[nr++] = (struct optf_range){ w[1], im.ph[i].p_vaddr, im.ph[i].p_filesz,
							       (im.ph[i].p_flags & PF_W) != 0, (im.ph[i].p_flags & PF_X) != 0, OPTF_OK };
			}
			ps5_image_close(&im);
		} else if (!strcmp(w[0], "game")) {
			game = title_options_game(w[1]);
		} else if (!strcmp(w[0], "use") || !strcmp(w[0], "raw")) {
			ROOM(use, nu);
			memcpy(use[nu++], w, sizeof use[0]);
		} else {
			break;
		}
	}
	title_options_sort(have, nh);
	const struct optf_version *v = title_options_version(f, have, nh);
	if (!v) {
		printf("version none\n");
		goto end;
	}
	printf("version %u\n", (unsigned)(v - f->version));
	if (!title_options_for(v, NULL, game)) {
		printf("left out all: game-version\n");
		goto end;
	}
	for (unsigned i = 0; i < nu; i++) {
		const struct optf_option *o = title_options_option(v, use[i][1]);
		uint32_t pick;
		if (!o) {
			printf("%s: no option\n", use[i][1]);
			continue;
		}
		if (!title_options_for(v, o, game)) {
			printf("left out %s: game-version\n", o->id);
			continue;
		}
		if (use[i][0][0] == 'r')
			pick = (uint32_t)strtoul(use[i][2], NULL, 10);
		else if (title_options_pick(o, use[i][2], &pick))
			printf("%s %s: no choice, the default\n", o->id, use[i][2]);
		else
			printf("%s %s: pick %u\n", o->id, use[i][2], pick);
		ROOM(act, na);
		act[na++] = (struct optf_active){ .option = o, .pick = pick };
	}
	int n = title_options_writes(act, na, r, nr, &p);
	for (unsigned i = 0; i < na; i++)
		if (act[i].refused.code)
			printf("left out %s: %s\n", act[i].option->id, title_options_error_name(act[i].refused.code));
	printf("writes:");
	print_patches(p, n);
end:
	free(p);
	free(have);
	free(r);
	free(act);
	free(use);
}

int main(int argc, char **argv)
{
	size_t n, ln;
	if (argc != 2)
		return 2;
	char *list = slurp(argv[1], &ln), *save;
	for (char *l = strtok_r(list, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
		char *q = strchr(l, ' ');
		if (q)
			*q++ = 0;
		char *text = slurp(l, &n);
		struct optf_file f;
		struct optf_error e;
		printf("== %s\n", l);
		if (title_options_parse(&f, text, n, NULL, &e)) {
			printf("refused %s\n", title_options_error_name(e.code));
			fprintf(stderr, "%s: %s: %s\n", l, title_options_error_name(e.code), e.where);
		} else {
			print_all(&f);
			if (q) {
				char *questions = slurp(q, &n);
				ask(&f, questions);
				free(questions);
			}
		}
		title_options_free(&f);
		free(text);
	}
	free(list);
	return 0;
}
