// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: process identity, limits and system information, import-coverage
 * batch 3 (research/libkernel-spec/batch3.md; title H's executable imports these under
 * libkernel).
 *
 * The notification request, getrlimit, sysconf, sysctl and sysctlbyname are written from the
 * clean-room specification research/clean-room/kernel_sysinfo.md (2026-12-20) and the public
 * FreeBSD 11.4 sources and manual pages it cites (sysconf(3), sysctl(3), getrlimit(2)); the
 * section numbers below are that file's. The functions kept outside that rewrite (the debug
 * text, the system version, the identity calls, seteuid, system, kill) cite their own sources
 * in their comments.
 *
 * POSIX names return -1 with the title's FreeBSD errno; sce names 0x80020000 | errno.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

#include "process.h"
#include "build_stamp.h"

#define BSD_EPERM   1
#define BSD_ENOENT  2
#define BSD_ESRCH   3
#define BSD_EIO     5
#define BSD_ENOMEM  12
#define BSD_EFAULT  14
#define BSD_ENOTDIR 20
#define BSD_EINVAL  22
#define BSD_ENAMETOOLONG 63

#define SCE_EINVAL  ((int)0x80020016u)
#define SCE_EFAULT  ((int)0x8002000Eu)
#define SCE_EIO     ((int)0x80020005u)
#define SCE_ENOTSUP ((int)0x8002002Du)

int ariel_getpid(void);

static int posix_fail(int e)
{
	ariel_thread()->errno_bsd = e;
	return -1;
}

/* ---- debug output ---- */

/* sceKernelDebugOutText(channel, text) (AnyPS5 System/src/Notification.cpp:20-36): a negative
 * channel EINVAL, a null text EFAULT, else the text written as it is (no newline added) with a
 * "[debug:<channel>] " prefix; 0. Ariel writes it to the run log (stdout, the loader's) */
int sceKernelDebugOutText(int channel, const char *text)
{
	ARIEL_CALL_HOT("%d, %p", channel, (const void *)text);
	if (channel < 0)
		return SCE_EINVAL;
	if (!text)
		return SCE_EFAULT;
	printf("[debug:%d] %s", channel, text);
	fflush(stdout);
	return 0;
}

/* ---- notification (spec 2.1, decision N1-B) ---- */

/* The console's libkernel only writes the request to the notification descriptor and returns 0
 * or that write's error (console note, firmware disassembly): it does not look at the size, kind,
 * device or flags. Ariel has no notification UI yet, so the text goes to the run log. The text
 * sits at byte 45 of the request (sceSysUtilSendSystemNotificationWithText's 3120-byte layout,
 * rank 6); a request too short to hold it, or with no NUL after it, is logged by its size. */
enum { NOTE_TEXT_AT = 45 };

int sceKernelSendNotificationRequest(int device, const void *request, size_t size, int flags)
{
	ARIEL_CALL("%d, %p, %zu, %#x", device, request, size, flags);
	if (!request)
		return SCE_EFAULT;      /* write(2) from an unreadable buffer: EFAULT */
	const char *text = (const char *)request + NOTE_TEXT_AT;
	if (size > NOTE_TEXT_AT && memchr(text, 0, size - NOTE_TEXT_AT))
		printf("[system notification] %s\n", text);
	else
		printf("[system notification] a request of %zu bytes with no text\n", size);
	fflush(stdout);
	return 0;
}

/* sceKernelGetSystemSwVersion(v) (SystemConfiguration.cpp:707-719): {u64 size; char string[0x1C];
 * u32 version}; null answers 0 and writes nothing; the string "01.000.000", the version
 * 0x01000000. The size member is not read or written (AnyPS5 neither). **Open:** what a console of
 * a given firmware answers; a title may compare it */
struct sw_version {
	uint64_t size;
	char string[0x1C];
	uint32_t version;
};
_Static_assert(sizeof(struct sw_version) == 0x28, "AnyPS5 Api.hpp:138 SceKernelSystemSwVersion");

int sceKernelGetSystemSwVersion(struct sw_version *v)
{
	ARIEL_CALL("%p", (void *)v);
	if (!v)
		return 0;
	memset(v->string, 0, sizeof v->string);
	memcpy(v->string, "01.000.000", sizeof "01.000.000");
	v->version = 0x01000000u;
	return 0;
}

