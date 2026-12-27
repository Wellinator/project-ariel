/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - launcher/update_run.h and system/libs/update_state.h, the launcher's side of ariel-system-update
 * (sdk/PROPOSAL-system-update.md step 5), CPU only, no network.
 *
 *   ./update_run_test        (make -C shell check)
 *
 * The program is this one, started by upd_start as "<self> check|download|install" with UPD_FAKE set: it prints that
 * text (a '|' ends a line, a '~' waits for the file UPD_GO, a '!' for a SIGTERM) and ends 0, or 1 when the text has a
 * '#'. A '^' does what the program does before ariel-update runs: it takes the lock of UPD_DIR/update, or ends "busy", and
 * leaves it to a child in a session of its own, which ends when UPD_GO is there. A '$' is ariel-update killed while its cp
 * writes: a process that leaves the lock to such a child and is ended by SIGKILL, then the program's end line for it. Every check is a predicate of a control word: with 0 it is the check, with its control's word a defect is fed into
 * the same predicate, which must fail. Check 24 starts no process. The names of the checks are in main().
 */
#define _GNU_SOURCE
#include "launcher/update_run.h"

#include "launcher/notify.h"

static char self[PATH_MAX], tmpd[] = "/tmp/update_run_test.XXXXXX", go_path[PATH_MAX], folder[PATH_MAX], mark[PATH_MAX], back[PATH_MAX];
static int fails;

/* ---- the stand-in ---- */
static volatile sig_atomic_t fake_term;
static void on_term(int s) { (void)s; fake_term = 1; }
static bool fake_writer(void)
{
	const int d = open(folder, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (d < 0 || flock(d, LOCK_EX | LOCK_NB))
		return false;
	const pid_t pid = fork();
	if (!pid) {
		const int null = open("/dev/null", O_RDWR | O_CLOEXEC);
		setsid();
		if (fcntl(d, F_DUPFD, 100) < 0 || dup2(null, 0) < 0 || dup2(null, 1) < 0 || dup2(null, 2) < 0)
			_exit(127);
		execl("/bin/sh", "sh", "-c", "n=0; while [ ! -e \"$0\" ] && [ $n -lt 2000 ]; do sleep 0.01; n=$((n + 1)); done", go_path,
		      (char *)NULL);
		_exit(127);
	}
	return pid > 0;
}
static int fake_killed(void)
{
	int ws = 0;
	fflush(stdout);
	const pid_t pid = fork();
	if (!pid) {
		if (fake_writer())
			raise(SIGKILL);
		_exit(1);
	}
	if (pid > 0 && waitpid(pid, &ws, 0) == pid && WIFSIGNALED(ws))
		printf("end io /usr/bin/ariel-update was ended by signal %d; its last line: x\n", WTERMSIG(ws));
	else
		printf("end usage the stand-in failed\n");
	return 1;
}
static int fake(const char *t)
{
	int rc = 0;
	signal(SIGTERM, on_term);
	for (; *t; t++) {
		if (*t == '#')
			rc = 1;
		else if (*t == '$')
			return fake_killed();
		else if (*t == '^') {
			if (!fake_writer()) {
				printf("end busy another download or install is running\n");
				return 1;
			}
		}
		else if (*t == '~' || *t == '!') {
			fflush(stdout);
			for (int k = 0; k < 1000 && !(*t == '!' ? fake_term : !access(go_path, F_OK)); k++)
				usleep(5000);
		} else
			putchar(*t == '|' ? '\n' : *t);
	}
	return rc;
}

/* ---- helpers ---- */
#define V "ariel-system-update 1 x 0.1.1|"
#define UPDATE    V "state checking|end update 0.1.2 1000|"
#define READY     V "state checking|update 0.1.2 1000|state downloading|progress 0 1000|progress 1000 1000|end ready 0.1.2 1000 /r/f|"
#define INSTALLED V "state installing|end installed 0.1.2|"

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	if (!f || fputs(text, f) < 0 || fclose(f))
		abort();
}
static enum upd_fail begin(struct upd_run *r, enum upd_op op, const char *text, unsigned ctl)
{
	char err[PATH_MAX + 64];
	setenv("UPD_FAKE", text, 1);
	unlink(go_path);
	return upd_start(r, op, self, false, ctl, err, sizeof err);
}
#define S 1000000000ull
static uint64_t look_now = 100 * S;             /* the looks' clock */
static const char *look_dir = folder;           /* where upd_poll looks */
static bool poll_it(struct upd_run *r, upd_log log) { return upd_poll(r, look_dir, look_now, log); }
static bool until_end(struct upd_run *r)
{
	for (int k = 0; k < 2000; k++) {
		if (poll_it(r, NULL))
			return true;
		usleep(2000);
	}
	return false;
}
static bool until(struct upd_run *r, bool (*what)(const struct upd_run *))
{
	for (int k = 0; k < 2000 && upd_going(r); k++) {
		poll_it(r, NULL);
		if (what(r))
			return true;
		usleep(2000);
	}
	return false;
}
static bool is_writing(const struct upd_run *r) { return r->writing; }
static bool is_moving(const struct upd_run *r) { return r->done > 0; }
static bool run(struct upd_run *r, enum upd_op op, const char *text, unsigned ctl)
{
	return begin(r, op, text, ctl) == UPD_F_NONE && until_end(r);
}
#define SAY(...) snprintf(why, n, __VA_ARGS__)

/* ---- the checks ---- */
static bool c_way(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	bool ok = r.at == UPD_IDLE && begin(&r, UPD_OP_CHECK, UPDATE, ctl) == UPD_F_NONE && r.at == UPD_CHECKING;
	ok = ok && until_end(&r) && r.at == UPD_AVAILABLE && !strcmp(r.version, "0.1.2") && r.bytes == 1000 && !upd_going(&r);
	ok = ok && run(&r, UPD_OP_DOWNLOAD, READY, ctl) && r.at == UPD_DOWNLOADED && upd_percent(&r) == 100;
	/* asked again: the file in RAM is still the one published */
	ok = ok && run(&r, UPD_OP_CHECK, UPDATE, ctl) && r.at == UPD_DOWNLOADED;
	const bool in_ram = ok;
	ok = ok && run(&r, UPD_OP_INSTALL, INSTALLED, ctl) && r.at == UPD_INSTALLED && !r.writing;
	const bool last = begin(&r, UPD_OP_CHECK, UPDATE, ctl) == UPD_F_RESTART && r.at == UPD_INSTALLED;
	SAY("check, download, check, install: %s, %s after the second check; nothing after it: %d", upd_at_word[r.at],
	    in_ram ? "in RAM" : "NOT in RAM", last);
	return ok && last;
}

