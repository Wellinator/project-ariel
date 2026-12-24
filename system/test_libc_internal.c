// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of title H's libSceLibcInternal functions (libs/libc_internal.c,
 * research/libkernel-spec/batch3.md, "Batch 3b"): basename, memrchr, the environment, gethostname,
 * syslog, utime, the directory streams, realpath, getifaddrs and __srget. Lot 9: the two heap
 * diagnostics of libSceLibcInternalExt (research/libkernel-spec/libc-ext.md). makecontext is in
 * test_kbatch3 (its context code). A temporary folder stands in for /app0 and /data, as in
 * test_files. Run by `make -C system check`. Exit 0 = every expectation held and the control
 * failed as it must.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <linux/if_link.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <netinet/in.h>
#include <netpacket/packet.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); _exit(9); }
uint64_t sceKernelGetProcessTimeCounter(void) { return 0; }   /* for kernel_apr.c; kernel_time.c is not part of this test */

char *ariel_basename(const char *);
void *ariel_memrchr(const void *, int, size_t);
char *ariel_getenv(const char *);
int ariel_setenv(const char *, const char *, int);
int ariel_unsetenv(const char *);
int ariel_gethostname(char *, size_t);
void ariel_syslog(int, const char *, ...);
struct ps5_utimbuf { int64_t actime, modtime; };
int ariel_utime(const char *, const struct ps5_utimbuf *);
struct ps5_dirent { uint32_t d_fileno; uint16_t d_reclen; uint8_t d_type, d_namlen; char d_name[256]; };
void *ariel_opendir(const char *);
struct ps5_dirent *ariel_readdir(void *);
int ariel_closedir(void *);
char *ariel_realpath(const char *, char *);
struct ps5_ifaddrs { struct ps5_ifaddrs *next; char *name; uint32_t flags; void *addr, *netmask, *dstaddr, *data; };
int ariel_getifaddrs(struct ps5_ifaddrs **);
void ariel_freeifaddrs(struct ps5_ifaddrs *);
extern const struct ifaddrs *ariel_libc_ifaddrs;
extern const char *ariel_libc_sysfs;
int ariel_srget(void *);
void ariel_libc_internal_fgetc(void *);
void _sceKernelRtldSetApplicationHeapAPI(void *api[]);
int ariel_mkdir(const char *, uint16_t);
int ariel_open(const char *, int, int);
int ariel_close(int);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}
static int err(void) { return ariel_thread()->errno_bsd; }
static int streq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static void *basename_in_thread(void *out) { *(char **)out = ariel_basename("/y/other"); return NULL; }

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	fputs(text, f);
	fclose(f);
}

/* the title's heap stand-in: counts what realpath takes from it */
static int g_heap_mallocs;
static void *heap_malloc(size_t n) { g_heap_mallocs++; return malloc(n); }
static void heap_free(void *p) { free(p); }

/* a fgetc stand-in for the libc.prx instance's: returns the byte the "FILE" points at */
static int fake_fgetc(void *fp) { return *(const unsigned char *)fp; }

/* lot 9: what one call of a diagnostic prints on stdout, as a malloc'd string */
void sceLibcInternalBacktraceForGame(const char *);
void sceLibcInternalHeapErrorReportForGame(void *, void *, uint32_t);
static void report(const void *ms, uint32_t error)
{
	sceLibcInternalHeapErrorReportForGame((void *)ms, (void *)0x1000, error);
}
static void backtrace(const void *name, uint32_t unused)
{
	(void)unused;
	sceLibcInternalBacktraceForGame(name);
}
static char *captured(void (*fn)(const void *, uint32_t), const void *arg, uint32_t error)
{
	char path[] = "/tmp/ariel-libci-out-XXXXXX";
	int fd = mkstemp(path), saved = dup(1);
	if (fd < 0 || saved < 0)
		return NULL;
	fflush(stdout);
	dup2(fd, 1);
	fn(arg, error);
	fflush(stdout);
	dup2(saved, 1);
	close(saved);
	char *buf = calloc(1, 4096);
	if (buf && pread(fd, buf, 4095, 0) < 0)
		buf[0] = 0;
	close(fd);
	unlink(path);
	return buf;
}

/* the ids the heap report prints: weak in libc_internal.c, defined by no file of this test */
int ariel_getpid(void) { return 0x5a17; }
int scePthreadGetthreadid(void) { return 0x2b03c; }