/* ---- identity (Process.cpp:684-702, 1285-1289) ---- */

/* the PS5 process runs as user and group 0 in both sources; issetugid 0 */
int ariel_getuid(void) { ARIEL_CALL_HOT(""); return 0; }
int ariel_geteuid(void) { ARIEL_CALL_HOT(""); return 0; }
int ariel_getgid(void) { ARIEL_CALL_HOT(""); return 0; }
int ariel_getegid(void) { ARIEL_CALL_HOT(""); return 0; }
int ariel_issetugid(void) { ARIEL_CALL_HOT(""); return 0; }

/* seteuid: 0 is the id the process has, 0; AnyPS5 throws for any other id (not modelled): Ariel
 * stops the run naming it */
int ariel_seteuid(uint32_t euid)
{
	ARIEL_CALL("%u", euid);
	if (euid != 0) {
		char why[96];
		snprintf(why, sizeof why, "seteuid(%u): a user id other than 0 is not modelled\n", euid);
		ariel_stop(why);
	}
	return 0;
}

/* system(command) (Process.cpp:730-733): no shell on the console; a null command (is there a
 * shell?) 1, any command 127 << 8 ("the shell could not run") */
int ariel_system(const char *command)
{
	ARIEL_CALL("\"%s\"", command ? command : "(null)");
	return command ? 127 << 8 : 1;
}

/* kill(pid, sig) (Signals.cpp:703-708): sig outside 0..128 EINVAL; a pid other than this process,
 * 0 or -this ESRCH; signal 0 checks only, 0. Sending a real signal to itself raises it; Ariel
 * generates no title signal yet (kernel_signal.c), so that stops the run naming it */
int ariel_kill(int pid, int sig)
{
	ARIEL_CALL("%d, %d", pid, sig);
	if (sig < 0 || sig > 128)
		return posix_fail(BSD_EINVAL);
	int self = ariel_getpid();
	if (pid != self && pid != 0 && pid != -self)
		return posix_fail(BSD_ESRCH);
	if (sig == 0)
		return 0;
	char why[96];
	snprintf(why, sizeof why, "kill(%d, %d): delivering a signal to the title is not modelled\n", pid, sig);
	ariel_stop(why);
	return -1;
}

/* ---- limits ---- */

struct ps5_rlimit { int64_t cur, max; };
#define RLIM_INF INT64_MAX

/* FreeBSD's resources 0..14 (sys/sys/resource.h:102-119, RLIM_NLIMITS 15) */
enum { RES_DATA = 2, RES_STACK = 3, RES_NPROC = 7, RES_NOFILE = 8, RES_COUNT = 15 };

/* Table R (spec 3.2): one value per resource, the soft and the hard limit alike. Every resource
 * FreeBSD's process 0 leaves at infinity stays there (init_main.c); DATA, STACK and NPROC are the
 * console note's (firmware 12.70; DATA decided R1); NOFILE is the host's soft limit (decided R2:
 * Ariel's descriptors are the host's, EMFILE comes at its limit). getrlimit and sysconf both read
 * it here, so they always agree. A host query that fails stops the run (decision S2). */
static int64_t limit_of(int resource)
{
	switch (resource) {
	case RES_DATA:
		return 0x800000000;
	case RES_STACK:
		return 0x200000;
	case RES_NPROC:
		return 1604;
	case RES_NOFILE: {
		struct rlimit host;
		if (getrlimit(RLIMIT_NOFILE, &host) != 0) {
			ariel_stop("getrlimit(RLIMIT_NOFILE): the host's descriptor limit could not be read\n");
			return RLIM_INF;
		}
		return host.rlim_cur == RLIM_INFINITY || host.rlim_cur > (rlim_t)RLIM_INF ? RLIM_INF
											  : (int64_t)host.rlim_cur;
	}
	default:
		return RLIM_INF;
	}
}

/* spec 2.2; the checks in FreeBSD 11.4's order (kern_resource.c:783-786, `which` unsigned) */
int ariel_getrlimit(int resource, struct ps5_rlimit *limit)
{
	ARIEL_CALL("%d, %p", resource, (void *)limit);
	if ((unsigned)resource >= RES_COUNT)
		return posix_fail(BSD_EINVAL);
	if (!limit)
		return posix_fail(BSD_EFAULT);
	limit->cur = limit->max = limit_of(resource);
	return 0;
}

