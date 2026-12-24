// SPDX-License-Identifier: MIT
/* ariel-savedata-migrate: the one-time move of the save data written before the clean-room
 * libSceSaveData (research/clean-room/savedata.md, item M) into its format (system/libs/savedata_param.h).
 *
 *   before                                                after (written; the old files are kept)
 *   savedata_prospero/<title>/<name>.param (1328 bytes)   savedata_prospero/<title>/<name>/sce_sys/param.txt
 *   savedata_prospero/<title>/<name>.blocks (text)          (its "blocks" line)
 *   savedata_prospero_memory/<title>/slot<N>.bin          savedata_prospero_memory/<title>/slot<N>/memory.bin
 *   savedata_prospero_memory/<title>/slot<N>.param        savedata_prospero_memory/<title>/slot<N>/sce_sys/param.txt
 *
 * under <root>/user/home/<user %08x>/. What the new library already wrote wins: a param.txt that holds
 * the parameters (or the blocks) keeps them, a memory.bin that exists is not replaced, so a second run
 * changes nothing. The old files stay until the author has seen the titles' saves and removes them.
 *
 * Usage: ariel-savedata-migrate [--dry-run] [root]   (root: the argument, else $ARIEL_ROOT, else "/") */
#include "libs/savedata_param.h"

#include <dirent.h>

#ifndef SDM_MUTATION
#define SDM_MUTATION 0          /* the test builds 1..5, each a broken rule it must see */
#endif

struct sdm_count {
	unsigned saves, memories, skipped, errors;
};

static int sdm_mkdir(const char *path)
{
	return mkdir(path, 0755) && errno != EEXIST ? -1 : 0;
}

/* the whole file into buf (exactly n bytes); -1 when it is not a regular file of that size */
static int sdm_read_exact(const char *path, void *buf, size_t n)
{
	struct stat st;
	const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0)
		return -1;
	int ret = -1;
#if SDM_MUTATION == 5
	if (!fstat(fd, &st) && S_ISREG(st.st_mode) && (size_t)st.st_size >= n && read(fd, buf, n) == (ssize_t)n)
#else
	if (!fstat(fd, &st) && S_ISREG(st.st_mode) && (size_t)st.st_size == n && read(fd, buf, n) == (ssize_t)n)
#endif
		ret = 0;
	close(fd);
	return ret;
}

/* data written to path through path.tmp, synced, renamed */
static int sdm_write_file(const char *path, const void *data, size_t n)
{
	char tmp[4400];
	if ((size_t)snprintf(tmp, sizeof tmp, "%s.tmp", path) >= sizeof tmp)
		return -1;
	const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0)
		return -1;
	const char *p = data;
	size_t done = 0;
	while (done < n) {
		const ssize_t w = write(fd, p + done, n - done);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0)
			break;
		done += (size_t)w;
	}
	const int ok = done == n && !fsync(fd);
	close(fd);
	if (!ok || rename(tmp, path)) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

/* dir/sce_sys/param.txt from m */
static int sdm_write_meta(const char *dir, const struct sd_meta *m)
{
	char path[4400], text[SD_META_MAX];
	const size_t n = sd_meta_format(text, sizeof text, m);
	if (!n || (size_t)snprintf(path, sizeof path, "%s/" SD_META_DIR, dir) >= sizeof path || sdm_mkdir(path))
		return -1;
	snprintf(path, sizeof path, "%s/" SD_META_FILE, dir);
	return sdm_write_file(path, text, n);
}

