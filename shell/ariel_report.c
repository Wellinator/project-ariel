// SPDX-License-Identifier: MIT
/* Project Ariel - ariel_report: the error report saved from the error screen, one zip a user
 * carries to a PC (sdk/PROPOSAL-error-reports.md, options 1A, 2A, 3, 4A, 6A; step 1). A separate
 * program the launcher starts when Save is chosen (step 4); it runs the same from SSH.
 *
 *   ariel_report [--root R] (--out <path>.zip | --out-dir DIR) --code AR-NNN --title-id ID
 *                [--summary S] [--subject S] [--detail S] [--title-dir DIR] [--log FILE]
 *                [--log-offset N] [--pid P] [--ran-from PATH] [--usb N [--usb-write P]]
 *
 * R: the console's tree (default $ARIEL_ROOT, else "/"); every system file below is read under
 * it. --out, --out-dir, --title-dir and --log are paths as given (not under R). --out-dir names the
 * zip as option 6A does, "<code>_<safe title id>_<UTC yyyymmdd-hhmmss>.zip" (safe_id below: the id
 * itself is never refused, it always reaches report.txt); --out is the caller's own name, refused
 * (exit 2) when its folder name breaks part_bad's rule. The code, summary, subject and
 * detail are the error screen's (shell/launcher/home.h struct home_notice); --title-dir the title's
 * folder (its sce_sys/param.json), --log the launcher's log (default R/run/ariel/launcher.log) and
 * --log-offset its length when the launcher started the title, --pid the title's process id (its
 * stop dump), --ran-from where the title ran from (/user/app, /mnt/ext1, /mnt/usbN). The folder of
 * --out must exist, except with --usb (below), which makes it (one level, 0755).
 *
 * --usb N: the zip goes to the drive /mnt/usb<N> (ARIEL-GAMES is /mnt/usb7, option 6A), mounted
 * read only, so this program opens its write window itself, as ariel_copy does (shell/ariel_copy.c
 * usb_write; step 3): "P <N> begin" (P: --usb-write, default /usr/lib/arielos/usb-write; "none"
 * calls nothing, the host test's) before anything is made, then the folder, the zip, and once
 * every file of it is closed (the zip's descriptor closed, renamed, the folder fsynced and
 * closed) "P <N> end". usb-write records the caller's pid (its $PPID, this program) as the
 * window's owner and refuses a second window while a live ariel_copy or ariel_report owns one; a
 * dead owner's window is closed and taken over by the next begin. A begin refused: exit 1,
 * "ariel_report: usb-write <N> begin: exit <k>", nothing written. A failure after begin: the tmp
 * closed and removed, then end; an end refused: exit 1, "ariel_report: usb-write <N> end: exit
 * <k>" (the zip may be on the drive: the drive's state is usb-write's to report). The zip's folder
 * must be R/mnt/usb<N> or under it (usb_path_bad: realpath, a folder not made yet judged by its
 * parent), else exit 2 before begin. Inside the window (step 4a): a signal (SIGTERM, SIGINT,
 * SIGHUP) only sets a flag, as ariel_copy's does; at the next cancel point the zip is closed, the
 * tmp removed, end run, exit 1 ("cancelled (signal <s>): nothing saved"); the last cancel point is
 * just before the rename: a signal after it lets the save finish (the prune and end too), then exit
 * 1 ("cancelled ... after the save: <out> kept"), no "saved" line. Before writing, the folder's
 * stale report tmps ("<report name>.tmp": a run killed by SIGKILL or a power loss) are removed
 * (sweep_tmp); after
 * the save, at most REPORTS_KEEP (20) reports are kept there, the oldest by the stamp in the name
 * removed first (prune: report_name's form only, never another file, never the save just made).
 * With --out-dir, a name already taken (two saves in one UTC second) gets "-1", "-2", ... (up to
 * -99) before ".zip"; --out's name is the caller's and replaces a file of that name.
 *
 * The zip (shell/zipw.h): every file under one folder named as the zip without ".zip":
 *   report.txt   the code, summary, subject and detail; the title id; the name, version and
 *                content id from <title-dir>/sce_sys/param.json (shell/launcher/param.h); the
 *                image's commit (R/etc/arielos-commit, os/br2-external/board/arielos/commit-stamp.sh);
 *                ariel-run's build, from the run log's "[ariel] image <c>, ariel-run <r>" line
 *                (system/loader/ariel_run.c, its first line; system/libs/build_stamp.h) searched in
 *                the first 64 KiB of the run's part; the board's uptime (R/proc/uptime); the UTC
 *                time; where the title ran from; what each file below holds or why it is missing
 *   run.log      the run's part of the launcher log: from --log-offset to the end, the last
 *                RUN_CAP bytes. The log is rotated by ariel-logd to <log>.1 at 32 MiB
 *                (os/logd/ariel-logd.c:7-10, rename(2) over the older .1): when the log is shorter
 *                than the offset it rotated during the run, so the part is <log>.1 from the offset,
 *                then the whole current log. If <log>.1 is shorter than the offset too (two
 *                rotations, 64 MiB written in one run), the run's start is gone: the whole current
 *                log, said in report.txt. A rotation after which the new log already grew past the
 *                offset is not seen (the length is the only mark this step has): the part then
 *                starts mid-file, past the run's start. Known limit, kept simple.
 *   init.log     R/run/ariel/init.log (os/.../usr/lib/arielos/bringup: LOG), the last LOG_CAP bytes
 *   kernel.log   R/dev/kmsg read to its end, non-blocking (what dmesg reads; the record format of
 *                Linux Documentation/ABI/testing/dev-kmsg: "<prio>,<seq>,<usec>,<flags>[,...];<text>",
 *                continuation lines starting with a space, dropped here), each record written
 *                "[<s>.<us>] <text>"; else the "---- kernel log ----" part of the ESP's
 *                ARIEL/boot.log at R/mnt/esp (bringup save_log: written at boot, the ESP mounted at
 *                /mnt/esp only while it is written, so it is rarely there); else left out and said
 *                in report.txt. The last LOG_CAP bytes.
 *   system.txt   the "ARIEL-REPORT:" lines of init.log; R/proc/meminfo; the GPU's temperature (the
 *                AMD card's hwmon temp1_input, found as system/libs/gpu_clock.h gclk_find_temp does:
 *                R/sys/class/drm/card*\/device/hwmon/hwmon*\/temp1_input with the device's vendor
 *                0x1002) and the clock pair last written through gpu-clock-set
 *                (R/run/ariel/gpu-clock-pair, "<MHz> <mV>", gpu_clock.h GCLK_RUN_DIR, GCLK_PAIR_NAME;
 *                the launcher has no clock read from sysfs, so this is the clock set, not one
 *                measured); R/proc/mounts; R/proc/bus/input/devices. Each part at most SYS_PART bytes.
 *   stop/        with --pid: the newest folder R/system_data/priv/ariel/stop-dumps/<pid>-<UTC>/
 *                (system/libs/agc_dump.c:1356-1358, the stop dump's place), its stop.txt and
 *                dcb-*.txt only, never a .bin (option 4A: the binaries are the title's own command
 *                buffers and the memory they point at, its shader code among them), in all at most
 *                STOP_CAP bytes (the dump's own bound, agc_dump.c SD_BYTES); a file past it is left
 *                out and named in report.txt. Regular files only (no link followed).
 *                The 4A check (step 1): dcb-<n>.txt quotes no byte of a program nor of any memory.
 *                Its lines are written at agc_dump.c:96, 140, 265, 291, 313-315 (the submission dump)
 *                and 694-735, 767-787, 852-867, 898-927 (the stop dump): each is a kind (load, ptr,
 *                code, index, range, ib, args), a dword position, a GPU address, a byte count and a
 *                skip reason; a program's bytes go only to dcb-<n>-<va>.bin (agc_dump.c:16-21,
 *                326-339). stop.txt (agc_dump.c:1125-1170, 1390-1427) holds the reason, the commits,
 *                each buffer's waits and writes with the 32 / 64-bit value at their label now, the
 *                files and the skips: no program bytes either. So no line is dropped from them.
 * Nothing else is ever added: no eboot.bin, no save, no shader code, no .bin.
 * The names: the folder (from --out's name, or --out-dir's made from the safe id) passes part_bad()
 * (zipw.h's rule, APPNOTE 4.4.17.1, and no '/', no leading '.', no character Windows refuses), else
 * exit 2; every entry name passes zipw.h's zipw_name_bad() again in zipw_add (with the safe id it
 * can trip only on a programming error). report.txt's "title id" is the safe form; when the id as
 * given differs, "title id (as given)" holds its bytes, control characters as \xNN (512 at most).
 * Each text file passes privacy_pass() before it is added (option 5A, step 2): IPv4 and IPv6
 * addresses, MAC addresses, the input devices' Uniq, USB serial numbers, the default login's
 * password and dropbearkey's output, each replaced by a fixed marker (the rules at privacy_pass).
 * Every cap above is met by what is written: a file is read as a window of twice its cap, redacted,
 * then cut (redact_cap, sys_cut; a stop dump file is judged against STOP_CAP once redacted).
 *
 * The zip is written to "<out>.tmp" (a stale one removed first, then made with O_EXCL), fsynced,
 * renamed to <out>, and the folder fsynced. Exit 0 and one stdout line "saved <out> <bytes>";
 * on any failure the tmp (and a renamed zip whose folder fsync failed) is removed, one stderr line
 * "ariel_report: <why>", exit 1; a bad command line exit 2. Outside the window (no --usb, or before
 * begin / after end), SIGTERM, SIGINT, SIGHUP remove the tmp and exit 1 at once.
 *
 * Test controls (shell/report_test.sh), compiled in only with -DARIEL_REPORT_CONTROLS (the test's
 * ariel_report_ctl, never the image's program): ARIEL_REPORT_TEST_FAULT = crc (every CRC stored
 * wrong, zipw.h), cdir (the central directory's offset one byte off), ldate (the local headers'
 * date one day on), month (every header's month one on), cap (every cap 64 times larger: ignored
 * for the test's files), bin (the stop dump's .bin files added), noipv4, noipv6, nomac, nouniq,
 * noserial, nopass, nokey (that privacy rule off), precut (the caps applied before the privacy
 * pass, step 1's order), openend (the zip kept open for writing across usb-write's end, so the
 * test's helper sees it); step 4a's: oldsig (step 3's handler: exit at once inside the window, no
 * end), nosweep (no tmp swept), mtime and namesort (the prune's age judged by mtime, by the name's
 * bytes), nokeep (the save just made may be pruned), nosuffix (a taken name replaced), nousbcheck
 * (--usb's folder not checked);
 * ARIEL_REPORT_TEST_NAME = an entry
 * added first under that name (the writer's own name check, which the command line cannot reach).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <glob.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "launcher/param.h"
#include "../system/libs/title_id_rule.h"
#include "zipw.h"

#define RUN_CAP    (8u << 20)           /* run.log: proposal point 3 */
#define LOG_CAP    (1u << 20)           /* init.log, kernel.log: proposal point 3 */
#define SYS_PART   (256u << 10)         /* each part of system.txt ("small", chosen) */
#define STOP_CAP   (16u << 20)          /* stop/: agc_dump.c SD_BYTES */
#define STAMP_SCAN (64u << 10)          /* where the run's "[ariel] image" line is looked for */
#define READ_MAX   (32u << 20)          /* any one read here (boot.log, a scanned file) */
#define CUT_ROOM   128u                 /* the cut marker's room inside a cap */

