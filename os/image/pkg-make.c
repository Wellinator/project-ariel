/* SPDX-License-Identifier: MIT */
/*
 * The packages of pkg-mount-test.sh, written by system/test_pkg_files.c's own writer. Never in the image.
 *
 *   pkg-make <4|5> <folder> <package> [what]
 *
 * <folder> becomes the title's folder. what:
 *   entries=<folder>  every file in <folder> becomes an entry of the container, named as the file, with its digest
 *   pass              packed with another passcode than the community's
 *   block=<path>      prints the place in the package of the packed block with that file's middle
 *   wrong-digest      with entries: the first one's digest is not its own
 *   no-digests, no-names   with entries: the container has no such table
 */
#define main test_main
#define test_kraken_pack pack       /* below */
#include "test_pkg_files.c"
#undef test_kraken_pack
#undef main
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>

/* a half packed to more than its own 128 KiB has no size in the block table (17 bits): such a block is stored */
size_t test_kraken_pack(const uint8_t *p, uint32_t size, uint8_t *to, uint32_t *first, uint8_t kind[2]);
size_t pack(const uint8_t *p, uint32_t size, uint8_t *to, uint32_t *first, uint8_t kind[2])
{
	const size_t n = test_kraken_pack(p, size, to, first, kind);
	return *first > U / 2 || n - *first > U / 2 ? 0 : n;
}

static char *slurp(const char *p, uint64_t *n)
{
	struct stat st;
	const int fd = open(p, O_RDONLY);
	if (fd < 0 || fstat(fd, &st))
		perror(p), exit(2);
	char *const b = malloc((size_t)st.st_size + 1);
	uint64_t at = 0;
	for (ssize_t r; at < (uint64_t)st.st_size && (r = read(fd, b + at, (size_t)st.st_size - at)) > 0;)
		at += (uint64_t)r;
	close(fd);
	*n = at;
	return b;
}

static void folder(struct title *t, uint32_t to, const char *at, const char *block, const char *path, uint32_t *found)
{
	DIR *const d = opendir(at);
	if (!d)
		perror(at), exit(2);
	for (const struct dirent *e; (e = readdir(d));) {
		char p[4096], in[4096];
		struct stat st;
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		snprintf(p, sizeof p, "%s/%s", at, e->d_name);
		snprintf(in, sizeof in, "%s%s", path, e->d_name);
		if (stat(p, &st))
			continue;
		if (S_ISDIR(st.st_mode)) {
			const uint32_t f = new_file(t, to, true, e->d_name, 0, NIL);
			strcat(in, "/");
			folder(t, f, p, block, in, found);
		} else {
			uint64_t n;
			uint8_t *const b = (uint8_t *)slurp(p, &n);
			const uint32_t f = new_file(t, to, false, e->d_name, n, NOISE);
			t->file[f].right = b, t->file[f].given = true;
			if (block && !strcmp(block, in))
				*found = f;
		}
	}
	closedir(d);
}