static bool c_bar(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	begin(&r, UPD_OP_DOWNLOAD, V "update 0.1.2 1000|progress 0 1000|progress 999 1000|progress 5 0|progress 2000 1000|progress x|~progress 1000 1000|end ready 0.1.2 1000 /r|", ctl);
	const unsigned p0 = upd_percent(&r);
	until(&r, is_moving);
	usleep(20000);
	poll_it(&r, NULL);
	const unsigned p1 = upd_percent(&r);
	const enum upd_at at = r.at;
	put(go_path, "");
	const bool e = until_end(&r);
	SAY("%u %%, then %u %% at 999 of 1000 (%s), %u %% at the end; wrong lines left out", p0, p1, upd_at_word[at], upd_percent(&r));
	return e && !p0 && p1 == 99 && at == UPD_DOWNLOADING && upd_percent(&r) == 100;
}

static bool c_answers(unsigned ctl, char *why, size_t n)
{
	static const struct { enum upd_op op; const char *end; enum upd_at at; } t[] = {
		{ UPD_OP_CHECK, "end none 0.1.1", UPD_UP_TO_DATE },
		{ UPD_OP_DOWNLOAD, "end none 0.1.1#", UPD_UP_TO_DATE },
		{ UPD_OP_INSTALL, "end none 0.1.2 next it is there: it starts at the next boot", UPD_INSTALLED },
		{ UPD_OP_INSTALL, "end none 0.1.2 running this system is the running one", UPD_UP_TO_DATE },
	};
	bool ok = true;
	n -= (size_t)snprintf(why, n, "none:");
	for (unsigned k = 0; k < sizeof t / sizeof t[0]; k++) {
		struct upd_run r;
		char text[200];
		upd_init(&r);
		snprintf(text, sizeof text, V "%s|", t[k].end);
		ok = run(&r, t[k].op, text, ctl) && r.at == t[k].at && ok;
		snprintf(why + strlen(why), 40, " %s", upd_at_word[r.at]);
	}
	return ok;
}

/* every status of the program: its own failure, a sentence of its own, the retry; then an unknown one, and no end line */
static bool c_failures(unsigned ctl, char *why, size_t n)
{
	static const struct { enum upd_op op; const char *end; enum upd_fail f; enum upd_op again; } t[] = {
		{ UPD_OP_CHECK, "network this board has no address", UPD_F_NETWORK, UPD_OP_CHECK },
		{ UPD_OP_CHECK, "resolve x", UPD_F_RESOLVE, UPD_OP_CHECK },
		{ UPD_OP_DOWNLOAD, "server x", UPD_F_SERVER, UPD_OP_DOWNLOAD },
		{ UPD_OP_CHECK, "http 404 arielos-update.txt", UPD_F_HTTP, UPD_OP_CHECK },
		{ UPD_OP_CHECK, "certificate x", UPD_F_CERTIFICATE, UPD_OP_CHECK },
		{ UPD_OP_CHECK, "clock x", UPD_F_CLOCK, UPD_OP_NONE },
		{ UPD_OP_CHECK, "redirect x", UPD_F_REDIRECT, UPD_OP_CHECK },
		{ UPD_OP_CHECK, "manifest x", UPD_F_MANIFEST, UPD_OP_CHECK },
		{ UPD_OP_DOWNLOAD, "size x", UPD_F_SIZE, UPD_OP_DOWNLOAD },
		{ UPD_OP_INSTALL, "hash x", UPD_F_HASH, UPD_OP_DOWNLOAD },
		{ UPD_OP_DOWNLOAD, "not-efi x", UPD_F_NOT_EFI, UPD_OP_NONE },
		{ UPD_OP_DOWNLOAD, "room 2 1", UPD_F_ROOM, UPD_OP_DOWNLOAD },
		{ UPD_OP_INSTALL, "busy x", UPD_F_BUSY, UPD_OP_INSTALL },
		{ UPD_OP_CHECK, "version x", UPD_F_VERSION, UPD_OP_NONE },
		{ UPD_OP_CHECK, "min-version 0.3.0 0.2.0", UPD_F_MIN_VERSION, UPD_OP_NONE },
		{ UPD_OP_CHECK, "data-version 0.3.0 2", UPD_F_DATA_VERSION, UPD_OP_NONE },
		{ UPD_OP_INSTALL, "no-file x", UPD_F_NO_FILE, UPD_OP_DOWNLOAD },
		{ UPD_OP_INSTALL, "refused the running system x is not marked good yet", UPD_F_REFUSED, UPD_OP_INSTALL },
		{ UPD_OP_INSTALL, "io x", UPD_F_IO, UPD_OP_INSTALL },
		{ UPD_OP_CHECK, "usage x", UPD_F_IO, UPD_OP_CHECK },
		{ UPD_OP_CHECK, "something-new x", UPD_F_IO, UPD_OP_CHECK },
		{ UPD_OP_INSTALL, "ready 0.1.2 1 /x", UPD_F_IO, UPD_OP_INSTALL },     /* another operation's answer */
	};
	unsigned bad = 0;
	SAY("all as they must be");
	for (unsigned k = 0; k < sizeof t / sizeof t[0]; k++) {
		struct upd_run r;
		char text[200];
		upd_init(&r);
		snprintf(text, sizeof text, V "end %s|#", t[k].end);
		if (!run(&r, t[k].op, text, ctl) || r.at != UPD_FAILED || r.fail != t[k].f || upd_retry(&r) != t[k].again ||
		    strcmp(r.detail, strchr(t[k].end, ' ') + 1)) {
			SAY("'%s': %s, failure %d, retry '%s', detail '%s'", t[k].end, upd_at_word[r.at], (int)r.fail,
			    upd_op_word[upd_retry(&r)], r.detail);
			bad++;
		}
	}
	return !bad;
}

/* the sentences: each there, its own, short enough for a notification, with none of the program's words */
static bool c_sentences(char *why, size_t n)
{
	static const char *const no[] = { "SHA", "EFI", "manifest", "http", "certificate", "tmpfs", "partition", "exit" };
	SAY("%d sentences", UPD_FAILS - 1);
	for (int a = 1; a < UPD_FAILS; a++) {
		const char *s = upd_fail_text((enum upd_fail)a);
		bool ok = s && strlen(s) > 20 && strlen(s) < NOTIF_TEXT_MAX && s[strlen(s) - 1] == '.';
		for (int b = 1; ok && b < a; b++)
			ok = strcmp(s, upd_fail_text((enum upd_fail)b)) != 0;
		for (unsigned k = 0; ok && k < sizeof no / sizeof no[0]; k++)
			ok = !strstr(s, no[k]);
		if (!ok) {
			SAY("failure %d: '%s'", a, s ? s : "none");
			return false;
		}
	}
	return true;
}

static bool c_no_end(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	const bool e = run(&r, UPD_OP_INSTALL, V, ctl);
	SAY("exit 0 with no end line: %s, failure %d", upd_at_word[r.at], (int)r.fail);
	return e && r.at == UPD_FAILED && r.fail == UPD_F_LOST && !r.writing;
}

