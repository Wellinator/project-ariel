/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a pkg-check that lies (copy_test.sh section 13, pkg_list_test.c): what a package that took over the real one, system/pkg_check.c,
 * could answer to ariel_copy, which is root. It never looks at the package. Never in the image.
 *
 * PKG_FAKE says how it lies; "plain": not at all, the control. Its sce_sys: param.json, then the files named below.
 *   slash  a name that leaves the folder      case   a name twice, in another case     huge   a size that makes the sum of the sizes small
 *   many   more files than there may be       print  another digest for the copy       gone   it ends in the middle, with its reason
 *   loud   it writes on stderr without end    loop   it takes a piece and never answers, busy
 * For the launcher's list (pkg_list_test.c):
 *   hang   it never answers                   stall  nor a request                      dies   it ends at once
 *   kind   a kind there is not                word   a verdict with no end              other  a reason that is not its own to give
 *   both   ready, with a refusal's verdict     large  a param.json over PKGC_ROOM, a title's all the same      sick   the drive's error, EIO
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
	struct pkgc_head h = { .word = PKGC_WORD, .ready = 1, .eboot = 1, .known = 1, .ps5 = 1, .kind = PKGC_BASE, .nmeta = 2, .image_blocks = 7, .unchecked = 2, .verdict = "ready" };
	struct pkgc_meta m[3] = { { sizeof(PARAM) - 1, "param.json" }, { 5, "icon0.png" }, { 5, "ICON0.PNG" } };
	struct pkgc_ask a;
	char pass[PKGC_PASSCODE];
	char *const room = mmap(NULL, PKGC_ROOM, PROT_READ | PROT_WRITE, MAP_SHARED, 4, 0);
	if (HOW("dies"))
		return 0;
	if (argc < 2 || room == MAP_FAILED || read(0, pass, sizeof pass) != sizeof pass)
		return 2;
	if (HOW("hang"))
		pause();
	if (HOW("kind"))
		h.kind = 9;
	if (HOW("word"))
		h.ready = 0, memset(h.verdict, 'x', sizeof h.verdict), memset(h.why, 'x', sizeof h.why);
	if (HOW("other"))
		h.ready = 0, strcpy(h.verdict, "no-space");
	if (HOW("both"))
		strcpy(h.verdict, "damaged");
	if (HOW("sick"))
		h.ready = 0, h.sys = 5, strcpy(h.verdict, "io");
	if (HOW("large"))
		m[0].size = PKGC_ROOM + 1;
	if (HOW("slash"))
		strcpy(m[1].name, "../x");
	if (HOW("case"))
		h.nmeta = 3;
	if (HOW("many"))
		h.nmeta = PKGC_METAS + 1;
	if (HOW("huge"))
		m[1].size = UINT64_MAX - 4095;
	h.print[0] = HOW("print") && !strcmp(argv[argc - 1], "app.pkg");
	if (!out(&h, sizeof h) || !out(m, h.nmeta <= 3 ? h.nmeta * sizeof m[0] : 0))
		return 1;
	while (read(0, &a, sizeof a) == sizeof a) {
		struct pkgc_say s = { .ok = 1 };
		if (HOW("stall"))
			pause();
		if (a.op == PKGC_DATA && HOW("gone")) {
			fprintf(stderr, "pkg-check: the block's\033[2J reason\n");
			return 1;
		}
		while (a.op == PKGC_DATA && HOW("loop"))
			;
		while (a.op == PKGC_DATA && HOW("loud"))
			fprintf(stderr, "pkg-check: the same words again and again\n");
		if (HOW("large"))
			memset(room, ' ', a.n), memcpy(room, PARAM, a.at ? 0 : sizeof(PARAM) - 1);
		else if (a.op == PKGC_META && a.n > 1000)
			s.ok = 0;
		else if (a.op == PKGC_META)
			memcpy(room, a.meta ? "icon\n" : PARAM, a.n);
		if (!out(&s, sizeof s))
			return 1;
	}
	return 0;
}