#define PS5_PAGE 16384

/* ---- sysconf (spec 2.3, table S in 3.1) ---- */

/* How each FreeBSD 11.4 _SC_ number (include/unistd.h:163-296) is answered. A number with no row
 * is one FreeBSD's sysconf does not know: -1 with EINVAL. Values are FreeBSD's unless the comment
 * names the console note (decisions S1 a-h, 2026-12-20). */
enum sc_how { SC_UNKNOWN = 0, SC_VALUE, SC_HOST };
struct sc_row {
	uint8_t how;
	int32_t value;
};
#define V(x) { SC_VALUE, (x) }
#define HOST { SC_HOST, 0 }
#define POSIX_2001 200112
#define SC_LAST 122
static const struct sc_row sc_rows[SC_LAST + 1] = {
	[1] = V(262144),        /* ARG_MAX: kern.argmax = ARG_MAX (syslimits.h:49); console note */
	[2] = HOST,             /* CHILD_MAX: the NPROC soft limit */
	[3] = V(128),           /* CLK_TCK (include/time.h:53); console note */
	[4] = V(1023),          /* NGROUPS_MAX: kern.ngroups (syslimits.h:58); console note */
	[5] = HOST,             /* OPEN_MAX: the NOFILE soft limit */
	[6] = V(1),             /* JOB_CONTROL */
	[7] = V(-1),            /* SAVED_IDS: kern.saved_ids 0 */
	[8] = V(POSIX_2001),    /* VERSION */
	[9] = V(99), [10] = V(2048), [11] = V(99), [12] = V(1000),     /* BC_* */
	[13] = V(0),            /* COLL_WEIGHTS_MAX: console note (FreeBSD 10), S1-a */
	[14] = V(32), [15] = V(2048), [16] = V(255),    /* EXPR_NEST_MAX, LINE_MAX, RE_DUP_MAX */
	[17] = V(199212), [18] = V(POSIX_2001), [19] = V(-1), [20] = V(1),     /* 2_VERSION .. 2_CHAR_TERM */
	[21] = V(-1), [22] = V(POSIX_2001), [23] = V(-1), [24] = V(-1), [25] = V(POSIX_2001),
	[26] = HOST,            /* STREAM_MAX: the NOFILE soft limit, at most SHRT_MAX */
	[27] = HOST,            /* TZNAME_MAX: pathconf on the zoneinfo directory, ENOENT */
	[28] = V(POSIX_2001), [29] = V(POSIX_2001), [30] = V(-1), [31] = V(POSIX_2001),
	[32] = V(POSIX_2001), [33] = V(POSIX_2001), [34] = V(-1), [35] = V(POSIX_2001),
	[36] = V(POSIX_2001), [37] = V(POSIX_2001), [38] = V(POSIX_2001), [39] = V(POSIX_2001),
	[40] = V(-1), [41] = V(POSIX_2001),
	[42] = V(16),           /* AIO_LISTIO_MAX: console note (FreeBSD 256), S1-b */
	[43] = V(1024), [44] = V(0),    /* AIO_MAX, AIO_PRIO_DELTA_MAX (vfs_aio.c:425-426) */
	[45] = V(2147483647),   /* DELAYTIMER_MAX (kern_time.c:1094) */
	[46] = V(-1),           /* MQ_OPEN_MAX */
	[47] = V(PS5_PAGE),     /* PAGESIZE: hw.pagesize 16384, console note */
	[48] = V(62),           /* RTSIG_MAX (kern_sig.c:248) */
	[49] = V(30),           /* SEM_NSEMS_MAX: console note (FreeBSD -1), S1-c */
	[50] = V(2147483647), [51] = V(128), [52] = V(32),     /* SEM_VALUE_MAX, SIGQUEUE_MAX, TIMER_MAX */
	[56] = V(1024),         /* IOV_MAX: kern.iov_max (syslimits.h:65) */
	[57] = HOST, [58] = HOST,       /* NPROCESSORS_CONF, _ONLN: the host's (decision S3) */
	[59] = V(-1), [60] = V(-1), [61] = V(-1), [62] = V(-1), [63] = V(-1), [64] = V(-1),     /* 2_PBS* */
	[65] = V(POSIX_2001), [66] = V(POSIX_2001), [67] = V(-1), [68] = V(POSIX_2001),
	/* 69 FILE_LOCKING: no case in FreeBSD; 70, 71 GETGR_R_SIZE_MAX, GETPW_R_SIZE_MAX: EINVAL on
	 * the console (console note; FreeBSD -1), S1-d */
	[72] = V(255),          /* HOST_NAME_MAX: MAXHOSTNAMELEN - 1 */
	[73] = V(33),           /* LOGIN_NAME_MAX: MAXLOGNAME */
	[74] = V(POSIX_2001), [75] = V(64), [76] = V(POSIX_2001), [77] = V(1), [78] = V(1),
	[79] = V(POSIX_2001), [80] = V(POSIX_2001), [81] = V(-1), [82] = V(POSIX_2001),
	[83] = V(POSIX_2001), [84] = V(POSIX_2001),
	[85] = V(4), [86] = V(256),     /* THREAD_DESTRUCTOR_ITERATIONS, THREAD_KEYS_MAX */
	[87] = V(POSIX_2001), [88] = V(POSIX_2001), [89] = V(POSIX_2001),
	[90] = V(-1),           /* THREAD_PROCESS_SHARED: console note (FreeBSD 200112), S1-e */
	[91] = V(-1),
	/* 92 THREAD_SPORADIC_SERVER: no case */
	[93] = V(16384),        /* THREAD_STACK_MIN: console note (FreeBSD 2048), S1-f */
	[94] = V(-1), [95] = V(POSIX_2001), [96] = V(POSIX_2001), [97] = V(-1),
	/* 98-100 TRACE_*: no case while _POSIX_TRACE is -1 */
	[101] = V(255),         /* TTY_NAME_MAX: NAME_MAX on devfs; console note */
	[102] = V(-1), [103] = V(-1), [104] = V(-1), [105] = V(1), [106] = V(-1),     /* TYPED_MEMORY_OBJECTS, V6_* */
	[107] = V(64),          /* ATEXIT_MAX: console note (FreeBSD 32), S1-g */
	[108] = V(-1), [109] = V(-1), [110] = V(-1), [111] = V(-1), [112] = V(-1),     /* XOPEN_* */
	[113] = V(-1),          /* XOPEN_SHM: no kern.ipc.shmmin on the console (console note) */
	[114] = V(-1), [115] = V(-1),
	/* 116, 117 XOPEN_VERSION, XOPEN_XCU_VERSION: not defined */
	[118] = V(POSIX_2001),  /* IPV6: console note */
	[119] = V(POSIX_2001),  /* RAW_SOCKETS */
	[120] = V(32),          /* SYMLOOP_MAX: MAXSYMLINKS */
	[121] = HOST,           /* PHYS_PAGES: the host's memory in 16 KiB pages (decision S3) */
	[122] = V(8),           /* CPUSET_SIZE: console note (FreeBSD 32), S1-h */
};
#undef V
#undef HOST