struct buf { char *p; size_t n, cap; };

#define REPORTS_KEEP 20                 /* the reports kept in the folder: proposal option 6A */
#define SUFFIX_MAX   99                 /* "-<k>" of a name taken in the same second: k at most */

static char g_root[PATH_MAX];           /* R without a trailing '/' ("" for "/") */
static char g_tmp[PATH_MAX];            /* the tmp zip, removed on every failure */
static volatile sig_atomic_t g_tmp_made;
static unsigned g_scale = 1;            /* the caps' factor: 64 under the "cap" control */
static bool g_add_bin;                  /* the "bin" control */
static bool g_open_end;                 /* the "openend" control */
static int g_fd = -1;                   /* the tmp zip while it is open for writing */
static const char *g_usbw = "/usr/lib/arielos/usb-write";
static int g_drive = -1;                /* --usb N; -1: no window */
static volatile sig_atomic_t g_window;  /* set just before begin; cleared once end ran (or begin failed) */
static volatile sig_atomic_t g_cancel;  /* the signal taken inside the window; 0: none */
static volatile sig_atomic_t g_old_sig; /* the "oldsig" control: step 3's handler (exit at once) */
/* step 4a's controls: "nosweep", "mtime" and "namesort" (the age judged by mtime, by the name's
 * bytes), "nosuffix", "nousbcheck" */
static bool g_no_sweep, g_no_suffix, g_no_usb_check, g_no_keep;   /* g_no_keep: "nokeep", the save may be pruned */
static int g_age_rule;                  /* 0 the name's stamp and suffix; 1 mtime; 2 the name's bytes */

/* "P <N> begin|end": 0, or the program's exit code (1 when it could not run); shell/ariel_copy.c
 * usb_write's form, its stdout to /dev/null */
static int usb_write(const char *what)
{
	if (!strcmp(g_usbw, "none"))
		return 0;
	char n[8];
	snprintf(n, sizeof(n), "%d", g_drive);
	fflush(NULL);
	const pid_t p = fork();
	if (p < 0)
		return 1;
	if (!p) {
		const int nul = open("/dev/null", O_WRONLY);
		if (nul >= 0)
			dup2(nul, 1);
		execl(g_usbw, g_usbw, n, what, (char *)NULL);
		_exit(127);
	}
	int st;
	while (waitpid(p, &st, 0) < 0)
		if (errno != EINTR)
			return 1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}

/* SIGTERM, SIGINT, SIGHUP. Inside the write window (from just before begin until end ran) only the
 * flag is set, as shell/ariel_copy.c's on_signal does: main stops at its next cancel_point(), which
 * closes the zip, removes the tmp and runs end (die). Outside it: the tmp removed, exit 1 at once.
 * Async-signal-safe: sig_atomic_t stores, unlink(2) and _exit(2) only (signal-safety(7)). */
static void on_signal(int s)
{
	if (g_window && !g_old_sig) {
		g_cancel = s;
		return;
	}
	if (g_tmp_made)
		unlink(g_tmp);
	_exit(1);
}

static void die(const char *fmt, ...)
{
	va_list ap;
	fputs("ariel_report: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	if (g_fd >= 0)
		close(g_fd);                    /* nothing open for writing at end (EBUSY) */
	if (g_tmp_made)
		unlink(g_tmp);
	if (g_window) {
		const int r = usb_write("end");
		g_window = 0;
		if (r)
			fprintf(stderr, "ariel_report: usb-write %d end: exit %d\n", g_drive, r);
	}
	exit(1);
}

/* A safe point inside the window: a signal taken there ends the run (die: the zip closed, the tmp
 * removed, end, exit 1). */
static void cancel_point(void)
{
	if (g_cancel)
		die("cancelled (signal %d): nothing saved", (int)g_cancel);
}

static int usage(const char *why)
{
	fprintf(stderr, "ariel_report: %s\nusage: ariel_report [--root R] --out <path>.zip | --out-dir DIR --code AR-NNN --title-id ID "
		"[--summary S] [--subject S] [--detail S] [--title-dir DIR] [--log FILE] [--log-offset N] [--pid P] "
		"[--ran-from PATH] [--usb N [--usb-write P]]\n", why);
	return 2;
}

static void buf_grow(struct buf *b, size_t more)
{
	if (b->n + more + 1 <= b->cap)
		return;
	size_t nc = b->cap ? b->cap : 4096;
	while (nc < b->n + more + 1)
		nc *= 2;
	char *p = realloc(b->p, nc);
	if (!p)
		die("out of memory (%zu bytes)", nc);
	b->p = p;
	b->cap = nc;
}

static void buf_add(struct buf *b, const void *d, size_t n)
{
	buf_grow(b, n);
	memcpy(b->p + b->n, d, n);
	b->n += n;
	b->p[b->n] = 0;
}

static void buf_printf(struct buf *b, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	const int n = vsnprintf(NULL, 0, fmt, ap);
	va_end(ap);
	if (n <= 0)
		return;
	buf_grow(b, (size_t)n);
	va_start(ap, fmt);
	vsnprintf(b->p + b->n, (size_t)n + 1, fmt, ap);
	va_end(ap);
	b->n += (size_t)n;
}

static void buf_free(struct buf *b) { free(b->p); memset(b, 0, sizeof *b); }

/* R + rel (rel starts with '/') */
static void under_root(char *out, size_t n, const char *rel) { snprintf(out, n, "%s%s", g_root, rel); }

/* path from byte `from`, at most `max` bytes, appended to b. 0 read, -1 (errno) not opened. A
 * regular file only (a link is not followed; /proc and /dev files are not S_ISREG on the board:
 * those are allowed by `any`). *size its length (0 for /proc). */
static int read_part(const char *path, uint64_t from, uint64_t max, struct buf *b, uint64_t *size, bool any)
{
	const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0)
		return -1;
	struct stat st;
	if (fstat(fd, &st) || (!any && !S_ISREG(st.st_mode))) {
		close(fd);
		errno = EINVAL;
		return -1;
	}
	if (size)
		*size = S_ISREG(st.st_mode) ? (uint64_t)st.st_size : 0;
	if (from && lseek(fd, (off_t)from, SEEK_SET) < 0) {
		close(fd);
		return -1;
	}
	uint64_t got = 0;
	while (got < max) {
		const size_t want = max - got < 65536 ? (size_t)(max - got) : 65536;
		buf_grow(b, want);
		const ssize_t r = read(fd, b->p + b->n, want);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			break;
		b->n += (size_t)r;
		got += (uint64_t)r;
	}
	if (b->p)
		b->p[b->n] = 0;
	close(fd);
	return 0;
}

/* A file's bytes [from, from + len) */
struct part { const char *path; uint64_t from, len; };

/* The last `win` bytes of the parts one after the other, read into b: the window the privacy pass
 * runs on before the cut (redact_cap; callers give twice the file's cap). When they pass it, the
 * window starts at a line's start. *pre: the bytes before the window, left out. Only the window is
 * read (memory: win). */
static int read_concat(const struct part *pt, unsigned n, size_t win, struct buf *b, uint64_t *pre)
{
	uint64_t total = 0;
	for (unsigned i = 0; i < n; i++)
		total += pt[i].len;
	*pre = 0;
	uint64_t skip = total > win ? total - win : 0;
	struct buf t = { 0 };
	for (unsigned i = 0; i < n; i++) {
		const uint64_t s = skip < pt[i].len ? skip : pt[i].len;
		skip -= s;
		if (pt[i].len > s && read_part(pt[i].path, pt[i].from + s, pt[i].len - s, &t, NULL, false)) {
			buf_free(&t);
			return -1;
		}
	}
	if (total <= win) {
		buf_add(b, t.p ? t.p : "", t.n);
		buf_free(&t);
		return 0;
	}
	size_t at = 0;
	const char *nl = t.n ? memchr(t.p, '\n', t.n) : NULL;
	if (nl && (size_t)(nl - t.p) + 1 < t.n)
		at = (size_t)(nl - t.p) + 1;
	*pre = total - t.n + at;
	buf_add(b, t.p + at, t.n - at);
	buf_free(&t);
	return 0;
}

/* A regular file's length, or -1 (errno) */
static int64_t file_len(const char *path)
{
	struct stat st;
	if (lstat(path, &st))
		return -1;
	if (!S_ISREG(st.st_mode)) {
		errno = EINVAL;
		return -1;
	}
	return (int64_t)st.st_size;
}

/* The last `win` bytes of a file from byte `from` (the rule of read_concat). */
static int read_tail(const char *path, uint64_t from, size_t win, struct buf *b, uint64_t *pre)
{
	const int64_t l = file_len(path);
	if (l < 0)
		return -1;
	const struct part p = { path, from, (uint64_t)l > from ? (uint64_t)l - from : 0 };
	return read_concat(&p, 1, win, b, pre);
}

/* The cut before the pass, in memory: the last cap bytes from a line's start, a marker line first.
 * Only the "precut" control uses it now (step 1's order, cut then redact). */
static void keep_tail(struct buf *b, size_t cap, uint64_t *cut)
{
	*cut = 0;
	if (b->n <= cap)
		return;
	size_t start = b->n - (cap - CUT_ROOM);
	const char *nl = memchr(b->p + start, '\n', b->n - start);
	if (nl && (size_t)(nl - b->p) + 1 < b->n)
		start = (size_t)(nl - b->p) + 1;
	*cut = start;
	struct buf t = { 0 };
	buf_printf(&t, "[ariel_report] the first %zu bytes cut (the cap: %zu bytes)\n", start, cap);
	buf_add(&t, b->p + start, b->n - start);
	buf_free(b);
	*b = t;
}