static bool c_title(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	char err[PATH_MAX + 64];
	upd_init(&r);
	bool ok = run(&r, UPD_OP_DOWNLOAD, READY, 0);
	setenv("UPD_FAKE", INSTALLED, 1);
	const enum upd_fail f = upd_start(&r, UPD_OP_INSTALL, self, true, ctl, err, sizeof err);
	ok = ok && f == UPD_F_TITLE_OPEN && r.at == UPD_DOWNLOADED && !upd_holds(&r);
	if (upd_going(&r))
		until_end(&r);
	/* a check and a download may go with one open */
	ok = ok && upd_start(&r, UPD_OP_CHECK, self, true, 0, err, sizeof err) == UPD_F_NONE && until_end(&r);
	SAY("an install with a title open: refusal %d", (int)f);
	return ok;
}

static bool c_one(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	begin(&r, UPD_OP_DOWNLOAD, V "~end ready 0.1.2 1 /r|", 0);
	const pid_t pid = r.run.pid;
	const int fd = r.run.fd;
	const enum upd_fail f = begin(&r, UPD_OP_CHECK, UPDATE, ctl);
	const bool same = r.run.pid == pid && r.at == UPD_DOWNLOADING;
	put(go_path, "");
	until_end(&r);
	if (!same) {
		close(fd);
		waitpid(pid, NULL, 0);
	}
	SAY("a check while a download goes: refusal %d, the download %s", (int)f, same ? "goes on" : "lost");
	return f == UPD_F_GOING && same && r.at == UPD_DOWNLOADED;
}

static bool c_cancel(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	bool ok = run(&r, UPD_OP_CHECK, UPDATE, ctl);
	begin(&r, UPD_OP_DOWNLOAD, V "progress 0 1000|progress 10 1000|!end cancelled|#", ctl);
	ok = ok && until(&r, is_moving) && upd_can_cancel(&r) && upd_cancel(&r) && !upd_can_cancel(&r) && until_end(&r);
	const enum upd_at down = r.at;
	ok = ok && down == UPD_AVAILABLE && r.bytes == 1000 && !strcmp(r.version, "0.1.2");
	ok = ok && run(&r, UPD_OP_DOWNLOAD, READY, ctl);
	begin(&r, UPD_OP_INSTALL, V "!end cancelled|#", ctl);
	usleep(50000);
	ok = ok && upd_holds(&r) && upd_cancel(&r) && until_end(&r) && r.at == UPD_DOWNLOADED;
	SAY("a download: back to %s; an install before it writes: %s", upd_at_word[down], upd_at_word[r.at]);
	return ok;
}

/* begun, cancelled once its first line is here (its SIGTERM is caught by then), and ended */
static bool heard;
static void hear(const char *l) { (void)l; heard = true; }
static bool cancelled(struct upd_run *r, enum upd_op op, const char *text, unsigned ctl)
{
	if (begin(r, op, text, ctl) != UPD_F_NONE)
		return false;
	heard = false;
	for (int k = 0; k < 2000 && !heard && upd_going(r); k++) {
		poll_it(r, hear);
		usleep(2000);
	}
	return heard && upd_cancel(r) && until_end(r);
}
static bool is(const struct upd_run *r, enum upd_at at, const char *version, unsigned long long bytes)
{
	return r->at == at && !strcmp(r->version, version) && r->bytes == bytes;
}
#define CANCELLED V "!end cancelled|#"
#define NEWER     V "end update 0.1.3 2000|"
#define TOO_OLD   V "end min-version 0.3.0 0.2.0|"
#define NO_SERVER V "end server x|#"

static bool c_named(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	unsigned ok = 0;
	/* 0: a file, a check that names a version this system cannot take, a check cancelled */
	upd_init(&r);
	if (run(&r, UPD_OP_DOWNLOAD, READY, ctl) && run(&r, UPD_OP_CHECK, TOO_OLD, ctl) && is(&r, UPD_FAILED, "0.3.0", 0) &&
	    cancelled(&r, UPD_OP_CHECK, CANCELLED, ctl) && is(&r, UPD_DOWNLOADED, "0.1.2", 1000))
		ok |= 1;
	/* 1: a file, a newer version found, a check that fails, one cancelled: the file */
	upd_init(&r);
	if (run(&r, UPD_OP_DOWNLOAD, READY, ctl) && run(&r, UPD_OP_CHECK, NEWER, ctl) && is(&r, UPD_AVAILABLE, "0.1.3", 2000) &&
	    run(&r, UPD_OP_CHECK, NO_SERVER, ctl) && cancelled(&r, UPD_OP_CHECK, CANCELLED, ctl) && is(&r, UPD_DOWNLOADED, "0.1.2", 1000))
		ok |= 2;
	/* 2: an install begun after the newer one was found again is the file's */
	if (run(&r, UPD_OP_CHECK, NEWER, ctl) && is(&r, UPD_AVAILABLE, "0.1.3", 2000) &&
	    begin(&r, UPD_OP_INSTALL, V "~" "end installed 0.1.2|", ctl) == UPD_F_NONE && is(&r, UPD_INSTALLING, "0.1.2", 1000))
		ok |= 4;
	put(go_path, "");
	until_end(&r);
	/* 3: the download fetches a newer one than the check found, and is cancelled */
	upd_init(&r);
	if (run(&r, UPD_OP_CHECK, UPDATE, ctl) && cancelled(&r, UPD_OP_DOWNLOAD, V "update 0.1.3 2000|!end cancelled|#", ctl) &&
	    is(&r, UPD_AVAILABLE, "0.1.3", 2000))
		ok |= 8;
	/* 4: a version that was available, then one published that this system cannot take: nothing to offer */
	upd_init(&r);
	if (run(&r, UPD_OP_CHECK, UPDATE, ctl) && run(&r, UPD_OP_CHECK, TOO_OLD, ctl) && upd_dismiss(&r) && is(&r, UPD_IDLE, "", 0))
		ok |= 16;
	/* 5: the same version published again with another size is not the file in RAM */
	upd_init(&r);
	if (run(&r, UPD_OP_DOWNLOAD, READY, ctl) && run(&r, UPD_OP_CHECK, V "end update 0.1.2 1001|", ctl) && is(&r, UPD_AVAILABLE, "0.1.2", 1001))
		ok |= 32;
	SAY("the six ways 0x%x of 0x3f", ok);
	return ok == 63;
}

static bool c_dismiss(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	bool ok = !upd_dismiss(&r) && run(&r, UPD_OP_DOWNLOAD, READY, ctl) && !upd_dismiss(&r);
	ok = ok && run(&r, UPD_OP_CHECK, NO_SERVER, ctl) && run(&r, UPD_OP_CHECK, NO_SERVER, ctl) && r.at == UPD_FAILED;
	ok = ok && upd_dismiss(&r) && r.fail == UPD_F_NONE && !r.detail[0];
	const enum upd_at file = r.at;
	ok = ok && is(&r, UPD_DOWNLOADED, "0.1.2", 1000);
	/* refused: the file is still good; damaged: it is not, its version is offered again */
	ok = ok && run(&r, UPD_OP_INSTALL, V "state installing|end refused x|#", ctl) && upd_dismiss(&r) && is(&r, UPD_DOWNLOADED, "0.1.2", 1000);
	ok = ok && run(&r, UPD_OP_INSTALL, V "end hash x|#", ctl) && upd_dismiss(&r) && is(&r, UPD_AVAILABLE, "0.1.2", 1000);
	SAY("a file in RAM, two checks that fail, dismissed: %s; then a refused and a damaged one: %s", upd_at_word[file], upd_at_word[r.at]);
	return ok;
}

