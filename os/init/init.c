/* SPDX-License-Identifier: MIT */
/*
 * ArielOS init, PID 1 (sdk/PROPOSAL-system-image.md point 6; sdk/PROPOSAL-boot-to-launcher.md 1A).
 *
 * The small part that must never fail, compiled:
 *   1. the kernel's file systems (proc, sysfs, devtmpfs, devpts, tmpfs on /run and /tmp) and the
 *      console as stdin / stdout / stderr;
 *   2. the hardware watchdog opened at once and fed every 20 s from this loop for the life of the
 *      system (proposal point 6: armed before the bring-up, sdk/PROPOSAL-watchdog.md amendment);
 *   3. the bring-up, /usr/lib/arielos/bringup (a busybox sh script: the disk, the data partition,
 *      USB, the report, the GPU clock, the network, SSH, the boot log, "ready"), run as a child;
 *   4. then the launcher, supervised (proposal 3A, 4A, 6): started from /system/ariel as
 *      ./shell/ariel_launcher --seconds 0, in its own session, stdin /dev/null, its stdout and
 *      stderr the write end of the log pipe (4b), its pid in
 *      /run/ariel/launcher.pid; started again 1 s after each end, whatever the cause; after 3 ends
 *      within 60 s PID 1 gives up until the next boot and copies both logs to ARIEL/launcher.log on
 *      the ESP. An end that says "no monitor connected" (exit status 20, system/libs/launcher_start.h) is
 *      not one of the 3: it is started again every 3 s until there is one, for ever, with one marker when
 *      the wait begins and one when a frame is on the screen. ARIEL/no-launcher on the
 *      ESP (read by the bring-up) starts nothing: the safe mode.
 *      ARIEL/launcher-test starts the test stand-in /usr/lib/arielos/launcher-stand-in in its place
 *      (the offline test, os/image/qemu-test.sh);
 *   4b. the launcher log (sdk/PROPOSAL-launcher-log.md 1A, 2A): one pipe made at boot (1 MiB,
 *      F_SETPIPE_SZ) whose read end PID 1 keeps open for the life of the system, so a writer never
 *      gets EPIPE (pipe(7), "I/O on pipes and FIFOs": a write with no reader raises SIGPIPE) while
 *      its reader, /usr/lib/arielos/ariel-logd, restarts. ariel-logd (os/logd/) reads it on fd 0,
 *      writes /run/ariel/launcher.log rotated at 32 MiB to launcher.log.1 (64 MiB at most on the
 *      board) and serves a 64 MiB ring to `ariel log` over SSH; it is started before the bring-up
 *      and supervised like the launcher (again 1 s after an end, given up after 3 ends in 60 s;
 *      its own lines in /run/ariel/logd.log). Whenever ariel-logd is not running (the second
 *      before a restart, or for good after a give-up) PID 1 reads the pipe itself and appends it
 *      to launcher.log with the same 32 MiB rotation (a write error: the bytes are counted and
 *      a "[log] N bytes lost" line written once the file works): the log never holds the title,
 *      and the launcher stays on the pipe. Only a pipe that could not be made at boot falls back
 *      to the old file, launcher.log truncated at each start, the previous start's kept as
 *      launcher.log.1, with a FAIL marker;
 *   4c. the system settled (sdk/PROPOSAL-system-update.md, point 3): when the bring-up left
 *      /run/ariel/system-pending (usr/lib/arielos/system-boot), what this start proves is settled once, by
 *      a system-boot child (the rules: trial.h). "good" takes the try counter off the system's boot entry,
 *      or moves a disk of the old layout: the launcher's first frame reached the screen (it writes
 *      LAUNCHER_SHOWN, system/libs/launcher_start.h) and that start has run for 60 s; or, on a counted
 *      start whose launcher never failed, a shutdown was asked with that frame shown; or ARIEL/no-launcher,
 *      at the bring-up's end. "again" gives back the try a counted start used: no monitor three times (once
 *      a start; the launcher goes on being started and the system stays on trial: what comes after can still
 *      make it good, or failed, which takes the try again), or a screen the launcher cannot use (exit status
 *      21, three times in a row: the launcher stays off, no restart), or a shutdown asked before any frame
 *      and any failure. "failed" records why and the board
 *      restarts, so that the loader uses the next try or goes back to the previous system: three other ends
 *      of the launcher, or no first frame 60 s after its start. It also records, and the shutdown goes on,
 *      when one is asked after a failure of the launcher, or a restart before it was ever started. Without a
 *      counter a give-up is what it always was. A shutdown waits for that child, TRIAL_HOLD_MS at most;
 *   5. reap orphans, and shut down cleanly on SIGTERM (busybox reboot) and SIGUSR2 (busybox
 *      poweroff): the launcher first (SIGTERM, it ends its title; SIGKILL after 5 s), then SSH, the
 *      mounts, the launcher's log to the ESP, then the kernel's reboot or power off (proposal 5A).
 *      A drive that does not answer cannot hold it: its unmount is given 30 s (in_time.h), and when
 *      one was left the kernel's own shutdown of the devices 20 s, then a restart without it;
 *   6. the power button (proposal 5A): the ACPI input devices named "Power Button" that report
 *      KEY_POWER (drivers/acpi/button.c:32, 579, 619), opened before the bring-up; a press is the
 *      SIGUSR2 power off. The loop waits in poll(2) on a signalfd and those devices.
 *
 * Every line goes to /run/ariel/init.log (ARIEL/boot.log at the bring-up's saves), the serial line
 * and tty1, in the sh init's format: "ARIEL-INIT: <step> ok|FAIL [detail] [t=<uptime>s]". PID 1
 * must never exit (the kernel panics): every failure is a marker and the boot goes on.
 *
 * The serial line stays open in PID 1 (never closed, O_NONBLOCK): on the board each close of
 * /dev/ttyS0 waited about 30 s for output that never drained (the tty's closing_wait,
 * drivers/tty/tty_port.c tty_port_init; the sh init wrote it from background subshells).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "log_drain.h"
#include "in_time.h"
#include "trial.h"
#include "launcher_start.h"     /* system/libs: what the launcher says of its start */