/* the host's processor count (decision S3; also hw.ncpu): stops the run when the host has none */
static int64_t host_processors(int online)
{
	long n = sysconf(online ? _SC_NPROCESSORS_ONLN : _SC_NPROCESSORS_CONF);
	if (n <= 0) {
		ariel_stop(online ? "sysconf(_SC_NPROCESSORS_ONLN): the host's processor count could not be read\n"
				  : "sysconf(_SC_NPROCESSORS_CONF): the host's processor count could not be read\n");
		return 1;
	}
	return n;
}

/* the names answered from the host or a limit (spec 2.3); -1 with errno unchanged for an
 * infinite soft limit (FreeBSD sysconf.c, decision S2) */
static int64_t sysconf_host(int name)
{
	int64_t v;
	switch (name) {
	case 2:
		v = limit_of(RES_NPROC);
		return v == RLIM_INF ? -1 : v;
	case 5:
		v = limit_of(RES_NOFILE);
		return v == RLIM_INF ? -1 : v;
	case 26:
		v = limit_of(RES_NOFILE);
		return v == RLIM_INF ? -1 : v > 32767 ? 32767 : v;     /* SHRT_MAX: __sFILE's short */
	case 27:
		return posix_fail(BSD_ENOENT);  /* no zoneinfo directory for the process (console note) */
	case 57:
	case 58:
		return host_processors(name == 58);
	case 121: {
		long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGESIZE);
		if (pages <= 0 || size <= 0) {
			ariel_stop("sysconf(_SC_PHYS_PAGES): the host's memory size could not be read\n");
			return -1;
		}
		return (int64_t)((unsigned __int128)pages * (unsigned long)size / PS5_PAGE);
	}
	}
	char why[80];
	snprintf(why, sizeof why, "sysconf(%d): marked as answered from the host, but no rule\n", name);
	ariel_stop(why);
	return -1;
}

