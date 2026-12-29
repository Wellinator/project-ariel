/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - one package's verdict and its outer image's files (libs/pkg_image.h).
 *
 *   pkg_outer FILE [--passcode 32-CHARACTERS] [--verify] [--files] [--names] [--read]
 *
 * Read only. It prints no name, title or id: a file of the outer image is named only when its name is one the
 * format fixes (research/pkg-image-format.md, 8.5). --verify checks every block. "opened" says the outer image
 * opens, not that Ariel can install the package (the contract's "ready" also needs what is inside it).
 * --files opens the inner image too (libs/pkg_files.h) and prints counts, no name. --names, only when asked for, lists the
 * game's files and their sizes. --read reads every file to its end, so every block a file uses is checked and unpacked.
 * Exit: 0 opened, 1 refused, 2 usage or no such file.
 */
#include "libs/pkg_files.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int refused(const struct pkg_err *e)
{
	printf("verdict %s: %s, %s (at %#llx)%s%s\n", pkg_why_verdict(e->why), pkg_why_code(e->why), pkg_why_text(e->why),
	       (unsigned long long)e->at, e->sys ? ": " : "", e->sys ? strerror(e->sys) : "");
	return 1;
}

static const char *known(const struct pkg_ent *t)
{
	static const char *const fixed[] = { "uroot", "pfs_image.dat", "naps_pkg_layout.dat", "flat_path_table",
	                                     "inode_flat_path_table" };
	for (size_t i = 0; i < sizeof fixed / sizeof *fixed; i++)
		if (!strcmp(t->name, fixed[i]))
			return fixed[i];
	return *t->name ? "(another name)" : "(super root)";
}

static int refused_files(const struct pkgf_err *e)
{
	printf("verdict %s: %s, %s (at %#llx)", pkgf_why_verdict(e), pkgf_why_code(e->why), pkgf_why_text(e->why), (unsigned long long)e->at);
	if (e->why == PKGF_OUTER)
		printf(": %s, %s (at %#llx)%s%s", pkg_why_code(e->outer.why), pkg_why_text(e->outer.why), (unsigned long long)e->outer.at,
		       e->outer.sys ? ": " : "", e->outer.sys ? strerror(e->outer.sys) : "");
	else if (e->why == PKGF_KRAKEN)
		printf(": %s, %s", kraken_why_code(e->kraken), kraken_why_text(e->kraken));
	puts("");
	return 1;
}

/* a path from uroot; a name's bytes are the package's: anything a terminal could act on is shown as \xNN */
static void print_path(const struct pkg_files *f, uint32_t e)
{
	uint32_t up[1024], n = 0;       /* pkg_files.c refuses a path over 1023 bytes */
	struct pkg_files_stat st;
	for (; e != pkg_files_root(f) && n < 1024 && pkg_files_stat(f, e, &st); e = st.parent)
		up[n++] = e;
	while (n--) {
		for (const char *p = pkg_files_name(f, up[n]); *p; p++)
			(uint8_t)*p < 0x20 || *p == 0x7F || *p == '\\' ? printf("\\x%02x", (uint8_t)*p) : putchar(*p);
		if (n)
			putchar('/');
	}
}

static int files(const struct pkg_image *im, bool names, bool read)
{
	enum { PIECE = 1 << 20 };
	struct pkgf_err e;
	struct pkg_files *const f = pkg_files_open(im, &e);
	if (!f)
		return refused_files(&e);
	const struct pkg_files_counts *const n = pkg_files_count(f);
	printf("inner image: %llu bytes, %u folders and %u files; the game's: %u folders, %u files, %llu bytes; index %llu bytes\n",
	       (unsigned long long)n->unpacked, n->folders, n->files, n->game_folders, n->game_files, (unsigned long long)n->game_bytes,
	       (unsigned long long)n->memory);
	printf("blocks: %u stored, %u %s, %u of one byte, %u of zeros, %u repeated, %u at an earlier block's place\n", n->stored, n->packed,
	       im->ps5 ? "Kraken" : "zlib", n->fill, n->zero, n->repeated, n->back);
	if (names) {       /* the folders in the order met; no recursion, as many levels as the paths allow */
		struct pkg_files_stat d, st;
		uint32_t at = pkg_files_root(f), i = 0, up[1024], depth = 0;
		for (pkg_files_stat(f, at, &d); ; ) {
			if (i == d.count) {
				if (!depth)
					break;
				i = up[--depth], at = d.parent;
				pkg_files_stat(f, at, &d);
				continue;
			}
			const uint32_t k = d.first + i++;
			pkg_files_stat(f, k, &st);
			st.folder ? printf("  %14s  ", "folder") : printf("  %14llu  ", (unsigned long long)st.size);
			print_path(f, k);
			puts("");
			if (st.folder && depth < 1024)
				up[depth++] = i, i = 0, at = k, d = st;
		}
	}
	int ret = 0;
	if (read) {
		struct pkg_files_reader *const rd = pkg_files_reader_new(f);
		uint8_t *const b = malloc(PIECE);
		struct pkg_files_stat st;
		uint64_t bytes = 0;
		uint32_t count = 0;
		if (!rd || !b) {
			fprintf(stderr, "pkg_outer: no memory\n");
			ret = 2;
		}
		for (uint32_t i = 0; !ret && pkg_files_stat(f, i, &st); i++) {
			if (st.folder)
				continue;
			uint64_t off = 0;
			int64_t got;
			while ((got = pkg_files_read(rd, i, off, b, PIECE, &e)) > 0)
				off += (uint64_t)got;
			if (got < 0)
				ret = refused_files(&e);
			bytes += off, count++;
		}
		if (!ret)
			printf("read: %u files, %llu bytes, none bad\n", count, (unsigned long long)bytes);
		pkg_files_reader_free(rd);
		free(b);
	}
	pkg_files_close(f);
	return ret;
}

int main(int argc, char **argv)
{
	const char *file = NULL, *passcode = NULL;
	bool verify = false, usage = false, inner = false, names = false, read = false;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--verify"))
			verify = true;
		else if (!strcmp(argv[i], "--files"))
			inner = true;
		else if (!strcmp(argv[i], "--names"))
			inner = names = true;
		else if (!strcmp(argv[i], "--read"))
			inner = read = true;
		else if (!strcmp(argv[i], "--passcode") && i + 1 < argc)
			passcode = argv[++i];
		else if (argv[i][0] != '-' && !file)
			file = argv[i];
		else
			usage = true;
	}
	if (usage || !file) {
		fprintf(stderr, "usage: pkg_outer FILE [--passcode 32-CHARACTERS] [--verify] [--files] [--names] [--read]\n");
		return 2;
	}
	struct stat st;
	int fd = open(file, O_RDONLY | O_CLOEXEC);
	if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		fprintf(stderr, "pkg_outer: cannot read the file: %s\n", fd < 0 ? strerror(errno) : "not a regular file");
		return 2;
	}
	const struct pkg_src src = { pkg_fd_read, &fd, (uint64_t)st.st_size };
	struct pkg_err e;
	struct pkg_image *const im = pkg_open(&src, passcode, &e);
	if (!im)
		return refused(&e);
	printf("%s, image %s, %u blocks of 64 KiB, superblock at block %u, inode table at block %u\n", im->ps5 ? "PS5" : "PS4",
	       im->encrypted ? "encrypted" : im->marker ? "in clear (marker)" : "in clear", im->nblocks, im->super, im->table);
	for (uint32_t i = 0; i < im->nent; i++)
		printf("  inode %2u in %2u  %-6s %14llu bytes %8u blocks  %s\n", im->ent[i].inode, im->ent[im->ent[i].parent].inode,
		       im->ent[i].folder ? "folder" : "file", (unsigned long long)im->ent[i].size, im->ent[i].blocks,
		       known(&im->ent[i]));
	int ret = 0;
	if (verify) {
		uint32_t n;
		if (!pkg_verify(im, &n, &e))
			ret = refused(&e);
		else
			printf("verify: %u of %u blocks checked, none bad\n", n, im->nblocks);
	}
	if (!ret && inner)
		ret = files(im, names, read);
	if (!ret)
		printf("verdict opened\n");
	pkg_close(im);
	close(fd);
	return ret;
}