/* The first line of a file (no newline), or "" */
static void first_line(const char *path, char *out, size_t n)
{
	struct buf b = { 0 };
	out[0] = 0;
	if (!read_part(path, 0, 4096, &b, NULL, true) && b.n) {
		const size_t l = strcspn(b.p, "\r\n");
		snprintf(out, n, "%.*s", (int)l, b.p);
	}
	buf_free(&b);
}

/* One line of report.txt: control characters (a newline in a log line) shown as spaces. */
static void field(struct buf *r, const char *key, const char *v)
{
	buf_printf(r, "%s: ", key);
	for (const char *p = v; *p; p++)
		buf_add(r, (unsigned char)*p < 0x20 || *p == 0x7f ? " " : p, 1);
	buf_add(r, "\n", 1);
}

/* The zip's folder, from --out's name (the caller's): zipw.h's rule (APPNOTE 4.4.17.1: no
 * backslash, no drive letter; no '.' or '..', no control character), and no '/' (one part); not
 * starting with '.' (as system/libs/title_id_rule.h refuses for an id naming a folder); none of the
 * characters Windows refuses in a name (< > " | ? *; ':' is zipw's), the PC the zip is opened on.
 * NULL when allowed, else the reason. */
static const char *part_bad(const char *s)
{
	const char *why = zipw_name_bad(s);
	if (why)
		return why;
	if (strchr(s, '/'))
		return "a '/'";
	if (s[0] == '.')
		return "a leading '.'";
	if (strpbrk(s, "<>\"|?*"))
		return "a character Windows refuses in a name";
	return NULL;
}

/* The title id's safe form, for names (--out-dir's file and so its zip folder; report.txt's
 * "title id"): each byte outside [A-Za-z0-9_-] becomes '_'; an empty id or one of '.' only is
 * "unknown-title" (title_id_rule.h's word); at most ARIEL_TITLE_ID_MAX - 1 bytes (63, title_id_rule.h
 * and kernel_file.c's cut). The id is never refused: it always reaches the report. */
static void safe_id(const char *id, char out[ARIEL_TITLE_ID_MAX])
{
	if (!id[0] || !id[strspn(id, ".")]) {
		snprintf(out, ARIEL_TITLE_ID_MAX, "%s", ARIEL_TITLE_ID_UNKNOWN);
		return;
	}
	size_t n = 0;
	for (; id[n] && n + 1 < ARIEL_TITLE_ID_MAX; n++) {
		const char c = id[n];
		out[n] = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'
		         ? c : '_';
	}
	out[n] = 0;
}

/* ---------------------------------------------------------------- the privacy pass (option 5A, step 2)
 *
 * Every text file passes before it is added; each rule puts a fixed marker in place of the private
 * text and keeps the rest of the line. Plain scanners, no regex. Line rules first, then the
 * address scan over the line they leave:
 *   key     dropbearkey's output, appended to init.log by bringup ("dropbearkey -t ed25519 -f ...
 *           >> $LOG"): the line holding "Public key portion is:", the line after it (the public key,
 *           "ssh-ed25519 <base64> <user>@<host>") and the next one when it starts with "Fingerprint:",
 *           each line replaced by "<removed>". dropbearkey's text is not in the repository: the form
 *           is dropbear's dropbearkey.c printpubkey() as remembered ("Public key portion is:\n%s %s
 *           %s@%s\nFingerprint: %s\n"), not checked against a run. "Generating ... key" is kept. Also
 *           any line that starts with a public key ("ssh-ed25519 AAAA", "ssh-rsa AAAA",
 *           "ecdsa-sha2-... AAAA"): the key line of a block whose head was cut off.
 *   pass    the default login's password (etc/arielos-login, "<user> <password>"), in the two forms
 *           the image writes: bringup's ssh mark "the default login <user> (password <p>) is on" (the
 *           text between "(password " and ")") and login-hint's "ssh <user>@<addr>   password <p>"
 *           (the word after "   password ", three spaces: usr/lib/arielos/login-hint), which bringup's
 *           last say line and the ariel-lease hook write to init.log. "<removed>" each. Any other
 *           "password" (bringup's "password logins off") is kept.
 *   serial  a USB device's serial number as the kernel announces it (drivers/usb/core/hub.c
 *           announce_device: "<dev>: SerialNumber: <s>"): the rest of the line after
 *           "SerialNumber: " is "<serial>".
 *   uniq    /proc/bus/input/devices' "U: Uniq=<v>" (drivers/input/input.c input_devices_seq_show): a
 *           value that is a MAC address is "<mac>", any other non-empty value "<removed>".
 *   ipv6    an IPv6 address (RFC 4291 2.2): hex groups of 1-4 digits joined by ':', eight of them,
 *           or at most seven with one "::", an IPv4 tail allowed ("::ffff:192.168.1.5"), a zone
 *           ("%eth0") taken with it; it must hold a decimal digit somewhere ("Bad::Fade" is a name,
 *           kept); nothing alphanumeric or '.' just before it, nor a ':' unless the character before
 *           that ':' is neither hex nor ':' ("addr:fe80::1" is taken, the middle of a longer hex
 *           chain is not); nothing alphanumeric nor a ".<digit>" just after. A last part of more than
 *           four decimal digits after a single ':' is a port: the address before it is taken
 *           ("2001:db8::7:51413" is "<ip>:51413"). So "12:34:56" (three groups), a PCI address
 *           "0000:03:00.0" and a HID id "0003:054C:0CE6.0001" are kept. "<ip>"; a prefix length
 *           after it ("/64") is kept.
 *   mac     six groups of exactly two hex digits joined by ':' (the kernel's %pM form) or all by
 *           '-', either case; nothing word-like or that separator around it, a separator before it
 *           allowed when the character before that one is not hex ("ether:aa:bb:..."); seven
 *           groups are a longer chain, kept. "<mac>".
 *   ipv4    a dotted quad: four decimal parts of 1-3 digits, each 0-255; nothing alphanumeric or '.'
 *           just before it, but a '.' or '_' when the character before that is not a digit
 *           ("src.192.168.1.5", "ip_192.168.1.5"); nothing alphanumeric nor a ".<digit>" just after
 *           it. So "6.18.62" (three parts), "[  123.456789]" and "1.2.3.4.5" are kept, "v0.4.0.1" too
 *           (a letter before it); a bare four-part version "0.4.0.1" is not told apart from an
 *           address and becomes "<ip>" (none is written by the image or the SDK today; privacy
 *           first). "<ip>".
 * The markers hold no digit, so no rule hits another's marker, and a second pass changes nothing.
 * A marker can be longer than what it replaces ("::1" for "<ip>", a one-byte Uniq for "<removed>"),
 * so the caps are applied after the pass (redact_cap): a file is read as a window of twice its cap,
 * redacted, then cut at a line's start to the cap.
 * Under the test build's ARIEL_REPORT_TEST_FAULT = noipv4|noipv6|nomac|nouniq|noserial|nopass|nokey
 * that one rule is off, and precut cuts before the pass (step 1's order; their controls in
 * report_test.sh). */
enum { PR_IPV4 = 1, PR_IPV6 = 2, PR_MAC = 4, PR_UNIQ = 8, PR_SERIAL = 16, PR_PASS = 32, PR_KEY = 64 };
static unsigned g_priv_off;             /* the rules turned off (the controls only) */

