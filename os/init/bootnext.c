// SPDX-License-Identifier: MIT
/*
 * reboot-to-ariel - reboot once straight back into ArielOS, without passing through another boot entry.
 *
 *   reboot-to-ariel          arm the firmware's one-shot BootNext for the ArielOS boot entry and reboot
 *   reboot-to-ariel --set    arm BootNext only; print "BootNext=0002 (ArielOS)"
 *
 * The firmware's BootOrder is left untouched (the configured default stays the default). The entry is the
 * Boot#### variable named "ArielOS" (or pointing at \EFI\ariel\BOOTX64.EFI), found by scanning
 * the global variables through efivarfs; the module is loaded and mounted when needed.
 * BootNext is the 2-byte boot number with the usual attributes (NV|BS|RT = 0x7); the efivarfs
 * file holds the 4-byte attributes followed by the data. The default action runs /sbin/reboot
 * (busybox) so PID 1 still stops the launcher and unmounts the console's storage cleanly.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define EFIVARS          "/sys/firmware/efi/efivars"
#define EFI_GLOBAL_GUID  "8be4df61-93ca-11d2-aa0d-00e098032b8c"
#define BOOT_ENTRY_NAME  "ArielOS"
#define BOOT_PATH_NEEDLE "EFI\\ariel\\BOOTX64.EFI"
#define MAX_VAR          65536

static void usage(FILE *f)
{
	fprintf(f, "usage: reboot-to-ariel [--set]\n"
	           "  --set    only set UEFI BootNext to the ArielOS boot entry\n"
	           "  (no option) set BootNext and reboot cleanly (BootOrder stays unchanged)\n");
}

static int fail(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	fputs("reboot-to-ariel: ", stderr);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
	va_end(ap);
	return -1;
}

static int dir_exists(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static void var_path(char *out, size_t len, const char *name)
{
	snprintf(out, len, "%s/%s", EFIVARS, name);
}

static ssize_t read_var(const char *name, uint8_t *buf, size_t cap)
{
	char path[PATH_MAX];
	var_path(path, sizeof path, name);
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	ssize_t n = read(fd, buf, cap);
	int e = errno;
	close(fd);
	errno = e;
	return n;
}

static int efivar_present(const char *name)
{
	char path[PATH_MAX];
	struct stat st;
	var_path(path, sizeof path, name);
	return stat(path, &st) == 0;
}

/* /proc/mounts says whether efivarfs is mounted read-only (1), read-write (0) or not found (-1) */
static int efivarfs_readonly(void)
{
	FILE *f = fopen("/proc/mounts", "r");
	if (!f)
		return -1;
	char line[1024];
	int ro = -1;
	while (fgets(line, sizeof line, f)) {
		char dev[256], mnt[512], type[128], opts[512];
		if (sscanf(line, "%255s %511s %127s %511s", dev, mnt, type, opts) != 4)
			continue;
		if (strcmp(mnt, EFIVARS) != 0)
			continue;
		ro = !strncmp(opts, "ro,", 3) || !strcmp(opts, "ro");
		break;
	}
	fclose(f);
	return ro;
}

/* efivarfs is a module (CONFIG_EFIVAR_FS=m) and nothing mounts it at boot: load and mount it */
static int ensure_efivarfs(void)
{
	if (!dir_exists("/sys/firmware/efi"))
		return fail("no EFI runtime (/sys/firmware/efi); this system was not booted through UEFI");
	if (!efivar_present("BootCurrent-" EFI_GLOBAL_GUID)) {
		pid_t pid = fork();
		if (pid < 0)
			return fail("fork: %s", strerror(errno));
		if (pid == 0) {
			execl("/sbin/modprobe", "modprobe", "efivarfs", (char *)NULL);
			execl("/bin/busybox", "busybox", "modprobe", "efivarfs", (char *)NULL);
			_exit(127);
		}
		int st = 0;
		while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
			;
		mkdir(EFIVARS, 0755);
		if (mount("efivarfs", EFIVARS, "efivarfs", 0, NULL) != 0 && errno != EBUSY &&
		    !efivar_present("BootCurrent-" EFI_GLOBAL_GUID))
			return fail("mount efivarfs: %s", strerror(errno));
	}
	if (!efivar_present("BootCurrent-" EFI_GLOBAL_GUID))
		return fail("efivarfs is mounted but BootCurrent is missing");
	if (efivarfs_readonly() == 1) {
		if (mount(NULL, EFIVARS, NULL, MS_REMOUNT, NULL) != 0)
			return fail("efivarfs is read-only and remounting rw failed: %s", strerror(errno));
		if (efivarfs_readonly() == 1)
			return fail("efivarfs is still read-only");
	}
	return 0;
}

/* Boot#### in the EFI global variable GUID; #### is four hex digits */
static int parse_boot_name(const char *name, unsigned *num)
{
	if (strlen(name) != 4 + 4 + 1 + 36)
		return 0;
	if (memcmp(name, "Boot", 4) != 0 || name[8] != '-')
		return 0;
	if (strcasecmp(name + 9, EFI_GLOBAL_GUID) != 0)
		return 0;
	unsigned v = 0;
	for (int i = 0; i < 4; i++) {
		int c = (unsigned char)name[4 + i];
		unsigned d;
		if (c >= '0' && c <= '9')
			d = (unsigned)(c - '0');
		else if (c >= 'A' && c <= 'F')
			d = (unsigned)(c - 'A' + 10);
		else if (c >= 'a' && c <= 'f')
			d = (unsigned)(c - 'a' + 10);
		else
			return 0;
		v = (v << 4) | d;
	}
	*num = v;
	return 1;
}

