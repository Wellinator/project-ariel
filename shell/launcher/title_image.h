/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title installed as a disk image or a package (launcher/title_exe.h), mounted while it runs
 * (sdk/PROPOSAL-pkg-install.md 2C, steps P4a-3 and P4c): what the PS5 does with an installed title's package, at the same place,
 * /mnt/sandbox/pfsmnt/<title id>-app0 (research/storage-layout-spec.md section 2). No display and no GPU:
 * title_image_test runs it with a stand-in for the mount program.
 *
 *   title_image_up    before the title's process: its image mounted by usr/lib/arielos/image-mount, the folder to run in
 *                     run[]. A title that is a plain folder runs from it, nothing mounted. A PS4 title is refused first (TITLE_PS4_WHY). A mount of that name left by
 *                     a launcher that was killed is undone first. false: it cannot start, why[] says so
 *   title_image_down  after its process is reaped, however it ended. "In use" is tried again for a second: a process of
 *                     its group that was just killed may still be going. One left is undone at that title's next start,
 *                     or by PID 1 at the shutdown (os/init/init.c unmount_images)
 *
 * Both wait for the program, on the menu's thread, IMAGE_WAIT_MS at most: a title's drive was read just before
 * (launcher.c launch_place), so a wait that long is a drive that stopped since. The program is left behind then.
 */
#ifndef ARIEL_LAUNCHER_TITLE_IMAGE_H
#define ARIEL_LAUNCHER_TITLE_IMAGE_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "title_exe.h"

#define IMAGE_MOUNT     "/usr/lib/arielos/image-mount"
#define IMAGE_TOP       "/mnt/sandbox/pfsmnt"
#define IMAGE_WAIT_MS   10000
#define TITLE_PS4_WHY   "Ariel cannot run PS4 titles yet"
#define IMAGE_NAME_MAX  32              /* image-mount's */

struct title_image {
	const char *prog, *top;         /* NULL: IMAGE_MOUNT, IMAGE_TOP (the test's stand-ins) */
	int wait_ms;                    /* 0: IMAGE_WAIT_MS */
	char name[IMAGE_NAME_MAX + 1];  /* "": nothing mounted */
};

int memfd_create(const char *name, unsigned flags);     /* glibc declares it only under _GNU_SOURCE */

/* prog a b: its exit code, -1 when it did not end in time, -2 when it could not run; why: the last line it wrote on
 * stderr, or what happened */
static inline int title_image_run(const struct title_image *m, const char *a, const char *b, char *why, size_t n)
{
	const char *const prog = m->prog ? m->prog : IMAGE_MOUNT;
	const int said = memfd_create("image-mount", 1u /* MFD_CLOEXEC */);
	snprintf(why, n, "the disk image's program could not run");
	const pid_t p = fork();
	if (!p) {
		sigset_t none;
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		const int nul = open("/dev/null", O_RDWR);
		if (nul >= 0) {
			dup2(nul, 0);
			dup2(nul, 1);
		}
		dup2(said, 2);
		execl(prog, prog, a, b, (char *)NULL);
		_exit(127);
	}
	int st = 0, rc = p < 0 ? -2 : -1;
	for (int t = 0; p > 0 && rc == -1 && t <= (m->wait_ms ? m->wait_ms : IMAGE_WAIT_MS); t += 5) {
		const pid_t w = waitpid(p, &st, WNOHANG);
		if (w == p)
			rc = WIFEXITED(st) && WEXITSTATUS(st) != 127 ? WEXITSTATUS(st) : -2;
		else if (w < 0 && errno != EINTR)
			rc = -2;
		else
			nanosleep(&(struct timespec){ 0, 5000000 }, NULL);
	}
	if (rc == -1) {
		kill(p, SIGKILL);
		snprintf(why, n, "its drive does not answer");
	} else if (rc >= 0) {
		char b2[512];
		const ssize_t k = said >= 0 ? pread(said, b2, sizeof b2 - 1, 0) : 0;
		b2[k > 0 ? k : 0] = 0;
		b2[strcspn(b2, "\n")] = 0;
		const char *t = strstr(b2, "image-mount: ");
		snprintf(why, n, "%.200s", t == b2 ? b2 + 13 : b2);
	}
	if (said >= 0)
		close(said);
	return rc;
}

static inline void title_image_down(struct title_image *m)
{
	char why[256];
	if (!m->name[0])
		return;
	int rc = 1;
	for (int i = 0; i < 10 && rc > 0; i++) {
		if (i)
			nanosleep(&(struct timespec){ 0, 100000000 }, NULL);
		rc = title_image_run(m, "-u", m->name, why, sizeof why);
		if (rc > 0 && !strstr(why, "in use"))
			break;
	}
	printf("[title] its disk image %s%s\n", rc ? "NOT unmounted: " : "unmounted", rc ? why : "");
	m->name[0] = 0;
}

static inline bool title_image_up(struct title_image *m, const char *dir, const char *id, char *run, size_t n, char *why,
                                  size_t wn)
{
	char image[PATH_MAX + 16];
	m->name[0] = 0;
	snprintf(run, n, "%s", dir);
	const char *const file = title_exe_name(dir);
	if (!strcmp(file, TITLE_EXE))
		return true;
	if (title_is_ps4(dir)) {
		snprintf(why, wn, TITLE_PS4_WHY);
		return false;
	}
	if (!id[0] || strlen(id) > IMAGE_NAME_MAX) {
		snprintf(why, wn, "its title id cannot name a mount");
		return false;
	}
	if ((size_t)snprintf(run, n, "%s/%s-app0", m->top ? m->top : IMAGE_TOP, id) >= n) {
		snprintf(why, wn, "a path too long");
		return false;
	}
	if (!access(run, F_OK))
		title_image_run(m, "-u", id, why, wn);
	snprintf(image, sizeof image, "%.*s/%s", PATH_MAX, dir, file);
	if (title_image_run(m, image, id, why, wn))
		return false;
	snprintf(m->name, sizeof m->name, "%s", id);
	printf("[title] its disk image mounted at %s\n", run);
	return true;
}

#endif /* ARIEL_LAUNCHER_TITLE_IMAGE_H */