int64_t ariel_sysconf(int name)
{
	ARIEL_CALL("%d", name);
	if (name < 0 || name > SC_LAST || sc_rows[name].how == SC_UNKNOWN)
		return posix_fail(BSD_EINVAL);
	if (sc_rows[name].how == SC_VALUE)
		return sc_rows[name].value;
	return sysconf_host(name);
}

/* ---- sysctl, sysctlbyname (spec 2.4, 2.5, table K in 3.2) ---- */

/* FreeBSD 11.4's struct kinfo_proc (sys/sys/user.h) at its amd64 size, KINFO_PROC_SIZE 1088
 * (sys/amd64/include/proc.h:70): ki_structsize at 0, ki_layout at 4, ki_pid at 72, ki_ppid at 76,
 * ki_flag at 368 (P_TRACED 0x800), ki_comm (COMMLEN 19 + 1) at 447. Ariel fills the size, the
 * pids and the command name; every other byte stays 0 */
struct kinfo_proc_ps5 {
	int32_t size, layout;
	uint8_t r0[64];
	int32_t pid, ppid;
	uint8_t r1[288];
	int64_t flag;
	uint8_t r2[71];
	char comm[20];
	uint8_t r3[621];
} __attribute__((packed));
_Static_assert(sizeof(struct kinfo_proc_ps5) == 1088, "FreeBSD 11.4 amd64 KINFO_PROC_SIZE");
_Static_assert(__builtin_offsetof(struct kinfo_proc_ps5, pid) == 72 &&
	       __builtin_offsetof(struct kinfo_proc_ps5, flag) == 368 &&
	       __builtin_offsetof(struct kinfo_proc_ps5, comm) == 447, "FreeBSD 11.4 sys/sys/user.h offsets");

static void mib_text(const int *name, unsigned n, char *out, size_t sz)
{
	size_t at = 0;
	out[0] = 0;
	for (unsigned i = 0; i < n && at < sz; i++)
		at += (size_t)snprintf(out + at, sz - at, "%s%d", i ? "." : "", name[i]);
}

/* FreeBSD's top-level numbers 0..9 by name (sys/sys/sysctl.h:828-837) */
static const char *const top_names[10] = {
	"sysctl", "kern", "vm", "vfs", "net", "debug", "hw", "machdep", "user", "p1003_1b",
};

/* a base PS5's model, padded with spaces to 47 characters (console note) */
#define HW_MODEL "100-000001020" "                                  "
_Static_assert(sizeof HW_MODEL == 47 + 1, "hw.model: 47 characters");

/* The two-level leaves Ariel answers (MIB numbers: sys/sys/sysctl.h:828-941). `num` is an int32
 * leaf's value, `text` a fixed string's */
enum leaf_kind { LEAF_TEXT, LEAF_INT, LEAF_VERSION, LEAF_BOOTTIME, LEAF_ARANDOM, LEAF_LOADAVG, LEAF_NCPU };
struct leaf {
	int top, sub;
	const char *name;
	enum leaf_kind kind;
	int32_t num;
	const char *text;
};
static const struct leaf leaves[] = {
	{ 1, 1, "kern.ostype", LEAF_TEXT, 0, "FreeBSD" },               /* FreeBSD; console note */
	{ 1, 2, "kern.osrelease", LEAF_TEXT, 0, "0.0-prototype" },      /* console note, 13.60 */
	{ 1, 3, "kern.osrevision", LEAF_INT, 199506, NULL },            /* BSD (sys/sys/param.h:43) */
	{ 1, 4, "kern.version", LEAF_VERSION, 0, NULL },                /* Ariel's own (decision K1) */
	{ 1, 8, "kern.argmax", LEAF_INT, 262144, NULL },                /* ARG_MAX */
	{ 1, 10, "kern.hostname", LEAF_TEXT, 0, "" },                   /* console note: empty */
	{ 1, 18, "kern.ngroups", LEAF_INT, 1023, NULL },                /* NGROUPS_MAX */
	{ 1, 21, "kern.boottime", LEAF_BOOTTIME, 0, NULL },
	{ 1, 24, "kern.osreldate", LEAF_INT, 900000, NULL },            /* console note (not 11.4's) */
	{ 1, 37, "kern.arandom", LEAF_ARANDOM, 0, NULL },
	{ 2, 2, "vm.loadavg", LEAF_LOADAVG, 0, NULL },
	{ 6, 1, "hw.machine", LEAF_TEXT, 0, "amd64" },
	{ 6, 2, "hw.model", LEAF_TEXT, 0, HW_MODEL },
	{ 6, 3, "hw.ncpu", LEAF_NCPU, 0, NULL },
	{ 6, 7, "hw.pagesize", LEAF_INT, PS5_PAGE, NULL },              /* console note */
};

