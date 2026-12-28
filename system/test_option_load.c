// SPDX-License-Identifier: MIT
/*
 * Project Ariel - loader/option_load.c on the CPU, driven by tools/title_option_load_test.py: a title's modules are
 * loaded as ariel-run loads them, the options applied, and the memory compared with the plain load, byte
 * for byte. Nothing of the title runs. Built again with OPTION_LOAD_MUTATION 1 to 16 as its controls.
 *
 *   test_option_load [--count] [--linked | --protected] FILES TITLE_DIR [ID=VALUE ...]
 * --linked, --protected: the options given too late, after module_link or module_protect of every module.
 * The [option] lines, then for each module "changed <module> <n>" and, without --count, " <at>=<byte now>"
 * for each byte that differs from the plain load; then "lost <n>": of those bytes, how many the
 * relocations wrote over; "left <0|1> <0|1>": the launcher's descriptor (ARIEL_OPTION_FD) still open, its variable
 * still there, once the options are applied; then the note kept for the run's end.
 */
#include <dirent.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "module.h"
#include "option_file.h"
#include "option_load.h"
#include "trap.h"

#define MAX 64

/* what module.c needs of the loader: every import goes to one made-up address */
static const char *g_note = "";
void trap_note(const char *t) { g_note = t; }
uint64_t trap_func(const char *lib, const char *nid) { return 0x1111111111111111u; }
uint64_t trap_data(const char *lib, const char *nid) { return 0x2222222222222222u; }
bool trap_contains(uint64_t a) { return true; }
uint64_t ariel_lib_lookup(const char *lib, const char *nid) { return 0; }
bool ariel_lib_contains(uint64_t a) { return false; }
void *ariel_libc_internal_proc_param(void) { return NULL; }

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

int main(int argc, char **argv)
{
	static struct module m[MAX];
	static uint8_t *plain[MAX], *now[MAX];
	char path[4096], *names[MAX];
	unsigned n = 0, nn = 0, lost = 0;
	bool count = false, linked = false, protected = false;
	for (; argc > 1 && !strncmp(argv[1], "--", 2); argv++, argc--) {
		count |= !strcmp(argv[1], "--count");
		linked |= !strcmp(argv[1], "--linked");
		protected |= !strcmp(argv[1], "--protected");
	}
	if (argc < 3)
		return 2;
	const char *title = argv[2];
	for (int i = 3; i < argc; i++)
		if (option_load_arg(argv[i]))
			return 2;
	snprintf(path, sizeof path, "%s/eboot.bin", title);
	if (module_load(&m[n++], path, 1))
		return 1;
	snprintf(path, sizeof path, "%s/sce_module", title);
	DIR *d = opendir(path);
	for (struct dirent *e; d && (e = readdir(d)) && nn < MAX - 2;)
		if (strstr(e->d_name, ".prx"))
			names[nn++] = strdup(e->d_name);
	if (d)
		closedir(d);
	qsort(names, nn, sizeof *names, by_name);
	for (unsigned i = 0; i < nn; i++) {
		snprintf(path, sizeof path, "%s/sce_module/%s", title, names[i]);
		if (module_load(&m[n], path, n + 1))
			return 1;
		n++;
		free(names[i]);
	}
	/* as ariel-run: a second libc.prx stands in for libSceLibcInternal */
	snprintf(path, sizeof path, "%s/sce_module/libc.prx", title);
	if (!access(path, R_OK) && !module_load_internal(&m[n], path, n + 1))
		n++;
	for (unsigned i = 0; i < n; i++)
		if ((linked && module_link(&m[i], m, n)) || (protected && module_protect(&m[i])))
			return 1;
	for (unsigned i = 0; i < n; i++) {
		if (!(plain[i] = malloc(m[i].span)) || !(now[i] = malloc(m[i].span)))
			return 1;
		memcpy(plain[i], m[i].base, m[i].span);
	}
	const char *v = getenv(ARIEL_OPTION_FD_ENV);
	const int fd = v ? atoi(v) : -1;
	option_load_apply(argv[1], title, "eboot.bin", m, n);
	const int open_now = fd > 2 && fcntl(fd, F_GETFD) >= 0, set_now = getenv(ARIEL_OPTION_FD_ENV) != NULL;
	for (unsigned i = 0; i < n; i++) {
		unsigned changed = 0;
		memcpy(now[i], m[i].base, m[i].span);
		for (uint64_t k = 0; k < m[i].span; k++)
			changed += now[i][k] != plain[i][k];
		printf("changed %s %u", m[i].name, changed);
		for (uint64_t k = 0; !count && k < m[i].span; k++)
			if (now[i][k] != plain[i][k])
				printf(" %" PRIx64 "=%02x", k, now[i][k]);
		printf("\n");
	}
	for (unsigned i = 0; i < n && !linked && !protected; i++) {
		if (module_link(&m[i], m, n) || module_protect(&m[i]))
			return 1;
		for (uint64_t k = 0; k < m[i].span; k++)
			lost += now[i][k] != plain[i][k] && m[i].base[k] != now[i][k];
	}
	printf("lost %u\nleft %d %d\nnote:\n%s", lost, open_now, set_now, g_note);
	return 0;
}
