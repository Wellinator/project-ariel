// SPDX-License-Identifier: MIT
/* Project Ariel - ariel-system-update: a new ArielOS version found and fetched from the project's
 * GitHub releases or on a USB drive (sdk/PROPOSAL-system-update-usb.md), and installed
 * (sdk/PROPOSAL-system-update.md, points 1, 2 and 4; steps 4 and 5). A
 * separate program the launcher starts (launcher/update_run.h), so the launcher never waits on the network
 * or the disk; it runs the same from SSH. It writes no disk itself: "install" has ariel-update do it.
 *
 *   ariel-system-update [options] check       is there a version higher than /etc/arielos-version?
 *   ariel-system-update [options] download    the same question, then the system file into RAM
 *   ariel-system-update [options] install     the file a download left there, onto the boot partition
 *   ariel-system-update --source usb [options] check|download      the same two, from a USB drive
 *
 * check reads https://github.com/Wellinator/project-ariel/releases/latest/download/arielos-update.txt,
 * at most 4096 bytes, with update_manifest.h (the format: os/release.sh, above cmd_manifest).
 * download reads it again, then .../releases/download/<tag>/<file> into /run/ariel/update/<file>.part,
 * stops at the stated size, compares the size and the SHA-256, looks for the MZ every EFI program
 * starts with (os/release.sh), writes the manifest beside it (arielos-update.txt, for install) and only then
 * renames it to <file>. /run is a tmpfs (os/init/init.c), so a power cut leaves nothing. Only the path of an "end ready" line is a file to use. A download starts
 * by removing what an earlier one left there, before it reads or asks anything, and every failure after
 * that leaves no system file. The ends before it is done may: "usage", "busy" (the files are the other
 * download's) and "io" while the folder is made, opened, locked, read or emptied. So may a death with no
 * end line (SIGKILL, a signal not caught below, a crash), at any point: an earlier file, the .part, or
 * the whole file when it comes between the rename and the end line. The next download removes them.
 *
 * With --source usb the same two files are looked for in ARIEL/UPDATE/ of /mnt/usb0 to usb7, where usb-mount
 * puts the drives and the system disk's ARIEL-GAMES (always at 7), read only. libcurl is not started and no
 * socket is made. The highest version this system can take is chosen, by the manifests alone, a tie going
 * to the lowest slot; what is wrong with its system file is a refusal, never a reason to take another
 * drive's. check looks at that file too: that it is there, and its size; download copies it into RAM with
 * the checks above. A drive is only read: regular files, no link followed, nothing locked or mounted.
 *
 * install asks the network nothing. It takes the folder's lock, reads the manifest the download kept there,
 * judges it as check does, and compares the file's size, SHA-256 and MZ with it again: the folder is root's
 * alone (0700), so this finds damaged memory, not somebody who can already write as root. Then it runs
 * "/usr/bin/ariel-update FILE SHA256", which hashes FILE once more, writes it beside the running system and
 * reads it back from the drive (its header says in what order, and what a power cut leaves). It never
 * restarts the board: the new system starts at the next boot. The file and its manifest are removed after
 * "installed" and "none", and when they are not good (a new download is needed); a refusal, a cancel and a
 * failure of ariel-update leave them, for another try.
 * What a signal does: check, download, and install until its "state installing" line: "cancelled". From that
 * line on, install takes none (nor a reader that went away) and ends with what ariel-update said. That one runs
 * in a session of its own, so a closed terminal or a signal to the launcher's group does not reach it; it
 * writes to a memory file, not to a pipe of this program, and holds the folder's lock, so when this program is
 * killed (SIGKILL) it still finishes, and another download or install is "busy" until then.
 *
 * What is trusted (the proposal, point 2): HTTPS with the server's certificate and name checked against
 * the image's CA bundle at every hop, redirects included, and only https in them; then the manifest's
 * size and hash. No option turns a check off. The requests say "User-Agent: ArielOS" and nothing of
 * the console: no version, no name, no number.
 * On a drive there is none of that: the hash proves only that the file is whole, not where it came from. Who
 * prepares a false drive can have another system installed (sdk/PROPOSAL-system-update-usb.md, "Decided", 1).
 *
 * --source usb is the launcher's; install takes none. The other options are for the tests; the launcher passes
 * none of them, and the network's (--tag, --base, --ca and the two limits) are refused with --source usb:
 *   --tag TAG           that release's manifest instead of the latest's (the board test: a daily build
 *                       is never "latest"); the manifest must name the same tag
 *   --base URL          in place of https://github.com/Wellinator/project-ariel/releases; https only
 *   --ca FILE           the CA bundle; --version-file FILE: this system's version
 *   --dir DIR           in place of /run/ariel/update; its parent must exist
 *   --connect-limit S, --stall-limit S      the two time limits below, 1 to 600 seconds
 *   --update-program FILE                   in place of /usr/bin/ariel-update
 *   --drives DIR        in place of /mnt, with --source usb only
 * They are safe although the launcher runs this as root: this program is not setuid, so whoever can
 * write its command line already has the rights it runs with, and could as well write the
 * system file directly. They are options and not environment variables, so nothing a launcher
 * inherited can point it elsewhere: the whole environment is dropped at the start, since libcurl,
 * OpenSSL and glibc read theirs too (https_proxy, SSL_CERT_FILE, SSLKEYLOGFILE, RES_OPTIONS...).
 * LD_PRELOAD and LD_LIBRARY_PATH act before main, so dropping them there is too late; the reason above
 * covers them: who can set them for this program already has the rights it runs with.
 *
 * The output, one line per event on stdout, in ariel_copy's form (version 1; one space between fields;
 * a path or a text always last; a byte that is not printable ASCII is printed as '?'):
 *
 *   ariel-system-update 1 <check|download|install> <this system's version, or ->
 *   state <checking|downloading|installing>  installing: ariel-update starts now, nothing stops it any more
 *   drive <n>                        --source usb: the slot chosen, or the one the end line is about; once, after
 *                                    "state checking"; left out when it is about none
 *   update <version> <bytes>         download: what is about to be fetched, or copied
 *   progress <bytes done> <bytes total>      at most one each 100 ms; the first 0, the last the total;
 *                                    one in between is left out while the reader is behind (a full pipe)
 *   end <status> [detail]            the last line, always (but for a death with none, above)
 *
 * The answers. check exits 0 with the first four, download only with "ready" (1 with "none" and the
 * two after it: nothing was fetched), install with "installed" and "none" (1 with the two after it):
 *   update <version> <bytes>         check: a higher version that this one can update to
 *   none <version>                   the published version is this one or a lower one
 *   min-version <version> <lowest>   a higher one, but this system is under the lowest that can take it
 *   data-version <version> <n>       a higher one, for a layout of the user's data this system does not know
 *   ready <version> <bytes> <path>   download: the file is there, whole and checked
 *   installed <version>              install: it is on the boot partition and starts at the next boot
 *   none <version> <next|running> <text>    install: nothing to do. next: it was installed before and starts at
 *                                    the next boot; running: this system is that version already, or a higher one
 * The failures (exit 1; a wrong command line is "usage", exit 2), each with a text:
 *   network       this board has no address, or no way to the server's (once that is known: see resolve)
 *   resolve       the server's name was not found, or could not be asked: a board with an address but no
 *                 route, asking for a server by name, ends here and not as "network"
 *   server        no answer: refused, silent past a limit, the connection was cut, or the file had not
 *                 begun when its limit ended
 *   http <code> <file>   the server answered another status than 200
 *   certificate   the server's certificate was refused, or the CA bundle was not read
 *   clock         the certificate is not valid yet or no longer: the clock is probably wrong (its time follows)
 *   redirect      a redirect to something that is not https, or too many of them
 *   manifest      arielos-update.txt is not one this program accepts, and why
 *   size, hash    the file is not of the stated size, or not of the stated SHA-256
 *   not-efi       the file is what was published but is no EFI program
 *   room <needed> <free>   not enough memory for the file
 *   busy          another download or install is running
 *   no-file       install: no download left a file (each start of the board empties the folder)
 *   no-update     --source usb: no drive has either file
 *   no-manifest   --source usb: a system file is there, arielos-update.txt is not
 *   no-system <file>   --source usb: the manifest is there, the system file it names is not
 *   drive-lost    --source usb: a drive could not be read: pulled out, or a read error. One name for both:
 *                 the drive may still be mounted when the read fails, so they cannot be told apart
 *   refused <text>   install: ariel-update refused, and why, in its words; the running system stays
 *   version       /etc/arielos-version is not a version
 *   cancelled     SIGTERM, SIGINT, SIGHUP, SIGQUIT, or nobody reads the output any more
 *   io            anything else; install: also an ariel-update that did not run or ended with no such word
 * On all of them the partial file is removed.
 *
 * Tests: update_manifest_test.c and system_update_test.py (make -C shell check-system-update). */