/* Two-level nodes a PS5 process does not have (console note: ENOENT by MIB; hw.physmem and
 * hw.realmem also by name, decision K6) */
static const int absent_nodes[][2] = {
	{ 1, 6 }, { 1, 7 }, { 1, 12 }, { 1, 27 }, { 1, 32 }, { 6, 4 }, { 6, 5 }, { 6, 11 }, { 6, 12 },
};

/* kern.proc's leaves below {1, 14} (KERN_PROC, sys/sys/sysctl.h) */
enum { KERN_PROC_PID = 1, KERN_PROC_PROC = 8, KERN_PROC_PATHNAME = 12 };

/* the names that are not two-level leaves but answer as a MIB (spec 2.5) */
static const struct {
	const char *name;
	int mib[3];
} proc_names[] = {
	{ "kern.proc.pid", { 1, 14, KERN_PROC_PID } },
	{ "kern.proc.proc", { 1, 14, KERN_PROC_PROC } },
	{ "kern.proc.pathname", { 1, 14, KERN_PROC_PATHNAME } },
};

#define TITLE_PATH "/app0/eboot.bin"    /* where Ariel mounts the executable (decision K2) */
#define TITLE_COMM "eboot.bin"

/* FreeBSD's struct loadavg (sys/sys/resource.h:161-164) and FSCALE (sys/sys/param.h:344-345) */
struct bsd_loadavg {
	uint32_t ldavg[3];
	uint32_t pad;
	int64_t fscale;
};
_Static_assert(sizeof(struct bsd_loadavg) == 24, "FreeBSD struct loadavg");
#define BSD_FSCALE 2048

/* the wall clock at boot, read once so it never drifts between reads (spec 2.4, kern.boottime) */
static struct { int64_t sec, usec; } g_boot;
static char g_version[96];
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void sysinfo_once(void)
{
	struct timespec now, up;
	clock_gettime(CLOCK_REALTIME, &now);
	clock_gettime(CLOCK_BOOTTIME, &up);
	int64_t ns = ((int64_t)now.tv_sec - up.tv_sec) * 1000000000 + (now.tv_nsec - up.tv_nsec);
	g_boot.sec = ns / 1000000000;
	g_boot.usec = (ns % 1000000000) / 1000;
	/* decision K1: Ariel's own string, with the image's commit when the image stamped one
	 * (libs/build_stamp.h) */
	char commit[ARIEL_STAMP_MAX + 1];
	if (ariel_stamp_name(ARIEL_STAMP_IMAGE, 0, commit) == 0)
		snprintf(g_version, sizeof g_version, "Project Ariel (ArielOS %s)", commit);
	else
		snprintf(g_version, sizeof g_version, "Project Ariel (no image stamp)");
}

/* FreeBSD's read rule (kern_sysctl.c:2008-2053): old null reports the size; else at most the
 * capacity is copied, the copied length reported, ENOMEM when the value did not fit */
static int reply(const void *value, size_t n, void *old, size_t *oldlenp)
{
	if (!old) {
		if (oldlenp)
			*oldlenp = n;
		return 0;
	}
	size_t room = oldlenp ? *oldlenp : 0;
	size_t k = room < n ? room : n;
	memcpy(old, value, k);
	if (oldlenp)
		*oldlenp = k;
	return room >= n ? 0 : posix_fail(BSD_ENOMEM);
}