/* whether the "[SceLibc]" lines of an output are the report of these values, whole and in order */
static int heap_said(const char *out, const char *name, const char *tag, int reason)
{
	char want[512], got[4096] = "";
	snprintf(want, sizeof want, "[SceLibc] A heap error is detected.\n[SceLibc] -- Mspace Name --\n[SceLibc] %s%s\n%s"
		 "[SceLibc] pid:<0x5a17> tid:<0x2b03c>\n", name, tag,
		 reason ? "[SceLibc] -- Error reason --\n[SceLibc] segment out of range.\n" : "");
	for (const char *at = out; at && *at;) {
		size_t n = strcspn(at, "\n") + (strchr(at, '\n') != NULL);
		if (!strncmp(at, "[SceLibc]", 9))
			strncat(got, at, n);
		at += n;
	}
	return !strcmp(got, want);
}

/* the names a directory listing holds, as one sorted-by-insertion string "a|b|c" (order free) */
static int listed(const char *path, const char *name, unsigned char *type)
{
	void *d = ariel_opendir(path);
	if (!d)
		return -1;
	int found = 0;
	for (struct ps5_dirent *e; (e = ariel_readdir(d));)
		if (!strcmp(e->d_name, name)) {
			found = e->d_namlen == strlen(name) && e->d_reclen >= 8 + strlen(name) + 1;
			if (type)
				*type = e->d_type;
		}
	ariel_closedir(d);
	return found;
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	char base[] = "/tmp/ariel-libci-XXXXXX", app0[256], p[512];
	if (!mkdtemp(base))
		return 1;
	snprintf(app0, sizeof app0, "%s/app0", base);
	mkdir(app0, 0755);
	snprintf(p, sizeof p, "%s/assets", app0);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/assets/a.txt", app0);
	put(p, "a");
	snprintf(p, sizeof p, "%s/sce_sys", app0);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/sce_sys/param.json", app0);
	put(p, "{\n  \"titleId\": \"TEST00002\",\n  \"contentVersion\": \"01.000.000\"\n}\n");
	/* the system root (sdk/PROPOSAL-storage-layout.md); XDG_DATA_HOME is set too, so the
	 * control below sees the old per-title layout if it came back */
	snprintf(p, sizeof p, "%s/xdg", base);
	setenv("XDG_DATA_HOME", p, 1);
	snprintf(p, sizeof p, "%s/root", base);
	setenv("ARIEL_ROOT", p, 1);
	setenv("ARIEL_HOST_ONLY", "host", 1);
	g_ariel.app0_dir = app0;

	/* control: the check must see a host variable if the title's environment showed it */
	int control_ok = !expect("control (must fail): the host's variable is seen", ariel_getenv("ARIEL_HOST_ONLY") != NULL, 1);
	g_bad -= control_ok;

	/* basename */
	expect("basename a/b/c", streq(ariel_basename("/a/b/c"), "c"), 1);
	expect("basename trailing slashes", streq(ariel_basename("/a/b//"), "b"), 1);
	expect("basename /", streq(ariel_basename("/"), "/"), 1);
	expect("basename ///", streq(ariel_basename("///"), "/"), 1);
	expect("basename no slash", streq(ariel_basename("file"), "file"), 1);
	expect("basename empty", streq(ariel_basename(""), "."), 1);
	expect("basename null", streq(ariel_basename(NULL), "."), 1);
	static char longname[1100];
	memset(longname, 'x', 1030);
	expect("basename 1030 bytes NULL", ariel_basename(longname) == NULL && err() == 63, 1);
	longname[1023] = 0;
	char *b1023 = ariel_basename(longname);
	expect("basename 1023 bytes fits", b1023 && strlen(b1023) == 1023, 1);
	/* one buffer per thread (research/clean-room/libc.md 12 item 12): another thread's result
	 * lives elsewhere and leaves this thread's text alone */
	char *mine = ariel_basename("/x/main");
	pthread_t bt;
	char *theirs = NULL;
	pthread_create(&bt, NULL, basename_in_thread, &theirs);
	pthread_join(bt, NULL);
	expect("basename: one buffer per thread", theirs && theirs != mine && streq(mine, "main"), 1);

	/* memrchr */
	static const unsigned char bytes[] = { 1, 0xff, 2, 0xff, 3 };
	expect("memrchr last", (const unsigned char *)ariel_memrchr(bytes, 0xff, 5) - bytes, 3);
	expect("memrchr c as unsigned char", (const unsigned char *)ariel_memrchr(bytes, -1, 5) - bytes, 3);
	expect("memrchr within n", (const unsigned char *)ariel_memrchr(bytes, 0xff, 3) - bytes, 1);
	expect("memrchr none", ariel_memrchr(bytes, 9, 5) == NULL, 1);
	expect("memrchr n 0", ariel_memrchr(bytes, 1, 0) == NULL, 1);

	/* the environment */
	expect("getenv unset", ariel_getenv("HOME") == NULL, 1);
	expect("getenv empty name EINVAL", ariel_getenv("") == NULL && err() == 22, 1);
	expect("getenv a=b EINVAL", ariel_getenv("a=b") == NULL && err() == 22, 1);
	expect("setenv", ariel_setenv("LANG", "en", 1), 0);
	char *lang = ariel_getenv("LANG");
	expect("getenv after setenv", streq(lang, "en"), 1);
	expect("setenv no overwrite", ariel_setenv("LANG", "pt", 0), 0);
	expect("value kept", streq(ariel_getenv("LANG"), "en"), 1);
	expect("setenv overwrite shorter", ariel_setenv("LANG", "e", 1), 0);
	expect("value in place", streq(ariel_getenv("LANG"), "e") && ariel_getenv("LANG") == lang, 1);
	expect("setenv overwrite longer", ariel_setenv("LANG", "english", 1), 0);
	expect("new value", streq(ariel_getenv("LANG"), "english"), 1);
	expect("the old pointer still readable", streq(lang, "e"), 1);
	expect("setenv null value EINVAL", ariel_setenv("X", NULL, 1) == -1 && err() == 22, 1);
	expect("setenv name with = EINVAL", ariel_setenv("X=1", "v", 1) == -1 && err() == 22, 1);
	expect("a prefix is not a match", ariel_getenv("LAN") == NULL, 1);
	expect("unsetenv", ariel_unsetenv("LANG"), 0);
	expect("gone", ariel_getenv("LANG") == NULL, 1);
	expect("unsetenv missing 0", ariel_unsetenv("NOPE"), 0);
	expect("unsetenv empty EINVAL", ariel_unsetenv("") == -1 && err() == 22, 1);
	expect("setenv again after unset", ariel_setenv("LANG", "de", 0) == 0 && streq(ariel_getenv("LANG"), "de"), 1);
	char nm[16];
	for (int i = 0; i < 40; i++) {      /* the table grows past its first 16 entries */
		snprintf(nm, sizeof nm, "V%d", i);
		ariel_setenv(nm, nm, 1);
	}
	expect("40 variables", streq(ariel_getenv("V0"), "V0") && streq(ariel_getenv("V39"), "V39"), 1);
	expect("and LANG kept across the growth", streq(ariel_getenv("LANG"), "de"), 1);

	/* gethostname: "" */
	char host[8];
	memset(host, 'z', sizeof host);
	expect("gethostname", ariel_gethostname(host, sizeof host), 0);
	expect("the name is empty", host[0], 0);
	expect("gethostname null 0", ariel_gethostname(NULL, 4), 0);
	expect("gethostname len 0 ENAMETOOLONG", ariel_gethostname(host, 0) == -1 && err() == 63, 1);

	/* syslog keeps the errno */
	ariel_thread()->errno_bsd = 35;
	ariel_syslog(6, "store %s %d (%m) 100%%", "started", 7);
	expect("syslog keeps errno", err(), 35);

	/* directory streams */
	unsigned char type = 0;
	expect("readdir /app0/assets sees a.txt", listed("/app0/assets", "a.txt", &type), 1);
	expect("a.txt is DT_REG", type, 8);
	expect("readdir /app0 sees assets", listed("/app0", "assets", &type), 1);
	expect("assets is DT_DIR", type, 4);
	expect("readdir sees '.'", listed("/app0", ".", NULL), 1);
	expect("opendir null EFAULT", ariel_opendir(NULL) == NULL && err() == 14, 1);
	expect("opendir empty ENOENT", ariel_opendir("") == NULL && err() == 2, 1);
	expect("opendir missing ENOENT", ariel_opendir("/app0/none") == NULL && err() == 2, 1);
	expect("opendir a file ENOTDIR", ariel_opendir("/app0/assets/a.txt") == NULL && err() == 20, 1);
	expect("readdir null EBADF", ariel_readdir(NULL) == NULL && err() == 9, 1);
	expect("closedir null EBADF", ariel_closedir(NULL) == -1 && err() == 9, 1);
	void *d = ariel_opendir("/app0/assets");
	int n = 0;
	ariel_thread()->errno_bsd = 0;
	while (ariel_readdir(d))
		n++;
	expect("three entries (., .., a.txt)", n, 3);
	expect("the end leaves errno 0", err(), 0);
	expect("readdir past the end NULL", ariel_readdir(d) == NULL, 1);
	expect("closedir", ariel_closedir(d), 0);
	/* many entries: more than one getdents buffer */
	expect("mkdir /data/many", ariel_mkdir("/data/many", 0755), 0);
	for (int i = 0; i < 300; i++) {
		snprintf(p, sizeof p, "/data/many/file-with-a-longish-name-%03d", i);
		int fd = ariel_open(p, 0x1 | 0x200, 0644);
		ariel_close(fd);
	}
	d = ariel_opendir("/data/many");
	n = 0;
	int seen299 = 0;
	for (struct ps5_dirent *e; (e = ariel_readdir(d));) {
		n++;
		seen299 |= !strcmp(e->d_name, "file-with-a-longish-name-299");
	}
	ariel_closedir(d);
	expect("302 entries over several buffers", n, 302);
	expect("the last file seen", seen299, 1);

	/* realpath */
	char out[1024];
	expect("realpath /app0/assets/../assets/./a.txt", streq(ariel_realpath("/app0/assets/../assets/./a.txt", out), "/app0/assets/a.txt"), 1);
	expect("realpath //app0///assets/", streq(ariel_realpath("//app0///assets/", out), "/app0/assets"), 1);
	expect("realpath /", streq(ariel_realpath("/", out), "/"), 1);
	expect("realpath /.. stays /", streq(ariel_realpath("/..", out), "/"), 1);
	expect("realpath relative from /", streq(ariel_realpath("app0/assets", out), "/app0/assets"), 1);
	expect("realpath /data/many", streq(ariel_realpath("/data/many", out), "/data/many"), 1);
	expect("realpath missing ENOENT", ariel_realpath("/app0/none", out) == NULL && err() == 2, 1);
	expect("realpath through a file ENOTDIR", ariel_realpath("/app0/assets/a.txt/x", out) == NULL && err() == 20, 1);
	expect("realpath null EINVAL", ariel_realpath(NULL, out) == NULL && err() == 22, 1);
	expect("realpath empty ENOENT", ariel_realpath("", out) == NULL && err() == 2, 1);
	expect("realpath null buffer before libc's heap ENOMEM", ariel_realpath("/app0", NULL) == NULL && err() == 12, 1);
	void *api[10] = { (void *)heap_malloc, (void *)heap_free };
	_sceKernelRtldSetApplicationHeapAPI(api);
	char *r = ariel_realpath("/app0/assets", NULL);
	expect("realpath null buffer from the title's heap", streq(r, "/app0/assets") && g_heap_mallocs == 1, 1);
	heap_free(r);

	/* utime */
	snprintf(p, sizeof p, "/data/many/file-with-a-longish-name-000");
	struct ps5_utimbuf ut = { 1000000000, 1200000000 };
	ariel_thread()->errno_bsd = 44;
	expect("utime", ariel_utime(p, &ut), 0);
	expect("utime keeps errno on success", err(), 44);
	char host_path[600];
	snprintf(host_path, sizeof host_path, "%s/root/data/many/file-with-a-longish-name-000", base);
	struct stat st;
	int sr = stat(host_path, &st);
	if (sr)
		printf("[note] the host file of /data is not at %s; the times are not checked\n", host_path);
	expect("utime set the times", !sr && st.st_mtime == 1200000000 && st.st_atime == 1000000000, 1);
	expect("utime: whole seconds, no nanoseconds", !sr && st.st_mtim.tv_nsec == 0 && st.st_atim.tv_nsec == 0, 1);
	struct ps5_utimbuf old = { -86400 * 400, -7 };          /* both before 1970 */
	expect("utime before 1970", ariel_utime(p, &old), 0);
	expect("utime set the times before 1970", !stat(host_path, &st) && st.st_atime == -86400 * 400 && st.st_mtime == -7 &&
	       st.st_mtim.tv_nsec == 0 && st.st_atim.tv_nsec == 0, 1);
	time_t from = time(NULL);
	expect("utime null = now", ariel_utime(p, NULL), 0);
	time_t to = time(NULL);
	expect("utime null: both times within a second of the clock", !stat(host_path, &st) && st.st_atime >= from - 1 &&
	       st.st_atime <= to + 1 && st.st_mtime >= from - 1 && st.st_mtime <= to + 1, 1);
	expect("utime under /app0 refused", ariel_utime("/app0/assets/a.txt", &ut), -1);
	expect("utime missing ENOENT", ariel_utime("/data/none", &ut) == -1 && err() == 2, 1);

	/* getifaddrs: the board's interfaces in FreeBSD's layouts (research/clean-room/libc.md section 9),
	 * from a fake host list and a fake sysfs: lo (one statistics file only: the others count 0;
	 * the host list's rtnl_link_stats are never read, spec 12 item 8) and eth0 (a MAC, 1000 Mb/s,
	 * IPv4 with the host's broadcast, a second IPv4 with none given, IPv6 link-local) */
	{
		char sys[600], d[700];
		snprintf(sys, sizeof sys, "%s/sysnet", base);
		mkdir(sys, 0755);
		static const char *const dirs[] = { "lo", "lo/statistics", "eth0", "eth0/statistics" };
		for (unsigned i = 0; i < 4; i++) {
			snprintf(d, sizeof d, "%s/%s", sys, dirs[i]);
			mkdir(d, 0755);
		}
		static const char *const files[][2] = {
			{ "lo/mtu", "65536\n" }, { "lo/statistics/rx_packets", "7\n" }, { "eth0/mtu", "1500\n" }, { "eth0/speed", "1000\n" },
			{ "eth0/statistics/rx_packets", "11\n" }, { "eth0/statistics/rx_errors", "12\n" },
			{ "eth0/statistics/tx_packets", "13\n" }, { "eth0/statistics/tx_errors", "14\n" },
			{ "eth0/statistics/collisions", "15\n" }, { "eth0/statistics/rx_bytes", "16\n" },
			{ "eth0/statistics/tx_bytes", "17\n" }, { "eth0/statistics/multicast", "18\n" },
			{ "eth0/statistics/rx_dropped", "19\n" }, { "eth0/statistics/tx_dropped", "20\n" },
		};
		for (unsigned i = 0; i < sizeof files / sizeof files[0]; i++) {
			snprintf(d, sizeof d, "%s/%s", sys, files[i][0]);
			put(d, files[i][1]);
		}
		static struct rtnl_link_stats lo_st = { .rx_packets = 101, .rx_errors = 102, .tx_packets = 103,
							.tx_errors = 104, .collisions = 105, .rx_bytes = 106,
							.tx_bytes = 107, .multicast = 108, .rx_dropped = 109,
							.tx_dropped = 110 };
		static struct rtnl_link_stats en_st = { .rx_packets = 201, .tx_dropped = 210 };
		struct sockaddr_ll lo_ll = { .sll_family = AF_PACKET, .sll_ifindex = 1, .sll_hatype = ARPHRD_LOOPBACK,
					     .sll_halen = 6 };
		struct sockaddr_ll en_ll = { .sll_family = AF_PACKET, .sll_ifindex = 2, .sll_hatype = ARPHRD_ETHER,
					     .sll_halen = 6, .sll_addr = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 } };
		struct sockaddr_in lo4 = { .sin_family = AF_INET }, lo4m = lo4, en4 = lo4, en4m = lo4, en4b = lo4,
				   ex4 = lo4, ex4m = lo4;
		inet_pton(AF_INET, "127.0.0.1", &lo4.sin_addr);
		inet_pton(AF_INET, "255.0.0.0", &lo4m.sin_addr);
		inet_pton(AF_INET, "192.168.1.50", &en4.sin_addr);
		inet_pton(AF_INET, "255.255.255.0", &en4m.sin_addr);
		inet_pton(AF_INET, "192.168.1.255", &en4b.sin_addr);
		inet_pton(AF_INET, "10.1.2.3", &ex4.sin_addr);
		inet_pton(AF_INET, "255.0.0.0", &ex4m.sin_addr);
		struct sockaddr_in6 en6 = { .sin6_family = AF_INET6, .sin6_scope_id = 2 }, en6m = { .sin6_family = AF_INET6 };
		inet_pton(AF_INET6, "fe80::1", &en6.sin6_addr);
		inet_pton(AF_INET6, "ffff:ffff:ffff:ffff::", &en6m.sin6_addr);
		const unsigned lo_f = IFF_UP | IFF_LOOPBACK | IFF_RUNNING | 0x10000u;
		const unsigned en_f = IFF_UP | IFF_BROADCAST | IFF_RUNNING | IFF_MULTICAST | 0x10000u;
		/* glibc's order: the link entries, then IPv4, then IPv6 */
		struct ifaddrs h[6] = {
			{ .ifa_name = "lo", .ifa_flags = lo_f, .ifa_addr = (struct sockaddr *)&lo_ll, .ifa_data = &lo_st },
			{ .ifa_name = "eth0", .ifa_flags = en_f, .ifa_addr = (struct sockaddr *)&en_ll, .ifa_data = &en_st },
			{ .ifa_name = "lo", .ifa_flags = lo_f, .ifa_addr = (struct sockaddr *)&lo4,
			  .ifa_netmask = (struct sockaddr *)&lo4m },
			{ .ifa_name = "eth0", .ifa_flags = en_f, .ifa_addr = (struct sockaddr *)&en4,
			  .ifa_netmask = (struct sockaddr *)&en4m, .ifa_broadaddr = (struct sockaddr *)&en4b },
			{ .ifa_name = "eth0", .ifa_flags = en_f, .ifa_addr = (struct sockaddr *)&ex4,
			  .ifa_netmask = (struct sockaddr *)&ex4m },
			{ .ifa_name = "eth0", .ifa_flags = en_f, .ifa_addr = (struct sockaddr *)&en6,
			  .ifa_netmask = (struct sockaddr *)&en6m },
		};
		for (unsigned i = 0; i + 1 < 6; i++)
			h[i].ifa_next = &h[i + 1];
		ariel_libc_sysfs = sys;
		ariel_libc_ifaddrs = h;

		struct ps5_ifaddrs *ifa = NULL, *e[8] = { 0 };
		expect("getifaddrs", ariel_getifaddrs(&ifa), 0);
		unsigned n = 0;
		for (struct ps5_ifaddrs *p = ifa; p && n < 8; p = p->next)
			e[n++] = p;
		static const char *const want_name[6] = { "lo", "lo", "eth0", "eth0", "eth0", "eth0" };
		static const uint8_t want_fam[6] = { 18, 2, 18, 2, 2, 28 };
		int order = n == 6;
		for (unsigned i = 0; order && i < 6; i++)
			order = streq(e[i]->name, want_name[i]) && ((const uint8_t *)e[i]->addr)[1] == want_fam[i];
		expect("six entries: per interface its link entry, then its addresses (lo; eth0 IPv4, IPv4, IPv6)",
		       order, 1);
		if (order) {
			const uint8_t *dl = e[0]->addr, *dd = e[0]->data;
			uint32_t u32;
			uint64_t u64;
			uint16_t u16;
			memcpy(&u16, dl + 2, 2);
			expect("lo's sockaddr_dl: 56 bytes, AF_LINK, index 1, loopback 0x18, name 2, no address",
			       dl[0] == 56 && dl[1] == 18 && u16 == 1 && dl[4] == 0x18 && dl[5] == 2 && dl[6] == 0 &&
			       !memcmp(dl + 8, "lo", 2) && dl[10] == 0, 1);
			memcpy(&u16, dd + 6, 2);
			memcpy(&u32, dd + 8, 4);
			memcpy(&u64, dd + 24, 8);
			expect("lo's if_data: type 0x18, link up (IFF_UP), 152 bytes, MTU 65536",
			       dd[0] == 0x18 && dd[3] == 0 && dd[4] == 2 && u16 == 152 && u32 == 65536, 1);
			uint64_t c[11];
			/* in packets, in errors, out packets, out errors, collisions, in bytes, out bytes,
			 * in multicasts, in drops, out drops; then out multicasts (88), which Linux lacks */
			static const unsigned off[11] = { 24, 32, 40, 48, 56, 64, 72, 80, 96, 104, 88 };
			int ok = 1;
			for (unsigned i = 0; i < 11; i++) {
				memcpy(&c[i], dd + off[i], 8);
				ok &= c[i] == (i ? 0u : 7u);
			}
			expect("lo's counters: rx_packets 7 from sysfs, every missing file 0 (not the host's stats)", ok, 1);
			expect("lo's flags UP LOOPBACK RUNNING (Linux's LOWER_UP dropped)", e[0]->flags, 0x49);
			const uint8_t *a = e[1]->addr, *m = e[1]->netmask;
			expect("lo's 127.0.0.1 / 255.0.0.0, no destination (no broadcast)",
			       a[0] == 16 && a[4] == 127 && a[7] == 1 && m && m[1] == 2 && m[4] == 255 && m[5] == 0 &&
			       !e[1]->dstaddr && !e[1]->data, 1);

			dl = e[2]->addr;
			dd = e[2]->data;
			memcpy(&u16, dl + 2, 2);
			static const uint8_t mac[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
			expect("eth0's sockaddr_dl: 56 bytes, index 2, Ethernet 6, name 4, its MAC after the name",
			       dl[0] == 56 && dl[1] == 18 && u16 == 2 && dl[4] == 6 && dl[5] == 4 && dl[6] == 6 && dl[7] == 0 &&
			       !memcmp(dl + 8, "eth0", 4) && !memcmp(dl + 12, mac, 6), 1);
			memcpy(&u32, dd + 8, 4);
			memcpy(&u64, dd + 16, 8);
			expect("eth0's if_data: type 6, address 6, header 14, link up (LOWER_UP), MTU 1500, 1e9 baud",
			       dd[0] == 6 && dd[2] == 6 && dd[3] == 14 && dd[4] == 2 && u32 == 1500 && u64 == 1000000000ull, 1);
			ok = 1;
			for (unsigned i = 0; i < 11; i++) {
				memcpy(&c[i], dd + off[i], 8);
				ok &= c[i] == (i < 10 ? 11u + i : 0u);
			}
			expect("eth0's ten counters from sysfs at 24..104, out multicasts 0", ok, 1);
			expect("eth0's flags: Linux's MULTICAST 0x1000 as FreeBSD's 0x8000", e[2]->flags, 0x8043);
			const uint8_t *b = e[3]->dstaddr, *x = e[4]->dstaddr;
			expect("192.168.1.50: the host's broadcast 192.168.1.255",
			       ((const uint8_t *)e[3]->addr)[4] == 192 && b && b[0] == 16 && b[4] == 192 && b[7] == 255, 1);
			expect("10.1.2.3 / 255.0.0.0 with no broadcast given: 10.255.255.255",
			       x && x[4] == 10 && x[5] == 255 && x[6] == 255 && x[7] == 255, 1);
			const uint8_t *s6 = e[5]->addr, *m6 = e[5]->netmask;
			memcpy(&u32, s6 + 24, 4);
			expect("fe80::1: sockaddr_in6 28 bytes, family 28, the address at 8, scope 2 at 24",
			       s6[0] == 28 && s6[1] == 28 && s6[8] == 0xfe && s6[9] == 0x80 && s6[23] == 1 && u32 == 2, 1);
			expect("its netmask /64, no destination", m6 && m6[0] == 28 && m6[1] == 28 && m6[8] == 0xff &&
			       m6[15] == 0xff && m6[16] == 0 && !e[5]->dstaddr, 1);
		}
		ariel_freeifaddrs(ifa);

		/* control: eth0 with no LOWER_UP must read down */
		h[1].ifa_flags = en_f & ~0x10000u;
		ifa = NULL;
		ariel_getifaddrs(&ifa);
		const uint8_t *cd = ifa && ifa->next && ifa->next->next ? ifa->next->next->data : NULL;
		expect("control: eth0 without LOWER_UP is seen down (state 1)", cd && cd[4] == 1, 1);
		ariel_freeifaddrs(ifa);
		h[1].ifa_flags = en_f;
		/* loopback too: its link state is the carrier (IFF_LOWER_UP), not IFF_UP
		 * (research/clean-room/libc.md section 12 item 7) */
		h[0].ifa_flags = lo_f & ~0x10000u;
		ifa = NULL;
		ariel_getifaddrs(&ifa);
		const uint8_t *ld = ifa && ifa->addr && ((const uint8_t *)ifa->addr)[1] == 18 ? ifa->data : NULL;
		expect("lo up without LOWER_UP is seen down (state 1)", ld && ld[4] == 1, 1);
		ariel_freeifaddrs(ifa);
		h[0].ifa_flags = lo_f;
		/* one sysfs counter file gone: that counter 0, the others still sysfs's (spec 12 item 8) */
		snprintf(d, sizeof d, "%s/eth0/statistics/tx_dropped", sys);
		unlink(d);
		ifa = NULL;
		ariel_getifaddrs(&ifa);
		cd = ifa && ifa->next && ifa->next->next ? ifa->next->next->data : NULL;
		uint64_t first = 0, last = 0;
		if (cd) {
			memcpy(&first, cd + 24, 8);
			memcpy(&last, cd + 104, 8);
		}
		expect("a missing counter file counts 0, the others stay sysfs's", cd && first == 11 && last == 0, 1);
		ariel_freeifaddrs(ifa);

		/* nothing listed: NULL and 0 */
		struct ifaddrs none = { .ifa_name = "x" };
		ariel_libc_ifaddrs = &none;
		ifa = (void *)1;
		expect("no entry: NULL, 0", ariel_getifaddrs(&ifa) == 0 && !ifa, 1);
		/* the stops (spec section 9: cases Linux cannot produce), each in a child */
		struct ifaddrs longname = h[2];
		longname.ifa_name = "a-name-of-16-chr";
		longname.ifa_next = NULL;
		struct ifaddrs nomask = h[2];
		nomask.ifa_netmask = NULL;
		nomask.ifa_next = NULL;
		const struct ifaddrs *stops[2] = { &longname, &nomask };
		static const char *const why[2] = { "a 16-byte name stops", "an address with no netmask stops" };
		for (unsigned i = 0; i < 2; i++) {
			fflush(stdout);
			pid_t pid = fork();
			if (!pid) {
				ariel_libc_ifaddrs = stops[i];
				struct ps5_ifaddrs *l;
				ariel_getifaddrs(&l);
				_exit(0);
			}
			int st = 0;
			waitpid(pid, &st, 0);
			expect(why[i], WIFEXITED(st) ? WEXITSTATUS(st) : -1, 9);
		}
		expect("getifaddrs null EFAULT", ariel_getifaddrs(NULL) == -1 && err() == 14, 1);

		/* the host's own list (this machine): lo with its link entry first */
		ariel_libc_ifaddrs = NULL;
		ariel_libc_sysfs = "/sys/class/net";
		ifa = NULL;
		int hr = ariel_getifaddrs(&ifa);
		int lo_link = 0;
		for (struct ps5_ifaddrs *p = ifa; p; p = p->next)
			lo_link |= streq(p->name, "lo") && ((const uint8_t *)p->addr)[1] == 18 && p->data;
		expect("the host's list: lo listed with its link entry", hr == 0 && lo_link, 1);
		ariel_freeifaddrs(ifa);
	}

	/* __srget calls the libc.prx instance's fgetc */
	static const unsigned char stream[] = { 'Q' };
	ariel_libc_internal_fgetc((void *)fake_fgetc);
	expect("__srget through fgetc", ariel_srget((void *)stream), 'Q');

	/* the heap error report (research/clean-room/lot5.md section 3) */
	uint8_t *ms = calloc(1, 0x600);                 /* room past the number for a name with no end */
	char wide[69];
	memset(wide, 'w', 68);                          /* the whole field, 0x3B0 to 0x3F4 */
	wide[68] = 0;
	static const struct { const char *what, *name, *tag; uint32_t number, error; } k_heap[] = {
		{ "a reason for error 1, no number at 0", "render heap", "", 0, 1 },
		{ "a number of one digit, padded to two places", "render heap", " ( 7)", 7, 1 },
		{ "a number of two digits", "render heap", " (42)", 42, 1 },
		{ "a number of ten digits", "render heap", " (3123456789)", 3123456789u, 1 },
		{ "no reason for error 0", "audio heap", " (17)", 17, 0 },
		{ "no reason for error 2", "audio heap", " (17)", 17, 2 },
		{ "no reason for a large error", "audio heap", "", 0, 0xFFFFFFF1u },
		{ "a name that fills its field", NULL, " (1717986918)", 0x66666666, 1 },     /* the number: "ffff" */
		{ "an empty name", "", "", 0, 1 },
	};
	for (size_t i = 0; i < sizeof k_heap / sizeof k_heap[0]; i++) {
		const char *name = k_heap[i].name ? k_heap[i].name : wide;
		memset(ms + 0x3B0, 0, 68);
		memcpy(ms + 0x3B0, name, strlen(name));
		memcpy(ms + 0x3F4, &k_heap[i].number, 4);
		char *said = captured(report, ms, k_heap[i].error), line[96];
		snprintf(line, sizeof line, "heap: %s", k_heap[i].what);
		expect(line, heap_said(said, name, k_heap[i].tag, k_heap[i].error == 1), 1);
		expect("heap: Ariel's line names the block it never read (0x1000 is not mapped)",
		       said && strstr(said, "\n[libc] ") && strstr(said, "block 0x1000,"), 1);
		free(said);
	}
	/* the control: the same comparison with another number expected */
	char *said = captured(report, ms, 1);
	int control2_ok = heap_said(said, "", "", 1) && !heap_said(said, "", " (43)", 1);
	free(said);
	said = captured(report, NULL, 1);
	expect("heap: a null mspace: one warning, no report", said && strstr(said, "[warn] sceLibcInternalHeapError") &&
	       !strstr(said, "[SceLibc]"), 1);
	free(said);
	said = captured(backtrace, "level heap", 0);
	expect("heap: the backtrace line names the heap", said && strstr(said, "[libc] backtrace of heap \"level heap\""), 1);
	free(said);
	free(ms);

	printf("[libc_internal] %d checks, %d bad; controls %s\n", g_checks, g_bad,
	       control_ok && control2_ok ? "failed as they must" : "DID NOT FAIL");
	return g_bad || !control_ok || !control2_ok ? 1 : 0;
}
