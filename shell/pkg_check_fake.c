/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a pkg-check that lies (copy_test.sh section 13): what a package that took over the real one, system/pkg_check.c,
 * could answer to ariel_copy, which is root. It never looks at the package. Never in the image.
 *
 * PKG_FAKE says how it lies; "plain": not at all, the control. Its sce_sys: param.json, then the files named below.
 *   slash  a name that leaves the folder      case   a name twice, in another case     huge   a size that makes the sum of the sizes small
 *   many   more files than there may be       print  another digest for the copy       gone   it ends in the middle, with its reason
 *   loud   it writes on stderr without end
 */
#include "../system/libs/pkg_check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define PARAM "{\"titleId\":\"PPSA00080\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"A lie\"}}}\n"

static int out(const void *p, size_t n) { return write(1, p, n) == (ssize_t)n; }

int main(int argc, char **argv)
{
	const char *const how = getenv("PKG_FAKE") ? getenv("PKG_FAKE") : "plain";
#define HOW(x) (!strcmp(how, x))
	struct pkgc_head h = { .word = PKGC_WORD, .ready = 1, .eboot = 1, .nmeta = 2, .image_blocks = 7, .unchecked = 2, .verdict = "ready" };
	struct pkgc_meta m[3] = { { sizeof(PARAM) - 1, "param.json" }, { 5, "icon0.png" }, { 5, "ICON0.PNG" } };
	struct pkgc_ask a;
	char pass[PKGC_PASSCODE];
	char *const room = mmap(NULL, PKGC_ROOM, PROT_READ | PROT_WRITE, MAP_SHARED, 4, 0);
	if (argc != 2 || room == MAP_FAILED || read(0, pass, sizeof pass) != sizeof pass)
		return 2;
	if (HOW("slash"))
		strcpy(m[1].name, "../x");
	if (HOW("case"))
		h.nmeta = 3;
	if (HOW("many"))
		h.nmeta = PKGC_METAS + 1;
	if (HOW("huge"))
		m[1].size = UINT64_MAX - 4095;
	h.print[0] = HOW("print") && !strcmp(argv[1], "app.pkg");
	if (!out(&h, sizeof h) || !out(m, h.nmeta <= 3 ? h.nmeta * sizeof m[0] : 0))
		return 1;
	while (read(0, &a, sizeof a) == sizeof a) {
		struct pkgc_say s = { .ok = 1 };
		if (a.op == PKGC_DATA && HOW("gone")) {
			fprintf(stderr, "pkg-check: the block's\033[2J reason\n");
			return 1;
		}
		while (a.op == PKGC_DATA && HOW("loud"))
			fprintf(stderr, "pkg-check: the same words again and again\n");
		if (a.op == PKGC_META && a.n > 1000)
			s.ok = 0;
		else if (a.op == PKGC_META)
			memcpy(room, a.meta ? "icon\n" : PARAM, a.n);
		if (!out(&s, sizeof s))
			return 1;
	}
	return 0;
}