static int reply_leaf(const struct leaf *l, void *old, size_t *oldlenp)
{
	switch (l->kind) {
	case LEAF_TEXT:
		return reply(l->text, strlen(l->text) + 1, old, oldlenp);
	case LEAF_INT:
		return reply(&l->num, sizeof l->num, old, oldlenp);
	case LEAF_VERSION:
		pthread_once(&g_once, sysinfo_once);
		return reply(g_version, strlen(g_version) + 1, old, oldlenp);
	case LEAF_BOOTTIME: {
		pthread_once(&g_once, sysinfo_once);
		int64_t tv[2] = { g_boot.sec, g_boot.usec };    /* FreeBSD struct timeval on amd64 */
		return reply(tv, sizeof tv, old, oldlenp);
	}
	case LEAF_ARANDOM: {
		/* a 256-byte buffer (FreeBSD 11.4 kern_mib.c:155-169): the asked length, at most 256 */
		uint8_t bytes[256];
		size_t n = oldlenp ? (*oldlenp < sizeof bytes ? *oldlenp : sizeof bytes) : 0;
		if (old && n) {
			for (size_t got = 0; got < n;) {
				ssize_t r = getrandom(bytes + got, n - got, 0);
				if (r <= 0) {
					ariel_stop("sysctl(kern.arandom): the host's random source failed\n");
					return -1;
				}
				got += (size_t)r;
			}
		}
		return reply(bytes, n, old, oldlenp);
	}
	case LEAF_LOADAVG: {
		/* the host's averages scaled by FSCALE, 0 when it has none (decision K5) */
		struct bsd_loadavg la = { { 0, 0, 0 }, 0, BSD_FSCALE };
		double host[3];
		int k = getloadavg(host, 3);
		for (int i = 0; i < k && i < 3; i++)
			la.ldavg[i] = (uint32_t)(host[i] * BSD_FSCALE + 0.5);
		return reply(&la, sizeof la, old, oldlenp);
	}
	case LEAF_NCPU: {
		int32_t n = (int32_t)host_processors(1);
		return reply(&n, sizeof n, old, oldlenp);
	}
	}
	return posix_fail(BSD_EINVAL);
}

static void stop_mib(const char *what, const int *name, unsigned namelen)
{
	char mib[24 * 12], why[sizeof mib + 96];
	mib_text(name, namelen, mib, sizeof mib);
	snprintf(why, sizeof why, "sysctl(%s): %s\n", mib, what);
	ariel_stop(why);
}

/* kern.proc.* (spec 2.4): FreeBSD 11.4 kern_proc.c, the level checks in each handler */
static int reply_proc(const int *name, unsigned namelen, void *old, size_t *oldlenp)
{
	int self = ariel_getpid();
	switch (name[2]) {
	case KERN_PROC_PATHNAME:        /* kern_proc.c:2049-2056 */
		if (namelen != 4)
			return posix_fail(BSD_EINVAL);
		if (name[3] != -1 && name[3] != self)
			return posix_fail(BSD_ESRCH);
		return reply(TITLE_PATH, sizeof TITLE_PATH, old, oldlenp);
	case KERN_PROC_PID:             /* kern_proc.c:1433-1440: only this process, -1 included ESRCH */
		if (namelen != 4)
			return posix_fail(BSD_EINVAL);
		if (name[3] != self)
			return posix_fail(BSD_ESRCH);
		break;
	case KERN_PROC_PROC:            /* kern_proc.c:1452-1454; one record (decision K4) */
		if (namelen > 4)
			return posix_fail(BSD_EINVAL);
		break;
	}
	struct kinfo_proc_ps5 kp;
	memset(&kp, 0, sizeof kp);
	kp.size = (int32_t)sizeof kp;
	kp.pid = self;
	kp.ppid = (int32_t)getppid();
	memcpy(kp.comm, TITLE_COMM, sizeof TITLE_COMM);
	return reply(&kp, sizeof kp, old, oldlenp);
}

