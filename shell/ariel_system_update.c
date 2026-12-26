// SPDX-License-Identifier: MIT
/* Project Ariel - ariel-system-update: a new ArielOS version found and fetched from the project's
 * GitHub releases (sdk/PROPOSAL-system-update.md, points 1, 2 and 4; step 4). A separate program the
 * launcher starts, so the launcher never waits on the network; it runs the same from SSH. It never
 * writes a disk. "install" is not written yet (it waits for the boot loader, the proposal's step 1).
 *
 *   ariel-system-update [options] check       is there a version higher than /etc/arielos-version?
 *   ariel-system-update [options] download    the same question, then the system file into RAM
 *
 * check reads https://github.com/Wellinator/project-ariel/releases/latest/download/arielos-update.txt,
 * at most 4096 bytes, with update_manifest.h (the format: os/release.sh, above cmd_manifest).
 * download reads it again, then .../releases/download/<tag>/<file> into /run/ariel/update/<file>.part,
 * stops at the stated size, compares the size and the SHA-256, looks for the MZ every EFI program
 * starts with (os/release.sh), and only then renames it to <file>. /run is a tmpfs (os/init/init.c), so
 * a power cut leaves nothing. Only the path of an "end ready" line is a file to use. A download starts
 * by removing what an earlier one left there, before it reads or asks anything, and every failure after
 * that leaves no system file. The ends before it is done may: "usage", "busy" (the files are the other
 * download's) and "io" while the folder is made, opened, locked, read or emptied. So may a death with no
 * end line (SIGKILL, a signal not caught below, a crash), at any point: an earlier file, the .part, or
 * the whole file when it comes between the rename and the end line. The next download removes them.
 *
 * What is trusted (the proposal, point 2): HTTPS with the server's certificate and name checked against
 * the image's CA bundle at every hop, redirects included, and only https in them; then the manifest's
 * size and hash. No option turns a check off. The requests say "User-Agent: ArielOS" and nothing of
 * the console: no version, no name, no number.
 *
 * The options are for the tests; the launcher passes none:
 *   --tag TAG           that release's manifest instead of the latest's (the board test: a daily build
 *                       is never "latest"); the manifest must name the same tag
 *   --base URL          in place of https://github.com/Wellinator/project-ariel/releases; https only
 *   --ca FILE           the CA bundle; --version-file FILE: this system's version
 *   --dir DIR           in place of /run/ariel/update; its parent must exist
 *   --connect-limit S, --stall-limit S      the two time limits below, 1 to 600 seconds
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
 *   ariel-system-update 1 <check|download> <this system's version, or ->
 *   state <checking|downloading>
 *   update <version> <bytes>         download: what is about to be fetched
 *   progress <bytes done> <bytes total>      at most one each 100 ms; the first 0, the last the total
 *   end <status> [detail]            the last line, always (but for a death with none, above)
 *
 * The answers. check exits 0 with the first four, download only with "ready" (1 with "none" and the
 * two after it: nothing was fetched):
 *   update <version> <bytes>         check: a higher version that this one can update to
 *   none <version>                   the published version is this one or a lower one
 *   min-version <version> <lowest>   a higher one, but this system is under the lowest that can take it
 *   data-version <version> <n>       a higher one, for a layout of the user's data this system does not know
 *   ready <version> <bytes> <path>   download: the file is there, whole and checked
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
 *   busy          another download is running
 *   version       /etc/arielos-version is not a version
 *   cancelled     SIGTERM, SIGINT, SIGHUP, SIGQUIT, or nobody reads the output any more
 *   io            anything else
 * On all of them the partial file is removed.
 *
 * Tests: update_manifest_test.c and system_update_test.py (make -C shell check-system-update). */