/* a file, then a check that finds a newer version or none, then one that fails or is cancelled: the file again */
#define NOTHING V "end none 0.1.1|"
static bool c_kept(unsigned ctl, char *why, size_t n)
{
	static const char *const found[] = { NEWER, NOTHING }, *const then[] = { TOO_OLD, NO_SERVER, CANCELLED };
	unsigned ok = 0;
	for (unsigned k = 0; k < 6; k++) {
		struct upd_run r;
		upd_init(&r);
		bool good = run(&r, UPD_OP_DOWNLOAD, READY, ctl) && run(&r, UPD_OP_CHECK, found[k / 3], ctl) &&
		            (k / 3 ? is(&r, UPD_UP_TO_DATE, "0.1.1", 0) : is(&r, UPD_AVAILABLE, "0.1.3", 2000));
		if (k % 3 == 2)
			good = good && cancelled(&r, UPD_OP_CHECK, then[2], ctl);
		else
			good = good && run(&r, UPD_OP_CHECK, then[k % 3], ctl) && r.at == UPD_FAILED && upd_dismiss(&r);
		ok |= (unsigned)(good && is(&r, UPD_DOWNLOADED, "0.1.2", 1000)) << k;
	}
	SAY("the six ways 0x%x of 0x3f", ok);
	return ok == 63;
}

/* "none" states no size: not the one of the version before */
static bool c_bytes(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	bool ok = run(&r, UPD_OP_CHECK, UPDATE, ctl) && run(&r, UPD_OP_CHECK, NOTHING, ctl);
	const unsigned long long b = r.bytes;
	ok = ok && is(&r, UPD_UP_TO_DATE, "0.1.1", 0);
	upd_init(&r);
	ok = run(&r, UPD_OP_DOWNLOAD, READY, ctl) && run(&r, UPD_OP_INSTALL, V "end none 0.1.2 next it is there|", ctl) &&
	     is(&r, UPD_INSTALLED, "0.1.2", 0) && ok;
	SAY("up to date with %llu bytes, installed before with %llu", b, r.bytes);
	return ok;
}

/* the program killed after it removed the file, before its end line: no-file, then a download */
static bool c_lost_late(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	bool ok = run(&r, UPD_OP_DOWNLOAD, READY, ctl) && run(&r, UPD_OP_INSTALL, V "state installing|#", ctl) &&
	          r.fail == UPD_F_LOST_INSTALL && upd_retry(&r) == UPD_OP_INSTALL &&
	          !strstr(upd_fail_text(r.fail), "ry again");           /* here it would not find it out */
	ok = ok && run(&r, UPD_OP_INSTALL, V "end no-file x|#", ctl) && r.at == UPD_FAILED && r.fail == UPD_F_NO_FILE;
	const enum upd_op again = upd_retry(&r);
	ok = ok && again == UPD_OP_DOWNLOAD && upd_dismiss(&r) && is(&r, UPD_AVAILABLE, "0.1.2", 1000);
	SAY("tried again: no-file, then '%s'; dismissed: %s", upd_op_word[again], upd_at_word[r.at]);
	return ok;
}

/* Every sequence of up to DEEP of these, the lines and the end given to the header with no process. The file in RAM is
 * followed apart from the header: 'k' as it was, 'h' there, 'g' gone. */
#define DEEP 4
static const struct act { const char *name; enum upd_op op; const char *line[2]; char file; } acts[] = {
	{ "check A", UPD_OP_CHECK, { "end update 0.1.2 1000" }, 'k' },
	{ "check B", UPD_OP_CHECK, { "end update 0.1.3 2000" }, 'k' },
	{ "check none", UPD_OP_CHECK, { "end none 0.1.1" }, 'k' },
	{ "check min-version", UPD_OP_CHECK, { "end min-version 0.3.0 0.2.0" }, 'k' },
	{ "check server", UPD_OP_CHECK, { "end server x" }, 'k' },
	{ "check cancelled", UPD_OP_CHECK, { "end cancelled" }, 'k' },
	{ "download ready", UPD_OP_DOWNLOAD, { "update 0.1.2 1000", "end ready 0.1.2 1000 /r" }, 'h' },
	{ "download server", UPD_OP_DOWNLOAD, { "end server x" }, 'g' },
	{ "download cancelled", UPD_OP_DOWNLOAD, { "update 0.1.2 1000", "end cancelled" }, 'g' },
	{ "install installed", UPD_OP_INSTALL, { "state installing", "end installed 0.1.2" }, 'g' },
	{ "install none next", UPD_OP_INSTALL, { "state installing", "end none 0.1.2 next x" }, 'g' },
	{ "install refused", UPD_OP_INSTALL, { "state installing", "end refused x" }, 'k' },
	{ "install hash", UPD_OP_INSTALL, { "end hash x" }, 'g' },
	{ "install cancelled", UPD_OP_INSTALL, { "end cancelled" }, 'k' },
	{ "install lost", UPD_OP_INSTALL, { "state installing" }, 'k' },
	{ "dismiss", UPD_OP_NONE, { NULL }, 'k' },
};
#define ACTS (sizeof acts / sizeof acts[0])

/* what is wrong with the state, or NULL */
static const char *wrong(const struct upd_run *r, bool file)
{
	if (r->at == UPD_DOWNLOADED && !file)
		return "downloaded, and the file is gone";
	if (r->at == UPD_DOWNLOADED && !is(r, UPD_DOWNLOADED, "0.1.2", 1000))
		return "downloaded does not name the file";
	if (r->at == UPD_UP_TO_DATE && !is(r, UPD_UP_TO_DATE, "0.1.1", 0) && !is(r, UPD_UP_TO_DATE, "0.1.2", 0))
		return "up to date with another version's bytes";
	if (file && (r->at == UPD_IDLE || is(r, UPD_AVAILABLE, "0.1.2", 1000)))
		return "the file in RAM is hidden";
	return NULL;
}