/* the load option's Description at offset 10 of an efivarfs Boot#### file is UTF-16LE */
static int utf16_eq(const uint8_t *p, size_t avail, const char *s)
{
	size_t n = strlen(s);
	if (avail < 2 * (n + 1))
		return 0;
	for (size_t i = 0; i < n; i++)
		if (p[2 * i] != (uint8_t)s[i] || p[2 * i + 1] != 0)
			return 0;
	return p[2 * n] == 0 && p[2 * n + 1] == 0;
}

/* an ASCII UTF-16LE substring (case-insensitive) at an even offset, as the file path node holds it */
static int utf16_contains_ci(const uint8_t *buf, size_t len, size_t from, const char *needle)
{
	size_t n = strlen(needle);
	for (size_t i = from; i + 2 * n <= len; i += 2) {
		size_t j = 0;
		while (j < n) {
			uint8_t lo = buf[i + 2 * j], hi = buf[i + 2 * j + 1];
			if (hi != 0 || lo > 0x7f || tolower(lo) != tolower((unsigned char)needle[j]))
				break;
			j++;
		}
		if (j == n)
			return 1;
	}
	return 0;
}

static int find_ariel_entry(unsigned *out)
{
	static uint8_t buf[MAX_VAR];
	uint8_t cur[8];
	unsigned current = 0xffff;
	int have_current = 0;
	ssize_t cn = read_var("BootCurrent-" EFI_GLOBAL_GUID, cur, sizeof cur);
	if (cn >= 6) {
		current = (unsigned)cur[4] | ((unsigned)cur[5] << 8);
		have_current = 1;
	}

	DIR *d = opendir(EFIVARS);
	if (!d)
		return fail("open %s: %s", EFIVARS, strerror(errno));
	unsigned best_num = 0;
	int best_score = 0, best_current = 0, found = 0;
	struct dirent *e;
	while ((e = readdir(d))) {
		unsigned num;
		if (!parse_boot_name(e->d_name, &num))
			continue;
		char path[PATH_MAX];
		var_path(path, sizeof path, e->d_name);
		int fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			continue;
		ssize_t n = read(fd, buf, sizeof buf);
		close(fd);
		if (n < 10)
			continue;
		int score = 0;
		if (utf16_eq(buf + 10, (size_t)n - 10, BOOT_ENTRY_NAME))
			score = 2;
		else if (utf16_contains_ci(buf, (size_t)n, 10, BOOT_PATH_NEEDLE))
			score = 1;
		if (!score)
			continue;
		int is_current = have_current && num == current;
		if (!found || score > best_score || (score == best_score && is_current && !best_current) ||
		    (score == best_score && is_current == best_current && num < best_num)) {
			found = 1;
			best_num = num;
			best_score = score;
			best_current = is_current;
		}
	}
	closedir(d);
	if (!found)
		return fail("no EFI boot entry named %s (or pointing at \\%s) in Boot#### variables",
		            BOOT_ENTRY_NAME, BOOT_PATH_NEEDLE);
	*out = best_num;
	return 0;
}

/* BootNext = attributes 0x7 (NV|BS|RT) + UINT16 boot number, through efivarfs */
static int write_bootnext(unsigned num)
{
	char path[PATH_MAX], name[64];
	snprintf(name, sizeof name, "BootNext-%s", EFI_GLOBAL_GUID);
	var_path(path, sizeof path, name);
	if (unlink(path) != 0 && errno != ENOENT)
		return fail("remove old BootNext: %s", strerror(errno));
	uint8_t want[6] = { 0x07, 0x00, 0x00, 0x00, (uint8_t)(num & 0xff), (uint8_t)(num >> 8) };
	int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
	if (fd < 0)
		return fail("create %s: %s", path, strerror(errno));
	ssize_t n = write(fd, want, sizeof want);
	int e = errno;
	close(fd);
	if (n != (ssize_t)sizeof want) {
		unlink(path);
		return fail("write BootNext: %s", n < 0 ? strerror(e) : "short write");
	}
	uint8_t got[6];
	ssize_t m = read_var(name, got, sizeof got);
	if (m != (ssize_t)sizeof got || memcmp(got, want, sizeof want) != 0)
		return fail("BootNext did not read back as written");
	return 0;
}

static void do_reboot(void)
{
	fflush(stdout);
	execl("/sbin/reboot", "reboot", (char *)NULL);
	execl("/bin/busybox", "busybox", "reboot", (char *)NULL);
	fprintf(stderr, "reboot-to-ariel: cannot run reboot: %s\n", strerror(errno));
	_exit(1);
}

int main(int argc, char **argv)
{
	int set_only = 0;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--set"))
			set_only = 1;
		else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
			usage(stdout);
			return 0;
		} else {
			usage(stderr);
			return 2;
		}
	}
	if (ensure_efivarfs() != 0)
		return 1;
	unsigned num;
	if (find_ariel_entry(&num) != 0)
		return 1;
	if (write_bootnext(num) != 0)
		return 1;
	if (set_only) {
		printf("BootNext=%04X (ArielOS)\n", num);
		fflush(stdout);
		return 0;
	}
	printf("BootNext=%04X (ArielOS), rebooting\n", num);
	do_reboot();
	return 1;
}
