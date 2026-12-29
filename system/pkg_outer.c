/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - one package's verdict and its outer image's files (libs/pkg_image.h).
 *
 *   pkg_outer FILE [--passcode 32-CHARACTERS] [--verify]
 *
 * Read only. It prints no name, title or id: a file of the outer image is named only when its name is one the
 * format fixes (research/pkg-image-format.md, 8.5). --verify checks every block. "opened" says the outer image
 * opens, not that Ariel can install the package (the contract's "ready" also needs what is inside it).
 * Exit: 0 opened, 1 refused, 2 usage or no such file.
 */
#include "libs/pkg_image.h"

#include <errno.h>
#include <fcntl.h>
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

int main(int argc, char **argv)
{
	const char *file = NULL, *passcode = NULL;
	bool verify = false, usage = false;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--verify"))
			verify = true;
		else if (!strcmp(argv[i], "--passcode") && i + 1 < argc)
			passcode = argv[++i];
		else if (argv[i][0] != '-' && !file)
			file = argv[i];
		else
			usage = true;
	}
	if (usage || !file) {
		fprintf(stderr, "usage: pkg_outer FILE [--passcode 32-CHARACTERS] [--verify]\n");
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
	if (!ret)
		printf("verdict opened\n");
	pkg_close(im);
	close(fd);
	return ret;
}