#define _GNU_SOURCE
#include <curl/curl.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <limits.h>
#include <linux/magic.h>
#include <openssl/evp.h>
#include <openssl/x509_vfy.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "net_address.h"
#include "update_manifest.h"

#define RELEASES       "https://github.com/Wellinator/project-ariel/releases"
#define MANIFEST       "arielos-update.txt"
/* The time limits are Ariel's choices, no source gives them. A connection (the name, TCP and TLS) gets
 * CONNECT_LIMIT seconds a hop; a transfer slower than STALL_BYTES a second for STALL_LIMIT seconds is
 * given up, so a slow line may take as long as it needs while it moves; the manifest, under 4 KiB,
 * gets MANIFEST_LIMIT seconds in all. The file's own first byte must come within the first two limits
 * added, 45 seconds, all the hops together: libcurl reads a redirect's body and drops it, so one that
 * never ends keeps moving and reaches neither the stall limit nor on_data (on_tick). */
#define CONNECT_LIMIT  15
#define STALL_LIMIT    30
#define STALL_BYTES    1024
#define MANIFEST_LIMIT 60
#define HOPS           5                        /* GitHub's link takes two (the proposal, "GitHub") */
#define RAM_LEFT       (256ull << 20)           /* memory that must stay free beside the file (a choice) */

static const char *o_base = RELEASES, *o_ca = "/etc/ssl/certs/ca-certificates.crt",
		  *o_version = "/etc/arielos-version", *o_dir = "/run/ariel/update", *o_tag,
		  *o_program = "/usr/bin/ariel-update", *o_source, *o_drives = "/mnt";
static long o_connect = CONNECT_LIMIT, o_stall = STALL_LIMIT;

static volatile sig_atomic_t g_cancel;
static int g_dir = -1, g_part = -1;             /* the folder; the partial file while it is open */
static char g_part_name[64];                    /* its name in g_dir while it exists */
static bool g_kept;                             /* the manifest is written there, its file not named yet */

static void on_signal(int s) { (void)s; g_cancel = 1; }

/* one line of the protocol; a reader that went away cancels the run */
static void line(const char *fmt, ...)
{
	char s[PATH_MAX + 256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(s, sizeof(s), fmt, ap);
	va_end(ap);
	for (char *c = s; *c; c++)
		if (*c < 0x20 || *c > 0x7e)
			*c = '?';
	puts(s);
	if (fflush(stdout))
		g_cancel = 1;
}

/* the end line and the exit, the partial file removed */
#define END(code, ...) do { drop_part(); line("end " __VA_ARGS__); exit(code); } while (0)
static void drop_part(void)
{
	if (g_part >= 0)
		close(g_part);
	g_part = -1;
	if (g_part_name[0])
		unlinkat(g_dir, g_part_name, 0);
	g_part_name[0] = 0;
	if (g_kept)
		unlinkat(g_dir, MANIFEST, 0);
	g_kept = false;
}

/* ------------------------------------------------------------------ one file, from either source */

struct get {
	CURL *c;                                /* the network's */
	const char *name;                       /* the file asked for, for the messages */
	uint64_t max, got;                      /* more than max bytes stops it */
	char *mem;                              /* the manifest, or NULL: into g_part and md */
	EVP_MD_CTX *md;
	unsigned char head[2];
	int over, werr;                         /* past max; a failed write's errno */
	int rerr;                               /* a failed read's errno, on a drive */
	int late;                               /* no byte of the file within the limit */
	struct timespec start, shown;
};

static long ms_since(const struct timespec *from)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (t.tv_sec - from->tv_sec) * 1000 + (t.tv_nsec - from->tv_nsec) / 1000000;
}