static const char *step(struct upd_run *r, bool *file, const struct act *a, unsigned ctl)
{
	const struct upd_lines l = { r, NULL };
	if (a->op == UPD_OP_NONE) {
		const bool failed = r->at == UPD_FAILED;
		if (upd_dismiss(r) != failed || r->at == UPD_FAILED)
			return "dismiss";
		return failed && *file && r->at != UPD_DOWNLOADED ? "a failure dismissed, and not back to the file" : wrong(r, *file);
	}
	upd_begun(r, a->op, ctl);
	if (a->op == UPD_OP_INSTALL && !(*file ? is(r, UPD_INSTALLING, "0.1.2", 1000) : is(r, UPD_INSTALLING, "", 0)))
		return "installing does not name the file";
	for (unsigned k = 0; k < 2 && a->line[k]; k++)
		upd_line(a->line[k], (void *)&l);
	r->run.wstatus = r->end[0] ? 0 : SIGKILL;       /* wait(2)'s word: exit 0, or ended by the signal */
	upd_ended(r);
	*file = a->file == 'k' ? *file : a->file == 'h';
	if (upd_going(r))
		return "it goes on after its end";
	if (*file && !strcmp(r->end, "cancelled") && r->at != UPD_DOWNLOADED)
		return "cancelled, and not back to the file";
	return wrong(r, *file);
}

static bool every(const struct upd_run *from, bool file, unsigned deep, unsigned ctl, unsigned *count, char *path, char *why, size_t n)
{
	const size_t l = strlen(path);
	for (unsigned k = 0; k < ACTS; k++) {
		struct upd_run r = *from;
		bool f = file;
		snprintf(path + l, 256 - l, "%s%s", l ? ", " : "", acts[k].name);
		const char *const bad = step(&r, &f, &acts[k], ctl);
		++*count;
		if (bad) {
			SAY("%s: %s (%s %s %llu)", path, bad, upd_at_word[r.at], r.version, r.bytes);
			return false;
		}
		/* nothing starts after UPD_INSTALLED (check 1) */
		if (deep > 1 && r.at != UPD_INSTALLED && !every(&r, f, deep - 1, ctl, count, path, why, n))
			return false;
	}
	path[l] = 0;
	return true;
}

static bool c_every(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	unsigned count = 0;
	char path[256] = "";
	upd_init(&r);
	if (!every(&r, false, DEEP, ctl, &count, path, why, n))
		return false;
	SAY("%u sequences of up to %d", count, DEEP);
	return true;
}

/* the program killed after "state installing": ariel-update goes on, so busy, then installed */
static bool c_lost(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	bool ok = run(&r, UPD_OP_DOWNLOAD, READY, ctl) && begin(&r, UPD_OP_INSTALL, V "state installing|~", ctl) == UPD_F_NONE && until(&r, is_writing);
	if (ok)
		kill(r.run.pid, SIGKILL);
	ok = ok && until_end(&r) && r.at == UPD_FAILED;
	const enum upd_fail f = r.fail;
	ok = ok && f == UPD_F_LOST_INSTALL && upd_retry(&r) == UPD_OP_INSTALL && strstr(upd_fail_text(f), "not known");
	ok = ok && run(&r, upd_retry(&r), V "end busy x|#", ctl) && r.fail == UPD_F_BUSY && upd_retry(&r) == UPD_OP_INSTALL;
	ok = ok && run(&r, upd_retry(&r), V "state installing|end none 0.1.2 next it is there|", ctl) && r.at == UPD_INSTALLED && !strcmp(r.version, "0.1.2");
	SAY("\"%s\"; tried again twice: %s", upd_fail_text(f), upd_at_word[r.at]);
	return ok;
}

/* ---- the hold of an install whose program died ---- */
#define WRITES V "^state installing|~"
/* a second later at each look */
static bool look(struct upd_run *r, const char *dir) { return upd_look(r, dir, look_now += S); }
static bool lost(struct upd_run *r, const char *text, unsigned ctl)
{
	if (begin(r, UPD_OP_INSTALL, text, ctl) != UPD_F_NONE || !until(r, is_writing))
		return false;
	kill(r->run.pid, SIGKILL);
	return until_end(r) && r->at == UPD_FAILED && r->fail == UPD_F_LOST_INSTALL;
}
/* the writer told to end, and gone */
static bool writer_ends(void)
{
	bool m;
	put(go_path, "");
	for (int k = 0; k < 1000 && upd_lock_of(folder, &m) != UPD_L_FREE; k++)
		usleep(5000);
	return upd_lock_of(folder, &m) == UPD_L_FREE;
}

static bool c_hold(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	unsigned ok = 0;
	upd_init(&r);
	/* the program is dead, its child writes */
	if (run(&r, UPD_OP_DOWNLOAD, READY, ctl) && lost(&r, WRITES, ctl) && upd_holds(&r) && !look(&r, folder) &&
	    !look(&r, folder) && upd_holds(&r))
		ok |= 1;
	/* Try Again */
	if (run(&r, UPD_OP_INSTALL, V "^state installing|end installed 0.1.2|", ctl) && r.fail == UPD_F_BUSY &&
	    !look(&r, folder) && upd_holds(&r))
		ok |= 2;
	if (upd_dismiss(&r) && r.at == UPD_DOWNLOADED && !look(&r, folder) && upd_holds(&r))
		ok |= 4;
	if (run(&r, UPD_OP_CHECK, V "state checking|end update 0.1.2 1000|", ctl) && !look(&r, folder) && upd_holds(&r))
		ok |= 8;
	if (run(&r, UPD_OP_DOWNLOAD, V "^state checking|end ready 0.1.2 1000 /r|", ctl) && r.fail == UPD_F_BUSY &&
	    !look(&r, folder) && upd_holds(&r))
		ok |= 16;
	const bool ended = writer_ends(), before = upd_holds(&r);
	const bool early = upd_look(&r, folder, look_now);      /* the same second: not looked at */
	const bool told = look(&r, folder);
	SAY("held 0x%x of 0x1f; the writer ended %d, released by itself %d", ok, ended, told && !upd_holds(&r));
	return ok == 31 && ended && before && !early && told && !upd_holds(&r) && !look(&r, folder);
}

static bool c_hold_ends(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	unsigned ok = 0;
	char none[PATH_MAX + 8];
	snprintf(none, sizeof none, "%s/none", tmpd);
	/* 0: killed before ariel-update began: the lock is free, seen on the turn it ended */
	upd_init(&r);
	if (lost(&r, V "state installing|~", ctl) && !upd_holds(&r))
		ok |= 1;
	/* 1: no folder */
	upd_init(&r);
	look_dir = none;
	if (lost(&r, V "state installing|~", ctl) && !upd_holds(&r))
		ok |= 2;
	look_dir = folder;
	/* 2: a download: not looked at while it goes, and its first "state" says that the lock is its own */
	upd_init(&r);
	if (lost(&r, WRITES, ctl) && writer_ends() && upd_holds(&r) &&
	    begin(&r, UPD_OP_DOWNLOAD, V "~state checking|progress 1 2|!end cancelled|#", ctl) == UPD_F_NONE) {
		const bool kept = !look(&r, folder) && upd_holds(&r);
		put(go_path, "");
		const bool own = until(&r, is_moving) && !upd_holds(&r);
		upd_cancel(&r);
		if (until_end(&r) && kept && own)
			ok |= 4;
	}
	/* 3: a folder that cannot be looked at (here a file: ENOTDIR): held, but not for ever */
	upd_init(&r);
	put(mark, "");
	look_dir = mark;
	if (lost(&r, V "state installing|~", ctl) && upd_holds(&r)) {
		unsigned held = 1;              /* upd_poll's look */
		while (held < 1000 && !look(&r, mark))
			held++;
		if (held == UPD_BLIND_NS / S && !upd_holds(&r))
			ok |= 8;
	}
	look_dir = folder;
	unlink(mark);
	SAY("the four ways 0x%x of 0xf", ok);
	return ok == 15;
}

