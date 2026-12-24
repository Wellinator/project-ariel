// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the GPU clock chosen by the user (sdk/PROPOSAL-manual-gpu-clock.md, approved
 * 2026-12-15: 1A, 2A, 3A, 4A, 5A; docs/DECISIONS.md). Header only: the launcher holds one state
 * and calls it at its start, just before a title starts, when it is reaped, and once a second from
 * its watcher thread; the UI track's drawing reads the same state (the contract, below). Host test:
 * system/test_gpu_clock.c (make -C system check-gpu-clock).
 *
 * The rules:
 *  - The choice: <root>/system_data/priv/arielos/gpu-clock, one line "fixed <MHz>", MHz one of the
 *    five points measured at 1000 mV (S3, S3b, S4: docs/BOARD-FACTS/machine-and-clock.md):
 *    1000 1250 1500 1750 2000. A missing file, or any other text, reads as fixed 1000 (3A).
 *  - Who writes the clock: usr/lib/arielos/gpu-clock-set <pair file> with ARIEL_GPU_CEIL=2000,
 *    as S11's wgp-check does (5A); the pair "<MHz> 1000" in <run>/gpu-clock-pair. Its answer line
 *    is the record (OD_SCLK in the file is not the setting). Never a second value after a
 *    failure, never a voltage of Ariel's own (the tool refuses any but 1000 mV).
 *  - When (2A): 1000 at the launcher's start (a launcher restarted after a crash under a title puts
 *    the board back); the choice just before a title starts (re-read from the file, so a change made
 *    in the advanced area holds from the next start); 1000 when the title is reaped, and after a
 *    failed start. Nothing during play.
 *  - The thermal limit (4A, amended 2026-12-18 by the author: a controlled throttle, not a latch
 *    until the next boot): hwmon temp1_input of the AMD card (which reads the firmware's
 *    GfxTemperature: research/bc250-power-characterization.md:37) is read once a second; while the
 *    clock set is above 1000, at the user's limit or more (below; default 85000 m°C, 85 C:
 *    tests/perf/telemetry.h TELE_CUTOFF_C,
 *    S9's backstop 5A) the clock goes to 1000 at once and <run>/gpu-clock-hot is written (a tmpfs
 *    file: a restarted launcher keeps the limit). While limited, once the reading stays below the
 *    threshold minus 10 C (75 C by default) for 5 reads in a row, the limit ends, the file is removed and, if
 *    a title runs, its chosen clock is written again. The 10 C and the 5 s are chosen values (no
 *    source gives a recovery point): 75 C sits just above the hottest reading at 2000 MHz on this
 *    board (S7, 74.75 C; research/bc250-power-characterization/results.md:122), and 5 reads of 0.25 C steps keep
 *    one noisy read from moving the clock. Test only: <run>/gpu-clock-hot-test-c, an integer C below
 *    the user's limit,
 *    lowers the threshold to that many degrees C (the recovery point with it: at 10 or below the
 *    limit never ends before a reboot); anything else in it is ignored, so it can never raise the
 *    threshold. While limited and still at or above the threshold, a failed write of 1000 is tried
 *    again each second. With no watcher thread (launcher.c) the limit is set at start and never
 *    ends: the safe side.
 *  - The limit is the user's (the author, 2026-12-18: "alterável pelo usuário com o valor padrão de
 *    85 graus", then "customizável com botão de + e - com mínimo de 65 até 100"):
 *    <root>/system_data/priv/arielos/gpu-clock-limit, one line "limit <C>", C an integer 65..100,
 *    stepped by 1 (gclk_limit_step); missing or any other text reads as 85. Read at every watcher
 *    tick, so a change holds within a second. The range is the author's: 85 is the cutoff of every
 *    test since 2026-11-06, and no source says this board is safe above it (it shows no
 *    temp1_crit): 86..100 is the author's accepted risk. Below about 70 the recovery point (the
 *    limit minus 10 C) can sit under a title's own reading at 1000 MHz (about 59-61 C:
 *    docs/BOARD-FACTS/machine-and-clock.md's line 46.97 + 0.2492 P, run 0c's T_idle 59.5 C), so the
 *    clock may stay at 1000 until the title ends: the safe side.
 *  - No gpu-clock-set (a host build, a dev PC) or ARIEL_GPU_CLOCK=off in the environment: the
 *    clock is not managed and nothing is written (one log line says so).
 *
 * The contract for the UI track (no layout): gclk_choice_load / gclk_choice_save / gclk_step for the
 * advanced area's row (values GCLK_POINTS, takes effect at the next title start); gclk_limit_load /
 * gclk_limit_save / gclk_limit_step for the temperature limit's row (+ and -, GCLK_LIMIT_MIN..MAX, default 85,
 * takes effect within a second); the running state
 * through the launcher's struct gclk: chosen, applied, latched (the row's "limited by temperature"
 * while the limit holds; it ends by itself when the board cools) and last (gpu-clock-set's answer, shown when a write failed).
 *
 * Controls (GCLK_MUTATION, make check-gpu-clock), each must make the test fail: 1 a value outside
 * the five accepted, 2 a missing file not read as 1000, 3 the latch at > instead of >=, 4 the reap
 * writes nothing, 5 the latch ignored at a title's start, 6 the latch not kept across a new start
 * of the launcher, 7 the launcher's start writes nothing, 8 the setter run without the raised
 * ceiling, 9 the test threshold allowed to raise the cutoff, 10 a failed start leaves the clock,
 * 11 the recovery at the threshold itself (no hysteresis), 12 the recovery on the first cool read,
 * 13 the recovery does not write the title's clock back, 14 a refused write of 1000 never retried,
 * 15 the user's limit ignored (85 always), 16 a limit outside 65..100 accepted.
 */
#ifndef ARIEL_GPU_CLOCK_H
#define ARIEL_GPU_CLOCK_H

#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "wgp_file.h"

#ifndef GCLK_MUTATION
#define GCLK_MUTATION 0
#endif

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"

#define GCLK_DIR_REL     "/system_data/priv/arielos"    /* under <root>, wgp-map's folder */
#define GCLK_NAME        "gpu-clock"
#define GCLK_RUN_DIR     "/run/ariel"
#define GCLK_PAIR_NAME   "gpu-clock-pair"
#define GCLK_HOT_NAME    "gpu-clock-hot"
#define GCLK_HOT_TEST    "gpu-clock-hot-test-c"
#define GCLK_SETTER      "/usr/lib/arielos/gpu-clock-set"
#define GCLK_BASE_MHZ    1000
#define GCLK_MV          1000           /* the board's own voltage, the only one allowed */
#define GCLK_HOT_MC      85000          /* 85 C in m°C: the default limit */
#define GCLK_LIMIT_NAME  "gpu-clock-limit"
#define GCLK_LIMIT_MIN   65             /* degrees C, the author's range */
#define GCLK_LIMIT_MAX   100
#define GCLK_COOL_DROP   10000          /* the recovery point: the threshold minus 10 C (chosen) */
#define GCLK_COOL_READS  5              /* reads in a row below it (once a second: 5 s, chosen) */
#define GCLK_NPOINTS     5

static const int GCLK_POINTS[GCLK_NPOINTS] = { 1000, 1250, 1500, 1750, 2000 };

struct gclk {
	bool managed;           /* false: no setter, or ARIEL_GPU_CLOCK=off: nothing is written */
	char data_dir[PATH_MAX];        /* <root>/system_data/priv/arielos */
	char run_dir[PATH_MAX];         /* /run/ariel (tests: a temporary folder) */
	char setter[PATH_MAX];          /* gpu-clock-set */
	char sysroot[PATH_MAX];         /* "" on the board; tests: a fake tree, passed to the setter too */
	char temp_path[PATH_MAX];       /* the AMD card's hwmon temp1_input; "" when none was found */
	int chosen;             /* the choice read at the last title start (or at init) */
	int applied;            /* the clock the last successful write set; 0: unknown (a write failed) */
	bool latched;           /* limited by temperature now: 1000 until the board cools */
	int cool;               /* reads in a row below the recovery point while limited */
	bool title_on;          /* between a title's start and its reap */
	int last_rc;            /* gpu-clock-set's exit status of the last write (-1: not run) */
	char last[192];         /* its answer line */
	void (*log)(const char *line);  /* NULL: stdout */
};

static inline void gclk_logf(const struct gclk *g, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static inline void gclk_logf(const struct gclk *g, const char *fmt, ...)
{
	char line[320];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	if (g->log)
		g->log(line);
	else {
		printf("%s\n", line);
		fflush(stdout);         /* the watcher's lines at once: on the board (2026-12-18) they
					 * waited in stdout's buffer until the title ended */
	}
}

static inline bool gclk_valid(int mhz)
{
#if GCLK_MUTATION == 1
	return mhz >= 1000 && mhz <= 2000;      /* control 1: any value in the range */
#endif
	for (int i = 0; i < GCLK_NPOINTS; i++)
		if (GCLK_POINTS[i] == mhz)
			return true;
	return false;
}

/* "fixed <MHz>" with MHz one of the five: 0 and *mhz; else -1 and *mhz = 1000. */
static inline int gclk_parse(const char *line, int *mhz)
{
	char word[16], tail[8];
	int v;
	*mhz = GCLK_BASE_MHZ;
	if (sscanf(line, "%15s %d %7s", word, &v, tail) != 2 || strcmp(word, "fixed") || !gclk_valid(v))
		return -1;
	*mhz = v;
	return 0;
}

/* The choice in data_dir: 0 read, 1 missing (fixed 1000), -1 refused (fixed 1000, why says). */
static inline int gclk_choice_load(const char *data_dir, int *mhz, char *why, size_t wn)
{
	char path[PATH_MAX], line[64];
	struct stat st;
	wgpf_path(path, sizeof path, data_dir, GCLK_NAME);
	*mhz = GCLK_BASE_MHZ;
	if (stat(path, &st)) {
		snprintf(why, wn, "no %s: fixed %d", path, GCLK_BASE_MHZ);
#if GCLK_MUTATION == 2
		*mhz = 2000;                    /* control 2: a missing file not read as 1000 */
#endif
		return 1;
	}
	wgpf_read_line(path, line, sizeof line);
	if (gclk_parse(line, mhz)) {
		snprintf(why, wn, "%s refused ('%.40s'): fixed %d", path, line, GCLK_BASE_MHZ);
		return -1;
	}
	snprintf(why, wn, "%s: fixed %d", path, *mhz);
	return 0;
}

/* The UI's write: the folder made if missing, the line written durably. 0 ok, -1 (why). */
static inline int gclk_choice_save(const char *data_dir, int mhz, char *why, size_t wn)
{
	char text[32], part[PATH_MAX];
	if (!gclk_valid(mhz)) {
		snprintf(why, wn, "%d MHz is not one of the five points", mhz);
		return -1;
	}
	snprintf(part, sizeof part, "%s", data_dir);
	for (char *p = part + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(part, 0755);
			*p = '/';
		}
	mkdir(part, 0755);
	const int n = snprintf(text, sizeof text, "fixed %d\n", mhz);
	return wgpf_write_durable(data_dir, GCLK_NAME, (const wgpv_u8 *)text, (size_t)n, NULL, why, wn);
}

/* The next point up (dir > 0) or down, stopping at the ends. */
static inline int gclk_step(int mhz, int dir)
{
	int i = 0;
	while (i < GCLK_NPOINTS - 1 && GCLK_POINTS[i] < mhz)
		i++;
	if (dir > 0 && i < GCLK_NPOINTS - 1)
		i++;
	else if (dir < 0 && i > 0)
		i--;
	return GCLK_POINTS[i];
}

static inline bool gclk_limit_valid(int c)
{
#if GCLK_MUTATION == 16
	return c >= 1 && c <= 200;              /* control 16: a limit outside the range accepted */
#endif
	return c >= GCLK_LIMIT_MIN && c <= GCLK_LIMIT_MAX;
}

/* The user's limit in data_dir: 0 read, 1 missing (85), -1 refused (85, why says). */
static inline int gclk_limit_load(const char *data_dir, int *c, char *why, size_t wn)
{
	char path[PATH_MAX], line[64], word[16], tail[8];
	struct stat st;
	int v;
	wgpf_path(path, sizeof path, data_dir, GCLK_LIMIT_NAME);
	*c = GCLK_HOT_MC / 1000;
	if (stat(path, &st)) {
		snprintf(why, wn, "no %s: limit %d", path, *c);
		return 1;
	}
	wgpf_read_line(path, line, sizeof line);
	if (sscanf(line, "%15s %d %7s", word, &v, tail) != 2 || strcmp(word, "limit") || !gclk_limit_valid(v)) {
		snprintf(why, wn, "%s refused ('%.40s'): limit %d", path, line, *c);
		return -1;
	}
	*c = v;
	snprintf(why, wn, "%s: limit %d", path, v);
	return 0;
}

/* The UI's write of the limit: the folder made if missing, the line written durably. 0 ok, -1. */
static inline int gclk_limit_save(const char *data_dir, int c, char *why, size_t wn)
{
	char text[32], part[PATH_MAX];
	if (!gclk_limit_valid(c)) {
		snprintf(why, wn, "%d C is outside %d..%d", c, GCLK_LIMIT_MIN, GCLK_LIMIT_MAX);
		return -1;
	}
	snprintf(part, sizeof part, "%s", data_dir);
	for (char *p = part + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(part, 0755);
			*p = '/';
		}
	mkdir(part, 0755);
	const int n = snprintf(text, sizeof text, "limit %d\n", c);
	return wgpf_write_durable(data_dir, GCLK_LIMIT_NAME, (const wgpv_u8 *)text, (size_t)n, NULL, why, wn);
}

/* + (dir > 0) or - one degree, kept in GCLK_LIMIT_MIN..MAX. */
static inline int gclk_limit_step(int c, int dir)
{
	c += dir > 0 ? 1 : dir < 0 ? -1 : 0;
	return c < GCLK_LIMIT_MIN ? GCLK_LIMIT_MIN : c > GCLK_LIMIT_MAX ? GCLK_LIMIT_MAX : c;
}

/* The threshold in m°C: the user's limit (85 by default), or the test file's C when lower. */
static inline int gclk_hot_mc(const struct gclk *g)
{
	char path[PATH_MAX], line[32], why[PATH_MAX + 64], *end;
	int user_c;
	gclk_limit_load(g->data_dir, &user_c, why, sizeof why);
#if GCLK_MUTATION == 15
	user_c = GCLK_HOT_MC / 1000;            /* control 15: the user's limit ignored */
#endif
	const int user = (user_c < GCLK_LIMIT_MAX ? user_c : GCLK_LIMIT_MAX) * 1000;   /* never above 100 */
	wgpf_path(path, sizeof path, g->run_dir, GCLK_HOT_TEST);
	wgpf_read_line(path, line, sizeof line);
	if (!line[0])
		return user;
	errno = 0;
	const long c = strtol(line, &end, 10);
	if (errno || *end || end == line)
		return user;
#if GCLK_MUTATION == 9
	if (c >= 1 && c <= 200)                 /* control 9: the test file may raise the cutoff */
		return (int)c * 1000;
#endif
	if (c >= 1 && c * 1000 < user)
		return (int)c * 1000;
	return user;
}

/* The AMD card's hwmon temp1_input under sysroot ("" when none). */
static inline void gclk_find_temp(struct gclk *g)
{
	char pat[PATH_MAX];
	glob_t gl;
	g->temp_path[0] = 0;
	snprintf(pat, sizeof pat, "%s/sys/class/drm/card[0-9]*/device/hwmon/hwmon*/temp1_input", g->sysroot);
	if (glob(pat, 0, NULL, &gl))
		return;
	for (size_t i = 0; i < gl.gl_pathc && !g->temp_path[0]; i++) {
		char vend[PATH_MAX], v[16];
		const char *p = gl.gl_pathv[i];
		const char *dev = strstr(p, "/hwmon/");
		snprintf(vend, sizeof vend, "%.*s/vendor", (int)(dev - p), p);
		wgpf_read_line(vend, v, sizeof v);
		if (!strcmp(v, "0x1002"))
			snprintf(g->temp_path, sizeof g->temp_path, "%s", p);
	}
	globfree(&gl);
}

/* One write through gpu-clock-set: 0 ok (applied = mhz), else its status (applied unknown). */
static inline int gclk_set(struct gclk *g, int mhz, const char *why)
{
	char pair[PATH_MAX], text[32], err[160], out[192];
	int pfd[2];
	if (!g->managed)
		return 0;
	snprintf(text, sizeof text, "%d %d\n", mhz, GCLK_MV);
	if (wgpf_write_durable(g->run_dir, GCLK_PAIR_NAME, (const wgpv_u8 *)text, strlen(text), NULL, err, sizeof err)) {
		g->applied = 0;
		g->last_rc = -1;
		snprintf(g->last, sizeof g->last, "the pair file: %s", err);
		gclk_logf(g, "[clock] %s: %d MHz not written (%s)", why, mhz, g->last);
		return -1;
	}
	wgpf_path(pair, sizeof pair, g->run_dir, GCLK_PAIR_NAME);
	if (pipe(pfd)) {
		g->applied = 0;
		g->last_rc = -1;
		snprintf(g->last, sizeof g->last, "pipe: %s", strerror(errno));
		gclk_logf(g, "[clock] %s: %d MHz not written (%s)", why, mhz, g->last);
		return -1;
	}
	fcntl(pfd[0], F_SETFD, FD_CLOEXEC);
	fcntl(pfd[1], F_SETFD, FD_CLOEXEC);
	/* the environment built before fork: the child calls only async-signal-safe functions */
	extern char **environ;
	static char ceil_env[] = "ARIEL_GPU_CEIL=2000";
	char *envp[256];
	int ne = 0;
	for (char **e = environ; *e && ne < 254; e++)
		if (strncmp(*e, "ARIEL_GPU_CEIL=", 15))
			envp[ne++] = *e;
#if GCLK_MUTATION != 8
	envp[ne++] = ceil_env;                  /* control 8: the setter run with the boot's ceiling */
#else
	(void)ceil_env;
#endif
	envp[ne] = NULL;
	char *argv[4] = { g->setter, pair, g->sysroot[0] ? g->sysroot : NULL, NULL };
	const pid_t pid = fork();
	if (pid == 0) {
		dup2(pfd[1], 1);
		dup2(pfd[1], 2);
		for (int fd = 3; fd < 1024; fd++)       /* the lease and every other fd of the launcher stay out */
			close(fd);
		execve(g->setter, argv, envp);
		_exit(127);
	}
	close(pfd[1]);
	size_t len = 0;
	ssize_t k;
	while (len < sizeof out - 1 && (k = read(pfd[0], out + len, sizeof out - 1 - len)) != 0) {
		if (k < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		len += (size_t)k;
	}
	close(pfd[0]);
	out[len] = 0;
	while (len && (out[len - 1] == '\n' || out[len - 1] == ' '))
		out[--len] = 0;
	int st = 0, rc;
	if (pid < 0)
		rc = -1;
	else {
		while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
			;
		rc = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
	}
	g->last_rc = rc;
	snprintf(g->last, sizeof g->last, "%s", out);
	g->applied = rc == 0 ? mhz : 0;
	gclk_logf(g, "[clock] %s: %d MHz, gpu-clock-set exit %d: %s", why, mhz, rc, out);
	return rc;
}

/* The launcher's start: the latch kept by /run, the temperature file found, 1000 written. */
static inline void gclk_init(struct gclk *g, const char *root, const char *run_dir, const char *setter,
			     const char *sysroot)
{
	char path[PATH_MAX], why[PATH_MAX + 64];
	struct stat st;
	memset(g, 0, sizeof *g);
	g->last_rc = -1;
	snprintf(g->data_dir, sizeof g->data_dir, "%s%s", root, GCLK_DIR_REL);
	snprintf(g->run_dir, sizeof g->run_dir, "%s", run_dir);
	snprintf(g->setter, sizeof g->setter, "%s", setter);
	snprintf(g->sysroot, sizeof g->sysroot, "%s", sysroot ? sysroot : "");
	const char *off = getenv("ARIEL_GPU_CLOCK");
	if (off && !strcmp(off, "off")) {
		gclk_logf(g, "[clock] ARIEL_GPU_CLOCK=off: the GPU clock is not managed");
		return;
	}
	if (access(g->setter, X_OK)) {
		gclk_logf(g, "[clock] no %s: the GPU clock is not managed", g->setter);
		return;
	}
	g->managed = true;
	mkdir(g->run_dir, 0755);
	wgpf_path(path, sizeof path, g->run_dir, GCLK_HOT_NAME);
#if GCLK_MUTATION != 6
	g->latched = stat(path, &st) == 0;      /* control 6: the latch forgotten by a new start */
#else
	(void)st;
#endif
	gclk_choice_load(g->data_dir, &g->chosen, why, sizeof why);
	gclk_find_temp(g);
	gclk_logf(g, "[clock] %s; temperature %s%s", why, g->temp_path[0] ? g->temp_path : "not found",
		  g->latched ? "; limited to 1000 MHz by temperature until the board cools" : "");
#if GCLK_MUTATION != 7
	gclk_set(g, GCLK_BASE_MHZ, "the launcher's start");     /* control 7: nothing at the start */
#endif
}

/* Just before a title starts: the choice re-read; 1000 while limited by temperature. */
static inline void gclk_title_start(struct gclk *g)
{
	char why[PATH_MAX + 64];
	if (!g->managed)
		return;
	gclk_choice_load(g->data_dir, &g->chosen, why, sizeof why);
	g->title_on = true;
	int want = g->chosen;
#if GCLK_MUTATION != 5
	if (g->latched)                         /* control 5: the latch ignored */
		want = GCLK_BASE_MHZ;
#endif
	if (want == g->applied)
		return;
	gclk_set(g, want, g->latched && g->chosen != GCLK_BASE_MHZ ? "a title starts (limited by temperature)" :
		 "a title starts");
}

/* The title reaped, or its start failed: back to 1000. */
static inline void gclk_title_end(struct gclk *g, const char *why)
{
	if (!g->managed)
		return;
	g->title_on = false;
#if GCLK_MUTATION == 4
	if (!strcmp(why, "the title ended"))    /* control 4: the reap writes nothing */
		return;
#endif
#if GCLK_MUTATION == 10
	if (!strcmp(why, "the title did not start"))    /* control 10: a failed start leaves the clock */
		return;
#endif
	if (g->applied == GCLK_BASE_MHZ)
		return;
	gclk_set(g, GCLK_BASE_MHZ, why);
}

/* The watcher's tick (once a second): 1 when it limited the clock now, 2 when the limit ended now,
 * else 0. */
static inline int gclk_watch(struct gclk *g)
{
	char line[32], path[PATH_MAX], *end;
	if (!g->managed || !g->temp_path[0])
		return 0;
	if (!g->latched && g->applied == GCLK_BASE_MHZ)
		return 0;
	wgpf_read_line(g->temp_path, line, sizeof line);
	errno = 0;
	const long mc = strtol(line, &end, 10);
	if (!line[0] || errno || *end) {
		g->cool = 0;                    /* an unreadable second is not a cool one */
		return 0;
	}
	const int hot = gclk_hot_mc(g);
	wgpf_path(path, sizeof path, g->run_dir, GCLK_HOT_NAME);
	if (g->latched) {
#if GCLK_MUTATION != 14
		if (mc >= hot && g->applied != GCLK_BASE_MHZ)   /* control 14: a failed 1000 never retried */
			gclk_set(g, GCLK_BASE_MHZ, "the temperature limit (again)");
#endif
#if GCLK_MUTATION == 11
		const int cool_mc = hot;        /* control 11: no hysteresis */
#else
		const int cool_mc = hot - GCLK_COOL_DROP;
#endif
		g->cool = mc < cool_mc ? g->cool + 1 : 0;
#if GCLK_MUTATION == 12
		if (g->cool < 1)                /* control 12: the first cool read ends it */
#else
		if (g->cool < GCLK_COOL_READS)
#endif
			return 0;
		g->latched = false;
		g->cool = 0;
		unlink(path);
		gclk_logf(g, "[clock] %ld m°C, below %d m°C for %d s: the temperature limit ends", mc, cool_mc,
			  GCLK_COOL_READS);
#if GCLK_MUTATION != 13
		if (g->title_on && g->chosen != g->applied)     /* control 13: the clock not written back */
			gclk_set(g, g->chosen, "the board cooled");
#endif
		return 2;
	}
#if GCLK_MUTATION == 3
	if (mc <= hot)                          /* control 3: > instead of >= */
		return 0;
#else
	if (mc < hot)
		return 0;
#endif
	g->latched = true;
	g->cool = 0;
	const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd >= 0) {
		dprintf(fd, "%ld\n", mc);
		close(fd);
	}
	gclk_logf(g, "[clock] %ld m°C at or above %d m°C: 1000 MHz until the board cools below %d m°C", mc, hot,
		  hot - GCLK_COOL_DROP);
	gclk_set(g, GCLK_BASE_MHZ, "the temperature limit");
	return 1;
}

#pragma GCC diagnostic pop

#endif