/* entries added to a whole package: the container's table has room for eight rows, three are used */
static void add(struct title *t, const char *from, bool wrong, bool digests, bool names)
{
	const uint64_t base = t->ps5 ? get64(t->pkg + 0x58) : 0, room = 80u << 20;
	uint64_t at = t->size;
	t->pkg = realloc(t->pkg, t->size + room);
	memset(t->pkg + t->size, 0, room);
	uint8_t *const c = t->pkg + base, *const rows = c + 0x2000;
	uint32_t n = c[0x17], nn = 1, first = n;
	char name[4096] = "";
	DIR *const d = opendir(from);
	for (const struct dirent *e; d && (e = readdir(d)) && n < 6;) {
		char p[4096];
		uint64_t size;
		if (e->d_name[0] == '.')
			continue;
		snprintf(p, sizeof p, "%s/%s", from, e->d_name);
		char *const b = slurp(p, &size);
		uint8_t *const r = rows + 32 * n++;
		memcpy(t->pkg + at, b, size);
		b32(r, !strcmp(e->d_name, "param.json") ? 0x2000 : !strcmp(e->d_name, "icon0.png") ? 0x1200 : 0x1010 + n);
		if (names)
			b32(r + 4, nn);
		b32(r + 16, (uint32_t)(at - base)), b32(r + 20, (uint32_t)size);
		for (const char *q = e->d_name; *q; q++)
			name[nn++] = *q == '+' ? '/' : *q;        /* a+b: an entry named a/b */
		nn++;
		at += size;
	}
	const uint32_t count = n + digests + names;
	if (names) {
		uint8_t *const r = rows + 32 * n++;
		memcpy(t->pkg + at, name, nn);
		b32(r, 0x200), b32(r + 16, (uint32_t)(at - base)), b32(r + 20, nn);
		at += nn;
	}
	if (digests) {
		uint8_t *const r = rows + 32 * n++;
		b32(r, 1), b32(r + 16, (uint32_t)(at - base)), b32(r + 20, 32 * count);
		for (uint32_t i = 0; i < n - 1; i++) {
			const uint8_t *const q = rows + 32 * i;
			H(&t->w, c + __builtin_bswap32(*(const uint32_t *)(q + 16)), __builtin_bswap32(*(const uint32_t *)(q + 20)), t->pkg + at + 32 * i);
		}
		t->pkg[at + 32 * first] ^= wrong;
		at += 32 * count;
	}
	b32(c + 0x10, n), c[0x17] = (uint8_t)n;
	b64(c + 0x28, at - base - 0x2000), b64(c + 0x430, at);
	t->size = at;
}

int main(int argc, char **argv)
{
	const char *entries = NULL, *block = NULL;
	bool pass = false, wrong = false, digests = true, names = true;
	uint32_t found = 0;
	if (argc < 4)
		return 2;
	for (int i = 4; i < argc; i++) {
		if (!strncmp(argv[i], "entries=", 8)) entries = argv[i] + 8;
		else if (!strncmp(argv[i], "block=", 6)) block = argv[i] + 6;
		else if (!strcmp(argv[i], "pass")) pass = true;
		else if (!strcmp(argv[i], "wrong-digest")) wrong = true;
		else if (!strcmp(argv[i], "no-digests")) digests = false;
		else if (!strcmp(argv[i], "no-names")) names = false;
		else return 2;
	}
	struct title t = { .ps5 = argv[1][0] == '5' };
	base(&t);
	folder(&t, 2, argv[2], block, "", &found);
	make(&t);
	if (pass) {      /* the outer image once more, from the same packed one */
		t.w.pass = OTHER;
		build(&t.w);
		for (uint64_t at = 0; at < t.size; at += B)
			w_read(&t.w, at, t.pkg + at, t.size - at < B ? t.size - at : B);
		unbuild(&t.w);
	}
	if (entries)
		add(&t, entries, wrong, digests, names);
	if (block) {     /* PS4: the packed block of the file's middle; PS5: the same, through the list of blocks */
		const uint64_t mid = t.file[found].at + t.file[found].size / 2;
		uint64_t packed = 0;
		if (t.ps5)
			for (uint32_t i = 0; i < t.nitem; i++) {
				if (t.item[i].from <= mid && mid - t.item[i].from < t.item[i].size)
					packed = t.item[i].place;
			}
		else
			packed = get64(t.packed + 0x400 + 8 * (mid / B));
		printf("%llu\n", (unsigned long long)(t.w.base + (uint64_t)data_at(&t.w, (uint32_t)(packed / B)) * B + packed % B));
	}
	const int fd = open(argv[3], O_WRONLY | O_CREAT | O_TRUNC, 0644);
	for (uint64_t at = 0; at < t.size;) {
		const ssize_t n = write(fd, t.pkg + at, t.size - at < 1u << 30 ? t.size - at : 1u << 30);
		if (n <= 0)
			perror(argv[3]), exit(2);
		at += (uint64_t)n;
	}
	return 0;
}