#define LOG        "/run/ariel/init.log"
#define BRINGUP    "/usr/lib/arielos/bringup"
#define WD_HOOK    "/run/ariel/watchdog-test"   /* written by the bring-up from ARIEL/watchdog-test */
#define FEED_EVERY 20                           /* s: a third of sp5100_tco's 60 s, 2/3 of i6300esb's 30 */
/* the launcher (sdk/PROPOSAL-boot-to-launcher.md 3A, 4A, 6) */
#define L_DIR      "/system/ariel"
#define L_PROG     "./shell/ariel_launcher"
#define L_STAND_IN "/usr/lib/arielos/launcher-stand-in"
#define L_LOG      "/run/ariel/launcher.log"
#define L_LOG1     "/run/ariel/launcher.log.1"
#define L_PID      "/run/ariel/launcher.pid"
/* the launcher log (sdk/PROPOSAL-launcher-log.md 1A) */
#define LOGD       "/usr/lib/arielos/ariel-logd"
#define LOGD_OUT   "/run/ariel/logd.log"        /* ariel-logd's own lines (starts and errors) */
#define PIPE_SIZE  (1 << 20)                    /* F_SETPIPE_SZ; the default pipe-max-size is 1 MiB (pipe(7)) */
#define LOG_ROTATE (32 << 20)                   /* launcher.log -> .1 at this size: ariel-logd's default */
#define SETTLE_MS  500                          /* the pipe's last bytes, before a copy to the ESP */
#define L_NONE     "/run/ariel/no-launcher"     /* written by the bring-up from ARIEL/no-launcher */
#define L_TEST     "/run/ariel/launcher-test"   /* written by the bring-up from ARIEL/launcher-test */
#define ESP_DEV    "/run/ariel/esp-dev"         /* the ESP's device, written by the bring-up */
#define ESP_DIR    "/mnt/esp"
#define UPDATE_LOCK "/run/ariel/update.lock"    /* flock(2) on it: ariel-update, boot-fonts or system-boot works on the boot partition */
#define AGAIN_MS   1000                         /* an end -> started again 1 s later */
                                                /* ... unless GIVE_UP_N ends fall within GIVE_UP_MS (trial.h):
                                                 * given up until the next boot */
#define STOP_MS    5000                         /* the shutdown's SIGTERM -> SIGKILL */
#define DRIVES_MS  30000                        /* the drives' unmounts together: what the kernel gives one disk
                                                 * command before it resets the device (SD_TIMEOUT, drivers/scsi/sd.h) */
#define DOWN_MS    20000                        /* reboot(2) with a drive left: its device_shutdown may wait for it */
/* the system settled (step 4c) */
#define S_PROG     "/usr/lib/arielos/system-boot"
#define S_PENDING  "/run/ariel/system-pending"  /* trial | alone | move, written by the bring-up's system-boot */
#define LOG_KEEP   (256 * 1024)                 /* the last bytes of each log copied to the ESP */
/* the power button (proposal 5A): drivers/acpi/button.c ACPI_BUTTON_DEVICE_NAME_POWER */
#define PB_NAME    "Power Button"
#define PB_MAX     4                            /* ACPI has two kinds (PNP0C0C, LNXPWRBN): room for both */

static int g_serial = -1, g_wd = -1;

static void put(int fd, const char *s, size_t n)
{
	while (n) {
		ssize_t w = write(fd, s, n);
		if (w <= 0)
			return;         /* a full serial buffer drops the rest, never blocks PID 1 */
		s += w;
		n -= (size_t)w;
	}
}