/* ariel-update itself killed while its cp writes: its program lives and says "io"; then failures where nothing writes */
static bool c_hold_io(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	unsigned ok = 0;
	upd_init(&r);
	if (run(&r, UPD_OP_DOWNLOAD, READY, ctl) && run(&r, UPD_OP_INSTALL, V "state installing|$", ctl) && r.at == UPD_FAILED &&
	    r.fail == UPD_F_IO && strstr(r.detail, "ended by signal 9") && upd_holds(&r) && !look(&r, folder) && upd_holds(&r))
		ok |= 1;
	if (run(&r, UPD_OP_INSTALL, V "^state installing|end installed 0.1.2|", ctl) && r.fail == UPD_F_BUSY && upd_holds(&r))
		ok |= 2;
	if (writer_ends() && look(&r, folder) && !upd_holds(&r))
		ok |= 4;
	/* nothing writes: not held on the very turn it ended */
	if (run(&r, UPD_OP_INSTALL, V "state installing|end refused x|#", ctl) && r.fail == UPD_F_REFUSED && !upd_holds(&r) &&
	    run(&r, UPD_OP_INSTALL, V "state installing|end io x|#", ctl) && r.fail == UPD_F_IO && !upd_holds(&r))
		ok |= 8;
	SAY("held, busy, let go, an ordinary failure: 0x%x of 0xf", ok);
	return ok == 15;
}

/* a launcher started again while the lock is held: by a download (no manifest is there), by an install (it is); by nobody */
static bool c_found(unsigned ctl, char *why, size_t n)
{
	struct upd_run r, next;
	unsigned ok = 0;
	char manifest[PATH_MAX + 32];
	snprintf(manifest, sizeof manifest, "%s/%s", folder, UPD_MANIFEST);
	upd_init(&r);
	upd_init(&next);
	next.ctl = ctl;
	const bool nobody = !upd_found(&next, folder) && !upd_holds(&next) && next.at == UPD_IDLE;
	const bool there = lost(&r, WRITES, 0);
	if (there && !upd_found(&next, folder) && !upd_holds(&next) && next.at == UPD_IDLE)
		ok |= 1;
	upd_init(&next);
	next.ctl = ctl;
	put(manifest, "");
	if (there && upd_found(&next, folder) && upd_holds(&next) && !upd_going(&next) && next.fail == UPD_F_LOST_INSTALL &&
	    upd_retry(&next) == UPD_OP_INSTALL && !look(&next, folder) && upd_holds(&next))
		ok |= 2;
	if (writer_ends() && look(&next, folder) && !upd_holds(&next) && upd_dismiss(&next) && is(&next, UPD_IDLE, "", 0))
		ok |= 4;
	unlink(manifest);
	SAY("nobody %d; a download, an install, its end: 0x%x of 0x7", nobody, ok);
	return nobody && ok == 7;
}

static bool c_writing(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	upd_init(&r);
	begin(&r, UPD_OP_INSTALL, V "state installing|~end installed 0.1.2|", ctl);
	bool ok = until(&r, is_writing);
	const bool offered = upd_can_cancel(&r), sent = upd_cancel(&r);
	upd_stop(&r);                           /* the launcher's end does not reach it either */
	ok = ok && !offered && !sent && !r.run.term && upd_holds(&r);
	put(go_path, "");
	ok = until_end(&r) && ok && r.at == UPD_INSTALLED;
	SAY("while it writes: a cancel offered %d, sent %d, SIGTERM %d; %s", offered, sent, r.run.term, upd_at_word[r.at]);
	return ok;
}

static bool c_start(char *why, size_t n)
{
	struct upd_run r;
	char err[PATH_MAX + 64];
	upd_init(&r);
	const enum upd_fail f = upd_start(&r, UPD_OP_CHECK, "/none/ariel-system-update", false, 0, err, sizeof err);
	SAY("no program: refusal %d (%s)", (int)f, err);
	return f == UPD_F_START && r.at == UPD_IDLE && !upd_going(&r) && err[0];
}

/* ---- the check at start ---- */
static bool address;
static bool fake_address(void) { return address; }

/* turns of 0.1 s from *now for `secs`; the turn's time it began at, or 0 */
static uint64_t turns(struct upd_auto *a, struct upd_run *r, bool up, bool on, uint64_t *now, unsigned secs, unsigned ctl)
{
	for (const uint64_t end = *now + secs * S; *now < end; *now += S / 10)
		if (upd_auto_turn(a, r, up, on, fake_address, mark, self, *now, ctl))
			return *now;
	return 0;
}

static bool c_auto_when(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	struct upd_auto a = { 0 };
	uint64_t now = 100 * S;
	setenv("UPD_FAKE", UPDATE, 1);
	unlink(mark);
	upd_init(&r);
	address = true;
	bool ok = !turns(&a, &r, false, true, &now, 20, ctl);          /* not up yet */
	address = false;
	ok = !turns(&a, &r, true, true, &now, 20, ctl) && ok && r.at == UPD_IDLE;     /* no network: silent, still waiting */
	const bool waited = ok;
	address = true;
	const uint64_t had = now, at = turns(&a, &r, true, true, &now, 20, ctl);
	const double took = at ? (double)(at - had) / 1e9 : -1;
	if (upd_going(&r))
		until_end(&r);
	SAY("begun with no network: %d; %.1f s after the address", !waited, took);
	return ok && took >= 5 && took < 7.5 && r.at == UPD_AVAILABLE;
}

static bool c_auto_once(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	struct upd_auto a = { 0 }, b = { 0 };
	uint64_t now = 100 * S;
	setenv("UPD_FAKE", V "end none 0.1.1|", 1);
	unlink(mark);
	address = true;
	upd_init(&r);
	bool ok = turns(&a, &r, true, true, &now, 20, ctl) && until_end(&r) && r.at == UPD_UP_TO_DATE;
	r.at = UPD_IDLE;
	ok = ok && !turns(&a, &r, true, true, &now, 20, ctl);          /* this launcher */
	upd_init(&r);
	const bool again = turns(&b, &r, true, true, &now, 20, ctl) != 0;     /* the next one, the same start of the board */
	if (upd_going(&r))
		until_end(&r);
	SAY("a second check in the same start of the board: %d", again);
	return ok && !again;
}