/* merge the old <base>.param / <base>.blocks into the metadata of dir; 1 changed, 0 nothing to do, -1 error */
static int sdm_merge(const char *dir, const char *base, bool with_blocks, bool dry)
{
	char path[4400];
	struct sd_meta m;
	const int r = sd_meta_read(dir, &m);
	if (r == -2)
		return -1;                       /* a param.txt that does not parse: left for the author */
	bool changed = false;
	snprintf(path, sizeof path, "%s.param", base);
#if SDM_MUTATION == 1
	if (true) {
#else
	if (!m.has_param) {
#endif
		struct sd_param p;
		if (!sdm_read_exact(path, &p, sizeof p)) {
			m.p = p;
			m.has_param = true;
			changed = true;
		}
	}
#if SDM_MUTATION == 2
	with_blocks = false;
#endif
	if (with_blocks && !m.has_blocks) {
		char text[32] = {0};
		snprintf(path, sizeof path, "%s.blocks", base);
		const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
		if (fd >= 0) {
			const ssize_t got = read(fd, text, sizeof text - 1);
			close(fd);
			char *end = NULL;
			errno = 0;
			const unsigned long long b = got > 0 ? strtoull(text, &end, 10) : 0;
			if (got > 0 && end != text && !errno && (*end == '\n' || !*end)) {
				m.blocks = b;
				m.has_blocks = true;
				changed = true;
			}
		}
	}
	if (!changed)
		return 0;
	return dry ? 1 : sdm_write_meta(dir, &m) ? -1 : 1;
}

/* src copied to dst (through dst.tmp) unless dst exists; 1 copied, 0 kept, -1 error */
__attribute__((unused)) static int sdm_copy_new(const char *src, const char *dst, bool dry)
{
	struct stat st;
#if SDM_MUTATION != 4
	if (!lstat(dst, &st))
		return 0;
#endif
	if (dry)
		return 1;
	const int in = open(src, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (in < 0 || fstat(in, &st) || !S_ISREG(st.st_mode)) {
		if (in >= 0)
			close(in);
		return -1;
	}
	char *buf = st.st_size ? malloc((size_t)st.st_size) : NULL;
	ssize_t got = 0;
	if (st.st_size) {
		if (!buf) {
			close(in);
			return -1;
		}
		for (;;) {
			const ssize_t r = read(in, buf + got, (size_t)st.st_size - (size_t)got);
			if (r < 0 && errno == EINTR)
				continue;
			if (r <= 0)
				break;
			got += r;
		}
	}
	close(in);
	const int ret = got == st.st_size && !sdm_write_file(dst, buf, (size_t)st.st_size) ? 1 : -1;
	free(buf);
	return ret;
}

static void sdm_note(struct sdm_count *c, int r, const char *what, const char *path)
{
	if (r < 0) {
		c->errors++;
		printf("error: %s %s (%s)\n", what, path, strerror(errno));
	} else if (r > 0) {
		printf("%s %s\n", what, path);
	}
}

/* one title's folder of saves: every save folder (a name the library accepts) */
static void sdm_saves(const char *title_dir, bool dry, struct sdm_count *c)
{
	DIR *d = opendir(title_dir);
	if (!d)
		return;
	struct dirent *e;
	while ((e = readdir(d))) {
		char dir[4300];
		struct stat st;
		if (!sd_name_ok(e->d_name, strlen(e->d_name)) ||
		    (size_t)snprintf(dir, sizeof dir, "%s/%s", title_dir, e->d_name) >= sizeof dir ||
		    lstat(dir, &st) || !S_ISDIR(st.st_mode))
			continue;
		const int r = sdm_merge(dir, dir, true, dry);
		if (r > 0)
			c->saves++;
		else if (r == 0)
			c->skipped++;
		sdm_note(c, r, dry ? "would migrate save" : "migrated save", dir);
	}
	closedir(d);
}

/* one title's memory areas: every slot<N>.bin */
static void sdm_memories(const char *title_dir, bool dry, struct sdm_count *c)
{
	DIR *d = opendir(title_dir);
	if (!d)
		return;
	struct dirent *e;
	while ((e = readdir(d))) {
		unsigned slot;
		char tail[8] = {0}, base[4300], dir[4300], path[4400];
		char canon[32];
		if (sscanf(e->d_name, "slot%u.%7s", &slot, tail) != 2 || strcmp(tail, "bin") ||
		    (snprintf(canon, sizeof canon, "slot%u.bin", slot), strcmp(canon, e->d_name)))
			continue;
		snprintf(base, sizeof base, "%s/slot%u", title_dir, slot);
		snprintf(dir, sizeof dir, "%s/slot%u", title_dir, slot);
		snprintf(path, sizeof path, "%s/slot%u.bin", title_dir, slot);
		if (!dry && sdm_mkdir(dir)) {
			sdm_note(c, -1, "cannot make", dir);
			continue;
		}
		char dst[4400];
		snprintf(dst, sizeof dst, "%s/memory.bin", dir);
#if SDM_MUTATION == 3
		int r = 0;
#else
		int r = sdm_copy_new(path, dst, dry);
#endif
		const int p = r < 0 ? 0 : sdm_merge(dir, base, false, dry);
		if (p < 0)
			r = -1;
		else if (p > 0 && r == 0)
			r = 1;
		if (r > 0)
			c->memories++;
		else if (r == 0)
			c->skipped++;
		sdm_note(c, r, dry ? "would migrate memory area" : "migrated memory area", dir);
	}
	closedir(d);
}

/* every user's every title under root */
static struct sdm_count sdm_run(const char *root, bool dry)
{
	struct sdm_count c = {0};
	char home[4096];
	snprintf(home, sizeof home, "%s/user/home", strcmp(root, "/") ? root : "");
	DIR *users = opendir(home);
	if (!users)
		return c;
	struct dirent *u;
	while ((u = readdir(users))) {
		if (u->d_name[0] == '.')
			continue;
		for (int area = 0; area < 2; area++) {
			char adir[4200];
			if ((size_t)snprintf(adir, sizeof adir, "%s/%s/%s", home, u->d_name,
					     area ? "savedata_prospero_memory" : "savedata_prospero") >= sizeof adir)
				continue;
			DIR *titles = opendir(adir);
			if (!titles)
				continue;
			struct dirent *t;
			while ((t = readdir(titles))) {
				char tdir[4300];
				if (t->d_name[0] == '.' ||
				    (size_t)snprintf(tdir, sizeof tdir, "%s/%s", adir, t->d_name) >= sizeof tdir)
					continue;
				(area ? sdm_memories : sdm_saves)(tdir, dry, &c);
			}
			closedir(titles);
		}
	}
	closedir(users);
	return c;
}

#ifndef SDM_NO_MAIN
int main(int argc, char **argv)
{
	bool dry = false;
	const char *root = getenv("ARIEL_ROOT");
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--dry-run"))
			dry = true;
		else if (argv[i][0] == '-') {
			fprintf(stderr, "usage: %s [--dry-run] [root]\n", argv[0]);
			return 2;
		} else
			root = argv[i];
	}
	if (!root || !root[0])
		root = "/";
	const struct sdm_count c = sdm_run(root, dry);
	printf("%s under %s: %u saves, %u memory areas, %u already in the new format, %u errors; "
	       "the old files are kept\n", dry ? "dry run" : "done", root, c.saves, c.memories, c.skipped, c.errors);
	return c.errors ? 1 : 0;
}
#endif