static bool c_digit(char c) { return c >= '0' && c <= '9'; }
static bool c_hex(char c) { return c_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
static bool c_word(char c) { return c_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

/* A dotted quad at s[0, n): its length, or 0. The trailing rule is checked here, the leading one by
 * the caller. */
static size_t ipv4_len(const char *s, size_t n)
{
	size_t p = 0;
	for (int k = 0; k < 4; k++) {
		if (k) {
			if (p >= n || s[p] != '.')
				return 0;
			p++;
		}
		unsigned v = 0, d = 0;
		while (p < n && d < 3 && c_digit(s[p])) {
			v = v * 10u + (unsigned)(s[p] - '0');
			p++;
			d++;
		}
		if (!d || v > 255 || (p < n && c_digit(s[p])))
			return 0;
	}
	if (p < n && (c_word(s[p]) || (s[p] == '.' && p + 1 < n && c_digit(s[p + 1]))))
		return 0;
	return p;
}

/* An IPv6 address at s[0, n) (the forms above): its length with a zone, or 0. */
static size_t ipv6_len(const char *s, size_t n)
{
	size_t p = 0, end = 0;
	unsigned groups = 0;
	bool dc = false, digit = false, port = false;
	if (n >= 2 && s[0] == ':' && s[1] == ':') {
		dc = true;
		p = end = 2;
	} else if (!n || !c_hex(s[0])) {
		return 0;
	}
	for (;;) {
		size_t q;
		if (p > 0 && groups <= 6 && (q = ipv4_len(s + p, n - p))) {   /* the IPv4 tail ends it */
			p += q;
			end = p;
			groups += 2;
			digit = true;
			break;
		}
		size_t h = 0;
		while (p + h < n && h < 5 && c_hex(s[p + h]))
			h++;
		if (!h)
			break;                          /* after "::" (end there) or a ':' (end before it) */
		if (h > 4) {
			/* ":<port>" after a single ':': five or more decimal digits, nothing word-like after */
			size_t d = 0;
			while (p + d < n && c_digit(s[p + d]))
				d++;
			if (groups && p >= 2 && s[p - 1] == ':' && s[p - 2] != ':' && d > 4 && !(p + d < n && c_word(s[p + d]))) {
				port = true;
				break;
			}
			return 0;
		}
		for (size_t i = 0; i < h; i++)
			digit = digit || c_digit(s[p + i]);
		groups++;
		p += h;
		end = p;
		if (p + 1 < n && s[p] == ':' && s[p + 1] == ':') {
			if (dc)
				return 0;               /* a second "::" */
			dc = true;
			p += 2;
			end = p;
		} else if (p + 1 < n && s[p] == ':' && c_hex(s[p + 1])) {
			p++;
		} else {
			break;
		}
	}
	if (!digit || groups > 8 || (dc ? groups > 7 : groups != 8))
		return 0;
	if (end < n && (c_word(s[end]) || (s[end] == '.' && end + 1 < n && c_digit(s[end + 1]))))
		return 0;
	if (!port && end < n && s[end] == ':' && end + 1 < n && c_hex(s[end + 1]))
		return 0;
	if (end + 1 < n && s[end] == '%' && c_word(s[end + 1])) {          /* the zone */
		end++;
		while (end < n && (c_word(s[end]) || s[end] == '.' || s[end] == '-'))
			end++;
	}
	return end;
}

/* A MAC address at s[0, n): 17, or 0 (the trailing rule here, the leading one by the caller). */
static size_t mac_len(const char *s, size_t n)
{
	if (n < 17 || (s[2] != ':' && s[2] != '-'))
		return 0;
	const char sep = s[2];
	for (size_t i = 0; i < 17; i++)
		if (i % 3 == 2 ? s[i] != sep : !c_hex(s[i]))
			return 0;
	if (n > 17 && (c_word(s[17]) || s[17] == sep))
		return 0;
	return 17;
}

/* May an address start at l[i], after prev? Not inside a word; after `sep` (':' or '-') only when
 * the character before that one is neither hex nor `sep` (not the middle of a longer chain). */
static bool start_ok(const char *l, size_t i, char sep)
{
	const char prev = i ? l[i - 1] : ' ';
	if (prev != sep)
		return !c_word(prev);
	return i < 2 || (!c_hex(l[i - 2]) && l[i - 2] != sep);
}

/* The address scan of one line, appended to out. */
static void scan_addresses(struct buf *out, const char *l, size_t n)
{
	size_t i = 0, from = 0;
	while (i < n) {
		const char prev = i ? l[i - 1] : ' ';
		size_t m = 0;
		const char *mark = NULL;
		const bool v4_start = (!c_word(prev) && prev != '.') ||
		                      ((prev == '.' || prev == '_') && (i < 2 || !c_digit(l[i - 2])));
		if (!(g_priv_off & PR_IPV6) && prev != '.' && start_ok(l, i, ':') && (l[i] == ':' || c_hex(l[i])) &&
		    (m = ipv6_len(l + i, n - i)))
			mark = "<ip>";
		else if (!(g_priv_off & PR_MAC) && c_hex(l[i]) && i + 2 < n && start_ok(l, i, l[i + 2]) &&
		         (m = mac_len(l + i, n - i)))
			mark = "<mac>";
		else if (!(g_priv_off & PR_IPV4) && v4_start && c_digit(l[i]) && (m = ipv4_len(l + i, n - i)))
			mark = "<ip>";
		if (!mark) {
			i++;
			continue;
		}
		buf_add(out, l + from, i - from);
		buf_add(out, mark, strlen(mark));
		i += m;
		from = i;
	}
	buf_add(out, l + from, n - from);
}

static bool starts(const char *l, size_t n, const char *t)
{
	const size_t k = strlen(t);
	return n >= k && !memcmp(l, t, k);
}

static const char *find_in(const char *l, size_t n, const char *t)
{
	return memmem(l, n, t, strlen(t));
}

/* A line that starts with an OpenSSH public key: "<type> AAAA..." */
static bool key_line(const char *l, size_t n)
{
	static const char *const types[] = { "ssh-ed25519 AAAA", "ssh-rsa AAAA", "ssh-dss AAAA", "ecdsa-sha2-" };
	for (unsigned i = 0; i < sizeof types / sizeof types[0]; i++)
		if (starts(l, n, types[i]))
			return i < 3 || find_in(l, n, " AAAA") != NULL;
	return false;
}

/* The rules over in[0, n), the result appended to out (one output line per input line). */
static void privacy_into(const char *in, size_t n, struct buf *out)
{
	struct buf line = { 0 };
	int key_next = 0;                       /* dropbearkey: 2 the key line next, 1 a Fingerprint line may be next */
	for (size_t at = 0; at < n; ) {
		const char *nl = memchr(in + at, '\n', n - at);
		const size_t len = nl ? (size_t)(nl - (in + at)) : n - at;
		const char *l = in + at;
		at += len + (nl ? 1 : 0);
		line.n = 0;
		if (!(g_priv_off & PR_KEY)) {
			bool drop = false;
			if (find_in(l, len, "Public key portion is:")) {
				drop = true;
				key_next = 2;
			} else if (key_next == 2 || key_line(l, len)) {
				drop = true;
				key_next = 1;
			} else if (key_next == 1 && starts(l, len, "Fingerprint:")) {
				drop = true;
				key_next = 0;
			} else {
				key_next = 0;
			}
			if (drop) {
				buf_add(out, "<removed>", 9);
				if (nl)
					buf_add(out, "\n", 1);
				continue;
			}
		}
		const char *s;
		if (!(g_priv_off & PR_UNIQ) && starts(l, len, "U: Uniq=") && len > 8 &&
		    !(len == 13 && starts(l + 8, 5, "<mac>")) && !(len == 17 && starts(l + 8, 9, "<removed>"))) {   /* a marker: kept */
			buf_add(&line, l, 8);
			if (mac_len(l + 8, len - 8) == len - 8)
				buf_add(&line, "<mac>", 5);
			else
				buf_add(&line, "<removed>", 9);
		} else if (!(g_priv_off & PR_SERIAL) && (s = find_in(l, len, "SerialNumber: ")) && s + 14 < l + len) {
			buf_add(&line, l, (size_t)(s + 14 - l));
			buf_add(&line, "<serial>", 8);
		} else if (!(g_priv_off & PR_PASS)) {
			/* "(password <p>)" and "   password <p>": each one in the line */
			size_t i = 0;
			while (i < len) {
				const char *a = find_in(l + i, len - i, "(password ");
				const char *c = find_in(l + i, len - i, "   password ");
				const char *hit = a && (!c || a < c) ? a : c;
				if (!hit)
					break;
				const size_t k = hit == a ? 10 : 12;
				size_t v = (size_t)(hit - l) + k, e = v;
				if (hit == a)
					while (e < len && l[e] != ')')
						e++;
				else
					while (e < len && l[e] != ' ' && l[e] != '\t')
						e++;
				buf_add(&line, l + i, v - i);
				if (e > v)
					buf_add(&line, "<removed>", 9);
				i = e;
			}
			buf_add(&line, l + i, len - i);
		} else {
			buf_add(&line, l, len);
		}
		scan_addresses(out, line.p ? line.p : "", line.n);
		if (nl)
			buf_add(out, "\n", 1);
	}
	buf_free(&line);
	if (!out->p)
		buf_add(out, "", 0);
}

static void privacy_pass(struct buf *b)
{
	struct buf out = { 0 };
	privacy_into(b->p ? b->p : "", b->n, &out);
	buf_free(b);
	*b = out;
}

static bool g_precut;                   /* the "precut" control: cut, then redact (step 1's order) */

/* b, a window of a file (pre: the file's bytes before it, left out), redacted and then cut to cap:
 * the last cap bytes in all, from a line's start, a marker line first when anything was left out.
 * *cut: the source's bytes left out (pre and the lines dropped from the window: the pass keeps one
 * output line per input line, so a line's start maps back). A line longer than the cap is cut
 * inside, past any marker the cut would split; that count is in the redacted text's bytes. */
static void redact_cap(struct buf *b, size_t cap, uint64_t pre, uint64_t *cut)
{
	if (g_precut) {
		uint64_t c;
		keep_tail(b, cap, &c);
		privacy_pass(b);
		*cut = pre + c;
		return;
	}
	struct buf o = { 0 };
	privacy_into(b->p ? b->p : "", b->n, &o);
	*cut = pre;
	if (!pre && o.n <= cap) {
		buf_free(b);
		*b = o;
		return;
	}
	const size_t room = cap - CUT_ROOM;
	size_t start = o.n > room ? o.n - room : 0, ls = start;     /* ls: the start of start's line */
	while (ls && o.p[ls - 1] != '\n')
		ls--;
	if (start != ls) {
		const char *nl = memchr(o.p + start, '\n', o.n - start);
		if (nl && (size_t)(nl - o.p) + 1 < o.n) {
			start = ls = (size_t)(nl - o.p) + 1;
		} else {                        /* one line past the cap: not inside a marker */
			for (size_t q = start; q > ls && q + 9 > start; q--) {
				if (o.p[q - 1] == '>')
					break;
				if (o.p[q - 1] == '<') {
					const char *gt = memchr(o.p + start, '>', q + 9 - start < o.n - start ? q + 9 - start : o.n - start);
					if (gt)
						start = (size_t)(gt - o.p) + 1;
					break;
				}
			}
		}
	}
	size_t lines = 0, src = 0;                                  /* ls's line in the source */
	for (size_t i = 0; i < ls; i++)
		lines += o.p[i] == '\n';
	for (size_t k = 0; k < lines && src < b->n; src++)
		k += b->p[src] == '\n';
	*cut = pre + src + (start - ls);
	struct buf t = { 0 };
	buf_printf(&t, "[ariel_report] the first %llu bytes cut (the cap: %zu bytes)\n", (unsigned long long)*cut, cap);
	buf_add(&t, o.p + start, o.n - start);
	buf_free(&o);
	buf_free(b);
	*b = t;
}

/* One file into the zip, as it is (every caller has passed it through the privacy rules). */
static void add_zip(struct zipw *z, const char *folder, const char *name, const struct buf *b)
{
	cancel_point();
	char full[ZIPW_MAX_NAME];
	if ((size_t)snprintf(full, sizeof full, "%s/%s", folder, name) >= sizeof full)
		die("a name too long in the zip: %s", name);
	if (zipw_add(z, full, b->p ? b->p : "", b->n))
		die("%s", z->err);
}

/* A file with no cap of its own (report.txt, system.txt): the pass, then the zip. */
static void add_text(struct zipw *z, const char *folder, const char *name, struct buf *b)
{
	privacy_pass(b);
	add_zip(z, folder, name, b);
}

/* ---------------------------------------------------------------- run.log */

static void run_log(struct zipw *z, const char *folder, const char *log, uint64_t offset, struct buf *rep,
		    char *stamp, size_t stampn)
{
	char log1[PATH_MAX];
	snprintf(log1, sizeof log1, "%s.1", log);
	struct buf b = { 0 };
	const size_t cap = (size_t)RUN_CAP * g_scale;
	const int64_t ls = file_len(log);
	if (ls < 0) {
		buf_printf(rep, "run.log: left out: %s: %s\n", log, strerror(errno));
		return;
	}
	const uint64_t size = (uint64_t)ls;
	const int64_t l1 = file_len(log1);
	struct part pt[2];
	unsigned np;
	if (size >= offset) {
		pt[0] = (struct part){ log, offset, size - offset };
		np = 1;
		buf_printf(rep, "run.log: %s from byte %llu (%llu bytes)", log, (unsigned long long)offset,
			   (unsigned long long)(size - offset));
	} else if (l1 >= 0 && (uint64_t)l1 >= offset) {
		/* rotated once during the run: <log>.1 from the offset, then the whole current log */
		pt[0] = (struct part){ log1, offset, (uint64_t)l1 - offset };
		pt[1] = (struct part){ log, 0, size };
		np = 2;
		buf_printf(rep, "run.log: rotated during the run: %s from byte %llu (%llu bytes), then %s (%llu bytes)", log1,
			   (unsigned long long)offset, (unsigned long long)pt[0].len, log, (unsigned long long)size);
	} else {
		pt[0] = (struct part){ log, 0, size };
		np = 1;
		buf_printf(rep, "run.log: the run's start is gone (the log rotated past the offset %llu): the whole of %s "
			   "(%llu bytes)", (unsigned long long)offset, log, (unsigned long long)size);
	}
	uint64_t cut = 0, pre = 0;
	if (read_concat(pt, np, 2 * cap, &b, &pre))
		die("%s: %s", log, strerror(errno));
	redact_cap(&b, cap, pre, &cut);
	add_zip(z, folder, "run.log", &b);
	buf_free(&b);
	const char *head_path = pt[0].path;     /* where the run's part starts: its stamp line is looked for there */
	const uint64_t head_at = pt[0].from;
	if (cut)
		buf_printf(rep, ", the first %llu bytes cut (the cap: %zu bytes)", (unsigned long long)cut, cap);
	buf_add(rep, "\n", 1);

	/* ariel-run's first line: "[ariel] image <c>, ariel-run <r>" */
	struct buf h = { 0 };
	stamp[0] = 0;
	if (!read_part(head_path, head_at, STAMP_SCAN, &h, NULL, false) && h.n) {
		for (char *p = h.p; p && *p; ) {
			char *e = strchr(p, '\n');
			if (e)
				*e = 0;
			if (!strncmp(p, "[ariel] image ", 14)) {
				snprintf(stamp, stampn, "%s", p + 8);
				break;
			}
			p = e ? e + 1 : NULL;
		}
	}
	buf_free(&h);
}

/* ---------------------------------------------------------------- kernel.log */

/* One /dev/kmsg record line into "[s.us] text"; continuation lines (" KEY=value") dropped. */
static void kmsg_line(struct buf *out, const char *l, size_t n)
{
	if (!n || l[0] == ' ')
		return;
	const char *semi = memchr(l, ';', n);
	/* the prefix before ';': prio, seq, usec, flags (each field a number but the flags) */
	unsigned long long f[3] = { 0, 0, 0 }, us = 0;
	unsigned k = 0;
	bool ok = semi != NULL;
	for (const char *p = l; ok && p < semi && k < 3; p++) {
		if (*p == ',')
			k++;
		else if (*p >= '0' && *p <= '9')
			f[k] = f[k] * 10u + (unsigned)(*p - '0');
		else
			ok = false;
	}
	ok = ok && k == 3;
	us = f[2];
	if (ok) {
		buf_printf(out, "[%5llu.%06llu] ", us / 1000000ull, us % 1000000ull);
		buf_add(out, semi + 1, n - (size_t)(semi + 1 - l));
	} else {
		buf_add(out, l, n);
	}
	buf_add(out, "\n", 1);
}

/* Keep the last `win` bytes of out from a line's start (when one is in them); *dropped counts the rest. */
static void kmsg_window(struct buf *out, size_t win, uint64_t *dropped)
{
	if (out->n <= win)
		return;
	size_t d = out->n - win;
	const char *nl = memchr(out->p + d - 1, '\n', out->n - d + 1);
	if (nl && (size_t)(nl - out->p) + 1 < out->n)
		d = (size_t)(nl - out->p) + 1;
	memmove(out->p, out->p + d, out->n - d);
	out->n -= d;
	out->p[out->n] = 0;
	*dropped += d;
}

static bool kernel_log(struct buf *out, struct buf *rep)
{
	char path[PATH_MAX];
	under_root(path, sizeof path, "/dev/kmsg");
	const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
	const size_t cap = (size_t)LOG_CAP * g_scale;
	uint64_t cut = 0, dropped = 0;
	if (fd >= 0) {
		char rec[8192 + 1];
		struct buf pend = { 0 };
		for (;;) {
			const ssize_t r = read(fd, rec, sizeof rec - 1);
			if (r < 0 && (errno == EINTR || errno == EPIPE))   /* EPIPE: records overwritten, go on */
				continue;
			if (r <= 0)                                         /* EAGAIN: the end (the device); 0: a file's */
				break;
			buf_add(&pend, rec, (size_t)r);
			size_t at = 0;
			for (;;) {
				const char *nl = memchr(pend.p + at, '\n', pend.n - at);
				if (!nl)
					break;
				kmsg_line(out, pend.p + at, (size_t)(nl - pend.p) - at);
				at = (size_t)(nl - pend.p) + 1;
			}
			memmove(pend.p, pend.p + at, pend.n - at);
			pend.n -= at;
			if (pend.n > cap) {                 /* a source with no newline: one line, cut at the cap */
				dropped += pend.n - (cap - CUT_ROOM);
				memmove(pend.p, pend.p + pend.n - (cap - CUT_ROOM), cap - CUT_ROOM);
				pend.n = cap - CUT_ROOM;
			}
			if (out->n > 3 * cap)               /* memory bounded: the oldest dropped, a window of 2 caps kept */
				kmsg_window(out, 2 * cap, &dropped);
		}
		if (pend.n)
			kmsg_line(out, pend.p, pend.n);
		buf_free(&pend);
		close(fd);
		kmsg_window(out, 2 * cap, &dropped);
		redact_cap(out, cap, dropped, &cut);
		buf_printf(rep, "kernel.log: /dev/kmsg");
		if (cut)
			buf_printf(rep, ", the first %llu bytes cut (the cap: %zu bytes)", (unsigned long long)cut, cap);
		buf_add(rep, "\n", 1);
		return true;
	}
	const int kerr = errno;
	under_root(path, sizeof path, "/mnt/esp/ARIEL/boot.log");
	struct buf b = { 0 };
	uint64_t size = 0;
	if (!read_part(path, 0, READ_MAX, &b, &size, false) && b.n) {
		static const char mark[] = "---- kernel log ----\n";
		const char *k = NULL;
		if (!strncmp(b.p, mark, sizeof mark - 1))
			k = b.p + sizeof mark - 1;
		else if ((k = strstr(b.p, "\n---- kernel log ----\n")))
			k += sizeof mark;
		if (k) {
			uint64_t pre = 0;
			buf_add(out, k, b.n - (size_t)(k - b.p));
			kmsg_window(out, 2 * cap, &pre);
			redact_cap(out, cap, pre, &cut);
			buf_printf(rep, "kernel.log: /dev/kmsg not read (%s): the kernel log part of the ESP's ARIEL/boot.log "
				   "(saved at boot, not now)", strerror(kerr));
			if (cut)
				buf_printf(rep, ", the first %llu bytes cut (the cap: %zu bytes)", (unsigned long long)cut, cap);
			buf_add(rep, "\n", 1);
			buf_free(&b);
			return true;
		}
	}
	buf_free(&b);
	buf_printf(rep, "kernel.log: left out: /dev/kmsg not read (%s) and no ESP boot.log with a kernel log part\n",
		   strerror(kerr));
	return false;
}

/* ---------------------------------------------------------------- system.txt */

/* A part of system.txt, whole lines of at most 2 caps (more: the source holds more, left out),
 * redacted, then cut at a line's end to the cap; appended to s with its blank line. b is freed. */
static void sys_cut(struct buf *s, struct buf *b, size_t cap, bool more)
{
	if (g_precut && b->n > cap)             /* the "precut" control: cut, then redact */
		b->n = cap;
	privacy_pass(b);
	size_t n = b->n;
	if (n > cap && !g_precut) {
		const char *nl = memrchr(b->p, '\n', cap);
		n = nl ? (size_t)(nl - b->p) + 1 : cap;
	}
	buf_add(s, b->p, n);
	if (n && b->p[n - 1] != '\n')
		buf_add(s, "\n", 1);
	if (n < b->n || more)
		buf_printf(s, "[ariel_report] cut at %zu bytes (the cap: %zu bytes)\n", n, cap);
	buf_add(s, "\n", 1);
	buf_free(b);
}

static void sys_part(struct buf *s, const char *title, const char *rel)
{
	char path[PATH_MAX];
	under_root(path, sizeof path, rel);
	struct buf b = { 0 };
	const size_t cap = (size_t)SYS_PART * g_scale;
	buf_printf(s, "== %s ==\n", title);
	if (read_part(path, 0, 2 * (uint64_t)cap + 1, &b, NULL, true)) {
		buf_printf(s, "not read: %s\n\n", strerror(errno));
		buf_free(&b);
		return;
	}
	const bool more = b.n > 2 * cap;
	if (more) {                             /* the window's last line is partial: dropped */
		const char *nl = memrchr(b.p, '\n', 2 * cap);
		b.n = nl ? (size_t)(nl - b.p) + 1 : 2 * cap;
	}
	sys_cut(s, &b, cap, more);
}

static void system_txt(struct zipw *z, const char *folder)
{
	struct buf s = { 0 }, b = { 0 }, lines = { 0 };
	char path[PATH_MAX];
	const size_t cap = (size_t)SYS_PART * g_scale;
	bool over = false;

	under_root(path, sizeof path, "/run/ariel/init.log");
	buf_printf(&s, "== ARIEL-REPORT lines of /run/ariel/init.log ==\n");
	if (read_part(path, 0, READ_MAX, &b, NULL, false)) {
		buf_printf(&s, "not read: %s\n\n", strerror(errno));
	} else {
		for (char *p = b.p; p && *p; ) {
			char *e = strchr(p, '\n');
			if (e)
				*e = 0;
			if (strstr(p, "ARIEL-REPORT:")) {
				const size_t l = strlen(p) + 1;
				if (lines.n + l > 2 * cap) {
					over = true;
					break;
				}
				buf_printf(&lines, "%s\n", p);
			}
			p = e ? e + 1 : NULL;
		}
		sys_cut(&s, &lines, cap, over);
	}
	buf_free(&b);

	sys_part(&s, "/proc/meminfo", "/proc/meminfo");

	/* the GPU: gpu_clock.h gclk_find_temp's path, the clock pair last set */
	buf_printf(&s, "== GPU ==\n");
	char pat[PATH_MAX], temp[PATH_MAX] = "";
	glob_t gl;
	under_root(pat, sizeof pat, "/sys/class/drm/card[0-9]*/device/hwmon/hwmon*/temp1_input");
	if (!glob(pat, 0, NULL, &gl)) {
		for (size_t i = 0; i < gl.gl_pathc && !temp[0]; i++) {
			const char *p = gl.gl_pathv[i], *dev = strstr(p + strlen(g_root), "/hwmon/");
			char vend[PATH_MAX], v[32];
			if (!dev)
				continue;
			snprintf(vend, sizeof vend, "%.*s/vendor", (int)(dev - p), p);
			first_line(vend, v, sizeof v);
			if (!strcmp(v, "0x1002"))
				snprintf(temp, sizeof temp, "%s", p);
		}
		globfree(&gl);
	}
	if (temp[0]) {
		char v[64], *end;
		first_line(temp, v, sizeof v);
		errno = 0;
		const long mc = strtol(v, &end, 10);
		if (end != v && !errno && !*end)
			buf_printf(&s, "temperature: %ld.%03ld C (%s)\n", mc / 1000, labs(mc % 1000), temp + strlen(g_root));
		else
			buf_printf(&s, "temperature: not read (%s: \"%s\")\n", temp + strlen(g_root), v);
	} else {
		buf_printf(&s, "temperature: no AMD card's hwmon temp1_input\n");
	}
	char pair[PATH_MAX], v[128];
	under_root(pair, sizeof pair, "/run/ariel/gpu-clock-pair");
	first_line(pair, v, sizeof v);
	if (v[0])
		buf_printf(&s, "clock set: %s (MHz mV, the pair last written through gpu-clock-set, /run/ariel/gpu-clock-pair)\n", v);
	else
		buf_printf(&s, "clock set: none written (no /run/ariel/gpu-clock-pair: the boot's clock)\n");
	buf_add(&s, "\n", 1);

	sys_part(&s, "/proc/mounts", "/proc/mounts");
	sys_part(&s, "/proc/bus/input/devices", "/proc/bus/input/devices");
	add_text(z, folder, "system.txt", &s);
	buf_free(&s);
}

/* ---------------------------------------------------------------- stop/ */

static int stop_order(const void *a, const void *b)
{
	const char *x = *(const char *const *)a, *y = *(const char *const *)b;
	const bool sx = !strcmp(x, "stop.txt"), sy = !strcmp(y, "stop.txt");
	if (sx != sy)
		return sx ? -1 : 1;
	return strverscmp(x, y);
}

static bool ends_with(const char *s, const char *t)
{
	const size_t a = strlen(s), b = strlen(t);
	return a >= b && !strcmp(s + a - b, t);
}

static void stop_dump(struct zipw *z, const char *folder, long pid, struct buf *rep)
{
	char base[PATH_MAX], pre[32], best[NAME_MAX + 1] = "";
	under_root(base, sizeof base, "/system_data/priv/ariel/stop-dumps");
	snprintf(pre, sizeof pre, "%ld-", pid);
	DIR *d = opendir(base);
	if (!d) {
		buf_printf(rep, "stop/: none (no /system_data/priv/ariel/stop-dumps: %s)\n", strerror(errno));
		return;
	}
	/* agc_dump.c:1298-1301: "<pid>-YYYYMMDDTHHMMSSZ", "-<k>" (k 1..9) when that name was taken */
	long best_k = -1;
	char best_t[17] = "";
	for (struct dirent *e; (e = readdir(d)); ) {
		const char *s = e->d_name;
		if (strncmp(s, pre, strlen(pre)))
			continue;
		s += strlen(pre);
		bool ok = strlen(s) >= 16 && s[8] == 'T' && s[15] == 'Z';
		for (int i = 0; ok && i < 15; i++)
			ok = i == 8 || (s[i] >= '0' && s[i] <= '9');
		long k = 0;
		if (ok && s[16]) {
			char *end;
			ok = s[16] == '-' && s[17] >= '1' && s[17] <= '9';
			k = ok ? strtol(s + 17, &end, 10) : 0;
			ok = ok && !*end;
		}
		if (!ok)
			continue;
		const int c = strncmp(s, best_t, 16);
		if (best_k < 0 || c > 0 || (c == 0 && k > best_k)) {
			memcpy(best_t, s, 16);
			best_k = k;
			snprintf(best, sizeof best, "%s", e->d_name);
		}
	}
	closedir(d);
	if (!best[0]) {
		buf_printf(rep, "stop/: none (no stop dump of pid %ld)\n", pid);
		return;
	}
	char dir[PATH_MAX];
	snprintf(dir, sizeof dir, "%s/%s", base, best);
	struct stat st;
	if (lstat(dir, &st) || !S_ISDIR(st.st_mode) || !(d = opendir(dir))) {
		buf_printf(rep, "stop/: /system_data/priv/ariel/stop-dumps/%s not read\n", best);
		return;
	}
	char **names = NULL;
	size_t nn = 0, left_bin = 0, left_other = 0;
	for (struct dirent *e; (e = readdir(d)); ) {
		if (e->d_name[0] == '.')
			continue;
		const bool want = !strcmp(e->d_name, "stop.txt") ||
		                  (!strncmp(e->d_name, "dcb-", 4) && ends_with(e->d_name, ".txt")) ||
		                  (g_add_bin && ends_with(e->d_name, ".bin"));
		if (!want) {
			if (ends_with(e->d_name, ".bin"))
				left_bin++;
			else
				left_other++;
			continue;
		}
		char **nv = realloc(names, (nn + 1) * sizeof *names);
		if (!nv || !(nv[nn] = strdup(e->d_name)))
			die("out of memory");
		names = nv;
		nn++;
	}
	closedir(d);
	if (nn)
		qsort(names, nn, sizeof *names, stop_order);
	const uint64_t cap = (uint64_t)STOP_CAP * g_scale;
	uint64_t total = 0;
	unsigned added = 0;
	struct buf over = { 0 };
	for (size_t i = 0; i < nn; i++) {
		char path[PATH_MAX], zname[NAME_MAX + 8];
		snprintf(path, sizeof path, "%s/%s", dir, names[i]);
		if (lstat(path, &st) || !S_ISREG(st.st_mode)) {
			buf_printf(&over, " %s (not a regular file)", names[i]);
			continue;
		}
		if (total + (uint64_t)st.st_size > cap) {
			buf_printf(&over, " %s (%lld bytes, past the cap)", names[i], (long long)st.st_size);
			continue;
		}
		struct buf b = { 0 };
		if (read_part(path, 0, (uint64_t)st.st_size, &b, NULL, false)) {
			buf_printf(&over, " %s (%s)", names[i], strerror(errno));
			continue;
		}
		privacy_pass(&b);               /* the cap judged on what is written */
		if (total + b.n > cap) {
			buf_printf(&over, " %s (%zu bytes redacted, past the cap)", names[i], b.n);
			buf_free(&b);
			continue;
		}
		snprintf(zname, sizeof zname, "stop/%s", names[i]);
		total += b.n;
		added++;
		add_zip(z, folder, zname, &b);
		buf_free(&b);
	}
	buf_printf(rep, "stop/: /system_data/priv/ariel/stop-dumps/%s: %u file(s), %llu bytes (the cap: %llu bytes); "
		   "%zu .bin file(s) and %zu other(s) not taken (option 4A)", best, added, (unsigned long long)total,
		   (unsigned long long)cap, left_bin, left_other);
	if (over.n)
		buf_printf(rep, "; left out:%s", over.p);
	buf_add(rep, "\n", 1);
	buf_free(&over);
	for (size_t i = 0; i < nn; i++)
		free(names[i]);
	free(names);
}

/* ---------------------------------------------------------------- the reports folder (step 4a) */

/* --usb N: the zip's folder must be R/mnt/usb<N> or a folder under it, both resolved by realpath(3)
 * (links and ".." followed). A folder that does not exist yet (the one level --usb makes) is judged
 * by its parent, resolved, with the folder's own name appended (not "." or ".."); a parent that
 * does not exist either is refused. NULL when allowed, else the reason. */
static const char *usb_path_bad(const char *dir_in)
{
	char mnt[PATH_MAX], rm[PATH_MAX], rd[PATH_MAX], dir[PATH_MAX];
	snprintf(mnt, sizeof mnt, "%s/mnt/usb%d", g_root, g_drive);
	if (!realpath(mnt, rm))
		return "no /mnt/usb<N> under the root";
	snprintf(dir, sizeof dir, "%s", dir_in);
	for (size_t l = strlen(dir); l > 1 && dir[l - 1] == '/'; l--)
		dir[l - 1] = 0;
	if (!realpath(dir, rd)) {
		if (errno != ENOENT)
			return "the folder could not be resolved";
		char parent[PATH_MAX], rp[PATH_MAX];
		const char *s = strrchr(dir, '/'), *last = s ? s + 1 : dir;
		if (!s)
			snprintf(parent, sizeof parent, ".");
		else if (s == dir)
			snprintf(parent, sizeof parent, "/");
		else
			snprintf(parent, sizeof parent, "%.*s", (int)(s - dir), dir);
		if (!last[0] || !strcmp(last, ".") || !strcmp(last, ".."))
			return "the folder could not be resolved";
		if (!realpath(parent, rp))
			return "neither the folder nor its parent exists";
		if ((size_t)snprintf(rd, sizeof rd, "%s/%s", strcmp(rp, "/") ? rp : "", last) >= sizeof rd)
			return "the folder's path is too long";
	}
	const size_t l = strlen(rm);
	if (strncmp(rd, rm, l) || (rd[l] && rd[l] != '/'))
		return "not under /mnt/usb<N>";
	return NULL;
}

static bool report_name(const char *s, char stamp[16], unsigned *k);

/* Inside the window, before the zip is written: the regular files named as a report's tmp,
 * "<report name>.tmp" (report_name's form, then ".tmp": a tmp left by an earlier run killed before
 * it could remove its own, SIGKILL or a power loss) are removed; nothing else is touched (no other
 * name, a user's "backup.zip.tmp" included; no folder, no link). A file that cannot be removed is
 * said on stderr and left; the save goes on. */
static void sweep_tmp(const char *dir)
{
	if (g_no_sweep)
		return;
	DIR *d = opendir(dir);
	if (!d)
		die("open the folder %s: %s", dir, strerror(errno));
	const int dfd = dirfd(d);
	for (struct dirent *e; (e = readdir(d)); ) {
		cancel_point();
		struct stat st;
		char base[NAME_MAX + 1], stamp[16];
		unsigned k;
		const size_t l = strlen(e->d_name);
		if (l <= 4 || !ends_with(e->d_name, ".zip.tmp"))
			continue;
		snprintf(base, sizeof base, "%.*s", (int)(l - 4), e->d_name);
		if (!report_name(base, stamp, &k) || fstatat(dfd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode))
			continue;
		if (unlinkat(dfd, e->d_name, 0) && errno != ENOENT)
			fprintf(stderr, "ariel_report: the stale %s/%s not removed: %s\n", dir, e->d_name, strerror(errno));
	}
	closedir(d);
}

/* s[e - 16, e) is "_<yyyymmdd-hhmmss>": main's UTC stamp (the digits' form only) */
static bool stamp_at(const char *s, size_t e)
{
	if (e < 16 || s[e - 16] != '_')
		return false;
	const char *t = s + e - 15;
	for (int i = 0; i < 15; i++)
		if (i == 8 ? t[i] != '-' : !c_digit(t[i]))
			return false;
	return true;
}

/* A report's name as main makes it with --out-dir: "AR-<NNN>_<safe id>_<yyyymmdd-hhmmss>.zip", or
 * with "-<k>" before ".zip" (k 1..9999, no leading zero: a name taken in the same second); the safe
 * id 1..63 bytes of [A-Za-z0-9_-] (safe_id). Parsed from the end: the stamp is fixed-width, so an
 * id holding '_' or "-<digits>" is no trouble. True: *stamp (15 bytes) and *k (0: no suffix). */
static bool report_name(const char *s, char stamp[16], unsigned *k)
{
	const size_t n = strlen(s);
	if (n < 4 || strcmp(s + n - 4, ".zip"))
		return false;
	size_t e = n - 4;
	*k = 0;
	if (!stamp_at(s, e)) {
		size_t d = e;
		while (d > 0 && c_digit(s[d - 1]))
			d--;
		if (d == e || e - d > 4 || d < 1 || s[d - 1] != '-' || s[d] == '0')
			return false;
		for (size_t i = d; i < e; i++)
			*k = *k * 10u + (unsigned)(s[i] - '0');
		e = d - 1;
		if (!stamp_at(s, e))
			return false;
	}
	if (e < 16 + 8 || strncmp(s, "AR-", 3) || !c_digit(s[3]) || !c_digit(s[4]) || !c_digit(s[5]) || s[6] != '_')
		return false;
	const size_t idl = e - 16 - 7;
	if (idl < 1 || idl > ARIEL_TITLE_ID_MAX - 1)
		return false;
	for (size_t i = 7; i < e - 16; i++) {
		const char c = s[i];
		if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c_digit(c) || c == '_' || c == '-'))
			return false;
	}
	memcpy(stamp, s + e - 15, 15);
	stamp[15] = 0;
	return true;
}