static bool c_auto_off(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	struct upd_auto a = { 0 };
	uint64_t now = 100 * S;
	unsigned v = 0;
	char w[PATH_MAX + 96];
	setenv("UPD_FAKE", UPDATE, 1);
	unlink(mark);
	address = true;
	upd_init(&r);
	const int missing = uset_load(&upd_set_def, tmpd, &v, 0, w, sizeof w);
	bool ok = missing == 1 && v == UPD_ON;
	ok = !uset_save(&upd_set_def, tmpd, UPD_OFF, w, sizeof w) && !uset_load(&upd_set_def, tmpd, &v, 0, w, sizeof w) && v == UPD_OFF && ok;
	const bool began = turns(&a, &r, true, v != UPD_OFF, &now, 20, ctl) != 0;
	if (upd_going(&r))
		until_end(&r);
	char p[PATH_MAX];
	snprintf(p, sizeof p, "%s/%s", tmpd, upd_set_def.file);
	put(p, "update-check maybe\n");
	ok = uset_load(&upd_set_def, tmpd, &v, 0, w, sizeof w) == -1 && v == UPD_ON && ok;
	unlink(p);
	SAY("on by default, off kept, a wrong file is on; switched off it began: %d", began);
	return ok && !began;
}

static bool auto_run(struct upd_run *r, const char *text, unsigned ctl)
{
	struct upd_auto a = { 0 };
	uint64_t now = 100 * S;
	setenv("UPD_FAKE", text, 1);
	unlink(mark);
	unlink(go_path);
	address = true;
	upd_init(r);
	return turns(&a, r, true, true, &now, 20, ctl) != 0;
}

static bool c_auto_silent(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	char t[200];
	const bool e = auto_run(&r, V "end server x|#", ctl) && until_end(&r);
	const enum upd_at at = r.at;
	const bool said = upd_notice(&r, "", t, sizeof t);
	/* taken over by a check by hand while it goes: its failure is shown */
	bool ok = auto_run(&r, V "~end server x|#", ctl) && upd_start(&r, UPD_OP_CHECK, self, false, ctl, t, sizeof t) == UPD_F_NONE;
	put(go_path, "");
	ok = ok && until_end(&r) && r.at == UPD_FAILED && r.fail == UPD_F_SERVER;
	SAY("its failure: %s, notified %d; taken over by hand: %d", upd_at_word[at], said, ok);
	return e && at == UPD_IDLE && !said && ok;
}

static bool c_auto_notice(unsigned ctl, char *why, size_t n)
{
	struct upd_run r;
	char t[NOTIF_TEXT_MAX] = "", u[NOTIF_TEXT_MAX];
	bool ok = auto_run(&r, UPDATE, ctl) && until_end(&r);
	const bool first = upd_notice(&r, "0.1.1", t, sizeof t), second = upd_notice(&r, "0.1.1", u, sizeof u);
	ok = ok && first && !second && strstr(t, "0.1.2") && r.at == UPD_AVAILABLE;
	/* the version that gave way to this one: still offered on the page, no notification */
	ok = auto_run(&r, UPDATE, ctl) && until_end(&r) && ok;
	const bool nag = upd_notice(&r, "0.1.2", u, sizeof u);
	ok = ok && !nag && r.at == UPD_AVAILABLE;
	/* by hand: none */
	upd_init(&r);
	ok = run(&r, UPD_OP_CHECK, UPDATE, ctl) && !upd_notice(&r, "", u, sizeof u) && ok;
	SAY("\"%s\", %d time(s); the version that came back: %d", t, first + second, nag);
	return ok;
}

/* ---- the previous system came back ---- */
static struct ups_returned event(const char *text)
{
	struct ups_returned e;
	put(back, text);
	ups_returned_read(back, &e);
	return e;
}
#define NAME "0.1.2-0123456789ab"

static bool c_back_words(unsigned ctl, char *why, size_t n)
{
	static const char *const w[] = { "launcher-ended", "launcher-hung", "no-start", "unknown" };
	char text[4][NOTIF_TEXT_MAX], in[128];
	bool ok = true;
	for (unsigned k = 0; k < 4; k++) {
		snprintf(in, sizeof in, "version=0.1.2\nsystem=" NAME "\nwhy=%s\n", w[k]);
		const struct ups_returned e = event(in);
		ups_returned_text(&e, text[k], sizeof text[k], ctl);
		ok = ok && e.there && !strcmp(ups_why_word[e.why], w[k]) && !strcmp(e.version, "0.1.2") && !strcmp(e.system, NAME) &&
		     !strncmp(text[k], "ArielOS 0.1.2 ", 14) && strlen(text[k]) + 1 < NOTIF_TEXT_MAX;
		for (unsigned j = 0; j < k; j++)
			ok = ok && strcmp(text[j], text[k]) != 0;
	}
	SAY("%s", text[3]);
	/* no version, no why, a why not known here; nothing, and no system */
	char t[NOTIF_TEXT_MAX];
	struct ups_returned e = event("version=unknown\nsystem=unknown-0123456789ab\n");
	ups_returned_text(&e, t, sizeof t, ctl);
	ok = ok && e.there && e.why == UPS_WHY_UNKNOWN && !strncmp(t, "The new version of ArielOS did", 30);
	ok = ok && event("version=0.1.3\nsystem=" NAME "\nwhy=moon\n").why == UPS_WHY_UNKNOWN;
	ok = ok && !event("version=0.1.3\nwhy=unknown\n").there && !event("").there;
	unlink(back);
	ups_returned_read(back, &e);
	return ok && !e.there;
}

static bool c_back_once(unsigned ctl, char *why, size_t n)
{
	char dir[PATH_MAX], file[PATH_MAX + 32];
	snprintf(dir, sizeof dir, "%s/not/there-yet%u", tmpd, ctl);
	snprintf(file, sizeof file, "%s/%s", dir, UPS_SAID_NAME);
	const struct ups_returned a = event("version=0.1.2\nsystem=" NAME "\nwhy=no-start\n"),
	                          b = event("version=0.1.3\nsystem=0.1.3-0123456789ab\nwhy=no-start\n");
	bool ok = ups_returned_due(&a, dir, ctl);
	upd_said_write(&a, dir);
	for (int k = 0; k < 400 && access(file, F_OK); k++)
		usleep(5000);
	usleep(50000);
	const bool again = ups_returned_due(&a, dir, ctl), other = ups_returned_due(&b, dir, ctl);
	ups_said_forget(dir);
	ok = ok && ups_returned_due(&a, dir, ctl);      /* installed again, and failed again */
	SAY("told again at the next start: %d; another system: %d", again, other);
	return ok && !again && other;
}