/* A launcher that shows a title reads nothing for as long as it plays: a full pipe must not hold the download. */
static bool reader_behind(void)
{
	struct pollfd p = { .fd = STDOUT_FILENO, .events = POLLOUT };
	return poll(&p, 1, 0) == 0;
}

/* the next n bytes kept; false: g says why not */
static bool take(struct get *g, const char *p, size_t n)
{
	if (n > g->max - g->got) {
		g->over = 1;
		return false;
	}
	if (g->mem)
		memcpy(g->mem + g->got, p, n);
	else {
		for (size_t i = 0; i < n && g->got + i < 2; i++)
			g->head[g->got + i] = (unsigned char)p[i];
		for (size_t w = 0; w < n; ) {
			const ssize_t r = write(g_part, p + w, n - w);
			if (r < 0 && errno == EINTR)
				continue;
			if (r <= 0) {
				g->werr = r < 0 ? errno : EIO;
				return false;
			}
			w += (size_t)r;
		}
		if (EVP_DigestUpdate(g->md, p, n) != 1) {
			g->werr = EIO;
			return false;
		}
	}
	g->got += n;
	if (!g->mem && g->got < g->max && ms_since(&g->shown) >= 100 && !reader_behind()) {
		clock_gettime(CLOCK_MONOTONIC, &g->shown);
		line("progress %llu %llu", (unsigned long long)g->got, (unsigned long long)g->max);
	}
	return true;
}

/* the end line of a file that was stopped here; it returns when it was not */
static void stopped(const struct get *g)
{
	if (g_cancel)
		END(1, "cancelled");
	if (g->late)
		END(1, "server %s did not begin within %ld seconds", g->name, o_connect + o_stall);
	if (g->over && g->mem)
		END(1, "manifest over %u bytes", UM_MAX);
	if (g->over)
		END(1, "size %s is longer than the %llu bytes the manifest states", g->name, (unsigned long long)g->max);
	if (g->werr == ENOSPC || g->werr == ENOMEM)
		END(1, "room %llu %llu", (unsigned long long)g->max, (unsigned long long)g->got);
	if (g->werr)
		END(1, "io writing %s: %s", g->name, strerror(g->werr));
}

/* ------------------------------------------------------------------ one HTTPS request */

static size_t on_data(char *p, size_t one, size_t n, void *arg)
{
	struct get *g = arg;
	long code = 0;
	n *= one;
	if (g_cancel)
		return CURL_WRITEFUNC_ERROR;
	curl_easy_getinfo(g->c, CURLINFO_RESPONSE_CODE, &code);
	if (code != 200)                        /* a page of another status is not the file */
		return CURL_WRITEFUNC_ERROR;
	return take(g, p, n) ? n : CURL_WRITEFUNC_ERROR;
}

/* Called at least about once a second, at every hop and while a redirect's body is dropped: a signal ends
 * a silent connection too, and the wait for the file's first byte has an end. */
static int on_tick(void *arg, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d)
{
	struct get *g = arg;
	(void)a; (void)b; (void)c; (void)d;
	if (!g->got && ms_since(&g->start) >= (o_connect + o_stall) * 1000)
		g->late = 1;
	return g_cancel || g->late;
}

static void no_name(const char *what)
{
	if (!has_address())
		END(1, "network this board has no address");
	END(1, "resolve %s", what);
}

/* the end line of a transfer that failed */
static void get_failed(struct get *g, CURLcode rc, const char *text)
{
	long code = 0, verify = 0, os = 0;
	curl_off_t named = 0, connected = 0;
	curl_easy_getinfo(g->c, CURLINFO_RESPONSE_CODE, &code);
	curl_easy_getinfo(g->c, CURLINFO_SSL_VERIFYRESULT, &verify);
	curl_easy_getinfo(g->c, CURLINFO_OS_ERRNO, &os);
	curl_easy_getinfo(g->c, CURLINFO_NAMELOOKUP_TIME_T, &named);
	curl_easy_getinfo(g->c, CURLINFO_APPCONNECT_TIME_T, &connected);
	if (!text[0])
		text = curl_easy_strerror(rc);
	stopped(g);
	switch (rc) {
	case CURLE_HTTP_RETURNED_ERROR:
	case CURLE_WRITE_ERROR:                 /* on_data's other reason: a status that is not 200 */
		END(1, "http %ld %s", code, g->name);
	case CURLE_COULDNT_RESOLVE_HOST:
		no_name(text);
		break;
	case CURLE_PEER_FAILED_VERIFICATION:
		if (verify == X509_V_ERR_CERT_NOT_YET_VALID || verify == X509_V_ERR_CERT_HAS_EXPIRED) {
			const time_t now = time(NULL);
			struct tm tm;
			char s[32] = "?";
			if (gmtime_r(&now, &tm))
				strftime(s, sizeof(s), "%Y-%m-%d %H:%M UTC", &tm);
			END(1, "clock the server's certificate %s; the clock says %s",
			    verify == X509_V_ERR_CERT_HAS_EXPIRED ? "has expired" : "is not valid yet", s);
		}
		END(1, "certificate %s", text);
	case CURLE_SSL_CACERT_BADFILE:
		END(1, "certificate the CA bundle %s was not read", o_ca);
	case CURLE_UNSUPPORTED_PROTOCOL:
	case CURLE_URL_MALFORMAT:
	case CURLE_TOO_MANY_REDIRECTS:
		END(1, "redirect %s", text);
	case CURLE_COULDNT_CONNECT:
		if (os == ENETUNREACH || os == EHOSTUNREACH || os == EADDRNOTAVAIL)
			END(1, "network %s", strerror((int)os));
		END(1, "server %s", text);
	case CURLE_OPERATION_TIMEDOUT:
		if (!named)
			no_name(text);
		if (!connected)
			END(1, "server no connection within the limit");
		END(1, "server it stopped answering after %llu bytes of %s", (unsigned long long)g->got, g->name);
	case CURLE_SSL_CONNECT_ERROR:
	case CURLE_GOT_NOTHING:
	case CURLE_PARTIAL_FILE:
	case CURLE_SEND_ERROR:
	case CURLE_RECV_ERROR:
	case CURLE_WEIRD_SERVER_REPLY:
		END(1, "server the connection was cut after %llu bytes of %s: %s", (unsigned long long)g->got, g->name, text);
	default:
		END(1, "io curl %d: %s", (int)rc, text);
	}
}

