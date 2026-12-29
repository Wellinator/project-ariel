// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the system's font files on disk (font_files.h, sdk/PROPOSAL-font.md 1A and 2A):
 * opened read only and mapped, so that only the pages used are in memory, and kept for the life of
 * the process (the title's mspace holds none of this). The first use of a file reads it whole once, to
 * check its SHA-256: it may come from a partition any PC can write to.
 *
 * The three CJK files are not in the image's RAM: they are on the boot partition, as
 * ARIEL/fonts/<name>-<the first 8 digits of its SHA-256>.ttc (sdk/PROPOSAL-font.md, Amendment 1), which is
 * unmounted after the boot. It is mounted here read only when one is opened, on a mount attached to no
 * folder (fsopen(2), fsmount(2)): nothing else sees it, and the kernel lets it go when the process ends, however
 * it ends.
 *
 * The system writes them there itself at its first start (usr/lib/arielos/boot-fonts), while a title may be running: the
 * title waits for it. When the partition cannot take them they are in FONT_RAM_DIR, under the same names.
 */
#include <errno.h>
#include <fcntl.h>
#include <openssl/sha.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "font.h"
#include "font_files.h"

/* where the image keeps the small ones; ARIEL_FONTS names another folder, for all of them under their plain names
 * (the tests, a board run's RAM folder) */
#define FONT_DIR "/system/ariel/fonts"
#define FONT_BOOT_DIR "ARIEL/fonts"             /* the CJK files, on the boot partition */
#define FONT_BOOT_DEV "/run/ariel/esp-dev"      /* the boot partition's device, written by the bring-up */
#ifndef FONT_RUN_DIR
#define FONT_RUN_DIR "/run/ariel"               /* the test has its own */
#endif
#define FONT_RAM_DIR FONT_RUN_DIR "/fonts"      /* the CJK files when the boot partition could not take them */
#define FONT_LOCK FONT_RUN_DIR "/fonts.lock"    /* flock(2): boot-fonts works, from before the launcher's first start to its end */
/* how long a writer of the boot partition (ariel-update, a log being saved) is waited for: a choice, above
 * an update's 21 s of 2026-11-22 (os/README/boot-system.md) with the fonts' 57.7 MB added; the same for boot-fonts */
#define FONT_BOOT_WAIT_S 120

static const struct { const char *name; size_t size; const char *sha256; } k_files[] = {
#define F(name, size, sha256) { name, size, sha256 },
	FONT_FILES(F)
#undef F
};
#define NFILES ((int)(sizeof k_files / sizeof k_files[0]))
_Static_assert(sizeof k_files / sizeof k_files[0] == 15, "three families of four weights, then CJK's three");
#define FONT_CJK_FIRST 12
static const uint8_t *g_map[NFILES];    /* under font_open.c's lock */

struct font_file ariel_font_file_of(int kind, int weight, int chinese)
{
	if (kind == FONT_FILE_CJK)      /* light, regular, bold: font_set.c lets no medium through */
		return (struct font_file){ weight == 3 ? FONT_CJK_FIRST + 2 : FONT_CJK_FIRST + weight, chinese ? FONT_CJK_CHINESE : FONT_CJK_JAPANESE };
	return (struct font_file){ kind * 4 + weight, 0 };
}

/* boot-fonts may be putting this very file there: its lock waited for, FONT_BOOT_WAIT_S at most. No lock file: no such
 * system, or no fonts to write */
static void wait_for_boot_fonts(void)
{
	const int f = open(FONT_LOCK, O_RDONLY | O_CLOEXEC);
	if (f < 0)
		return;
	for (int i = 0; i <= FONT_BOOT_WAIT_S * 10 && FONT_OPEN_MUTATION != 6; i++) {
		if (!flock(f, LOCK_SH | LOCK_NB) || errno != EWOULDBLOCK)
			break;
		if (!i)
			printf("[font] the system is writing its fonts on the boot partition: waiting for it\n");
		nanosleep(&(struct timespec){ .tv_nsec = 100000000 }, NULL);
	}
	close(f);
}

/* The boot partition on a mount of its own, read only, and FONT_BOOT_DIR/name opened in it: the open file, and
 * then its mapping, keep the mount. While somebody has the partition mounted read-write the kernel answers
 * EBUSY (fs/super.c, get_tree_bdev_flags: one superblock, one SB_RDONLY). -1 and errno; dev: the device, named in the error */
static int boot_open(const char *name, char *dev, size_t dev_size)
{
	FILE *f = fopen(FONT_BOOT_DEV, "re");
	if (!f)
		return -1;
	const bool said = fgets(dev, (int)dev_size, f) != NULL;
	fclose(f);
	dev[said ? strcspn(dev, "\n") : 0] = 0;
	if (dev[0] != '/') {
		errno = ENODEV;
		return -1;
	}
	int mnt = -1, e = 0;
	for (int i = 0; i <= FONT_BOOT_WAIT_S * 10; i++) {
		int fs = fsopen("vfat", FSOPEN_CLOEXEC);
		if (fs < 0)
			return -1;
		if (!fsconfig(fs, FSCONFIG_SET_STRING, "source", dev, 0) && !fsconfig(fs, FSCONFIG_SET_FLAG, "ro", NULL, 0) &&
		    !fsconfig(fs, FSCONFIG_CMD_CREATE, NULL, NULL, 0))
			mnt = fsmount(fs, FSMOUNT_CLOEXEC, MOUNT_ATTR_RDONLY | MOUNT_ATTR_NOSUID | MOUNT_ATTR_NODEV | MOUNT_ATTR_NOEXEC);
		e = errno;
		close(fs);
		if (mnt >= 0 || e != EBUSY)
			break;
		if (!i)
			printf("[font] the boot partition %s is being written: waiting for it\n", dev);
		nanosleep(&(struct timespec){ .tv_nsec = 100000000 }, NULL);
	}
	if (mnt < 0) {
		errno = e;
		return -1;
	}
	char path[256];
	snprintf(path, sizeof path, FONT_BOOT_DIR "/%s", name);
	const int fd = openat(mnt, path, O_RDONLY | O_CLOEXEC);
	e = errno;
	close(mnt);
	errno = e;
	return fd;
}

const uint8_t *ariel_font_file(int file, size_t *size, char *why, size_t why_size)
{
	*size = k_files[file].size;
	if (g_map[file])
		return g_map[file];
	const char *dir = getenv("ARIEL_FONTS");
	char path[512];
	int fd;
	if (file >= FONT_CJK_FIRST && !(dir && *dir)) {
		char name[128], dev[128] = "";
		const char *dot = strrchr(k_files[file].name, '.');
		snprintf(name, sizeof name, "%.*s-%.8s%s", (int)(dot - k_files[file].name), k_files[file].name, k_files[file].sha256, dot);
		wait_for_boot_fonts();
		snprintf(path, sizeof path, FONT_RAM_DIR "/%s", name);
		fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0) {
			fd = boot_open(name, dev, sizeof dev);
			const int e = errno;
			snprintf(path, sizeof path, FONT_BOOT_DIR "/%s on the boot partition (%s)", name, *dev ? dev : "no " FONT_BOOT_DEV);
			errno = e;
		}
	} else {
		snprintf(path, sizeof path, "%s/%s", dir && *dir ? dir : FONT_DIR, k_files[file].name);
		fd = open(path, O_RDONLY | O_CLOEXEC);
	}
	struct stat st;
	if (fd < 0 || fstat(fd, &st)) {
		snprintf(why, why_size, "the system font file %s cannot be opened: %s", path, strerror(errno));
		if (fd >= 0)
			close(fd);
		return NULL;
	}
	if (st.st_size != (off_t)k_files[file].size) {
		snprintf(why, why_size, "the system font file %s is damaged: %lld bytes, not %zu", path, (long long)st.st_size, k_files[file].size);
		close(fd);
		return NULL;
	}
	void *p = mmap(NULL, k_files[file].size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (p == MAP_FAILED) {
		snprintf(why, why_size, "the system font file %s cannot be mapped: %s", path, strerror(errno));
		return NULL;
	}
	struct timespec a, b;
	clock_gettime(CLOCK_MONOTONIC, &a);
	unsigned char md[SHA256_DIGEST_LENGTH];
	char hex[2 * SHA256_DIGEST_LENGTH + 1];
	SHA256(p, k_files[file].size, md);
	clock_gettime(CLOCK_MONOTONIC, &b);
	for (int i = 0; i < SHA256_DIGEST_LENGTH; i++)
		snprintf(hex + 2 * i, 3, "%02x", md[i]);
	if (strcmp(hex, k_files[file].sha256) && FONT_OPEN_MUTATION != 2) {
		munmap(p, k_files[file].size);
		snprintf(why, why_size, "the system font file %s is damaged: its SHA-256 is %s", path, hex);
		return NULL;
	}
	printf("[font] %s: %zu bytes, checked in %.1f ms\n", path, k_files[file].size,
	       (double)(b.tv_sec - a.tv_sec) * 1e3 + (double)(b.tv_nsec - a.tv_nsec) / 1e6);
	return g_map[file] = p;
}

int ariel_font_files_check(void)
{
	int bad = 0;
	for (int i = 0; i < NFILES; i++) {
		char why[1024];
		size_t size;
		if (!ariel_font_file(i, &size, why, sizeof why) && ++bad)
			printf("[font] %s\n", why);
	}
	printf("[font] %d of the system's %d font files opened\n", NFILES - bad, NFILES);
	return bad;
}