/* the event told, then an install: the two threads in the wrong order leave no record */
static bool c_back_order(unsigned ctl, char *why, size_t n)
{
	const struct ups_returned e = event("version=0.1.2\nsystem=" NAME "\nwhy=no-start\n");
	char w[PATH_MAX + 96];
	const unsigned told = ups_said_ask(), installed = ups_said_ask();
	bool ok = !ups_said_do(installed, NULL, tmpd, w, sizeof w, ctl) && !ups_said_do(told, &e, tmpd, w, sizeof w, ctl);
	const bool left = !ups_returned_due(&e, tmpd, 0);
	/* in order, and through the thread */
	ok = ok && !ups_said_do(ups_said_ask(), &e, tmpd, w, sizeof w, ctl) && !ups_returned_due(&e, tmpd, 0);
	upd_said_forget(tmpd);
	bool gone = false;
	for (int k = 0; k < 400 && !(gone = ups_returned_due(&e, tmpd, 0)); k++)
		usleep(5000);
	SAY("a late write after the removal left a record: %d; removed by the thread: %d", left, gone);
	return ok && !left && gone;
}

struct check { const char *name; bool (*fn)(unsigned, char *, size_t); unsigned ctl[5]; };

int main(int argc, char **argv)
{
	const char *t = getenv("UPD_FAKE"), *d = getenv("UPD_DIR");
	if (t && d && argc == 2) {
		snprintf(go_path, sizeof go_path, "%s/go", d);
		snprintf(folder, sizeof folder, "%s/update", d);
		return fake(t);
	}
	const ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
	self[l > 0 ? l : 0] = 0;
	if (!mkdtemp(tmpd)) {
		perror("mkdtemp");
		return 1;
	}
	setenv("UPD_DIR", tmpd, 1);
	snprintf(go_path, sizeof go_path, "%s/go", tmpd);
	snprintf(folder, sizeof folder, "%s/update", tmpd);
	if (mkdir(folder, 0700)) {
		perror("mkdir");
		return 1;
	}
	snprintf(mark, sizeof mark, "%s/update-checked", tmpd);
	snprintf(back, sizeof back, "%s/system-returned", tmpd);
	static const struct check checks[] = {
		{ "1 check, download, install: the states; the file in RAM kept by a second check", c_way, { UPD_CTL_LOSE_FILE } },
		{ "2 the bar: 100 % only at the end", c_bar, { UPD_CTL_ROUND } },
		{ "3 nothing to do: up to date, or installed before and waiting for the restart", c_answers, { UPD_CTL_NEXT_IS_OLD } },
		{ "4 every failure by its name, with its retry", c_failures, { UPD_CTL_SAME_RETRY } },
		{ "5 a program that ends with no end line", c_no_end, { UPD_CTL_NO_END } },
		{ "6 no install with a title open", c_title, { UPD_CTL_OVER_TITLE } },
		{ "7 one operation at a time", c_one, { UPD_CTL_TWO } },
		{ "8 a cancel leads back to the state before", c_cancel, { UPD_CTL_CANCEL_FAILS } },
		{ "9 an install that writes is not cancelled", c_writing, { UPD_CTL_CUT } },
		{ "10 the check at start: after the launcher and the address", c_auto_when, { UPD_CTL_NO_ADDRESS, UPD_CTL_NO_SETTLE } },
		{ "11 once per start of the board", c_auto_once, { UPD_CTL_NO_MARK } },
		{ "12 the setting", c_auto_off, { UPD_CTL_ALWAYS } },
		{ "13 a failure of the check at start is silent", c_auto_silent, { UPD_CTL_LOUD } },
		{ "14 one notification, none for the version that gave way", c_auto_notice, { UPD_CTL_NAG } },
		{ "15 the previous system came back: worded by its why", c_back_words, { UPS_CTL_ONE_TEXT } },
		{ "16 told once per event", c_back_once, { UPS_CTL_EVERY_START, UPS_CTL_ANY_SYSTEM } },
		{ "17 the version and the bytes are those of what the state names", c_named, { UPD_CTL_LAST_NAME } },
		{ "18 a failure dismissed: back to the file in RAM", c_dismiss, { UPD_CTL_HIDE_FILE } },
		{ "19 an install whose program was killed: not known, then found out", c_lost, { UPD_CTL_SURE } },
		{ "20 the record: the last request wins", c_back_order, { UPS_CTL_ANY_ORDER } },
		{ "21 a file in RAM is what a cancel and a dismissal lead to, whatever was found since", c_kept, { UPD_CTL_BURY_FILE } },
		{ "22 no bytes of an earlier version", c_bytes, { UPD_CTL_OLD_BYTES } },
		{ "23 an install whose program was killed with the file removed", c_lost_late, { UPD_CTL_SAME_RETRY } },
		{ "24 every short sequence", c_every,
		  { UPD_CTL_BURY_FILE, UPD_CTL_OLD_BYTES, UPD_CTL_LAST_NAME, UPD_CTL_HIDE_FILE, UPD_CTL_GHOST } },
		{ "25 its program killed, ariel-update writes on: held until it ended, whatever is tried", c_hold,
		  { UPD_CTL_LET_GO, UPD_CTL_FORGET, UPD_CTL_STUCK, UPD_CTL_ANY_STATE } },
		{ "26 nothing writes, or it cannot be known: not held for ever", c_hold_ends,
		  { UPD_CTL_STUCK, UPD_CTL_LOOK_OVER, UPD_CTL_BLIND, UPD_CTL_NOT_OURS } },
		{ "27 a launcher started again finds the install that writes, and takes no download for one", c_found, { UPD_CTL_ANY_LOCK } },
		{ "28 ariel-update killed, what it started writes on: held; an ordinary failure is not, from its first turn", c_hold_io,
		  { UPD_CTL_ONLY_DEAD, UPD_CTL_LATE_LOOK } },
	};
	unsigned seen = 0, controls = 0;
	char why[1024];
	for (unsigned i = 0; i < sizeof checks / sizeof checks[0]; i++) {
		const bool ok = checks[i].fn(0, why, sizeof why);
		printf("%s %s: %s\n", ok ? "[ok]   " : "[FAIL] ", checks[i].name, why);
		fails += !ok;
		for (unsigned k = 0; k < sizeof checks[i].ctl / sizeof checks[i].ctl[0] && checks[i].ctl[k]; k++, controls++) {
			const bool bad = !checks[i].fn(checks[i].ctl[k], why, sizeof why);
			printf("%s control 0x%x of %s: %s\n", bad ? "[ok]    seen" : "[FAIL]  NOT SEEN", checks[i].ctl[k], checks[i].name, why);
			seen += bad;
			fails += !bad;
		}
	}
	bool ok = c_sentences(why, sizeof why);
	printf("%s 29 a sentence of its own for every failure: %s\n", ok ? "[ok]   " : "[FAIL] ", why);
	fails += !ok;
	ok = c_start(why, sizeof why);
	printf("%s 30 no program: %s\n", ok ? "[ok]   " : "[FAIL] ", why);
	fails += !ok;
	printf("update_run_test: %d failures, %u/%u controls seen\n", fails, seen, controls);
	char cmd[PATH_MAX + 16];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmpd);
	if (system(cmd))
		fprintf(stderr, "update_run_test: %s not removed\n", tmpd);
	return fails ? 1 : 0;
}