static void say(const char *fmt, ...)
{
	char line[1024];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line) - 1, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if ((size_t)n > sizeof(line) - 2)
		n = (int)sizeof(line) - 2;
	line[n++] = '\n';
	int f = open(LOG, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
	if (f >= 0) {
		put(f, line, (size_t)n);
		close(f);
	}
	if (g_serial >= 0)
		put(g_serial, line, (size_t)n);
	int t = open("/dev/tty1", O_WRONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
	if (t >= 0) {
		put(t, line, (size_t)n);
		close(t);
	}
}

/* the first word of a file, or "?" */
static const char *word(const char *path, char *buf, size_t len)
{
	int f = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t n = f >= 0 ? read(f, buf, len - 1) : -1;
	if (f >= 0)
		close(f);
	if (n <= 0) {
		snprintf(buf, len, "?");
		return buf;
	}
	buf[n] = 0;
	buf[strcspn(buf, " \n")] = 0;
	return buf;
}

/* a whole first line of a file (the watchdog's identity has spaces), or "?" */
static const char *line1(const char *path, char *buf, size_t len)
{
	int f = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t n = f >= 0 ? read(f, buf, len - 1) : -1;
	if (f >= 0)
		close(f);
	if (n <= 0) {
		snprintf(buf, len, "?");
		return buf;
	}
	buf[n] = 0;
	buf[strcspn(buf, "\n")] = 0;
	return buf;
}

/* "ARIEL-INIT: <what> [t=<uptime>s]", the uptime as /proc/uptime writes it */
static void mark(const char *fmt, ...)
{
	char what[900], up[32];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(what, sizeof(what), fmt, ap);
	va_end(ap);
	say("ARIEL-INIT: %s [t=%ss]", what, word("/proc/uptime", up, sizeof(up)));
}

static int mnt(const char *src, const char *dst, const char *type, unsigned long flags, const char *opts,
               char *failed, size_t len)
{
	if (mount(src, dst, type, flags, opts) == 0 || errno == EBUSY)
		return 0;
	size_t u = strlen(failed);
	snprintf(failed + u, len - u, " %s (%s)", dst, strerror(errno));
	return -1;
}

/* step 1: the kernel's file systems (devtmpfs is not mounted by the kernel for an initramfs) */
static void mounts(void)
{
	char failed[512] = "";
	int bad = 0;
	bad |= mnt("proc", "/proc", "proc", 0, NULL, failed, sizeof(failed));
	bad |= mnt("sysfs", "/sys", "sysfs", 0, NULL, failed, sizeof(failed));
	bad |= mnt("devtmpfs", "/dev", "devtmpfs", 0, NULL, failed, sizeof(failed));
	mkdir("/dev/pts", 0755);
	bad |= mnt("devpts", "/dev/pts", "devpts", 0, "gid=5,mode=620,ptmxmode=666", failed, sizeof(failed));
	bad |= mnt("tmpfs", "/run", "tmpfs", MS_NOSUID | MS_NODEV, "mode=0755", failed, sizeof(failed));
	bad |= mnt("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV, "mode=1777", failed, sizeof(failed));
	int c = open("/dev/console", O_RDWR | O_NOCTTY);
	if (c >= 0) {
		dup2(c, 0);
		dup2(c, 1);
		dup2(c, 2);
		if (c > 2)
			close(c);
	}
	mkdir("/run/ariel", 0755);
	g_serial = open("/dev/ttyS0", O_WRONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
	char ver[128];
	say("ArielOS %s, init", line1("/etc/arielos-version", ver, sizeof(ver)));
	if (bad)
		mark("mounts FAIL%s", failed);
	else
		mark("mounts ok");
}

/* the hardware watchdog (sdk/PROPOSAL-watchdog.md): the lowest /sys/class/watchdog/watchdogN,
 * opened once on a close-on-exec descriptor (no child inherits it) and never closed; the kernel
 * has WATCHDOG_NOWAYOUT, so from here on only a clean reboot or power-off stops it (the driver's
 * reboot notifier). The timeout is the driver's default. */
static void watchdog(void)
{
	DIR *d = opendir("/sys/class/watchdog");
	int best = -1;
	struct dirent *e;
	while (d && (e = readdir(d))) {
		int n;
		char tail;
		if (sscanf(e->d_name, "watchdog%d%c", &n, &tail) == 1 && (best < 0 || n < best))
			best = n;
	}
	if (d)
		closedir(d);
	if (best < 0) {
		mark("watchdog skipped: none");
		return;
	}
	char p[96], dev[32], id[128], to[32], nwo[32], bs[32];
	snprintf(dev, sizeof(dev), "/dev/watchdog%d", best);
	snprintf(p, sizeof(p), "/sys/class/watchdog/watchdog%d/identity", best);
	line1(p, id, sizeof(id));
	g_wd = open(dev, O_WRONLY | O_CLOEXEC);
	if (g_wd < 0) {
		mark("watchdog FAIL open %s (%s): %s", dev, id, strerror(errno));
		return;
	}
	snprintf(p, sizeof(p), "/sys/class/watchdog/watchdog%d/timeout", best);
	word(p, to, sizeof(to));
	snprintf(p, sizeof(p), "/sys/class/watchdog/watchdog%d/nowayout", best);
	word(p, nwo, sizeof(nwo));
	snprintf(p, sizeof(p), "/sys/class/watchdog/watchdog%d/bootstatus", best);
	word(p, bs, sizeof(bs));
	mark("watchdog ok %s, timeout %s s, nowayout %s, bootstatus %s (%s)", id, to, nwo, bs, dev);
}

/* the power button's input devices (step 6 above) */
static struct {
	int fd;                         /* -1: gone */
	char dev[32];
} g_pb[PB_MAX];
static int g_npb;

static int has_key(int fd, int key)
{
	unsigned char bits[KEY_MAX / 8 + 1];
	memset(bits, 0, sizeof(bits));
	if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0)
		return 0;
	return (bits[key / 8] >> (key % 8)) & 1;
}

/* every /dev/input/event* named "Power Button" with KEY_POWER: the ACPI button driver registers
 * them at its initcall, before PID 1 runs, so devtmpfs already has their nodes */
static void power_button(void)
{
	char found[512] = "";
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	while (d && (e = readdir(d)) && g_npb < PB_MAX) {
		if (strncmp(e->d_name, "event", 5) || strlen(e->d_name) > 16)
			continue;
		char dev[32], name[64] = "", phys[64] = "";
		snprintf(dev, sizeof(dev), "/dev/input/%.16s", e->d_name);
		const int fd = open(dev, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0 || strcmp(name, PB_NAME) ||
		    !has_key(fd, KEY_POWER)) {
			close(fd);
			continue;
		}
		if (ioctl(fd, EVIOCGPHYS(sizeof(phys) - 1), phys) < 0)
			snprintf(phys, sizeof(phys), "?");
		g_pb[g_npb].fd = fd;
		snprintf(g_pb[g_npb].dev, sizeof(g_pb[g_npb].dev), "%s", dev);
		g_npb++;
		size_t u = strlen(found);
		snprintf(found + u, sizeof(found) - u, "%s%s (%s)", u ? ", " : "", dev, phys);
	}
	if (d)
		closedir(d);
	if (g_npb)
		mark("powerbutton ok " PB_NAME ": %s", found);
	else
		mark("powerbutton FAIL none: no input device named " PB_NAME " with KEY_POWER");
}

/* a press (KEY_POWER down) on button i: 1; a device gone is closed and left out of the poll */
static int power_pressed(int i)
{
	struct input_event ev[16];
	int pressed = 0;
	ssize_t r;
	while ((r = read(g_pb[i].fd, ev, sizeof(ev))) > 0) {
		for (size_t k = 0; k < (size_t)r / sizeof(ev[0]); k++)
			if (ev[k].type == EV_KEY && ev[k].code == KEY_POWER && ev[k].value == 1)
				pressed = 1;
	}
	if (r < 0 && errno != EAGAIN && errno != EINTR) {
		mark("powerbutton FAIL %s: %s, no longer read", g_pb[i].dev, strerror(errno));
		close(g_pb[i].fd);
		g_pb[i].fd = -1;
	}
	return pressed;
}

static void feed(void)
{
	if (g_wd >= 0)
		put(g_wd, "\n", 1);
}

static pid_t start_bringup(const sigset_t *old)
{
	pid_t pid = fork();
	if (pid == 0) {
		sigprocmask(SIG_SETMASK, old, NULL);
		execl("/bin/sh", "sh", BRINGUP, (char *)NULL);
		_exit(127);
	}
	if (pid < 0)
		mark("bringup FAIL fork: %s", strerror(errno));
	return pid;
}

static int64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void sleep_ms(int ms)
{
	struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 };
	nanosleep(&t, NULL);
}

/* "exit N" or "signal S" */
static const char *how_ended(int st, char *buf, size_t len)
{
	if (WIFEXITED(st))
		snprintf(buf, len, "exit %d", WEXITSTATUS(st));
	else if (WIFSIGNALED(st))
		snprintf(buf, len, "signal %d", WTERMSIG(st));
	else
		snprintf(buf, len, "status 0x%x", st);
	return buf;
}

static struct {
	pid_t pid;                      /* running, or 0 */
	int starts;                     /* this boot */
	int test;                       /* the stand-in (ARIEL/launcher-test) */
	int off;                        /* given up, skipped, or stopped by the shutdown: never again */
	int64_t started;                /* ms, the running start's */
	int64_t again;                  /* ms, the next start (0: none due) */
	struct give_up last;            /* its last ends (trial.h) */
	int waits;                      /* for a monitor: said, and its starts are not until one shows a frame */
} L;

static struct {
	struct trial t;                 /* what there is to settle (trial.h) */
	pid_t pid;                      /* system-boot running, or 0 */
	enum trial_act act;             /* what it does */
	int restart;                    /* the board's restart after a failure is asked for (the main loop does it) */
} S;

/* the launcher log's pipe (step 4b): [0] the read end, [1] the write end; both kept by PID 1 for
 * the life of the system, both close-on-exec (only dup2 hands them on). -1: no pipe, the
 * launcher writes the old file */
static int g_lp[2] = { -1, -1 };

static struct {
	pid_t pid;                      /* running, or 0 */
	int starts;
	int off;                        /* given up (or no pipe): never started again this boot */
	int64_t started, again;
	int64_t ends[GIVE_UP_N];
	int nends;
} D;

/* the pipe, once at boot. A refused 1 MiB is a marker and the default size is kept: fcntl(2)
 * F_SETPIPE_SZ, "Changing the capacity of a pipe" (EPERM above /proc/sys/fs/pipe-max-size without
 * CAP_SYS_RESOURCE, EBUSY when the pipe holds more than the new size; fs/pipe.c pipe_set_size) */
static void log_pipe(void)
{
	if (pipe2(g_lp, O_CLOEXEC)) {
		g_lp[0] = g_lp[1] = -1;
		D.off = 1;
		mark("logd FAIL pipe: %s; the launcher log is the old file (" L_LOG ", truncated at each start)",
		     strerror(errno));
		return;
	}
	/* the read end non-blocking: PID 1 reads it while ariel-logd is down and must never wait
	 * on it (one open file description: ariel-logd sets the same flag) */
	fcntl(g_lp[0], F_SETFL, fcntl(g_lp[0], F_GETFL) | O_NONBLOCK);
	if (fcntl(g_lp[1], F_SETPIPE_SZ, PIPE_SIZE) < 0)
		mark("logd FAIL F_SETPIPE_SZ %d: %s; the pipe kept at %d bytes", PIPE_SIZE, strerror(errno),
		     fcntl(g_lp[1], F_GETPIPE_SZ));
	D.again = now_ms();
}

static void start_logd(const sigset_t *old)
{
	D.again = 0;
	D.starts++;
	pid_t pid = fork();
	if (pid == 0) {
		sigprocmask(SIG_SETMASK, old, NULL);
		setsid();
		dup2(g_lp[0], 0);       /* dup2 clears close-on-exec on the copy */
		int o = open(LOGD_OUT, O_WRONLY | O_CREAT | O_APPEND, 0644);
		if (o >= 0) {
			dup2(o, 1);
			dup2(o, 2);
			if (o > 2)
				close(o);
		}
		execl(LOGD, "ariel-logd", (char *)NULL);
		dprintf(2, "ariel-logd: exec " LOGD ": %s\n", strerror(errno));
		_exit(127);
	}
	if (pid < 0) {
		mark("logd FAIL fork: %s", strerror(errno));
		D.again = now_ms() + AGAIN_MS;
		return;
	}
	D.pid = pid;
	D.started = now_ms();
	mark("logd started pid %d (start %d)", pid, D.starts);
}

/* ariel-logd ended: again in 1 s, or given up; either way PID 1 reads the pipe meanwhile
 * (drain_pipe) */
static void logd_ended(int st)
{
	const int64_t t = now_ms();
	char how[48];
	how_ended(st, how, sizeof(how));
	D.pid = 0;
	if (D.nends == GIVE_UP_N) {
		memmove(D.ends, D.ends + 1, sizeof(D.ends[0]) * (GIVE_UP_N - 1));
		D.nends--;
	}
	D.ends[D.nends++] = t;
	const long ran = (long)(t - D.started);
	if (D.nends == GIVE_UP_N && t - D.ends[0] <= GIVE_UP_MS) {
		D.off = 1;
		mark("logd FAIL gave up: %d ends in %d s (last: %s after %ld.%01ld s); PID 1 reads the pipe into "
		     L_LOG " from now on, no network copy (why: " LOGD_OUT ")", GIVE_UP_N,
		     GIVE_UP_MS / 1000, how, ran / 1000, ran % 1000 / 100);
		return;
	}
	mark("logd ended: %s after %ld.%01ld s, started again in %d s", how, ran / 1000, ran % 1000 / 100,
	     AGAIN_MS / 1000);
	D.again = t + AGAIN_MS;
}

/* while ariel-logd is not running (D.pid == 0: never while it runs, so the two never read at
 * once): the pipe into launcher.log with ariel-logd's rotation (log_drain.h), so a writer is
 * never held and ariel-logd, back, appends after it */
static unsigned long long g_log_dropped;
static void drain_pipe(void)
{
	log_drain(g_lp[0], L_LOG, L_LOG1, LOG_ROTATE, &g_log_dropped);
}

/* the pipe's last bytes into the file before a copy to the ESP: up to SETTLE_MS for ariel-logd
 * to read them, or read here when it is not running (FIONREAD on a pipe: the bytes in it,
 * fs/pipe.c pipe_ioctl) */
static void settle_log(void)
{
	if (g_lp[0] < 0)
		return;
	const int64_t end = now_ms() + SETTLE_MS;
	int n = 0;
	while (ioctl(g_lp[0], FIONREAD, &n) == 0 && n > 0 && now_ms() < end) {
		if (D.pid > 0)
			sleep_ms(10);
		else
			drain_pipe();
	}
}

/* the launcher's output goes through the pipe whenever the pipe exists: ariel-logd or, while it
 * is down or given up, PID 1 reads it (the old unbounded file only without a pipe) */
static int log_piped(void)
{
	return g_lp[1] >= 0;
}

/* the last LOG_KEEP bytes of a file into fd, after a heading */
static void copy_tail(int out, const char *path, const char *heading)
{
	char buf[8192];
	int f = open(path, O_RDONLY | O_CLOEXEC);
	struct stat st;
	if (f < 0 || fstat(f, &st)) {
		int n = snprintf(buf, sizeof(buf), "---- %s: none ----\n", heading);
		put(out, buf, (size_t)n);
		if (f >= 0)
			close(f);
		return;
	}
	off_t skip = st.st_size > LOG_KEEP ? st.st_size - LOG_KEEP : 0;
	int n = skip ? snprintf(buf, sizeof(buf), "---- %s, its first %lld bytes left out ----\n", heading,
	                        (long long)skip)
	             : snprintf(buf, sizeof(buf), "---- %s ----\n", heading);
	put(out, buf, (size_t)n);
	lseek(f, skip, SEEK_SET);
	ssize_t r;
	while ((r = read(f, buf, sizeof(buf))) > 0)
		put(out, buf, (size_t)r);
	close(f);
}

/* Is the boot partition being updated? The file stays when nobody holds it (usr/lib/arielos/system-slots, ss_lock). */
static int update_runs(void)
{
	const int f = open(UPDATE_LOCK, O_RDONLY | O_CLOEXEC);
	const int held = f >= 0 && flock(f, LOCK_SH | LOCK_NB) && errno == EWOULDBLOCK;
	if (f >= 0)
		close(f);
	return held;
}

/* both launcher logs to ARIEL/launcher.log on the ESP (proposal 4A), on a give-up and a shutdown. A title that outlived
 * the launcher may hold the partition read only, with a system font open (system/libs/font_files.c): the kernel then answers
 * EBUSY to a read-write mount, so it is joined read only, made writable for the log and read only again. Not while an update
 * runs or the system writes its fonts (UPDATE_LOCK; usr/lib/arielos/boot-fonts, for tens of seconds at the first start of a
 * new system): the partition is then its own, and its read-only check must stay one. A give-up's log is saved when they
 * end (PID 1's loop, each LOG_AGAIN_MS): of a new system that does not come up it is what says why */
#define LOG_AGAIN_MS 1000
static const char *g_log_waits;                 /* the save that waits; NULL: none */
static void save_launcher_log(const char *why)
{
	g_log_waits = NULL;
	char dev[128], up[32];
	settle_log();           /* the launcher's last lines, still in the pipe at its end */
	word(ESP_DEV, dev, sizeof(dev));
	if (dev[0] != '/') {
		mark("launcher log FAIL not saved (%s): no ESP device", why);
		return;
	}
	int e = mount(dev, ESP_DIR, "vfat", 0, NULL) ? errno : 0;
	if (e == EBUSY && update_runs()) {
		g_log_waits = why;
		mark("launcher log waits (%s): %s is held by an update or by the writing of the fonts (%s)", why, dev, UPDATE_LOCK);
		return;
	}
	const int held = e == EBUSY && !mount(dev, ESP_DIR, "vfat", MS_RDONLY, NULL);
	if (held && (e = mount(NULL, ESP_DIR, NULL, MS_REMOUNT, NULL) ? errno : 0))
		umount(ESP_DIR);
	if (e) {
		mark("launcher log FAIL not saved (%s): mount %s: %s", why, dev, strerror(e));
		return;
	}
	mkdir(ESP_DIR "/ARIEL", 0755);
	int f = open(ESP_DIR "/ARIEL/launcher.log", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	int ok = f >= 0;
	if (ok) {
		char head[160];
		int n = snprintf(head, sizeof(head), "ArielOS launcher log, saved at the %s, %d start(s) this boot [t=%ss]\n",
		                 why, L.starts, word("/proc/uptime", up, sizeof(up)));
		put(f, head, (size_t)n);
		/* the same two files either way: rotated by size (ariel-logd) or per start (the fallback) */
		copy_tail(f, L_LOG1, "the older file (launcher.log.1)");
		copy_tail(f, L_LOG, "the newer file (launcher.log)");
		ok = fsync(f) == 0;
		close(f);
	}
	int um = held ? mount(NULL, ESP_DIR, NULL, MS_REMOUNT | MS_RDONLY, NULL) : 0;
	um |= umount(ESP_DIR);
	if (ok && um == 0)
		mark("launcher log ok ARIEL/launcher.log (%s)", why);
	else
		mark("launcher log FAIL (%s): %s", why, !ok ? "write" : "umount");
}

static void start_launcher(const sigset_t *old)
{
	L.again = 0;
	const int piped = log_piped();
	if (!piped)
		rename(L_LOG, L_LOG1);  /* the fallback: one file per start (ariel-logd rotates by size) */
	trial_starts(LAUNCHER_SHOWN);
	L.starts++;
	pid_t pid = fork();
	if (pid == 0) {
		sigprocmask(SIG_SETMASK, old, NULL);
		setsid();
		int n = open("/dev/null", O_RDONLY);
		if (n > 0) {
			dup2(n, 0);
			close(n);
		}
		int o = piped ? dup(g_lp[1]) : open(L_LOG, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (o >= 0) {
			dup2(o, 1);
			dup2(o, 2);
			if (o > 2)
				close(o);
		}
		char up[32];
		dprintf(1, "ARIEL-LAUNCHER: start %d%s [t=%ss]\n", L.starts, L.test ? ", the stand-in" : "",
		        word("/proc/uptime", up, sizeof(up)));
		if (chdir(L_DIR)) {
			dprintf(1, "ARIEL-LAUNCHER: cd %s: %s\n", L_DIR, strerror(errno));
			_exit(126);
		}
		if (L.test)
			execl("/bin/sh", "sh", L_STAND_IN, "--seconds", "0", (char *)NULL);
		else
			execl(L_PROG, "ariel_launcher", "--seconds", "0", (char *)NULL);
		dprintf(1, "ARIEL-LAUNCHER: exec: %s\n", strerror(errno));
		_exit(127);
	}
	if (pid < 0) {
		mark("launcher FAIL fork: %s", strerror(errno));
		L.again = now_ms() + AGAIN_MS;
		return;
	}
	L.pid = pid;
	L.started = now_ms();
	int f = open(L_PID, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (f >= 0) {
		dprintf(f, "%d\n", pid);
		close(f);
	}
	if (L.waits)
		return;                 /* one each 3 s, for as long as there is no monitor: the log is in RAM */
	mark("launcher started pid %d (start %d%s)%s", pid, L.starts,
	     L.test ? ", the stand-in: ARIEL/launcher-test" : "",
	     piped ? "" : ", log FAIL: the old file (no pipe)");
}

/* the launcher that runs has had a frame on the screen */
static int launcher_shown(void)
{
	return trial_shown(LAUNCHER_SHOWN, L.pid);
}

/* The try is being given back: no launcher meanwhile, so that no second child of step 4c is needed before the first has
 * ended (two would write the boot partition in any order). Its end wakes the loop (SIGCHLD). */
static int launcher_held(void)
{
	return S.pid > 0 && S.act == TRIAL_AGAIN;
}

/* step 4c: what the bring-up left to settle */
static void read_pending(void)
{
	char w[16];
	word(S_PENDING, w, sizeof(w));
	S.t.kind = !strcmp(w, "trial") ? TRIAL_COUNTED : !strcmp(w, "alone") ? TRIAL_ALONE :
	           !strcmp(w, "move") ? TRIAL_MOVE : TRIAL_NONE;
}

static void settle_system(enum trial_act a, const sigset_t *old)
{
	if (a == TRIAL_WAIT)
		return;
	if (a != TRIAL_AGAIN)           /* that one may leave the system on trial (trial_end) */
		S.t.kind = TRIAL_NONE;
	S.act = a;
	if (a == TRIAL_ENDED || a == TRIAL_HUNG)
		S.restart = 1;
	pid_t pid = fork();
	if (pid == 0) {
		sigprocmask(SIG_SETMASK, old, NULL);
		setsid();
		const int n = open("/dev/null", O_RDWR);        /* its lines go to init.log and the serial line */
		if (n >= 0) {
			dup2(n, 0);
			dup2(n, 1);
			dup2(n, 2);
		}
		execl("/bin/sh", "sh", S_PROG, a == TRIAL_GOOD ? "good" : a == TRIAL_AGAIN ? "again" : "failed",
		      a == TRIAL_ENDED ? "launcher-ended" : a == TRIAL_HUNG ? "launcher-hung" :
		      a == TRIAL_SPENT ? "unknown" : (char *)NULL, (char *)NULL);
		_exit(127);
	}
	if (pid < 0) {
		mark("system FAIL fork: %s", strerror(errno));
		return;
	}
	S.pid = pid;
}

static void settled(int st)
{
	char how[48];
	S.pid = 0;
	if (!WIFEXITED(st) || WEXITSTATUS(st))
		mark("system FAIL not settled: %s (why: the ARIEL-SYSTEM line in " LOG ")", how_ended(st, how, sizeof(how)));
	else if (S.act == TRIAL_GOOD)
		mark("system ok settled: this start is a good one");
	else if (S.act == TRIAL_AGAIN)
		mark("system ok no evidence: the try this start used is given back");
	else if (S.act == TRIAL_SPENT)
		mark("system ok recorded: a restart before the launcher was started, the try is used");
	else
		mark("system ok recorded: this start failed (%s)", S.act == TRIAL_HUNG ? "the launcher hung" : "the launcher ended");
}

/* the launcher ended by itself (not by the shutdown): again in 1 s, or given up (3A); with no monitor again in
 * TRIAL_MONITOR_MS, always */
static void launcher_ended(int st, const sigset_t *old)
{
	const int64_t t = now_ms();
	char how[48];
	how_ended(st, how, sizeof(how));
	L.pid = 0;
	unlink(L_PID);
	const int status = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
	const int gives_up = trial_gives_up(&L.last, status, t);
	const long ran = (long)(t - L.started);
	const int trial = S.t.kind == TRIAL_COUNTED;    /* its rules are trial.h's, with no window */
	const char *const blind = trial_blind(status);
	const enum trial_act a = trial_end(&S.t, status);
	if (status == LAUNCHER_NO_MONITOR) {
		if (!L.waits) {
			mark("launcher waits: %s (%s), started again every %d s until there is one; said once", blind, how,
			     TRIAL_MONITOR_MS / 1000);
			say("ArielOS: no monitor connected: the launcher starts by itself when there is one; SSH stays on");
		}
		L.waits = 1;
		L.again = t + TRIAL_MONITOR_MS;
		settle_system(a, old);  /* the try given back, once; else nothing */
		return;
	}
	L.waits = 0;
	if (a != TRIAL_WAIT) {
		L.off = 1;
		if (a == TRIAL_AGAIN) {
			mark("launcher skipped: %s, %d times (%s)", blind, TRIAL_ENDS, how);
			say("ArielOS: %s: this new system stays on trial and this start does not count; connect another one and restart. SSH stays on",
			    blind);
		} else {
			mark("launcher FAIL gave up: %d ends in %d s (last: %s after %ld.%01ld s)", GIVE_UP_N,
			     (int)((t - L.last.ends[0]) / 1000), how, ran / 1000, ran % 1000 / 100);
			say("ArielOS: this new system never brought its launcher up: restarting, the boot loader tries it again or goes back");
		}
		save_launcher_log(a == TRIAL_AGAIN ? blind : "give-up on trial");
		settle_system(a, old);
		return;
	}
	if (!trial && gives_up) {
		L.off = 1;
		mark("launcher FAIL gave up: %d ends in %d s (last: %s after %ld.%01ld s)", GIVE_UP_N,
		     GIVE_UP_MS / 1000, how, ran / 1000, ran % 1000 / 100);
		say("ArielOS: the launcher is not started again until the next boot; SSH stays on; its log: ARIEL/launcher.log");
		save_launcher_log("give-up");
		return;
	}
	mark("launcher ended: %s after %ld.%01ld s, started again in %d s", how, ran / 1000, ran % 1000 / 100,
	     AGAIN_MS / 1000);
	L.again = t + AGAIN_MS;
}

/* one wait step of the shutdown: ariel-logd reaped if it ended (not started again: the system is
 * going down), and the pipe read here while it is not running, so a launcher writing its last
 * lines is never held (the rule of sdk/PROPOSAL-launcher-log.md) */
static void stop_wait_step(void)
{
	int st = 0;
	if (D.pid > 0 && waitpid(D.pid, &st, WNOHANG) == D.pid) {
		char how[48];
		mark("logd ended during the shutdown: %s", how_ended(st, how, sizeof(how)));
		D.pid = 0;
	}
	if (D.pid == 0 && g_lp[0] >= 0)
		drain_pipe();
	sleep_ms(50);
}

/* the shutdown's first step (5A): SIGTERM, the launcher ends its title and exits; SIGKILL after 5 s */
static void stop_launcher(void)
{
	L.off = 1;
	L.again = 0;
	if (L.pid <= 0)
		return;
	const int64_t t0 = now_ms();
	kill(L.pid, SIGTERM);
	int st = 0;
	pid_t p = 0;
	while ((p = waitpid(L.pid, &st, WNOHANG)) == 0 && now_ms() - t0 < STOP_MS)
		stop_wait_step();
	if (p == L.pid) {
		char how[48];
		const long ms = (long)(now_ms() - t0);
		mark("launcher stopped: %s after SIGTERM, %ld.%01ld s", how_ended(st, how, sizeof(how)), ms / 1000,
		     ms % 1000 / 100);
	} else {
		kill(-L.pid, SIGKILL);          /* its session's group (setsid) */
		kill(L.pid, SIGKILL);
		for (int i = 0; i < 40 && (p = waitpid(L.pid, &st, WNOHANG)) == 0; i++)
			stop_wait_step();
		mark("launcher FAIL stopped by SIGKILL: no end %d s after SIGTERM%s", STOP_MS / 1000,
		     p == L.pid ? "" : " (not reaped after SIGKILL either)");
	}
	L.pid = 0;
	unlink(L_PID);
}

static void unmount_said(const char *m, int e, char *failed, size_t len)
{
	if (!e)
		return;
	size_t u = strlen(failed);
	snprintf(failed + u, len - u, " %s (%s)", m, e == IN_TIME_STUCK ? "its drive does not answer" : strerror(e));
}
/* m's file system written back, and no other (syncfs(2)): it waits for its own drive only */
static void write_back(const char *m)
{
	const int f = open(m, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (f >= 0) {
		syncfs(f);
		close(f);
	}
}
/* 0 or errno; EINVAL: not a mount point. umount(2) writes a file system back only as its last mount goes: one that stays
 * (EBUSY: a process holds a file open there, an SSH session or an ariel_copy) is written back here, since reboot(2)
 * writes nothing */
static int unmount_do(const void *m)
{
	if (umount(m) == 0 || errno == EINVAL || errno == ENOENT)
		return 0;
	const int e = errno;
	write_back(m);
	return e;
}
static void unmount(const char *m, char *failed, size_t len)
{
	unmount_said(m, unmount_do(m), failed, len);
}
/* the NVMe SSD's games (usr/lib/arielos/ext1-mount, sdk/PROPOSAL-nvme-games.md step 3), both
 * read only: the bind at /mnt/ext1 first, then the home subvolume it was bound from. During
 * a copy onto the SSD (usr/lib/arielos/ext1-write, step 3b) the ariel folder's read-write
 * bind and, for a moment in its begin, home read-write: unmounted too, so a power-off in the
 * middle of a copy leaves the volume cleanly unmounted. The first errno */
static int unmount_ssd(const void *unused)
{
	static const char *const m[] = { "/mnt/ext1", "/run/ariel/ext1-rw", "/run/ariel/ext1-wtop", "/run/ariel/ext1-home" };
	int first = 0;
	(void)unused;
	for (unsigned i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
		const int e = unmount_do(m[i]);
		first = first ? first : e;
	}
	return first;
}
/* in_time_wait with the watchdog fed meanwhile (its shortest timeout is 30 s, FEED_EVERY) */
static unsigned wait_fed(struct in_time *j, unsigned n, int ms)
{
	unsigned left = n;
	for (int t = 0; t < ms && left; t += 10000) {
		feed();
		left = in_time_wait(j, n, 10000);
	}
	feed();
	return left;
}
/* The titles' disk images still mounted (usr/lib/arielos/image-mount, sdk/PROPOSAL-pkg-install.md 2C): each holds the
 * file system its file is on (the loop device keeps the file open), so they go before the drives, the SSD and the
 * console's storage. Each in a child, as the drives below: an image can be on a drive that does not answer. The count
 * left there at DRIVES_MS. The marker names no image, its mount point says which title it is.
 * A package's mount has a server that keeps the package open until it sees the unmount (system/pkg_mount.c): it holds
 * the lock IMAGES_RUN<name>, its pid inside, so it is waited for, 3 s, then killed. A mount whose server is gone is
 * detached even when something still holds it: nothing of it can be read. */
#define IMAGES_TOP "/mnt/sandbox/pfsmnt/"
#define IMAGES_RUN "/run/ariel/pkg-mount/"
static int unmount_image(const void *at)
{
	char lock[sizeof(IMAGES_RUN) + 40], pid[16] = "";
	const char *const name = (const char *)at + strlen(IMAGES_TOP);
	const size_t len = strlen(name), end = strlen("-app0");
	snprintf(lock, sizeof(lock), IMAGES_RUN "%.*s", (int)(len > end ? len - end : 0), name);
	const int f = len > end ? open(lock, O_RDONLY | O_CLOEXEC) : -1;
	if (f >= 0 && !flock(f, LOCK_SH | LOCK_NB))
		return umount2(at, MNT_DETACH) ? errno : 0;
	const int e = unmount_do(at);
	if (f < 0 || e)
		return e;
	for (int i = 0; flock(f, LOCK_SH | LOCK_NB); i++) {
		if (i == 300 && pread(f, pid, sizeof(pid) - 1, 0) > 0 && atoi(pid) > 1)
			kill(atoi(pid), SIGKILL);
		sleep_ms(10);
	}
	return 0;
}
static unsigned unmount_images(char *failed, size_t len)
{
	static char at[16][sizeof(IMAGES_TOP) + 40];    /* a name is 32 letters at most, then "-app0" */
	struct in_time off[16];
	unsigned n = 0;
	char line[1024];
	FILE *f = fopen("/proc/mounts", "re");
	if (!f)
		return 0;
	while (n < 16 && fgets(line, sizeof(line), f))
		if (sscanf(line, "%*s %60s", at[n]) == 1 && !strncmp(at[n], IMAGES_TOP, strlen(IMAGES_TOP)))
			n++;
	fclose(f);
	for (unsigned i = 0; i < n; i++)
		in_time_start(&off[i], unmount_image, at[i]);
	const unsigned left = n ? wait_fed(off, n, DRIVES_MS) : 0;
	unsigned bad = 0;
	for (unsigned i = 0; i < n; i++)
		if (off[i].rc && !bad++)        /* the first reason alone: the drives and /user need the line's room */
			unmount_said("a title's disk image", off[i].rc, failed, len);
	if (n)
		mark("shutdown: %u of %u disk images unmounted", n - bad, n);
	return left;
}
static const char *const own[] = { "/data", "/system_data", "/user", "/mnt/ariel" };      /* the console's storage */
static int write_back_own(const void *unused)
{
	(void)unused;
	for (unsigned i = 0; i < sizeof(own) / sizeof(own[0]); i++)
		write_back(own[i]);
	return 0;
}
static int reboot_do(const void *how)
{
	reboot(*(const int *)how);
	return errno;
}

/* the sh init's shutdown with the launcher stopped first: the launcher, SSH, the mounts released
 * (a failure is now a marker), the launcher's log to the ESP, then the kernel's reboot or power off */
static void shutdown_now(const char *what, int how)
{
	say("ArielOS: %s", what);
	stop_launcher();
	/* ariel-logd is not started again but stays up to the end (the reboot ends it); the pipe's
	 * last bytes are settled into the file by save_launcher_log. PID 1 reads the pipe only
	 * while ariel-logd is not running (D.pid == 0), so a refused reboot never has two readers */
	D.again = 0;
	D.off = 1;
	char buf[32];
	int pid = atoi(word("/run/dropbear.pid", buf, sizeof(buf)));
	if (pid > 1)
		kill(pid, SIGTERM);
	/* the saves first, before a drive can hold anything up or the end is forced: the console's storage alone. No sync(2):
	 * it waits for every drive, one that does not answer too */
	struct in_time saves;
	in_time_start(&saves, write_back_own, NULL);
	if (wait_fed(&saves, 1, DRIVES_MS))
		mark("shutdown: the console's storage is still being written after %d s", DRIVES_MS / 1000);
	char failed[512] = "";
	unsigned left = unmount_images(failed, sizeof(failed));
	/* the drives and the SSD each in a child, together, and left there at DRIVES_MS */
	char m[8][16];
	struct in_time off[9];
	for (int i = 0; i < 8; i++) {
		snprintf(m[i], sizeof(m[i]), "/mnt/usb%d", i);
		in_time_start(&off[i], unmount_do, m[i]);
	}
	in_time_start(&off[8], unmount_ssd, NULL);
	left += wait_fed(off, 9, DRIVES_MS);
	for (int i = 0; i < 9; i++)
		unmount_said(i < 8 ? m[i] : "the internal SSD", off[i].rc, failed, sizeof(failed));
	for (unsigned i = 0; i < sizeof(own) / sizeof(own[0]); i++)
		unmount(own[i], failed, sizeof(failed));
	if (failed[0])
		mark("unmount FAIL%s", failed);
	else
		mark("unmount ok");
	if (L.starts)
		save_launcher_log(what);
	if (left || failed[0]) {        /* a drive is still in use: the kernel's shutdown of the devices may wait for it */
		struct in_time down;
		in_time_start(&down, reboot_do, &how);
		if (wait_fed(&down, 1, DOWN_MS)) {
			/* emergency_restart: no device is waited for (drivers/tty/sysrq.c, CONFIG_MAGIC_SYSRQ=y); a power off
			 * ends as a restart then, the console storage is written back and unmounted already */
			mark("shutdown: a drive holds the kernel's %s: restarted without it", what);
			sleep_ms(200);          /* the restart drops what the serial port has not sent: this line was cut short */
			const int f = open("/proc/sysrq-trigger", O_WRONLY | O_CLOEXEC);
			if (f >= 0) {
				put(f, "b", 1);
				close(f);
			}
			return;
		}
		errno = down.rc;
	} else {
		sync();
		reboot(how);
	}
	mark("shutdown FAIL reboot(%s): %s", what, strerror(errno));
}

int main(void)
{
	setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
	/* the console's tree at its own paths (system-image point 5A): the runtime and the launcher
	 * resolve /user, /system_data and /data under ARIEL_ROOT (system/libs/root_rule.h) */
	setenv("ARIEL_ROOT", "/", 1);
	mounts();
	watchdog();
	power_button();

	sigset_t set, old;
	sigemptyset(&set);
	sigaddset(&set, SIGCHLD);
	sigaddset(&set, SIGTERM);
	sigaddset(&set, SIGUSR2);
	sigprocmask(SIG_BLOCK, &set, &old);
	/* the signals as a descriptor, so one poll(2) waits for them and the power button; without it
	 * the loop still collects them below, at each feed or launcher timer */
	const int sfd = signalfd(-1, &set, SFD_NONBLOCK | SFD_CLOEXEC);
	if (sfd < 0)
		mark("signals FAIL signalfd: %s", strerror(errno));

	log_pipe();
	if (D.again)
		start_logd(&old);       /* before the bring-up: the pipe has its reader before any writer */
	pid_t bringup = start_bringup(&old);
	int pending = 0;                /* a reboot / power off asked during the bring-up: done after it */
	int64_t asked = 0;              /* ms, since when it waits for step 4c's child; 0: not asked yet */
	int feeding = 1;
	int64_t next = now_ms();
	for (;;) {
		const int64_t now = now_ms();
		if (now >= next) {
			if (feeding)
				feed();
			next = now + FEED_EVERY * 1000;
		}
		const struct trial_times when = {
			.next = next, .launcher = launcher_held() ? 0 : L.again, .logd = D.again, .started = L.pid > 0 ? L.started : 0,
			.closing = pending && bringup <= 0, .asked = S.pid > 0 ? asked : 0,
		};
		int64_t until = trial_wake(&S.t, &when, now);
		if (g_log_waits && until > now + LOG_AGAIN_MS)
			until = now + LOG_AGAIN_MS;
		const int64_t wait = until - now > 0 ? until - now : 1;
		struct pollfd pf[2 + PB_MAX];
		pf[0] = (struct pollfd){ .fd = sfd, .events = POLLIN };
		for (int i = 0; i < g_npb; i++)
			pf[1 + i] = (struct pollfd){ .fd = g_pb[i].fd, .events = POLLIN };   /* -1: ignored */
		/* ariel-logd not running (restarting, given up, or ended after the shutdown began):
		 * PID 1 is the pipe's reader, never both at once */
		const int draining = g_lp[0] >= 0 && D.pid == 0;
		pf[1 + g_npb] = (struct pollfd){ .fd = draining ? g_lp[0] : -1, .events = POLLIN };
		poll(pf, (nfds_t)(2 + g_npb), (int)wait);
		if (draining && pf[1 + g_npb].revents)
			drain_pipe();
		/* the signals: dequeued here (which also empties the signalfd) */
		static const struct timespec zero;
		siginfo_t si;
		int s;
		while ((s = sigtimedwait(&set, &si, &zero)) > 0)
			if (s == SIGTERM || s == SIGUSR2)
				pending = s;
		for (int i = 0; i < g_npb; i++) {
			if (g_pb[i].fd < 0 || !pf[1 + i].revents || !power_pressed(i))
				continue;
			if (!pending) {
				mark("powerbutton pressed: KEY_POWER on %s, power off", g_pb[i].dev);
				pending = SIGUSR2;
			}
		}
		{
			int st;
			pid_t p;
			while ((p = waitpid(-1, &st, WNOHANG)) > 0) {
				if (p == L.pid) {
					launcher_ended(st, &old);
					continue;
				}
				if (p == D.pid) {
					logd_ended(st);
					continue;
				}
				if (p == S.pid) {
					settled(st);
					continue;
				}
				if (p != bringup)
					continue;
				bringup = 0;
				read_pending();
				if (!WIFEXITED(st) || WEXITSTATUS(st))
					mark("bringup FAIL %s %d", WIFEXITED(st) ? "exit" : "signal",
					     WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
				/* the watchdog's test hook: the board must reset by itself */
				if (access(WD_HOOK, F_OK) == 0) {
					if (g_wd >= 0) {
						feeding = 0;
						mark("watchdog test: feeding stopped, the board resets by itself");
					} else {
						mark("watchdog test: no watchdog armed, nothing to stop");
					}
				}
				/* the launcher, once the bring-up is done (SSH is up before it) */
				if (access(L_NONE, F_OK) == 0) {
					L.off = 1;
					mark("launcher skipped: ARIEL/no-launcher");
					if (S.t.kind != TRIAL_NONE)     /* the safe mode: the bring-up's end is all there is to prove */
						settle_system(TRIAL_GOOD, &old);
				} else {
					L.test = access(L_TEST, F_OK) == 0;
					L.again = now_ms();
				}
			}
		}
		if (g_log_waits && !update_runs())
			save_launcher_log(g_log_waits);
		if (S.restart && !pending)
			pending = SIGTERM;
		S.restart = 0;
		if (!pending || bringup > 0) {
			asked = 0;
		} else {
			if (!asked)
				asked = now_ms();
			settle_system(trial_closing(&S.t, pending == SIGTERM, L.started > 0, launcher_shown()), &old);
			S.restart = 0;          /* what was asked goes on, no restart of its own after it */
			if (S.pid > 0 && trial_held_enough(asked, now_ms())) {
				mark("system FAIL not settled: still running %d s after the shutdown was asked", TRIAL_HOLD_MS / 1000);
				S.pid = 0;
			}
		}
		if (pending && bringup <= 0 && S.pid > 0) {
			/* step 4c's child writes the boot partition: its end first (SIGCHLD wakes the poll) */
		} else if (pending && bringup <= 0) {
			shutdown_now(pending == SIGTERM ? "reboot" : "poweroff",
			             pending == SIGTERM ? RB_AUTOBOOT : RB_POWER_OFF);
			pending = 0;    /* only if the kernel refused: the marker is out, PID 1 goes on */
		} else {
			if (!D.off && !D.pid && D.again && now_ms() >= D.again)
				start_logd(&old);
			if (!L.off && !L.pid && L.again && now_ms() >= L.again && !launcher_held())
				start_launcher(&old);
			if (L.waits && launcher_shown()) {      /* seen at the loop's next wake, a feed at the latest */
				L.waits = 0;
				mark("launcher ok pid %d (start %d): a monitor is there, its first frame is on the screen", L.pid,
				     L.starts);
			}
			if (L.pid > 0 && S.t.kind != TRIAL_NONE) {
				const enum trial_act a = trial_look(&S.t, now_ms() - L.started, launcher_shown());
				if (a == TRIAL_HUNG) {
					mark("launcher FAIL hung: no first frame %d s after its start", TRIAL_UP_MS / 1000);
					say("ArielOS: this new system never drew its launcher: restarting, the boot loader tries it again or goes back");
				}
				settle_system(a, &old);
			}
		}
	}
}