/* one MIB answered (spec 2.4), after the argument checks of ariel_sysctl */
static int answer_mib(const int *name, unsigned namelen, void *old, size_t *oldlenp, const void *new)
{
	bool absent = name[0] < 0 || (name[0] >= 10 && name[0] <= 255);
	for (size_t i = 0; !absent && i < sizeof absent_nodes / sizeof absent_nodes[0]; i++)
		absent = name[0] == absent_nodes[i][0] && name[1] == absent_nodes[i][1];
	if (absent) {
		if (new)
			stop_mib("a write to a node Ariel does not have", name, namelen);
		return posix_fail(BSD_ENOENT);
	}
	for (size_t i = 0; i < sizeof leaves / sizeof leaves[0]; i++) {
		const struct leaf *l = &leaves[i];
		if (name[0] != l->top || name[1] != l->sub)
			continue;
		if (namelen > 2)
			return posix_fail(BSD_ENOTDIR);         /* below a leaf (kern_sysctl.c:1833; K7) */
		if (new)
			return posix_fail(BSD_EPERM);           /* no CTLFLAG_WR */
		return reply_leaf(l, old, oldlenp);
	}
	if (name[0] == 1 && name[1] == 14 && namelen >= 3 &&
	    (name[2] == KERN_PROC_PID || name[2] == KERN_PROC_PROC || name[2] == KERN_PROC_PATHNAME)) {
		if (new)
			return posix_fail(BSD_EPERM);
		return reply_proc(name, namelen, old, oldlenp);
	}
	stop_mib(new ? "a write to a node Ariel does not model" : "a node Ariel does not model", name, namelen);
	return -1;
}

int ariel_sysctl(const int *name, unsigned namelen, void *old, size_t *oldlenp, const void *new, size_t newlen)
{
	ARIEL_CALL("%p, %u, %p, %p, %p, %zu", (const void *)name, namelen, old, (void *)oldlenp, new, newlen);
	if (namelen > 24 || namelen < 2)        /* CTL_MAXNAME; kern_sysctl.c:1962-1967 */
		return posix_fail(BSD_EINVAL);
	if (!name)
		return posix_fail(BSD_EFAULT);
	return answer_mib(name, namelen, old, oldlenp, new);
}

/* FreeBSD 11.4 sysctlbyname(3): the name turned into a MIB (name2oid, kern_sysctl.c:1075-1125),
 * then answered as sysctl answers it (spec 2.5) */
int ariel_sysctlbyname(const char *name, void *old, size_t *oldlenp, const void *new, size_t newlen)
{
	ARIEL_CALL("\"%.200s\", %p, %p, %p, %zu", name ? name : "(null)", old, (void *)oldlenp, new, newlen);
	if (!name)
		return posix_fail(BSD_EFAULT);
	size_t len = strnlen(name, 1024);
	if (len >= 1024)                        /* MAXPATHLEN */
		return posix_fail(BSD_ENAMETOOLONG);
	/* name2oid stops at an empty component: "kern.osreldate." is "kern.osreldate" */
	size_t used = 0;
	unsigned parts = 0;
	for (size_t at = 0; at < len;) {
		const char *dot = memchr(name + at, '.', len - at);
		size_t end = dot ? (size_t)(dot - name) : len;
		if (end == at)
			break;
		parts++;
		used = end;
		at = end + 1;
	}
	if (parts == 1) {
		for (int i = 0; i < 10; i++)
			if (strlen(top_names[i]) == used && !memcmp(name, top_names[i], used))
				return posix_fail(BSD_EINVAL);  /* a one-level MIB: namelen < 2 */
	}
	for (size_t i = 0; parts >= 2 && i < sizeof leaves / sizeof leaves[0]; i++)
		if (strlen(leaves[i].name) == used && !memcmp(name, leaves[i].name, used)) {
			int mib[2] = { leaves[i].top, leaves[i].sub };
			return answer_mib(mib, 2, old, oldlenp, new);
		}
	for (size_t i = 0; parts >= 2 && i < sizeof proc_names / sizeof proc_names[0]; i++)
		if (strlen(proc_names[i].name) == used && !memcmp(name, proc_names[i].name, used))
			return answer_mib(proc_names[i].mib, 3, old, oldlenp, new);
	if (new) {
		char why[1100];
		snprintf(why, sizeof why, "sysctlbyname(\"%s\"): a write to a node Ariel does not model\n", name);
		ariel_stop(why);
		return -1;
	}
	printf("[sysctl] no node named \"%.200s\": ENOENT\n", name);
	fflush(stdout);
	return posix_fail(BSD_ENOENT);
}