struct report_ent { char *name; char stamp[16]; unsigned k; time_t mtime; };

/* Oldest first: the stamp (UTC, its digits sort as the time does), then the suffix as a number (a
 * name without one first, then -1, -2, ..., -10), then the name's bytes (two reports of different
 * codes or ids in one second: a fixed order). Controls: "mtime", "namesort". */
static int report_age(const void *a, const void *b)
{
	const struct report_ent *x = a, *y = b;
	if (g_age_rule == 1 && x->mtime != y->mtime)
		return x->mtime < y->mtime ? -1 : 1;
	if (g_age_rule == 0) {
		const int c = strcmp(x->stamp, y->stamp);
		if (c)
			return c;
		if (x->k != y->k)
			return x->k < y->k ? -1 : 1;
	}
	return strcmp(x->name, y->name);
}

/* After a save, inside the window: at most REPORTS_KEEP reports in the folder, the oldest removed
 * first. Only regular files whose name is a report's (report_name) count and are ever removed; the
 * save just made (keep) is never removed (a clock set back would make it the oldest). A file that
 * cannot be removed is said on stderr and left. */
static void prune(const char *dir, const char *keep)
{
	DIR *d = opendir(dir);
	if (!d) {
		fprintf(stderr, "ariel_report: the old reports not pruned: open %s: %s\n", dir, strerror(errno));
		return;
	}
	const int dfd = dirfd(d);
	struct report_ent *v = NULL;
	size_t n = 0;
	for (struct dirent *e; (e = readdir(d)); ) {
		struct report_ent r = { 0 };
		struct stat st;
		if (!report_name(e->d_name, r.stamp, &r.k) || fstatat(dfd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) ||
		    !S_ISREG(st.st_mode))
			continue;
		r.mtime = st.st_mtime;
		struct report_ent *nv = realloc(v, (n + 1) * sizeof *v);
		if (!nv || !(r.name = strdup(e->d_name)))
			die("out of memory");
		v = nv;
		v[n++] = r;
	}
	if (n > 1)
		qsort(v, n, sizeof *v, report_age);
	size_t over = n > REPORTS_KEEP ? n - REPORTS_KEEP : 0;
	for (size_t i = 0; i < n && over; i++) {
		if (!g_no_keep && !strcmp(v[i].name, keep))
			continue;
		if (unlinkat(dfd, v[i].name, 0) && errno != ENOENT)
			fprintf(stderr, "ariel_report: the old report %s/%s not removed: %s\n", dir, v[i].name, strerror(errno));
		over--;
	}
	for (size_t i = 0; i < n; i++)
		free(v[i].name);
	free(v);
	closedir(d);
}