#define _GNU_SOURCE
#include <curl/curl.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <ifaddrs.h>
#include <limits.h>
#include <linux/magic.h>
#include <net/if.h>
#include <netinet/in.h>
#include <openssl/evp.h>
#include <openssl/x509_vfy.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <time.h>
#include <unistd.h>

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
		  *o_version = "/etc/arielos-version", *o_dir = "/run/ariel/update", *o_tag;
static long o_connect = CONNECT_LIMIT, o_stall = STALL_LIMIT;

static volatile sig_atomic_t g_cancel;
static int g_dir = -1, g_part = -1;             /* the folder; the partial file while it is open */
static char g_part_name[64];                    /* its name in g_dir while it exists */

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
}

/* ------------------------------------------------------------------ one HTTPS request */

struct get {
	CURL *c;
	const char *name;                       /* the file asked for, for the messages */
	uint64_t max, got;                      /* more than max bytes stops it */
	char *mem;                              /* the manifest, or NULL: into g_part and md */
	EVP_MD_CTX *md;
	unsigned char head[2];
	int over, werr;                         /* past max; a failed write's errno */
	int late;                               /* no byte of the file within the limit */
	struct timespec start, shown;
};

static long ms_since(const struct timespec *from)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (t.tv_sec - from->tv_sec) * 1000 + (t.tv_nsec - from->tv_nsec) / 1000000;
}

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
	if (n > g->max - g->got) {
		g->over = 1;
		return CURL_WRITEFUNC_ERROR;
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
				return CURL_WRITEFUNC_ERROR;
			}
			w += (size_t)r;
		}
		if (EVP_DigestUpdate(g->md, p, n) != 1) {
			g->werr = EIO;
			return CURL_WRITEFUNC_ERROR;
		}
	}
	g->got += n;
	if (!g->mem && g->got < g->max && ms_since(&g->shown) >= 100) {
		clock_gettime(CLOCK_MONOTONIC, &g->shown);
		line("progress %llu %llu", (unsigned long long)g->got, (unsigned long long)g->max);
	}
	return n;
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

/* an interface that is up, not the loopback, with an IPv4 address or an IPv6 one past the link */
static bool has_address(void)
{
	struct ifaddrs *all, *i;
	bool yes = false;
	if (getifaddrs(&all))
		return true;                    /* not known: the other name is the less wrong one */
	for (i = all; i && !yes; i = i->ifa_next) {
		if (!i->ifa_addr || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK))
			continue;
		yes = i->ifa_addr->sa_family == AF_INET ||
		      (i->ifa_addr->sa_family == AF_INET6 &&
		       !IN6_IS_ADDR_LINKLOCAL(&((struct sockaddr_in6 *)(void *)i->ifa_addr)->sin6_addr));
	}
	freeifaddrs(all);
	return yes;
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