/* url whole into g->mem or g_part; it does not return on a failure */
static void get(struct get *g, const char *url)
{
	char text[CURL_ERROR_SIZE] = "";
	CURL *const c = g->c = curl_easy_init();
	CURLcode bad = c ? CURLE_OK : CURLE_FAILED_INIT;
	if (!c)
		END(1, "io curl %d: %s", (int)bad, curl_easy_strerror(bad));
#define SET(opt, val) do { if (bad == CURLE_OK) bad = curl_easy_setopt(c, opt, val); } while (0)
	SET(CURLOPT_ERRORBUFFER, text);
	SET(CURLOPT_URL, url);
	SET(CURLOPT_PROTOCOLS_STR, "https");
	SET(CURLOPT_REDIR_PROTOCOLS_STR, "https");
	SET(CURLOPT_FOLLOWLOCATION, 1L);
	SET(CURLOPT_MAXREDIRS, (long)HOPS);
	SET(CURLOPT_SSL_VERIFYPEER, 1L);
	SET(CURLOPT_SSL_VERIFYHOST, 2L);
	SET(CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
	SET(CURLOPT_CAINFO, o_ca);
	SET(CURLOPT_CAPATH, NULL);              /* that bundle alone, not a folder built into libcurl too */
	SET(CURLOPT_USERAGENT, "ArielOS");
	SET(CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);     /* one file: what the tests' server speaks */
	SET(CURLOPT_FAILONERROR, 1L);
	SET(CURLOPT_NOSIGNAL, 1L);
	SET(CURLOPT_QUICK_EXIT, 1L);            /* no wait at the exit for a name lookup that timed out */
	SET(CURLOPT_CONNECTTIMEOUT, o_connect);
	SET(CURLOPT_LOW_SPEED_LIMIT, (long)STALL_BYTES);
	SET(CURLOPT_LOW_SPEED_TIME, o_stall);
	if (g->mem)
		SET(CURLOPT_TIMEOUT, (long)MANIFEST_LIMIT);
	SET(CURLOPT_WRITEFUNCTION, on_data);
	SET(CURLOPT_WRITEDATA, g);
	SET(CURLOPT_NOPROGRESS, 0L);
	SET(CURLOPT_XFERINFOFUNCTION, on_tick);
	SET(CURLOPT_XFERINFODATA, g);
#undef SET
	/* no proxy. The image's libcurl is built without them and does not know the option: as good */
	const CURLcode proxy = curl_easy_setopt(c, CURLOPT_PROXY, "");
	if (bad == CURLE_OK && proxy != CURLE_UNKNOWN_OPTION && proxy != CURLE_NOT_BUILT_IN)
		bad = proxy;
	if (bad != CURLE_OK)                    /* a libcurl without one of them: never go on without it */
		END(1, "io libcurl does not take an option: %s", curl_easy_strerror(bad));
	clock_gettime(CLOCK_MONOTONIC, &g->start);
	const CURLcode rc = curl_easy_perform(c);
	if (rc != CURLE_OK)
		get_failed(g, rc, text);
	long code = 0;
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	if (code != 200)                        /* an empty answer never reached on_data */
		END(1, "http %ld %s", code, g->name);
	curl_easy_cleanup(c);
}

/* ------------------------------------------------------------------ the question */

/* this system's version, one line */
static bool own_version(char *s, size_t cap, struct um_version *v)
{
	FILE *f = fopen(o_version, "re");
	const size_t n = f ? fread(s, 1, cap - 1, f) : 0;
	if (f)
		fclose(f);
	s[n] = 0;
	if (n && s[n - 1] == '\n')
		s[n - 1] = 0;
	return um_version(s, strlen(s), true, v);
}

/* it returns only with an update, all else is an end line */
static void judge(const struct um_manifest *m, const struct um_version *ours, int code)
{
	if (o_tag && strcmp(o_tag, m->tag))
		END(1, "manifest it is of %s, not of %s", m->tag, o_tag);
	switch (um_judge(m, ours)) {
	case UM_NONE:
		END(code, "none %s", m->version);
	case UM_DATA_VERSION:
		END(code, "data-version %s %u", m->version, m->data_version);
	case UM_MIN_VERSION:
		END(code, "min-version %s %s", m->version, m->min);
	case UM_UPDATE:
		break;
	}
}

/* the manifest fetched into text, its length returned, and judged */
static size_t ask(char text[UM_MAX], struct um_manifest *m, const struct um_version *ours, int code)
{
	char url[2048];
	struct get g = { .name = MANIFEST, .max = UM_MAX, .mem = text };
	line("state checking");
	if (o_tag)
		snprintf(url, sizeof(url), "%s/download/%s/" MANIFEST, o_base, o_tag);
	else
		snprintf(url, sizeof(url), "%s/latest/download/" MANIFEST, o_base);
	get(&g, url);
	const char *why = um_parse(text, (size_t)g.got, m);
	if (why)
		END(1, "manifest %s", why);
	judge(m, ours, code);
	return (size_t)g.got;
}

/* ------------------------------------------------------------------ the USB drives */

#define DRIVES   8                              /* usb-mount's slots, /mnt/usb0 to usb7 */
/* no wait at a FIFO, no link followed; the folders and the files alike */
#define ON_DRIVE (O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)

/* What a slot holds, the least telling first: the highest is the answer. With no update to take, what is
 * wrong comes before S_OLD: a good file of an earlier update left on ARIEL-GAMES must not hide that the
 * drive just plugged in is damaged. */
enum rank { S_NOTHING, S_OLD, S_NO_MANIFEST, S_BAD, S_LOST, S_NOT_FOR_US, S_UPDATE };

struct slot {
	enum rank rank;
	int n, dir;                             /* its ARIEL/UPDATE, open, or -1 */
	struct um_manifest m;                   /* zeros when it has none that is good */
	char text[UM_MAX], why[NAME_MAX + 128];
	size_t text_n;
};

/* a regular file of a drive; -1 and errno, ELOOP for anything that is not one */
static int plain(int dir, const char *name, struct stat *st)
{
	const int fd = openat(dir, name, ON_DRIVE);
	if (fd < 0 && errno == ENXIO)           /* a socket (open(2)) */
		errno = ELOOP;
	if (fd < 0)
		return -1;
	const int bad = fstat(fd, st) ? errno : S_ISREG(st->st_mode) ? 0 : ELOOP;
	if (!bad)
		return fd;
	close(fd);
	errno = bad;
	return -1;
}

/* fd to its end into g->mem or g_part; false: g or g_cancel says why not */
static bool drain(struct get *g, int fd)
{
	static char b[256 << 10];
	for (;;) {
		if (g_cancel)
			return false;
		const ssize_t r = read(fd, b, sizeof(b));
		if (r < 0 && errno == EINTR)
			continue;
		if (r < 0)
			g->rerr = errno;
		if (r <= 0)
			return r == 0;
		if (!take(g, b, (size_t)r))
			return false;
	}
}

static void lost(struct slot *s, const char *what, int err)
{
	s->rank = S_LOST;
	snprintf(s->why, sizeof(s->why), "%s was not read: %s", what, strerror(err));
}

/* no manifest there: is there a system file? */
static void look_for_system(struct slot *s)
{
	struct stat st;
	const int again = openat(s->dir, ".", ON_DRIVE | O_DIRECTORY);
	DIR *d = again >= 0 ? fdopendir(again) : NULL;
	if (!d) {
		lost(s, "ARIEL/UPDATE", errno);
		if (again >= 0)
			close(again);
		return;
	}
	for (struct dirent *e; errno = 0, (e = readdir(d)); ) {
		const size_t l = strlen(e->d_name);
		if (l <= 12 || strncmp(e->d_name, "arielos-", 8) || strcmp(e->d_name + l - 4, ".efi"))
			continue;
		if (fstatat(s->dir, e->d_name, &st, AT_SYMLINK_NOFOLLOW))
			break;
		if (S_ISREG(st.st_mode)) {
			s->rank = S_NO_MANIFEST;
			snprintf(s->why, sizeof(s->why), "%s is there without " MANIFEST, e->d_name);
			break;
		}
	}
	if (errno && s->rank == S_NOTHING)
		lost(s, "ARIEL/UPDATE", errno);
	closedir(d);
}

/* slot n, by its manifest alone */
static void look(struct slot *s, int n, const struct um_version *ours)
{
	char root[PATH_MAX];
	const char *const step[] = { root, "ARIEL", "UPDATE" };
	struct stat st;
	*s = (struct slot){ .n = n, .dir = AT_FDCWD };
	snprintf(root, sizeof(root), "%s/usb%d", o_drives, n);
	for (int i = 0; i < 3; i++) {
		const int next = openat(s->dir, step[i], ON_DRIVE | O_DIRECTORY), err = errno;
		if (s->dir >= 0)
			close(s->dir);
		s->dir = next;
		if (next < 0) {
			if (err != ENOENT && err != ENOTDIR && err != ELOOP)
				lost(s, i ? step[i] : "the drive", err);
			return;
		}
	}
	const int fd = plain(s->dir, MANIFEST, &st);
	if (fd < 0) {
		if (errno == ENOENT)
			look_for_system(s);
		else if (errno == ELOOP) {
			s->rank = S_BAD;
			snprintf(s->why, sizeof(s->why), "it is not a regular file");
		} else
			lost(s, MANIFEST, errno);
		return;
	}
	struct get g = { .name = MANIFEST, .max = UM_MAX, .mem = s->text };
	drain(&g, fd);
	close(fd);
	if (g_cancel)
		END(1, "cancelled");
	if (g.rerr) {
		lost(s, MANIFEST, g.rerr);
		return;
	}
	s->text_n = (size_t)g.got;
	const char *const why = g.over ? "over 4096 bytes" : um_parse(s->text, s->text_n, &s->m);
	if (why) {
		s->rank = S_BAD;
		s->m = (struct um_manifest){ 0 };
		snprintf(s->why, sizeof(s->why), "%s", why);
		return;
	}
	const enum um_answer a = um_judge(&s->m, ours);
	s->rank = a == UM_UPDATE ? S_UPDATE : a == UM_NONE ? S_OLD : S_NOT_FOR_US;
}

/* The drive to take the update from, its manifest in text and *m, and the system file it names, open; all else
 * is an end line. The file stays open through the copy: another drive in the slot is never read in its place. */
static int ask_drives(char text[UM_MAX], size_t *text_n, struct um_manifest *m, const struct um_version *ours, int code)
{
	static struct slot a, best;
	struct stat st;
	best.dir = -1;
	line("state checking");
	for (int n = 0; n < DRIVES; n++) {
		look(&a, n, ours);
		if (a.rank > best.rank || (a.rank == best.rank && um_compare(&a.m.v, &best.m.v) > 0)) {
			const int old = best.dir;
			best = a;
			a.dir = old;
		}
		if (a.dir >= 0)
			close(a.dir);
	}
	if (best.rank == S_NOTHING)
		END(1, "no-update no drive has ARIEL/UPDATE/" MANIFEST);
	line("drive %d", best.n);
	if (best.rank == S_LOST)
		END(1, "drive-lost %s", best.why);
	if (best.rank == S_BAD)
		END(1, "manifest %s", best.why);
	if (best.rank == S_NO_MANIFEST)
		END(1, "no-manifest %s", best.why);
	judge(&best.m, ours, code);
	*m = best.m;
	memcpy(text, best.text, best.text_n);
	*text_n = best.text_n;
	const int fd = plain(best.dir, m->file, &st);
	if (fd < 0 && (errno == ENOENT || errno == ELOOP))
		END(1, "no-system %s", m->file);
	if (fd < 0)
		END(1, "drive-lost %s was not read: %s", m->file, strerror(errno));
	if ((uint64_t)st.st_size != m->size)
		END(1, "size %s has %llu bytes, the manifest states %u", m->file, (unsigned long long)st.st_size, m->size);
	close(best.dir);
	return fd;
}

/* the drive's file whole into g_part; it does not return on a failure */
static void copy(struct get *g, int fd)
{
	if (!drain(g, fd) && !g_cancel && g->rerr)
		END(1, "drive-lost %s was not read after %llu bytes: %s", g->name, (unsigned long long)g->got, strerror(g->rerr));
	stopped(g);
	close(fd);
}

/* ------------------------------------------------------------------ the download */

/* The folder held by a lock on itself. For a download it is made when missing, and emptied of what earlier
 * ones left: only names this program makes, arielos-*.efi, arielos-*.efi.part and arielos-update.txt. */
static void open_folder(bool down)
{
	struct stat st;
	if (down && mkdir(o_dir, 0700) && errno != EEXIST)
		END(1, "io mkdir %s: %s", o_dir, strerror(errno));
	g_dir = open(o_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (g_dir < 0 && errno == ENOENT)
		END(1, "no-file nothing was downloaded since the board started");
	if (g_dir < 0 || fstat(g_dir, &st))
		END(1, "io open %s: %s", o_dir, strerror(errno));
	if (st.st_uid != geteuid() || (st.st_mode & 022))
		END(1, "io %s can be written by another user", o_dir);
	if (flock(g_dir, LOCK_EX | LOCK_NB))
		END(1, "%s", errno == EWOULDBLOCK ? "busy another download or install is running" : "io the folder's lock");
	if (!down)
		return;
	const int again = openat(g_dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	DIR *d = again >= 0 ? fdopendir(again) : NULL;
	if (!d)
		END(1, "io read %s: %s", o_dir, strerror(errno));
	for (struct dirent *e; (e = readdir(d)); ) {
		const char *const n = e->d_name;
		const size_t l = strlen(n);
		if (!strncmp(n, "arielos-", 8) && (!strcmp(n, MANIFEST) || (l > 12 && !strcmp(n + l - 4, ".efi")) || (l > 17 && !strcmp(n + l - 9, ".efi.part"))) &&
		    unlinkat(g_dir, n, 0))
			END(1, "io remove %s/%s: %s", o_dir, n, strerror(errno));
	}
	closedir(d);
}

/* Room for the file: in its file system and, when that is RAM (/run), in the memory the kernel says
 * programs can still take (proc_meminfo(5), MemAvailable), RAM_LEFT kept apart. */
static void need_room(uint64_t need)
{
	struct statfs fs;
	if (fstatfs(g_dir, &fs))
		END(1, "io statfs %s: %s", o_dir, strerror(errno));
	uint64_t room = (uint64_t)fs.f_bavail * (uint64_t)fs.f_bsize;
	FILE *f = fs.f_type == TMPFS_MAGIC ? fopen("/proc/meminfo", "re") : NULL;
	if (f) {
		char s[128];
		unsigned long long kb;
		while (fgets(s, sizeof(s), f))
			if (sscanf(s, "MemAvailable: %llu kB", &kb) == 1) {
				const uint64_t ram = kb * 1024 > RAM_LEFT ? kb * 1024 - RAM_LEFT : 0;
				room = ram < room ? ram : room;
			}
		fclose(f);
	}
	if (room < need)
		END(1, "room %llu %llu", (unsigned long long)need, (unsigned long long)room);
}

#define HEX_MAX (2 * EVP_MAX_MD_SIZE + 1)
static void hex_of(EVP_MD_CTX *md, char hex[HEX_MAX])
{
	unsigned char sum[EVP_MAX_MD_SIZE];
	unsigned n = 0;
	if (EVP_DigestFinal_ex(md, sum, &n) != 1)
		END(1, "io SHA-256");
	EVP_MD_CTX_free(md);
	hex[0] = 0;
	for (unsigned i = 0; i < n; i++)
		snprintf(hex + 2 * i, 3, "%02x", sum[i]);
}

/* the manifest as it came, for install: before the file's rename, so a file with its name has it */
static void keep_manifest(const char *text, size_t n)
{
	const int fd = openat(g_dir, MANIFEST, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fd < 0)
		END(1, "io make %s/" MANIFEST ": %s", o_dir, strerror(errno));
	g_kept = true;
	const ssize_t w = write(fd, text, n);
	if (close(fd) || w != (ssize_t)n)
		END(1, "io write %s/" MANIFEST, o_dir);
}

/* from: the system file open on a drive, or -1: the network's */
static void fetch(const struct um_manifest *m, const char *text, size_t text_n, int from)
{
	char url[2048], hex[HEX_MAX], part[sizeof(g_part_name)];
	struct get g = { .name = m->file, .max = m->size, .md = EVP_MD_CTX_new() };
	if (!g.md || EVP_DigestInit_ex(g.md, EVP_sha256(), NULL) != 1)
		END(1, "io libcrypto has no SHA-256");
	need_room(m->size);
	snprintf(part, sizeof(part), "%s.part", m->file);
	g_part = openat(g_dir, part, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (g_part < 0)
		END(1, "io make %s/%s: %s", o_dir, part, strerror(errno));
	memcpy(g_part_name, part, sizeof(part));
	line("update %s %u", m->version, m->size);
	line("state downloading");
	line("progress 0 %u", m->size);
	clock_gettime(CLOCK_MONOTONIC, &g.shown);
	if (from >= 0)
		copy(&g, from);
	else {
		snprintf(url, sizeof(url), "%s/download/%s/%s", o_base, m->tag, m->file);
		get(&g, url);
	}
	if (g.got != m->size)
		END(1, "size %s has %llu bytes, the manifest states %u", m->file, (unsigned long long)g.got, m->size);
	hex_of(g.md, hex);
	if (strcmp(hex, m->sha256))
		END(1, "hash %s has the SHA-256 %s, the manifest states %s", m->file, hex, m->sha256);
	if (g.got < 2 || g.head[0] != 'M' || g.head[1] != 'Z')
		END(1, "not-efi %s does not start with MZ", m->file);
	const int closed = close(g_part);
	g_part = -1;
	if (closed)
		END(1, "io close %s: %s", m->file, strerror(errno));
	if (m->size)
		line("progress %u %u", m->size, m->size);
	keep_manifest(text, text_n);
	if (g_cancel)                           /* the last moment a signal is heard: past here the file is whole */
		END(1, "cancelled");
	if (renameat(g_dir, g_part_name, g_dir, m->file))
		END(1, "io rename %s: %s", m->file, strerror(errno));
	g_part_name[0] = 0;
	g_kept = false;
	END(0, "ready %s %u %s/%s", m->version, m->size, o_dir, m->file);
}

/* ------------------------------------------------------------------ the install */

static void forget(const char *file)
{
	if (file)
		unlinkat(g_dir, file, 0);
	unlinkat(g_dir, MANIFEST, 0);
}

/* what the download left, checked again; it returns only with a file to install */
static void recheck(struct um_manifest *m, const struct um_version *ours)
{
	static unsigned char b[1 << 20];
	char text[UM_MAX + 1], hex[HEX_MAX];
	const int mfd = openat(g_dir, MANIFEST, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (mfd < 0 && errno == ENOENT)
		END(1, "no-file no download has ended well since the board started");
	const ssize_t n = mfd >= 0 ? read(mfd, text, sizeof(text)) : -1;
	if (n < 0)
		END(1, "io read %s/" MANIFEST ": %s", o_dir, strerror(errno));
	close(mfd);
	const char *const why = um_parse(text, (size_t)n, m);
	if (why) {
		forget(NULL);
		END(1, "manifest %s", why);
	}
	if (um_judge(m, ours) == UM_NONE) {
		forget(m->file);
		END(0, "none %s running this system is that version, or a higher one", m->version);
	}
	judge(m, ours, 1);
	const int fd = openat(g_dir, m->file, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0 && errno == ENOENT)
		END(1, "no-file %s is not there", m->file);
	if (fd < 0)
		END(1, "io open %s/%s: %s", o_dir, m->file, strerror(errno));
	EVP_MD_CTX *const md = EVP_MD_CTX_new();
	if (!md || EVP_DigestInit_ex(md, EVP_sha256(), NULL) != 1)
		END(1, "io libcrypto has no SHA-256");
	uint64_t got = 0;
	bool mz = false;
	for (ssize_t r; (r = read(fd, b, sizeof(b))) != 0; got += (uint64_t)r) {
		if (g_cancel)
			END(1, "cancelled");
		if (r < 0)
			END(1, "io read %s: %s", m->file, strerror(errno));
		if (!got)
			mz = r > 1 && b[0] == 'M' && b[1] == 'Z';
		if (EVP_DigestUpdate(md, b, (size_t)r) != 1)
			END(1, "io SHA-256");
	}
	close(fd);
	hex_of(md, hex);
	const bool whole = got == m->size, same = !strcmp(m->sha256, hex);
	if (whole && same && mz)
		return;
	forget(m->file);
	if (!whole)
		END(1, "size %s has %llu bytes, the manifest states %u", m->file, (unsigned long long)got, m->size);
	if (!same)
		END(1, "hash %s has the SHA-256 %s, the manifest states %s", m->file, hex, m->sha256);
	END(1, "not-efi %s does not start with MZ", m->file);
}

/* ariel-update run on it, and its last word (its header, "Exit"; tools/ariel.py reads the same three) */
static void install(const struct um_manifest *m)
{
	static const char *const word[] = { "ARIEL-UPDATE: done: ", "ARIEL-UPDATE: nothing to do: ", "ARIEL-UPDATE: refused: " };
	static char out[65536];
	char path[PATH_MAX];
	snprintf(path, sizeof(path), "%s/%s", o_dir, m->file);
	char *const argv[] = { (char *)o_program, path, (char *)m->sha256, NULL };
	char *const env[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL };
	if (access(o_program, X_OK))
		END(1, "io %s: %s", o_program, strerror(errno));
	const int said = memfd_create("ariel-update", MFD_CLOEXEC), null = open("/dev/null", O_RDONLY | O_CLOEXEC);
	if (said < 0 || null < 0)
		END(1, "io its output: %s", strerror(errno));
	if (!g_cancel)
		line("state installing");
	if (g_cancel)                           /* the last moment a signal is heard, or a reader's end */
		END(1, "cancelled");
	const pid_t pid = fork();
	if (pid < 0)
		END(1, "io fork: %s", strerror(errno));
	if (!pid) {
		setsid();
		signal(SIGPIPE, SIG_DFL);       /* the caught ones go back to the default by themselves */
		/* the folder's lock kept until it ends; high, away from the numbers a shell script uses */
		if (fcntl(g_dir, F_DUPFD, 100) < 0 || dup2(null, 0) < 0 || dup2(said, 1) < 0 || dup2(said, 2) < 0)
			_exit(127);
		execve(o_program, argv, env);
		_exit(127);
	}
	int ws = 0;
	while (waitpid(pid, &ws, 0) < 0)
		if (errno != EINTR)
			END(1, "io waitpid: %s", strerror(errno));
	const off_t end = lseek(said, 0, SEEK_END), most = (off_t)sizeof(out) - 1;
	const ssize_t n = pread(said, out, sizeof(out) - 1, end > most ? end - most : 0);
	out[n > 0 ? n : 0] = 0;
	int k = -1;
	const char *text = "", *last = "nothing";
	for (char *l = strtok(out, "\n"); l; l = strtok(NULL, "\n")) {
		last = l;
		for (int i = 0; i < 3; i++)
			if (!strncmp(l, word[i], strlen(word[i]))) {
				k = i;
				text = l + strlen(word[i]);
			}
	}
	const int code = WIFEXITED(ws) ? WEXITSTATUS(ws) : -1;
	if (k == 0 && code == 0) {
		forget(m->file);
		END(0, "installed %s", m->version);
	}
	if (k == 1 && code == 0) {
		forget(m->file);
		END(0, "none %s %s %s", m->version, strstr(text, "it starts at the next boot") ? "next" : "running", text);
	}
	if (k == 2 && code == 1)
		END(1, "refused %s", text);
	if (WIFSIGNALED(ws))
		END(1, "io %s was ended by signal %d; its last line: %s", o_program, WTERMSIG(ws), last);
	END(1, "io %s ended with %d; its last line: %s", o_program, code, last);
}

static bool seconds(const char *s, long *out)
{
	uint32_t v;
	if (!um_number(s, strlen(s), 600, &v) || !v)
		return false;
	*out = (long)v;
	return true;
}

int main(int argc, char **argv)
{
	static const struct option opts[] = {
		{ "tag", 1, NULL, 't' }, { "base", 1, NULL, 'b' }, { "ca", 1, NULL, 'c' }, { "version-file", 1, NULL, 'v' },
		{ "dir", 1, NULL, 'd' }, { "connect-limit", 1, NULL, 'n' }, { "stall-limit", 1, NULL, 's' },
		{ "update-program", 1, NULL, 'u' }, { "source", 1, NULL, 'o' }, { "drives", 1, NULL, 'm' }, { NULL, 0, NULL, 0 }
	};
	const char *wrong = NULL;
	bool net = false, drives = false;       /* an option of that source was given */
	clearenv();
	const struct sigaction sa = { .sa_handler = on_signal };
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	sigaction(SIGQUIT, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);
	opterr = 0;                             /* the end line says it */
	for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1; ) {
		net |= strchr("tbcns", o) != NULL;
		switch (o) {
		case 't': o_tag = optarg; break;
		case 'b': o_base = optarg; break;
		case 'c': o_ca = optarg; break;
		case 'v': o_version = optarg; break;
		case 'd': o_dir = optarg; break;
		case 'n': if (!seconds(optarg, &o_connect)) wrong = "--connect-limit is 1 to 600"; break;
		case 's': if (!seconds(optarg, &o_stall)) wrong = "--stall-limit is 1 to 600"; break;
		case 'u': o_program = optarg; break;
		case 'o': o_source = optarg; break;
		case 'm': o_drives = optarg; drives = true; break;
		default: wrong = "an unknown option, or one with no value";
		}
	}
	const char *const op = optind == argc - 1 ? argv[optind] : "";
	const bool down = !strcmp(op, "download"), put = !strcmp(op, "install");
	if (!wrong && !down && !put && strcmp(op, "check"))
		wrong = "ariel-system-update [options] check|download|install";
	if (!wrong && o_source && (put || strcmp(o_source, "usb")))
		wrong = "--source is usb, for check and download";
	if (!wrong && (o_source ? net : drives))
		wrong = "an option of the other source";
	if (!wrong && o_tag && !um_tag(o_tag, strlen(o_tag)))
		wrong = "--tag is v<x.y.z> or daily-YYYY-MM-DD";
	if (!wrong && (strncmp(o_base, "https://", 8) || strlen(o_base) > 1024))
		wrong = "--base is an https address";
	if (!wrong && (strlen(o_dir) > PATH_MAX - 64 || strlen(o_drives) > PATH_MAX - 64))
		wrong = "--dir or --drives is too long";
	if (wrong) {
		line("ariel-system-update 1 - -");
		END(2, "usage %s", wrong);
	}
	char text[64], manifest[UM_MAX];
	struct um_version ours;
	struct um_manifest m;
	const bool known = own_version(text, sizeof(text), &ours);
	line("ariel-system-update 1 %s %s", op, known ? text : "-");
	if (down)                               /* first: no later end leaves an earlier file */
		open_folder(true);
	if (!known)
		END(1, "version %s does not hold one", o_version);
	if (put) {
		open_folder(false);
		recheck(&m, &ours);
		install(&m);
	}
	size_t n = 0;
	int from = -1;
	if (o_source)
		from = ask_drives(manifest, &n, &m, &ours, down ? 1 : 0);
	else {
		const CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT);
		if (rc != CURLE_OK)
			END(1, "io libcurl: %s", curl_easy_strerror(rc));
		n = ask(manifest, &m, &ours, down ? 1 : 0);
	}
	if (!down)
		END(0, "update %s %u", m.version, m.size);
	fetch(&m, manifest, n, from);
}