/* ---------------------------------------------------------------- main */

int main(int argc, char **argv)
{
	const char *root = getenv("ARIEL_ROOT"), *out = NULL, *out_dir = NULL, *code = NULL, *title_id = NULL;
	const char *summary = "", *subject = "", *detail = "", *title_dir = NULL, *log = NULL, *ran_from = "";
	uint64_t offset = 0;
	long pid = 0;
	unsigned fault = 0;
#ifdef ARIEL_REPORT_CONTROLS
	const char *f = getenv("ARIEL_REPORT_TEST_FAULT");
	if (f && !strcmp(f, "crc"))
		fault = ZIPW_FAULT_CRC;
	else if (f && !strcmp(f, "cdir"))
		fault = ZIPW_FAULT_CDIR;
	else if (f && !strcmp(f, "ldate"))
		fault = ZIPW_FAULT_LDATE;
	else if (f && !strcmp(f, "month"))
		fault = ZIPW_FAULT_MONTH;
	else if (f && !strcmp(f, "cap"))
		g_scale = 64;
	else if (f && !strcmp(f, "bin"))
		g_add_bin = true;
	else if (f && !strcmp(f, "noipv4"))
		g_priv_off = PR_IPV4;
	else if (f && !strcmp(f, "noipv6"))
		g_priv_off = PR_IPV6;
	else if (f && !strcmp(f, "nomac"))
		g_priv_off = PR_MAC;
	else if (f && !strcmp(f, "nouniq"))
		g_priv_off = PR_UNIQ;
	else if (f && !strcmp(f, "noserial"))
		g_priv_off = PR_SERIAL;
	else if (f && !strcmp(f, "nopass"))
		g_priv_off = PR_PASS;
	else if (f && !strcmp(f, "nokey"))
		g_priv_off = PR_KEY;
	else if (f && !strcmp(f, "precut"))
		g_precut = true;
	else if (f && !strcmp(f, "openend"))
		g_open_end = true;
	else if (f && !strcmp(f, "oldsig"))
		g_old_sig = 1;
	else if (f && !strcmp(f, "nosweep"))
		g_no_sweep = true;
	else if (f && !strcmp(f, "mtime"))
		g_age_rule = 1;
	else if (f && !strcmp(f, "namesort"))
		g_age_rule = 2;
	else if (f && !strcmp(f, "nosuffix"))
		g_no_suffix = true;
	else if (f && !strcmp(f, "nokeep"))
		g_no_keep = true;
	else if (f && !strcmp(f, "nousbcheck"))
		g_no_usb_check = true;
	else if (f && f[0])
		return usage("ARIEL_REPORT_TEST_FAULT: crc|cdir|ldate|month|cap|bin|noipv4|noipv6|nomac|nouniq|noserial|nopass|nokey|precut|openend|"
			     "oldsig|nosweep|mtime|namesort|nokeep|nosuffix|nousbcheck");
#endif
	static const struct option opts[] = {
		{ "root", 1, 0, 'R' }, { "out", 1, 0, 'o' }, { "out-dir", 1, 0, 'O' }, { "code", 1, 0, 'c' }, { "summary", 1, 0, 's' },
		{ "subject", 1, 0, 'S' }, { "detail", 1, 0, 'd' }, { "title-id", 1, 0, 't' },
		{ "title-dir", 1, 0, 'T' }, { "log", 1, 0, 'l' }, { "log-offset", 1, 0, 'L' }, { "pid", 1, 0, 'p' },
		{ "ran-from", 1, 0, 'F' }, { "usb", 1, 0, 'U' }, { "usb-write", 1, 0, 'W' }, { 0, 0, 0, 0 },
	};
	for (int c; (c = getopt_long(argc, argv, "", opts, NULL)) != -1; ) {
		char *end;
		switch (c) {
		case 'R': root = optarg; break;
		case 'o': out = optarg; break;
		case 'O': out_dir = optarg; break;
		case 'c': code = optarg; break;
		case 's': summary = optarg; break;
		case 'S': subject = optarg; break;
		case 'd': detail = optarg; break;
		case 't': title_id = optarg; break;
		case 'T': title_dir = optarg; break;
		case 'l': log = optarg; break;
		case 'F': ran_from = optarg; break;
		case 'W': g_usbw = optarg; break;
		case 'U':
			if (optarg[0] < '0' || optarg[0] > '7' || optarg[1])
				return usage("--usb: a drive 0..7 (/mnt/usb<N>)");
			g_drive = optarg[0] - '0';
			break;
		case 'L':
			errno = 0;
			offset = strtoull(optarg, &end, 10);
			if (errno || end == optarg || *end || optarg[0] == '-')
				return usage("--log-offset: a byte count");
			break;
		case 'p':
			errno = 0;
			pid = strtol(optarg, &end, 10);
			if (errno || end == optarg || *end || pid <= 0)
				return usage("--pid: a process id");
			break;
		default:
			return usage("unknown option");
		}
	}
	if (optind != argc)
		return usage("no operands are taken");
	if (!(out || out_dir) || (out && out_dir) || !code || !title_id)
		return usage("--out or --out-dir (one), --code and --title-id are needed");
	if (strlen(code) != 6 || strncmp(code, "AR-", 3) || code[3] < '0' || code[3] > '9' || code[4] < '0' ||
	    code[4] > '9' || code[5] < '0' || code[5] > '9')
		return usage("--code: AR-NNN");
	char safe[ARIEL_TITLE_ID_MAX];
	safe_id(title_id, safe);
	const time_t now = time(NULL);
	char outbuf[PATH_MAX];
	if (out_dir) {      /* option 6A's name: AR-<code>_<titleId>_<UTC yyyymmdd-hhmmss>.zip */
		struct tm t;
		gmtime_r(&now, &t);
		if (!out_dir[0] || strlen(out_dir) > 2048)
			return usage("--out-dir: a folder");
		snprintf(outbuf, sizeof outbuf, "%s/%s_%s_%04d%02d%02d-%02d%02d%02d.zip", out_dir, code, safe,
			 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
		out = outbuf;
	}
	const char *why;
	const char *slash = strrchr(out, '/'), *bname = slash ? slash + 1 : out;
	const size_t bl = strlen(bname);
	if (bl <= 4 || strcmp(bname + bl - 4, ".zip") || bl - 4 >= 200 || strlen(out) + 12 >= PATH_MAX)
		return usage("--out: <path>/<name>.zip");
	char folder[256];
	snprintf(folder, sizeof folder, "%.*s", (int)(bl - 4), bname);
	if ((why = part_bad(folder))) {
		fprintf(stderr, "ariel_report: --out's name refused as the zip's folder: %s\n", why);
		return 2;
	}
	if (!root || !root[0])
		root = "/";
	if (!realpath(root, g_root))
		return usage("the root does not exist");
	if (!strcmp(g_root, "/"))
		g_root[0] = 0;
	if (strlen(g_root) > 1024)
		return usage("the root's path is too long");
	char deflog[PATH_MAX];
	if (!log) {
		under_root(deflog, sizeof deflog, "/run/ariel/launcher.log");
		log = deflog;
	}

	char dir[PATH_MAX];                 /* the zip's folder */
	if (!slash)
		snprintf(dir, sizeof dir, ".");
	else if (slash == out)
		snprintf(dir, sizeof dir, "/");
	else
		snprintf(dir, sizeof dir, "%.*s", (int)(slash - out), out);
	if (g_drive >= 0 && !g_no_usb_check && (why = usb_path_bad(dir))) {
		fprintf(stderr, "ariel_report: --usb %d: the zip's folder %s refused: %s\n", g_drive, dir, why);
		return 2;
	}

	struct sigaction sa = { .sa_handler = on_signal, .sa_flags = SA_RESTART };
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	if (g_drive >= 0) {                 /* the drive's write window, opened by this program */
		g_window = 1;               /* a signal from here on is taken at a cancel point */
		const int r = usb_write("begin");
		if (r) {
			g_window = 0;       /* no end: a refused begin may be another owner's window */
			fprintf(stderr, "ariel_report: usb-write %d begin: exit %d\n", g_drive, r);
			return 1;
		}
		cancel_point();
		if (mkdir(dir, 0755) && errno != EEXIST)
			die("mkdir %s: %s", dir, strerror(errno));
		cancel_point();
	}

	/* --out-dir's name taken (two saves in one UTC second): "-1", "-2", ... before ".zip". Inside
	 * the window no other ariel_report writes the drive (usb-write's one owner); without --usb two
	 * runs at once could pick the same name (not guarded). */
	if (out_dir && !g_no_suffix) {
		const size_t stem = strlen(outbuf) - 4;
		for (unsigned k = 1; ; k++) {
			struct stat st;
			if (lstat(outbuf, &st)) {
				if (errno == ENOENT)
					break;
				die("%s: %s", outbuf, strerror(errno));
			}
			if (k > SUFFIX_MAX)
				die("%.*s: %u reports of the same second already", (int)stem, outbuf, SUFFIX_MAX + 1);
			snprintf(outbuf + stem, sizeof outbuf - stem, "-%u.zip", k);
		}
		slash = strrchr(out, '/');
		bname = slash ? slash + 1 : out;
		snprintf(folder, sizeof folder, "%.*s", (int)(strlen(bname) - 4), bname);
	}
	if (g_drive >= 0)
		sweep_tmp(dir);

	snprintf(g_tmp, sizeof g_tmp, "%s.tmp", out);
	if (unlink(g_tmp) && errno != ENOENT)
		die("%s: %s", g_tmp, strerror(errno));
	const int fd = open(g_tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
	if (fd < 0)
		die("%s: %s", g_tmp, strerror(errno));
	g_fd = fd;
	g_tmp_made = 1;
	cancel_point();
	struct zipw z;
	if (zipw_open(&z, fd, now))
		die("%s", z.err);
	z.fault = fault;
#ifdef ARIEL_REPORT_CONTROLS
	/* the writer's own name check, out of reach of the command line's (which refuses first) */
	const char *tn = getenv("ARIEL_REPORT_TEST_NAME");
	if (tn && zipw_add(&z, tn, "x", 1))
		die("%s", z.err);
#endif

	/* report.txt's head */
	struct buf rep = { 0 };
	char v[PATH_MAX], path[PATH_MAX];
	buf_printf(&rep, "Ariel error report (shell/ariel_report.c)\n\n");
	field(&rep, "code", code);
	field(&rep, "summary", summary);
	field(&rep, "subject", subject);
	field(&rep, "detail", detail);
	/* the id always reaches the report (it is how a problem is replicated): its safe form, and the
	 * bytes as given when they differ */
	field(&rep, "title id", safe);
	if (strcmp(safe, title_id)) {
		buf_printf(&rep, "title id (as given): ");
		size_t i = 0;
		for (; title_id[i] && i < 512; i++) {
			const unsigned char ch = (unsigned char)title_id[i];
			if (ch < 0x20 || ch == 0x7f)
				buf_printf(&rep, "\\x%02x", ch);
			else
				buf_add(&rep, &title_id[i], 1);
		}
		buf_printf(&rep, "%s\n", title_id[i] ? " [cut at 512 bytes]" : "");
	}
	if (title_dir) {
		snprintf(path, sizeof path, "%s/sce_sys/param.json", title_dir);
		struct buf pj = { 0 };
		static struct param_info pi;
		char err[200];
		if (read_part(path, 0, 1u << 20, &pj, NULL, false))
			buf_printf(&rep, "param.json: not read (%s: %s)\n", path, strerror(errno));
		else if (param_parse(pj.p ? pj.p : "", pj.n, &pi, err, sizeof err))
			buf_printf(&rep, "param.json: refused (%s)\n", err);
		else {
			const char *name = param_name(&pi);
			field(&rep, "title name", name ? name : "not in param.json");
			field(&rep, "title version", pi.version[0] ? pi.version : "not in param.json");
			field(&rep, "content id", pi.content_id[0] ? pi.content_id : "not in param.json");
			if (strcmp(pi.title_id, title_id))
				field(&rep, "param.json's titleId (differs)", pi.title_id);
		}
		buf_free(&pj);
	} else {
		buf_printf(&rep, "param.json: no title folder given\n");
	}
	field(&rep, "ran from", ran_from[0] ? ran_from : "not given");
	under_root(path, sizeof path, "/etc/arielos-commit");
	first_line(path, v, sizeof v);
	field(&rep, "image commit", v[0] ? v : "not found (/etc/arielos-commit)");

	/* the files; their lines gathered apart, after the head's last fields */
	struct buf what = { 0 };
	char stamp[1100];
	run_log(&z, folder, log, offset, &what, stamp, sizeof stamp);
	const char *ar = strstr(stamp, ", ariel-run ");
	if (ar) {
		field(&rep, "ariel-run build", ar + 12);
		buf_printf(&rep, "the run's image: %.*s\n", (int)(ar - stamp - 6 > 0 ? ar - stamp - 6 : 0), stamp + 6);
	} else {
		field(&rep, "ariel-run build", "no \"[ariel] image\" line in the run's log");
	}
	under_root(path, sizeof path, "/proc/uptime");
	first_line(path, v, sizeof v);
	v[strcspn(v, " ")] = 0;
	buf_printf(&rep, "board uptime: %s%s\n", v[0] ? v : "not read", v[0] ? " s" : "");
	struct tm tm;
	gmtime_r(&now, &tm);
	buf_printf(&rep, "saved at: %04d-%02d-%02dT%02d:%02d:%02dZ\n", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
		   tm.tm_hour, tm.tm_min, tm.tm_sec);

	struct buf b = { 0 };
	uint64_t cut = 0, pre = 0;
	under_root(path, sizeof path, "/run/ariel/init.log");
	if (!read_tail(path, 0, 2 * (size_t)LOG_CAP * g_scale, &b, &pre)) {
		redact_cap(&b, (size_t)LOG_CAP * g_scale, pre, &cut);
		buf_printf(&what, "init.log: /run/ariel/init.log");
		if (cut)
			buf_printf(&what, ", the first %llu bytes cut (the cap: %zu bytes)", (unsigned long long)cut,
				   (size_t)LOG_CAP * g_scale);
		buf_add(&what, "\n", 1);
		add_zip(&z, folder, "init.log", &b);
	} else {
		buf_printf(&what, "init.log: left out: /run/ariel/init.log: %s\n", strerror(errno));
	}
	buf_free(&b);
	if (kernel_log(&b, &what))              /* redacted and cut there */
		add_zip(&z, folder, "kernel.log", &b);
	buf_free(&b);
	system_txt(&z, folder);
	buf_printf(&what, "system.txt: ARIEL-REPORT lines, /proc/meminfo, the GPU, /proc/mounts, /proc/bus/input/devices\n");
	if (pid)
		stop_dump(&z, folder, pid, &what);
	else
		buf_printf(&what, "stop/: no --pid given\n");
	buf_printf(&rep, "\nThe files:\n");
	buf_add(&rep, what.p, what.n);
	buf_free(&what);
	add_text(&z, folder, "report.txt", &rep);
	buf_free(&rep);

	cancel_point();
	if (zipw_finish(&z))
		die("%s", z.err);
	const uint64_t bytes = z.off;
	zipw_free(&z);
	if (fsync(fd))
		die("fsync %s: %s", g_tmp, strerror(errno));
	g_fd = -1;                          /* closed below, never twice (die) */
	if (close(fd))
		die("close %s: %s", g_tmp, strerror(errno));
	cancel_point();                     /* the last one: past the rename the save is made */
	if (rename(g_tmp, out))
		die("rename %s: %s", out, strerror(errno));
	g_tmp_made = 0;
	const int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd < 0 || fsync(dfd)) {
		const int e = errno;
		if (dfd >= 0)
			close(dfd);
		unlink(out);
		die("fsync the folder %s: %s (the zip removed)", dir, strerror(e));
	}
	close(dfd);
	if (g_drive >= 0)                   /* the newest REPORTS_KEEP, still inside the window */
		prune(dir, bname);
	if (g_window) {                     /* every file of the zip closed: read only again */
		const int keep = g_open_end ? open(out, O_WRONLY | O_CLOEXEC) : -1;
		const int r = usb_write("end");
		if (keep >= 0)
			close(keep);
		g_window = 0;
		if (r) {
			fprintf(stderr, "ariel_report: usb-write %d end: exit %d (%s may be on the drive)\n", g_drive, r, out);
			return 1;
		}
	}
	if (g_cancel) {                     /* a signal past the last cancel point: the save stands */
		fprintf(stderr, "ariel_report: cancelled (signal %d) after the save: %s kept\n", (int)g_cancel, out);
		return 1;
	}
	printf("saved %s %llu\n", out, (unsigned long long)bytes);
	return 0;
}