/* the manifest fetched and judged; it returns only with an update, all else is an end line */
static void ask(struct um_manifest *m, const struct um_version *ours, int code)
{
	char url[2048], text[UM_MAX];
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

/* ------------------------------------------------------------------ the download */

/* The folder made when missing, held by a lock on itself, and emptied of what earlier downloads left:
 * only names this program makes, arielos-*.efi and arielos-*.efi.part. */
static void open_folder(void)
{
	struct stat st;
	if (mkdir(o_dir, 0700) && errno != EEXIST)
		END(1, "io mkdir %s: %s", o_dir, strerror(errno));
	g_dir = open(o_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (g_dir < 0 || fstat(g_dir, &st))
		END(1, "io open %s: %s", o_dir, strerror(errno));
	if (st.st_uid != geteuid() || (st.st_mode & 022))
		END(1, "io %s can be written by another user", o_dir);
	if (flock(g_dir, LOCK_EX | LOCK_NB))
		END(1, "%s", errno == EWOULDBLOCK ? "busy another download is running" : "io the folder's lock");
	const int again = openat(g_dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	DIR *d = again >= 0 ? fdopendir(again) : NULL;
	if (!d)
		END(1, "io read %s: %s", o_dir, strerror(errno));
	for (struct dirent *e; (e = readdir(d)); ) {
		const char *const n = e->d_name;
		const size_t l = strlen(n);
		if (!strncmp(n, "arielos-", 8) && ((l > 12 && !strcmp(n + l - 4, ".efi")) || (l > 17 && !strcmp(n + l - 9, ".efi.part"))) &&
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

static void fetch(const struct um_manifest *m)
{
	char url[2048], hex[2 * EVP_MAX_MD_SIZE + 1] = "", part[sizeof(g_part_name)];
	unsigned char sum[EVP_MAX_MD_SIZE];
	unsigned n = 0;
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
	snprintf(url, sizeof(url), "%s/download/%s/%s", o_base, m->tag, m->file);
	get(&g, url);
	if (g.got != m->size)
		END(1, "size %s has %llu bytes, the manifest states %u", m->file, (unsigned long long)g.got, m->size);
	if (EVP_DigestFinal_ex(g.md, sum, &n) != 1)
		END(1, "io SHA-256");
	EVP_MD_CTX_free(g.md);
	for (unsigned i = 0; i < n; i++)
		snprintf(hex + 2 * i, 3, "%02x", sum[i]);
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
	if (g_cancel)                           /* the last moment a signal is heard: past here the file is whole */
		END(1, "cancelled");
	if (renameat(g_dir, g_part_name, g_dir, m->file))
		END(1, "io rename %s: %s", m->file, strerror(errno));
	g_part_name[0] = 0;
	END(0, "ready %s %u %s/%s", m->version, m->size, o_dir, m->file);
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
		{ "dir", 1, NULL, 'd' }, { "connect-limit", 1, NULL, 'n' }, { "stall-limit", 1, NULL, 's' }, { NULL, 0, NULL, 0 }
	};
	const char *wrong = NULL;
	clearenv();
	const struct sigaction sa = { .sa_handler = on_signal };
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	sigaction(SIGQUIT, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);
	opterr = 0;                             /* the end line says it */
	for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1; )
		switch (o) {
		case 't': o_tag = optarg; break;
		case 'b': o_base = optarg; break;
		case 'c': o_ca = optarg; break;
		case 'v': o_version = optarg; break;
		case 'd': o_dir = optarg; break;
		case 'n': if (!seconds(optarg, &o_connect)) wrong = "--connect-limit is 1 to 600"; break;
		case 's': if (!seconds(optarg, &o_stall)) wrong = "--stall-limit is 1 to 600"; break;
		default: wrong = "an unknown option, or one with no value";
		}
	const char *const op = optind == argc - 1 ? argv[optind] : "";
	const bool down = !strcmp(op, "download");
	if (!wrong && !down && strcmp(op, "check"))
		wrong = "ariel-system-update [options] check|download";
	if (!wrong && o_tag && !um_tag(o_tag, strlen(o_tag)))
		wrong = "--tag is v<x.y.z> or daily-YYYY-MM-DD";
	if (!wrong && (strncmp(o_base, "https://", 8) || strlen(o_base) > 1024))
		wrong = "--base is an https address";
	if (!wrong && strlen(o_dir) > PATH_MAX - 64)
		wrong = "--dir is too long";
	if (wrong) {
		line("ariel-system-update 1 - -");
		END(2, "usage %s", wrong);
	}
	char text[64];
	struct um_version ours;
	struct um_manifest m;
	const bool known = own_version(text, sizeof(text), &ours);
	line("ariel-system-update 1 %s %s", op, known ? text : "-");
	if (down)                               /* first: no later end leaves an earlier file */
		open_folder();
	if (!known)
		END(1, "version %s does not hold one", o_version);
	const CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT);
	if (rc != CURLE_OK)
		END(1, "io libcurl: %s", curl_easy_strerror(rc));
	ask(&m, &ours, down ? 1 : 0);
	if (!down)
		END(0, "update %s %u", m.version, m.size);
	fetch(&m);
}
