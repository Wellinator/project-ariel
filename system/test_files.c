// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/kernel_file.c's paths and open / read / close against
 * research/libkernel-spec/files.md. Run by `make -C system check`. A temporary folder stands in for
 * /app0, with a file "Data/Level0.txt" and a file "outside.txt" next to the folder. Exit 0 = every
 * expectation held and the control failed as it must.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); _exit(9); }
/* what WriteAddressFromTimeCounter stores (kernel_apr.c); kernel_time.c is not part of this test */
#define TEST_TIME_COUNTER 0x7C0FFEE123ull
uint64_t sceKernelGetProcessTimeCounter(void) { return TEST_TIME_COUNTER; }

int sceKernelOpen(const char *, int, uint16_t);
int sceKernelAioSubmitReadCommands(void *req, int size, int prio, int32_t *id);
int sceKernelAioSubmitWriteCommands(void *req, int size, int prio, int32_t *id);
void sceKernelAioInitializeParam(void *param);
int sceKernelAioPollRequests(const int32_t *ids, int num, int32_t *states);
int sceKernelAioWaitRequest(int32_t id, int32_t *state, uint32_t *usec);
int sceKernelAioDeleteRequest(int32_t id, int32_t *ret);
int sceKernelClose(int);
int64_t sceKernelRead(int, void *, size_t);
int ariel_open(const char *, int, int);
int ariel_close(int);
int64_t sceKernelLseek(int, int64_t, int);
int64_t sceKernelPread(int, void *, size_t, int64_t);
struct ps5_ts { int64_t tv_sec, tv_nsec; };
struct ps5_stat {
	uint32_t st_dev, st_ino;
	uint16_t st_mode, st_nlink;
	uint32_t st_uid, st_gid, st_rdev;
	struct ps5_ts st_atim, st_mtim, st_ctim;
	int64_t st_size, st_blocks;
	uint32_t st_blksize, st_flags, st_gen;
	int32_t st_lspare;
	struct ps5_ts st_birthtim;
};
int sceKernelStat(const char *, struct ps5_stat *);
int sceKernelFstat(int, struct ps5_stat *);
int ariel_stat(const char *, struct ps5_stat *);
int sceKernelMkdir(const char *, uint16_t);
int64_t sceKernelWrite(int, const void *, size_t);
int64_t ariel_write(int, const void *, size_t);
int sceAppContentInitialize(const void *, void *);
int sceAppContentAppParamGetInt(uint32_t, int32_t *);
int sceAppContentAddcontMount(uint32_t, const void *, void *);
int sceAppContentDownloadDataGetAvailableSpaceKb(const void *, size_t *);
int sceAppContentTemporaryDataMount2(uint32_t, void *);
int sceAppContentTemporaryDataFormat(const void *);
int sceAppContentTemporaryDataGetAvailableSpaceKb(const void *, size_t *);
int sceAppContentTemporaryDataUnmount(const void *);
int sceKernelWriteThrottlingStatus(uint64_t *);
#define AC(e) ((int)(0x80D90000u | (e)))
int ariel_mkdir(const char *, uint16_t);
int ariel_fstat(int, struct ps5_stat *);
int ariel_lstat(const char *, struct ps5_stat *);
int ariel_access(const char *, int);
int ariel_app0_path(const char *, char *, size_t);
int64_t ariel_pread(int, void *, size_t, int64_t);
struct ps5_statfs {
	uint32_t f_version, f_type;
	uint64_t f_flags, f_bsize, f_iosize, f_blocks, f_bfree;
	int64_t f_bavail;
	uint64_t f_files;
	int64_t f_ffree;
	uint64_t f_syncwrites, f_asyncwrites, f_syncreads, f_asyncreads, f_spare[10];
	uint32_t f_namemax, f_owner;
	int32_t f_fsid[2];
	char f_charspare[80], f_fstypename[16], f_mntfromname[88], f_mntonname[88];
};
int ariel_fstatfs(int, struct ps5_statfs *);
int ariel_pipe(int *);
int ariel_tcgetattr(int, void *);
int ariel_tcsetattr(int, int, const void *);
int sceKernelGetdents(int, char *, int);
int ariel_getdents(int, char *, int);
int sceKernelGetdirentries(int, char *, int, int64_t *);
int64_t sceKernelPwrite(int, const void *, size_t, int64_t);
int64_t ariel_pwrite(int, const void *, size_t, int64_t);
int ariel_truncate(const char *, int64_t);
int ariel_flock(int, int);
int sceKernelFtruncate(int, int64_t);
int sceKernelTruncate(const char *, int64_t);
int sceKernelFsync(int);
int sceKernelFdatasync(int);
int ariel_fsync(int);
int sceKernelFchmod(int, uint16_t);
int sceKernelChmod(const char *, uint16_t);
int ariel_chmod(const char *, int);
int sceKernelUtimes(const char *, const void *);
int ariel_utimes(const char *, const void *);
int ariel_futimes(int, const void *);
int sceKernelRename(const char *, const char *);
int ariel_rename(const char *, const char *);
int sceKernelUnlink(const char *);
int ariel_unlink(const char *);
int sceKernelRmdir(const char *);
int ariel_rmdir(const char *);

#define S(e) ((int)(0x80020000u | (e)))
static int g_bad, g_checks;
/* the watchdog: a defect that keeps an APR wait from ever holding leaves the worker in the wait
 * and this thread in sceKernelAprWaitCommandBuffer for good. Each check re-arms the alarm; with no
 * new check for WATCHDOG_S seconds the test names the last check that passed and exits 3 */
#define WATCHDOG_S 60
#define WATCHDOG_CHILD_S 20     /* a `./test_files apr-...` run of its own */
static const char *volatile g_last_check = "(none yet)";

static void watchdog_fired(int sig)
{
	(void)sig;
	char line[400];
	int n = snprintf(line, sizeof line, "[bad] watchdog: no progress for the time limit; the case after \"%s\" hung\n",
			 g_last_check);
	if (n > 0)
		(void)!write(1, line, (size_t)n < sizeof line ? (size_t)n : sizeof line - 1);
	_exit(3);
}

static void watchdog_arm(unsigned seconds)
{
	signal(SIGALRM, watchdog_fired);
	alarm(seconds);
}

static int expect(const char *what, long long got, long long want)
{
	g_last_check = what;
	alarm(WATCHDOG_S);
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	fputs(text, f);
	fclose(f);
}

int sceKernelAprResolveFilepathsToIdsAndFileSizes(const char **, uint32_t, uint32_t *, uint64_t *, uint32_t *);
int sceKernelAprResolveFilepathsWithPrefixToIds(const char *, const char **, uint32_t, uint32_t *, uint32_t *);
int sceKernelAprResolveFilepathsToIdsForEach(const char **, uint32_t, uint32_t *, int *);
int sceKernelAprGetFileSize(uint32_t, uint64_t *);
int sceKernelAprGetFileStat(uint32_t, struct ps5_stat *);
int sceAmprCommandBufferConstructor(void *);
int sceAmprAprCommandBufferConstructor(void *, uint64_t *, uint64_t *);
int sceAmprCommandBufferSetBuffer(void *, void *, uint32_t);
int sceAmprCommandBufferReset(void *);
int sceAmprAprCommandBufferReadFile(void *, uint64_t *, uint64_t *, uint32_t, void *, uint64_t, uint64_t);
int sceKernelAprSubmitCommandBufferAndGetResult(const void *, uint32_t, uint32_t *, uint32_t *);
int sceKernelAprWaitCommandBuffer(uint32_t);
int sceAmprAprCommandBufferDestructor(void *, uint64_t *, uint64_t *);
int sceAmprCommandBufferDestructor(void *);
int sceAmprAmmCommandBufferConstructor(void *);
int sceAmprAmmCommandBufferDestructor(void *);
int ampr_is_amm_buffer(const void *);
void *sceAmprCommandBufferClearBuffer(void *);
uint32_t sceAmprCommandBufferGetSize(const void *);
uint32_t sceAmprCommandBufferGetCurrentOffset(const void *);
uint32_t sceAmprMeasureCommandSizeReadFile(void);
uint64_t sceAmprMeasureCommandSizeWriteKernelEventQueue_04_00(uint64_t, int32_t, uint64_t);
int sceAmprCommandBufferWriteKernelEventQueue_04_00(void *, uint64_t, int32_t, uint64_t, uint64_t);
int sceKernelCreateEqueue(uint64_t *, const char *);
int sceKernelDeleteEqueue(uint64_t);
int sceKernelAddAmprEvent(uint64_t, int, void *);
int sceKernelWaitEqueue(uint64_t, void *, int, int *, const unsigned *);
int sceKernelAddReadEvent(uint64_t, int, size_t, void *);
int sceKernelAddWriteEvent(uint64_t, int, size_t, void *);
int sceKernelDeleteReadEvent(uint64_t, int);
int sceKernelDeleteWriteEvent(uint64_t, int);
int sceKernelCheckReachability(const char *);
const char *ariel_mount_host(const char *);
void sceKernelSync(void);
int ariel_fcntl(int d, int cmd, intptr_t arg);
int ariel_shutdown(int d, int how);
/* sync(2) wrapped at the link (Makefile: -Wl,--wrap=sync) to count sceKernelSync's host sync */
void __real_sync(void);
static int g_syncs;
void __wrap_sync(void)
{
	g_syncs++;
	__real_sync();
}

/* ---- lot 7: what title D records (ampr.c, kernel_apr.c; research/libkernel-spec/apr.md, "Lot 7") ---- */

uint32_t sceAmprCommandBufferGetType(const void *);
void *sceAmprCommandBufferGetBufferBaseAddress(const void *);
uint32_t sceAmprCommandBufferGetNumCommands(const void *);
uint64_t sceAmprMeasureCommandSizeWriteAddress_04_00(uint64_t, uint64_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeWriteAddressFromTimeCounter_04_00(uint64_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(uint64_t, uint8_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(uint64_t, uint8_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeWriteCounter_04_00(uint8_t, uint8_t, uint64_t, uint8_t, uint8_t);
uint64_t sceAmprMeasureCommandSizeWaitOnAddress_04_00(uint64_t, uint64_t, uint8_t, uint8_t);
uint64_t sceAmprMeasureCommandSizeWaitOnCounter_04_00(uint8_t, uint8_t, uint64_t, uint8_t, uint8_t, uint64_t, uint8_t);
uint64_t sceAmprMeasureCommandSizeNop(uint32_t);
uint64_t sceAmprMeasureCommandSizeNopWithData(uint32_t);
uint64_t sceAmprMeasureCommandSizeSetMarker(const char *);
uint64_t sceAmprMeasureCommandSizeSetMarkerWithColor(const char *, uint32_t);
uint64_t sceAmprMeasureCommandSizePushMarker(const char *);
uint64_t sceAmprMeasureCommandSizePushMarkerWithColor(const char *, uint32_t);
uint64_t sceAmprMeasureCommandSizePopMarker(void);
uint64_t sceAmprMeasureCommandSizeReadFileGather(uint64_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeReadFileScatter(void *, uint64_t);
uint64_t sceAmprMeasureCommandSizeReadFileGatherScatter(void *, uint64_t, uint64_t);
uint64_t sceAmprMeasureCommandSizeResetGatherScatterState(void);
uint64_t sceAmprMeasureCommandSizeMapBegin(uint64_t, uint64_t, uint32_t, uint32_t);
uint64_t sceAmprMeasureCommandSizeMapDirectBegin(uint64_t, uint64_t, uint64_t, uint32_t, uint32_t);
uint64_t sceAmprMeasureCommandSizeMapEnd(void);
int sceAmprCommandBufferWriteAddress_04_00(void *, uint64_t, uint64_t, uint64_t);
int sceAmprCommandBufferWriteAddressFromTimeCounter_04_00(void *, uint64_t, uint64_t);
int sceAmprCommandBufferWriteAddressFromCounter_04_00(void *, uint64_t, uint8_t, uint64_t);
int sceAmprCommandBufferWriteAddressFromCounterPair_04_00(void *, uint64_t, uint8_t, uint64_t);
int sceAmprCommandBufferWriteCounter_04_00(void *, uint8_t, uint8_t, uint64_t, uint8_t, uint8_t);
int sceAmprCommandBufferWaitOnAddress_04_00(void *, uint64_t, uint64_t, uint8_t, uint8_t);
int sceAmprCommandBufferWaitOnCounter_04_00(void *, uint8_t, uint8_t, uint64_t, uint8_t, uint8_t, uint64_t, uint8_t);
int sceAmprCommandBufferNop(void *, uint32_t);
int sceAmprCommandBufferNopWithData(void *, uint32_t, const uint32_t *);
int sceAmprCommandBufferConstructNop(void *, int16_t, const void *, uint32_t, const uint32_t *);
int sceAmprCommandBufferSetMarker(void *, const char *);
int sceAmprCommandBufferSetMarkerWithColor(void *, const char *, const uint32_t *);
int sceAmprCommandBufferPushMarker(void *, const char *);
int sceAmprCommandBufferPushMarkerWithColor(void *, const char *, uint32_t);
int sceAmprCommandBufferPopMarker(void *);
int sceAmprCommandBufferConstructMarker(void *, uint32_t, const char *, const uint32_t *);
int sceAmprAprCommandBufferReadFileGather(void *, uint64_t *, uint64_t *, uint64_t, uint64_t);
int sceAmprAprCommandBufferReadFileScatter(void *, uint64_t *, uint64_t *, void *, uint64_t);
int sceAmprAprCommandBufferReadFileGatherScatter(void *, uint64_t *, uint64_t *, void *, uint64_t, uint64_t);
int sceAmprAprCommandBufferResetGatherScatterState(void *, uint64_t *, uint64_t *);
int sceAmprAprCommandBufferMapBegin(void *, uint64_t, uint64_t, int32_t, int32_t);
int sceAmprAprCommandBufferMapDirectBegin(void *, uint64_t, uint64_t, uint64_t, int32_t, int32_t);
int sceAmprAprCommandBufferMapEnd(void *);

#define A(p) ((uint64_t)(uintptr_t)(p))
#define EINVAL7 ((int)0x80020016u)
#define EPERM7 ((int)0x80020001u)

/* the measure answers `bytes`, and recording the same command moves the offset by as much */
#define REC(ob, what, measure, call, bytes) do { \
	uint32_t off_ = sceAmprCommandBufferGetCurrentOffset(ob); \
	expect(what ": measure", (long long)(measure), bytes); \
	expect(what ": record", (call) == 0 ? (long long)(sceAmprCommandBufferGetCurrentOffset(ob) - off_) : -1, bytes); \
} while (0)

static void new_buffer(uint8_t *ob, uint8_t *mem, uint32_t n, uint64_t *g, uint64_t *s)
{
	sceAmprCommandBufferConstructor(ob);
	sceAmprAprCommandBufferConstructor(ob, g, s);
	sceAmprCommandBufferSetBuffer(ob, mem, n);
}

static int submit_wait(uint8_t *ob)
{
	uint32_t res = 7, id = 0;
	if (sceKernelAprSubmitCommandBufferAndGetResult(ob, 0, &res, &id))
		return -1;
	return sceKernelAprWaitCommandBuffer(id);
}

static int becomes(const uint64_t *p, uint64_t v);

/* the title's 0x18-byte command buffer object (apr_cmd.h struct apr_cmdbuf), for a buffer made by hand */
struct t_cmdbuf {
	uint16_t type, recording;
	uint32_t offset, num_commands, size;
	uint8_t *base;
};
_Static_assert(sizeof(struct t_cmdbuf) == 0x18, "apr_cmd.h");

/* submits without waiting for the run */
static void submit_async(uint8_t *ob)
{
	uint32_t res = 0, id = 0;
	sceKernelAprSubmitCommandBufferAndGetResult(ob, 0, &res, &id);
}

/* `./test_files apr-fields` / `apr-mask-held`: counter waits in a process of their own, as a wait
 * that never holds keeps its priority's APR queue forever (research/clean-room/kernel_apr.md 2.1, 2.2).
 * Prints the stage the run reached and counter 11 */
static int apr_sub_counters(const char *mode)
{
	uint8_t ob[0x18], mem[256];
	uint64_t g = 0, s = 0, stage = 0, c11 = 0;
	new_buffer(ob, mem, sizeof mem, &g, &s);
	/* counter 10 = 0x00017FFF: low half 0x7FFF (positive), high half 0x0001 (positive) */
	sceAmprCommandBufferWriteCounter_04_00(ob, 10, 1, 0x00017FFFu, 0, 0);
	if (!strcmp(mode, "apr-mask-held")) {
		/* differs from counter 10 inside the mask: must hold */
		sceAmprCommandBufferWaitOnCounter_04_00(ob, 10, 1, 0x00027ABCu, 0, 1, 0xFFFFF000u, 0);
		sceAmprCommandBufferWriteAddress_04_00(ob, A(&stage), 1, 0);
		submit_async(ob);
		usleep(100000);
		printf("[sub] %s stage %llu\n", mode, (unsigned long long)__atomic_load_n(&stage, __ATOMIC_ACQUIRE));
		return 0;
	}
	/* access 2, compare 5: 0x7FFF > 0x8001 only as signed 16-bit numbers (-32767) */
	sceAmprCommandBufferWaitOnCounter_04_00(ob, 10, 2, 0x8001, 5, 0, 0, 0);
	sceAmprCommandBufferWriteAddress_04_00(ob, A(&stage), 1, 0);
	/* access 3, compare 5: 0x0001 > 0xFFFF only as a signed 16-bit number (-1), not as 32 bits */
	sceAmprCommandBufferWaitOnCounter_04_00(ob, 10, 3, 0xFFFF, 5, 0, 0, 0);
	sceAmprCommandBufferWriteAddress_04_00(ob, A(&stage), 2, 0);
	/* masked: differs from counter 10 only outside the mask 0xFFFFF000, so it holds at once */
	sceAmprCommandBufferWaitOnCounter_04_00(ob, 10, 1, 0x00017ABCu, 0, 1, 0xFFFFF000u, 0);
	sceAmprCommandBufferWriteAddress_04_00(ob, A(&stage), 3, 0);
	/* counter 11 = 0x12FF, then byte 0 add 1: the byte wraps to 0, byte 1 stays 0x12 */
	sceAmprCommandBufferWriteCounter_04_00(ob, 11, 1, 0x12FF, 0, 0);
	sceAmprCommandBufferWriteCounter_04_00(ob, 11, 4, 1, 4, 0);
	sceAmprCommandBufferWriteAddressFromCounter_04_00(ob, A(&c11), 11, 0);
	sceAmprCommandBufferWriteAddress_04_00(ob, A(&stage), 4, 0);
	submit_async(ob);
	becomes(&stage, 4);
	printf("[sub] %s stage %llu counter 11 %#llx\n", mode, (unsigned long long)__atomic_load_n(&stage, __ATOMIC_ACQUIRE),
	       (unsigned long long)__atomic_load_n(&c11, __ATOMIC_ACQUIRE));
	return 0;
}

/* `./test_files apr-gather-fresh` / `apr-gather-same`: a gather read in a second buffer with no read
 * before it stops by name; the same gather after a read in its own buffer runs (the control). The
 * file is made here: the child has no /app0 of the parent's */
static int apr_sub_gather(const char *mode)
{
	char dir[] = "/tmp/ariel-gather-XXXXXX", p[256];
	if (!mkdtemp(dir))
		return 1;
	snprintf(p, sizeof p, "%s/g.bin", dir);
	FILE *f = fopen(p, "wb");
	if (!f)
		return 1;
	fputs("0123456789abcdef", f);
	fclose(f);
	g_ariel.app0_dir = dir;
	const char *paths[1] = { "/app0/g.bin" };
	uint32_t id = 99;
	uint64_t size = 0;
	if (sceKernelAprResolveFilepathsToIdsAndFileSizes(paths, 1, &id, &size, NULL))
		return 1;
	uint8_t ob[0x18], mem[128], d[8] = { 0 };
	uint64_t g = 0, s = 0;
	new_buffer(ob, mem, sizeof mem, &g, &s);
	sceAmprAprCommandBufferReadFile(ob, &g, &s, id, d, 4, 0);
	const uint32_t at = sceAmprCommandBufferGetCurrentOffset(ob);
	sceAmprAprCommandBufferReadFileGather(ob, &g, &s, 4, 8);
	const uint32_t end = sceAmprCommandBufferGetCurrentOffset(ob);
	submit_wait(ob);
	printf("[sub] %s first buffer read \"%.8s\"\n", mode, (const char *)d);
	/* the second buffer: the gather record alone (ampr.c refuses to record it so, hence by hand), or
	 * the read and the gather again */
	struct t_cmdbuf second = { .type = 1, .offset = end - at, .num_commands = 1, .size = end - at, .base = mem + at };
	if (!strcmp(mode, "apr-gather-same"))
		second = (struct t_cmdbuf){ .type = 1, .offset = end, .num_commands = 2, .size = end, .base = mem };
	memset(d, 0, sizeof d);
	submit_wait((uint8_t *)&second);
	printf("[sub] %s ran to the end, read \"%.8s\"\n", mode, (const char *)d);
	return 0;
}

/* `./test_files apr-...`: one buffer whose run must stop by name (ariel_stop above exits 9), or, for
 * the control, must not */
static int apr_sub_run(const char *mode)
{
	uint8_t ob[0x18], mem[64];
	uint64_t g = 0, s = 0, target = 0;
	if (!strcmp(mode, "apr-fields") || !strcmp(mode, "apr-mask-held"))
		return apr_sub_counters(mode);
	if (!strncmp(mode, "apr-gather-", 11))
		return apr_sub_gather(mode);
	if (!strcmp(mode, "apr-counter-255") || !strcmp(mode, "apr-counter-254")) {
		/* a 64-bit wait (access 0) on counter 255 names a counter 256 (kernel_apr.md decision 1);
		 * on 254 it reads 254 and 255, both 0, and holds at once (the control) */
		new_buffer(ob, mem, sizeof mem, &g, &s);
		sceAmprCommandBufferWaitOnCounter_04_00(ob, mode[14] == '5' ? 255 : 254, 0, 0, 0, 0, 0, 0);
		sceAmprCommandBufferWriteAddress_04_00(ob, A(&target), 1, 0);
		submit_wait(ob);
		printf("[sub] %s ran to the end, target %llu\n", mode, (unsigned long long)target);
		return 0;
	}
	if (!strcmp(mode, "apr-amm-full")) {
		static uint8_t many[8193][0x18];
		for (int i = 0; i < 8193; i++)
			sceAmprAmmCommandBufferConstructor(many[i]);
		printf("[sub] %s made 8193 AMM buffers\n", mode);
		return 0;
	}
	if (!strncmp(mode, "apr-amm", 7)) {
		/* the console's sce::Ampr::AmmCommandBuffer: the generic constructor, then the AMM one */
		sceAmprCommandBufferConstructor(ob);
		sceAmprAmmCommandBufferConstructor(ob);
		sceAmprCommandBufferSetBuffer(ob, mem, sizeof mem);
		sceAmprCommandBufferWriteAddress_04_00(ob, A(&target), 1, 0);
		if (!strcmp(mode, "apr-amm-destroyed"))
			sceAmprAmmCommandBufferDestructor(ob);
		submit_wait(ob);
		printf("[sub] %s ran to the end, target %llu\n", mode, (unsigned long long)target);
		return 0;
	}
	new_buffer(ob, mem, strcmp(mode, "apr-overflow") ? sizeof mem : 8, &g, &s);
	if (!strcmp(mode, "apr-at-start"))
		sceAmprCommandBufferWriteAddress_04_00(ob, A(&target), 1, 1);
	else if (!strcmp(mode, "apr-map"))
		sceAmprAprCommandBufferMapBegin(ob, 0x200000000ull, 0x8000, 0, 3);
	else if (!strcmp(mode, "apr-nop-null"))
		sceAmprCommandBufferConstructNop(ob, 0, NULL, 4, NULL);
	else if (!strcmp(mode, "apr-map-offset"))
		sceAmprAprCommandBufferMapDirectBegin(ob, 0x200000000ull, 1ull << 63, 0x8000, 0, 3);
	else if (!strcmp(mode, "apr-overflow"))
		sceAmprCommandBufferWriteAddress_04_00(ob, A(&target), 4, 0);  /* 12 bytes into 8 */
	else
		sceAmprCommandBufferWriteAddress_04_00(ob, A(&target), 1, 0);
	submit_wait(ob);
	printf("[sub] %s ran to the end, target %llu\n", mode, (unsigned long long)target);
	return 0;
}

/* runs this test again in `mode`: its exit code, its output in out */
static int sub_run(const char *mode, char *out, size_t n)
{
	char self[512], cmd[600];
	ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
	out[0] = 0;
	if (k <= 0)
		return -1;
	self[k] = 0;
	snprintf(cmd, sizeof cmd, "'%s' %s", self, mode);
	FILE *f = popen(cmd, "r");
	if (!f)
		return -1;
	size_t got = fread(out, 1, n - 1, f);
	out[got] = 0;
	int st = pclose(f);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* waits up to 2 s for *p to become v */
static int becomes(const uint64_t *p, uint64_t v)
{
	for (int k = 0; k < 2000 && __atomic_load_n(p, __ATOMIC_ACQUIRE) != v; k++)
		usleep(1000);
	return __atomic_load_n(p, __ATOMIC_ACQUIRE) == v;
}

/* 1 when every control failed as it must */
static int apr_lot7(void)
{
	uint8_t ob[0x18], mem[1024], fresh[0x18];
	uint64_t g = 9, s = 9, t[8] = { 0 }, zero = 0, five = 5, done = 0;
	int controls = 1, c;
	char text[200];

	/* the object's getters (AnyPS5 Export.cpp:508-526) */
	sceAmprCommandBufferConstructor(ob);
	expect("l7 type of a generic buffer 0", sceAmprCommandBufferGetType(ob), 0);
	sceAmprAprCommandBufferConstructor(ob, &g, &s);
	expect("l7 type of an APR buffer 1", sceAmprCommandBufferGetType(ob), 1);
	sceAmprCommandBufferSetBuffer(ob, mem, 0x100);
	expect("l7 base address", sceAmprCommandBufferGetBufferBaseAddress(ob) == (void *)mem, 1);
	expect("l7 no commands yet", sceAmprCommandBufferGetNumCommands(ob), 0);

	/* title D's buffer (eboot.bin 0x2baa8d9-0x2baa921): 0x100 bytes, a ReadFile, then value 2 written
	 * on completion */
	uint8_t dd[16];
	memset(dd, 0x55, sizeof dd);
	expect("l7 D: read", sceAmprAprCommandBufferReadFile(ob, &g, &s, 1, dd, 16, 0), 0);
	expect("l7 D: write address", sceAmprCommandBufferWriteAddress_04_00(ob, A(&t[0]), 2, 0), 0);
	expect("l7 D: 40 of the 0x100 bytes, 2 commands", sceAmprCommandBufferGetCurrentOffset(ob) == 40 &&
	       sceAmprCommandBufferGetNumCommands(ob) == 2, 1);
	expect("l7 D: submit and wait", submit_wait(ob), 0);
	expect("l7 D: the file's bytes, then the value", !memcmp(dd, "0123456789abcdef", 16) && t[0] == 2, 1);
	c = !expect("control (must fail): the written value is the read's size", t[0] == 16, 1);
	g_bad -= c;
	controls &= c;

	/* sizes: each measure against the stand-in module's value, and against what the record takes.
	 * The buffer is a program: every record's effect is checked after the run */
	new_buffer(ob, mem, sizeof mem, &g, &s);
	memset(t, 0, sizeof t);
	REC(ob, "l7 write counter 5 = 0x123 (4)", sceAmprMeasureCommandSizeWriteCounter_04_00(5, 1, 0x123, 0, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 5, 1, 0x123, 0, 0), 4);
	REC(ob, "l7 address from counter 5 (12)", sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(A(&t[0]), 5, 0),
	    sceAmprCommandBufferWriteAddressFromCounter_04_00(ob, A(&t[0]), 5, 0), 12);
	REC(ob, "l7 write counter 2 = 0x80000001 (8)", sceAmprMeasureCommandSizeWriteCounter_04_00(2, 1, 0x80000001u, 0, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 2, 1, 0x80000001u, 0, 0), 8);
	REC(ob, "l7 write counter 3 = 0xFFF (4)", sceAmprMeasureCommandSizeWriteCounter_04_00(3, 1, 0xFFF, 0, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 3, 1, 0xFFF, 0, 0), 4);
	REC(ob, "l7 address from pair 2 (8)", sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(A(&t[1]), 2, 0),
	    sceAmprCommandBufferWriteAddressFromCounterPair_04_00(ob, A(&t[1]), 2, 0), 8);
	REC(ob, "l7 counter 2 or 0x10 (8)", sceAmprMeasureCommandSizeWriteCounter_04_00(2, 1, 0x10, 1, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 2, 1, 0x10, 1, 0), 8);
	REC(ob, "l7 counter 2 and-not 1 (8)", sceAmprMeasureCommandSizeWriteCounter_04_00(2, 1, 1, 2, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 2, 1, 1, 2, 0), 8);
	REC(ob, "l7 counter 2 xor 0xF0 (8)", sceAmprMeasureCommandSizeWriteCounter_04_00(2, 1, 0xF0, 3, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 2, 1, 0xF0, 3, 0), 8);
	REC(ob, "l7 counter 2 add 0x20 (8)", sceAmprMeasureCommandSizeWriteCounter_04_00(2, 1, 0x20, 4, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 2, 1, 0x20, 4, 0), 8);
	REC(ob, "l7 counter 2 high half = 0xABCD (8)", sceAmprMeasureCommandSizeWriteCounter_04_00(2, 3, 0xABCD, 0, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 2, 3, 0xABCD, 0, 0), 8);
	REC(ob, "l7 counter 2 top byte add 0x1FF (8)", sceAmprMeasureCommandSizeWriteCounter_04_00(2, 7, 0x1FF, 4, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 2, 7, 0x1FF, 4, 0), 8);
	REC(ob, "l7 address from counter 2 (8)", sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(A(&t[2]), 2, 0),
	    sceAmprCommandBufferWriteAddressFromCounter_04_00(ob, A(&t[2]), 2, 0), 8);
	REC(ob, "l7 write counters 8 and 9 as 64 bits (12)",
	    sceAmprMeasureCommandSizeWriteCounter_04_00(8, 0, 0x1122334455667788ull, 0, 0),
	    sceAmprCommandBufferWriteCounter_04_00(ob, 8, 0, 0x1122334455667788ull, 0, 0), 12);
	REC(ob, "l7 address from pair 8 (12)", sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(A(&t[3]), 8, 0),
	    sceAmprCommandBufferWriteAddressFromCounterPair_04_00(ob, A(&t[3]), 8, 0), 12);
	REC(ob, "l7 write address 3 (8)", sceAmprMeasureCommandSizeWriteAddress_04_00(A(&t[4]), 3, 0),
	    sceAmprCommandBufferWriteAddress_04_00(ob, A(&t[4]), 3, 0), 8);
	REC(ob, "l7 write address 0x3FFFFFFFF (12)", sceAmprMeasureCommandSizeWriteAddress_04_00(A(&t[5]), 0x3FFFFFFFFull, 0),
	    sceAmprCommandBufferWriteAddress_04_00(ob, A(&t[5]), 0x3FFFFFFFFull, 0), 12);
	REC(ob, "l7 write address 64 bits (16)",
	    sceAmprMeasureCommandSizeWriteAddress_04_00(A(&t[6]), 0xFEDCBA9876543210ull, 0),
	    sceAmprCommandBufferWriteAddress_04_00(ob, A(&t[6]), 0xFEDCBA9876543210ull, 0), 16);
	REC(ob, "l7 address from the time counter (8)", sceAmprMeasureCommandSizeWriteAddressFromTimeCounter_04_00(A(&t[7]), 0),
	    sceAmprCommandBufferWriteAddressFromTimeCounter_04_00(ob, A(&t[7]), 0), 8);
	/* waits the run finds satisfied: each form of the record */
	REC(ob, "l7 wait counter 5, masked 16/16 (8)", sceAmprMeasureCommandSizeWaitOnCounter_04_00(5, 1, 0x23, 0, 1, 0xFF, 0),
	    sceAmprCommandBufferWaitOnCounter_04_00(ob, 5, 1, 0x23, 0, 1, 0xFF, 0), 8);
	REC(ob, "l7 wait counter 5 above 0xFF (4)", sceAmprMeasureCommandSizeWaitOnCounter_04_00(5, 1, 0xFF, 1, 0, 0, 0),
	    sceAmprCommandBufferWaitOnCounter_04_00(ob, 5, 1, 0xFF, 1, 0, 0, 0), 4);
	REC(ob, "l7 wait counter 3 = 0xFFF (8)", sceAmprMeasureCommandSizeWaitOnCounter_04_00(3, 1, 0xFFF, 0, 0, 0, 0),
	    sceAmprCommandBufferWaitOnCounter_04_00(ob, 3, 1, 0xFFF, 0, 0, 0, 0), 8);
	REC(ob, "l7 wait counters 8, 9 as 64 bits (12)",
	    sceAmprMeasureCommandSizeWaitOnCounter_04_00(8, 0, 0x1122334455667788ull, 0, 0, 0, 0),
	    sceAmprCommandBufferWaitOnCounter_04_00(ob, 8, 0, 0x1122334455667788ull, 0, 0, 0, 0), 12);
	REC(ob, "l7 wait counter 8, masked 32/32 (12)",
	    sceAmprMeasureCommandSizeWaitOnCounter_04_00(8, 1, 0x55660000u, 0, 1, 0xFFFF0000u, 0),
	    sceAmprCommandBufferWaitOnCounter_04_00(ob, 8, 1, 0x55660000u, 0, 1, 0xFFFF0000u, 0), 12);
	REC(ob, "l7 wait counters 8, 9 masked 64/64 (20)",
	    sceAmprMeasureCommandSizeWaitOnCounter_04_00(8, 0, 0x1100000000000000ull, 0, 1, 0xFF00000000000000ull, 0),
	    sceAmprCommandBufferWaitOnCounter_04_00(ob, 8, 0, 0x1100000000000000ull, 0, 1, 0xFF00000000000000ull, 0), 20);
	/* counter 2's top byte is 0xAA by now: less than 1 only as a signed byte (compare 6) */
	REC(ob, "l7 wait counter 2's top byte signed < 1 (8)", sceAmprMeasureCommandSizeWaitOnCounter_04_00(2, 7, 1, 6, 0, 0, 0),
	    sceAmprCommandBufferWaitOnCounter_04_00(ob, 2, 7, 1, 6, 0, 0, 0), 8);
	REC(ob, "l7 wait address = 0 (8)", sceAmprMeasureCommandSizeWaitOnAddress_04_00(A(&zero), 0, 0, 0),
	    sceAmprCommandBufferWaitOnAddress_04_00(ob, A(&zero), 0, 0, 0), 8);
	REC(ob, "l7 wait address = 3, written above (12)", sceAmprMeasureCommandSizeWaitOnAddress_04_00(A(&t[4]), 3, 0, 1),
	    sceAmprCommandBufferWaitOnAddress_04_00(ob, A(&t[4]), 3, 0, 1), 12);
	REC(ob, "l7 wait address below 2^32 (16)", sceAmprMeasureCommandSizeWaitOnAddress_04_00(A(&five), 1ull << 32, 2, 0),
	    sceAmprCommandBufferWaitOnAddress_04_00(ob, A(&five), 1ull << 32, 2, 0), 16);
	/* what the run skips */
	const uint32_t colour = 0x11223344, nopdata[2] = { 0xAAAAAAAA, 0xBBBBBBBB };
	REC(ob, "l7 set marker \"abc\" (8)", sceAmprMeasureCommandSizeSetMarker("abc"), sceAmprCommandBufferSetMarker(ob, "abc"), 8);
	REC(ob, "l7 set marker with colour (12)", sceAmprMeasureCommandSizeSetMarkerWithColor("abc", colour),
	    sceAmprCommandBufferSetMarkerWithColor(ob, "abc", &colour), 12);
	REC(ob, "l7 push marker \"abcd\" (12)", sceAmprMeasureCommandSizePushMarker("abcd"),
	    sceAmprCommandBufferPushMarker(ob, "abcd"), 12);
	REC(ob, "l7 push marker \"\" with colour (12)", sceAmprMeasureCommandSizePushMarkerWithColor("", colour),
	    sceAmprCommandBufferPushMarkerWithColor(ob, "", colour), 12);
	REC(ob, "l7 pop marker (4)", sceAmprMeasureCommandSizePopMarker(), sceAmprCommandBufferPopMarker(ob), 4);
	uint32_t n0 = sceAmprCommandBufferGetNumCommands(ob);
	memset(text, 'm', sizeof text);
	text[59] = 0;
	REC(ob, "l7 marker of 59 bytes: one record (64)", sceAmprMeasureCommandSizeSetMarker(text),
	    sceAmprCommandBufferConstructMarker(ob, 1, text, NULL), 64);
	expect("l7 marker of 59 bytes: 1 command", sceAmprCommandBufferGetNumCommands(ob) - n0, 1);
	text[59] = 'm';
	text[60] = 0;
	REC(ob, "l7 marker of 60 bytes: 64 + 8", sceAmprMeasureCommandSizePushMarker(text),
	    sceAmprCommandBufferConstructMarker(ob, 2, text, NULL), 72);
	expect("l7 marker of 60 bytes: 2 commands", sceAmprCommandBufferGetNumCommands(ob) - n0, 3);
	text[60] = 'm';
	text[120] = 0;
	REC(ob, "l7 marker of 120 bytes, colour: 64 + 64 + 12", sceAmprMeasureCommandSizePushMarkerWithColor(text, colour),
	    sceAmprCommandBufferConstructMarker(ob, 6, text, &colour), 140);
	expect("l7 marker of 120 bytes: 3 commands", sceAmprCommandBufferGetNumCommands(ob) - n0, 6);
	expect("l7 construct marker 3 pops", sceAmprCommandBufferConstructMarker(ob, 3, NULL, NULL), 0);
	REC(ob, "l7 nop of 3 words (12)", sceAmprMeasureCommandSizeNop(3), sceAmprCommandBufferNop(ob, 3), 12);
	REC(ob, "l7 nop with 2 words of data (12)", sceAmprMeasureCommandSizeNopWithData(3),
	    sceAmprCommandBufferNopWithData(ob, 2, nopdata), 12);
	n0 = sceAmprCommandBufferGetCurrentOffset(ob);
	expect("l7 construct nop: a word and 5 bytes take 16", sceAmprCommandBufferConstructNop(ob, 3, "12345", 5, &colour) == 0 &&
	       sceAmprCommandBufferGetCurrentOffset(ob) - n0 == 16, 1);
	expect("l7 construct nop: the word, the payload, zero padding",
	       !memcmp(mem + sceAmprCommandBufferGetCurrentOffset(ob) - 12, "\x44\x33\x22\x11" "12345\0\0\0", 12), 1);
	REC(ob, "l7 write address 1, last (8)", sceAmprMeasureCommandSizeWriteAddress_04_00(A(&done), 1, 0),
	    sceAmprCommandBufferWriteAddress_04_00(ob, A(&done), 1, 0), 8);
	c = !expect("control (must fail): write address 1 measured as AnyPS5's 32 bytes",
		    (long long)sceAmprMeasureCommandSizeWriteAddress_04_00(A(&done), 1, 0), 32);
	g_bad -= c;
	controls &= c;
	expect("l7 program: submit and wait", submit_wait(ob), 0);
	expect("l7 ran to its last record", done, 1);
	expect("l7 counter 5 into an address", t[0], 0x123);
	expect("l7 counters 2 and 3 as a pair", t[1], 0xFFF80000001ull);
	expect("l7 counter 2 after or, and-not, xor, add, half, byte", t[2], 0xAACD0100u);
	expect("l7 counters 8 and 9 as a pair", t[3], 0x1122334455667788ull);
	expect("l7 write address: 2, 34 and 64 bits", t[4] == 3 && t[5] == 0x3FFFFFFFFull && t[6] == 0xFEDCBA9876543210ull, 1);
	expect("l7 the process time counter", t[7], (long long)TEST_TIME_COUNTER);
	c = !expect("control (must fail): the pair read as counter 2 alone", t[1], 0x80000001u);
	g_bad -= c;
	controls &= c;

	/* waits that hold the run until the title's memory changes (AnyPS5 Apr.cpp:255-267, 649-662):
	 * equal, greater as signed, at or after on a wrapping count */
	uint64_t flag = 0, sflag = ~0ull, wrap = 0xFFFFFFFFFFFFFFF0ull, stage = 0;
	uint32_t res = 0, id = 0;
	new_buffer(ob, mem, sizeof mem, &g, &s);
	sceAmprCommandBufferWaitOnAddress_04_00(ob, A(&flag), 5, 0, 0);
	sceAmprCommandBufferWriteAddress_04_00(ob, A(&stage), 1, 0);
	sceAmprCommandBufferWaitOnAddress_04_00(ob, A(&sflag), 1, 5, 0);
	sceAmprCommandBufferWriteAddress_04_00(ob, A(&stage), 2, 0);
	sceAmprCommandBufferWaitOnAddress_04_00(ob, A(&wrap), 0x10, 4, 0);
	sceAmprCommandBufferWriteAddress_04_00(ob, A(&stage), 3, 0);
	expect("l7 waits: submit", sceKernelAprSubmitCommandBufferAndGetResult(ob, 0, &res, &id), 0);
	usleep(30000);
	expect("l7 wait: held while the address is not 5", __atomic_load_n(&stage, __ATOMIC_ACQUIRE), 0);
	__atomic_store_n(&flag, 5, __ATOMIC_RELEASE);
	expect("l7 wait: runs on once it is 5", becomes(&stage, 1), 1);
	usleep(30000);
	expect("l7 wait: -1 is not greater than 1 as signed", __atomic_load_n(&stage, __ATOMIC_ACQUIRE), 1);
	__atomic_store_n(&sflag, 2, __ATOMIC_RELEASE);
	expect("l7 wait: 2 is", becomes(&stage, 2), 1);
	usleep(30000);
	expect("l7 wait: a count 0x20 behind the reference holds", __atomic_load_n(&stage, __ATOMIC_ACQUIRE), 2);
	__atomic_store_n(&wrap, 0x10, __ATOMIC_RELEASE);
	expect("l7 waits: the buffer ends", sceKernelAprWaitCommandBuffer(id) == 0 && stage == 3, 1);

	/* gather and scatter reads continue the read before them (Export.cpp:425-454, Apr.cpp:548-564).
	 * Big.bin, id 1, is "0123456789abcdef0123" */
	uint8_t d[8], e[4], f[6];
	memset(d, 0x55, sizeof d);
	memset(e, 0x55, sizeof e);
	memset(f, 0x55, sizeof f);
	sceAmprCommandBufferConstructor(ob);
	sceAmprAprCommandBufferConstructor(ob, &g, &s);
	sceAmprCommandBufferSetBuffer(ob, mem, sizeof mem);
	expect("l7 gather before any read EINVAL", sceAmprAprCommandBufferReadFileGather(ob, &g, &s, 4, 8), EINVAL7);
	expect("l7 scatter before any read EINVAL", sceAmprAprCommandBufferReadFileScatter(ob, &g, &s, e, 4), EINVAL7);
	expect("l7 gather-scatter before any read EINVAL",
	       sceAmprAprCommandBufferReadFileGatherScatter(ob, &g, &s, f, 4, 0), EINVAL7);
	expect("l7 read 4 at 2", sceAmprAprCommandBufferReadFile(ob, &g, &s, 1, d, 4, 2), 0);
	REC(ob, "l7 gather 4 at 8 (8)", sceAmprMeasureCommandSizeReadFileGather(4, 8),
	    sceAmprAprCommandBufferReadFileGather(ob, &g, &s, 4, 8), 8);
	REC(ob, "l7 scatter 4 (12)", sceAmprMeasureCommandSizeReadFileScatter(e, 4),
	    sceAmprAprCommandBufferReadFileScatter(ob, &g, &s, e, 4), 12);
	REC(ob, "l7 gather-scatter 4 at 0 (16)", sceAmprMeasureCommandSizeReadFileGatherScatter(f, 4, 0),
	    sceAmprAprCommandBufferReadFileGatherScatter(ob, &g, &s, f, 4, 0), 16);
	REC(ob, "l7 gather 2 at 0x40000 (12)", sceAmprMeasureCommandSizeReadFileGather(2, 0x40000),
	    sceAmprAprCommandBufferReadFileGather(ob, &g, &s, 2, 0x40000), 12);
	expect("l7 gather-scatter at 2^32 measures 20", (long long)sceAmprMeasureCommandSizeReadFileGatherScatter(f, 4, 1ull << 32), 20);
	REC(ob, "l7 reset gather / scatter state (4)", sceAmprMeasureCommandSizeResetGatherScatterState(),
	    sceAmprAprCommandBufferResetGatherScatterState(ob, &g, &s), 4);
	expect("l7 gather after the reset EINVAL", sceAmprAprCommandBufferReadFileGather(ob, &g, &s, 4, 8), EINVAL7);
	expect("l7 reads: submit and wait", submit_wait(ob), 0);
	expect("l7 gather: offset 8, where the read's destination ended", !memcmp(d, "234589ab", 8), 1);
	expect("l7 scatter: from where the gather ended in the file", !memcmp(e, "cdef", 4), 1);
	expect("l7 gather-scatter: its own offset; gather past the end: zero", !memcmp(f, "0123\0\0", 6), 1);
	c = !expect("control (must fail): the scatter read from offset 0", !memcmp(e, "0123", 4), 1);
	g_bad -= c;
	controls &= c;

	/* MapBegin / MapEnd: the checks and what a map allows (Export.cpp:286-316, 402-416); not run */
	new_buffer(ob, mem, sizeof mem, &g, &s);
	expect("l7 map end outside a map EPERM", sceAmprAprCommandBufferMapEnd(ob), EPERM7);
	expect("l7 map of a size off the 16 KiB grid EINVAL", sceAmprAprCommandBufferMapBegin(ob, 0x200000000ull, 0x1000, 0, 3),
	       EINVAL7);
	expect("l7 map at 0 EINVAL", sceAmprAprCommandBufferMapBegin(ob, 0, 0x4000, 0, 3), EINVAL7);
	expect("l7 map with protection bit 2 EINVAL", sceAmprAprCommandBufferMapBegin(ob, 0x200000000ull, 0x4000, 0, 4), EINVAL7);
	REC(ob, "l7 map begin (12)", sceAmprMeasureCommandSizeMapBegin(0x200000000ull, 0x8000, 0, 3),
	    sceAmprAprCommandBufferMapBegin(ob, 0x200000000ull, 0x8000, 0, 3), 12);
	expect("l7 a second begin EPERM", sceAmprAprCommandBufferMapBegin(ob, 0x200000000ull, 0x8000, 0, 3), EPERM7);
	expect("l7 in a map: write on completion EPERM", sceAmprCommandBufferWriteAddress_04_00(ob, A(&done), 1, 0), EPERM7);
	expect("l7 in a map: counter on completion EPERM", sceAmprCommandBufferWriteCounter_04_00(ob, 1, 1, 1, 0, 0), EPERM7);
	expect("l7 in a map: event on completion EPERM", sceAmprCommandBufferWriteKernelEventQueue_04_00(ob, 1, 1, 1, 0), EPERM7);
	expect("l7 in a map: write at start accepted", sceAmprCommandBufferWriteAddress_04_00(ob, A(&done), 1, 1), 0);
	REC(ob, "l7 map end (4)", sceAmprMeasureCommandSizeMapEnd(), sceAmprAprCommandBufferMapEnd(ob), 4);
	REC(ob, "l7 map direct begin (16)", sceAmprMeasureCommandSizeMapDirectBegin(0x200000000ull, 0x4000, 0x8000, 0, 3),
	    sceAmprAprCommandBufferMapDirectBegin(ob, 0x200000000ull, 0x4000, 0x8000, 0, 3), 16);
	expect("l7 map direct with an offset off the grid measures EINVAL",
	       (long long)sceAmprMeasureCommandSizeMapDirectBegin(0x200000000ull, 0x1000, 0x8000, 0, 3), 0x80020016ll);
	expect("l7 map end", sceAmprAprCommandBufferMapEnd(ob), 0);
	expect("l7 map: 5 commands recorded", sceAmprCommandBufferGetNumCommands(ob), 5);

	/* the other checks (Export.cpp:148-166, 300-316, 466-494, 528-618) */
	new_buffer(ob, mem, sizeof mem, &g, &s);
	sceAmprCommandBufferConstructor(fresh);
	expect("l7 write to a null address EINVAL", sceAmprCommandBufferWriteAddress_04_00(ob, 0, 1, 0), EINVAL7);
	expect("l7 write to an address off 8 EINVAL", sceAmprCommandBufferWriteAddress_04_00(ob, A(&done) + 4, 1, 0), EINVAL7);
	expect("l7 write above the address bound EINVAL", sceAmprCommandBufferWriteAddress_04_00(ob, 0xF00000000000ull, 1, 0),
	       EINVAL7);
	expect("l7 write into a null buffer EINVAL", sceAmprCommandBufferWriteAddress_04_00(NULL, A(&done), 1, 0), EINVAL7);
	expect("l7 write with no memory bound EPERM", sceAmprCommandBufferWriteAddress_04_00(fresh, A(&done), 1, 0), EPERM7);
	expect("l7 measure of a null address EINVAL", (long long)sceAmprMeasureCommandSizeWriteAddress_04_00(0, 1, 0), 0x80020016ll);
	expect("l7 time counter to an address off 8 EINVAL",
	       sceAmprCommandBufferWriteAddressFromTimeCounter_04_00(ob, A(&done) + 1, 0), EINVAL7);
	expect("l7 from counter 128 EINVAL", sceAmprCommandBufferWriteAddressFromCounter_04_00(ob, A(&done), 128, 0), EINVAL7);
	expect("l7 pair of an odd counter EINVAL", sceAmprCommandBufferWriteAddressFromCounterPair_04_00(ob, A(&done), 3, 0),
	       EINVAL7);
	expect("l7 pair of an odd counter measures EINVAL",
	       (long long)sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(A(&done), 3, 0), 0x80020016ll);
	expect("l7 write counter 128, access 8, operation 5 EINVAL",
	       sceAmprCommandBufferWriteCounter_04_00(ob, 128, 1, 1, 0, 0) == EINVAL7 &&
	       sceAmprCommandBufferWriteCounter_04_00(ob, 1, 8, 1, 0, 0) == EINVAL7 &&
	       sceAmprCommandBufferWriteCounter_04_00(ob, 1, 1, 1, 5, 0) == EINVAL7, 1);
	expect("l7 wait on address: compare 7, flush 2, null EINVAL",
	       sceAmprCommandBufferWaitOnAddress_04_00(ob, A(&done), 0, 7, 0) == EINVAL7 &&
	       sceAmprCommandBufferWaitOnAddress_04_00(ob, A(&done), 0, 0, 2) == EINVAL7 &&
	       sceAmprCommandBufferWaitOnAddress_04_00(ob, 0, 0, 0, 0) == EINVAL7, 1);
	expect("l7 wait on counter: access 8, compare 7, mask op 2, flush 2 EINVAL",
	       sceAmprCommandBufferWaitOnCounter_04_00(ob, 1, 8, 0, 0, 0, 0, 0) == EINVAL7 &&
	       sceAmprCommandBufferWaitOnCounter_04_00(ob, 1, 1, 0, 7, 0, 0, 0) == EINVAL7 &&
	       sceAmprCommandBufferWaitOnCounter_04_00(ob, 1, 1, 0, 0, 2, 0, 0) == EINVAL7 &&
	       sceAmprCommandBufferWaitOnCounter_04_00(ob, 1, 1, 0, 0, 0, 0, 2) == EINVAL7, 1);
	expect("l7 wait on counter measures: masked 2^32 reference 20, plain 12, mask 0x10000 12",
	       sceAmprMeasureCommandSizeWaitOnCounter_04_00(1, 1, 1ull << 32, 0, 1, 1, 0) == 20 &&
	       sceAmprMeasureCommandSizeWaitOnCounter_04_00(1, 1, 1ull << 32, 0, 0, 0, 0) == 12 &&
	       sceAmprMeasureCommandSizeWaitOnCounter_04_00(1, 1, 1, 0, 1, 0x10000, 0) == 12, 1);
	expect("l7 nop of 0 and of 17 words EINVAL", sceAmprCommandBufferNop(ob, 0) == EINVAL7 &&
	       sceAmprCommandBufferNop(ob, 17) == EINVAL7 && sceAmprMeasureCommandSizeNop(17) == 0x80020016u, 1);
	expect("l7 nop with no memory EPERM before the count", sceAmprCommandBufferNop(fresh, 0), EPERM7);
	expect("l7 nop with 16 words of data EINVAL", sceAmprCommandBufferNopWithData(ob, 16, nopdata), EINVAL7);
	expect("l7 construct nop: 61 bytes, 57 with a word EINVAL",
	       sceAmprCommandBufferConstructNop(ob, 0, text, 61, NULL) == EINVAL7 &&
	       sceAmprCommandBufferConstructNop(ob, 0, text, 57, &colour) == EINVAL7, 1);
	expect("l7 construct nop: 60 bytes fill a record", sceAmprCommandBufferConstructNop(ob, 0, text, 60, NULL) == 0 &&
	       sceAmprCommandBufferGetCurrentOffset(ob) == 64, 1);
	expect("l7 marker: null text, null colour, type 4, type 5 without a colour EINVAL",
	       sceAmprCommandBufferSetMarker(ob, NULL) == EINVAL7 &&
	       sceAmprCommandBufferSetMarkerWithColor(ob, "a", NULL) == EINVAL7 &&
	       sceAmprCommandBufferConstructMarker(ob, 4, "a", &colour) == EINVAL7 &&
	       sceAmprCommandBufferConstructMarker(ob, 5, "a", NULL) == EINVAL7 &&
	       sceAmprMeasureCommandSizePushMarker(NULL) == 0x80020016u, 1);
	expect("l7 pop marker with no memory EPERM", sceAmprCommandBufferPopMarker(fresh), EPERM7);
	expect("l7 gather of 0 bytes measures EINVAL", (long long)sceAmprMeasureCommandSizeReadFileGather(0, 0), 0x80020016ll);

	/* the stops by name, each in a run of its own (kernel_apr.c, ampr.c) */
	char out[2048];
	expect("l7 stop: a write recorded at_start", sub_run("apr-at-start", out, sizeof out) == 9 &&
	       strstr(out, "[stop] APR: WriteAddress recorded at_start") != NULL, 1);
	expect("l7 stop: MapBegin, naming size and address", sub_run("apr-map", out, sizeof out) == 9 &&
	       strstr(out, "[stop] APR: MapBegin of 0x8000 bytes at 0x200000000") != NULL, 1);
	expect("l7 stop: a 12-byte record into 8 bytes", sub_run("apr-overflow", out, sizeof out) == 9 &&
	       strstr(out, "a 12-byte record does not fit: the title bound 8 bytes") != NULL, 1);
	expect("l7 stop: construct nop, a null payload with a length", sub_run("apr-nop-null", out, sizeof out) == 9 &&
	       strstr(out, "[stop] sceAmprCommandBufferConstructNop: a null payload") != NULL, 1);
	expect("l7 stop: map direct, an offset of 2^63", sub_run("apr-map-offset", out, sizeof out) == 9 &&
	       strstr(out, "[stop] sceAmprAprCommandBufferMapDirectBegin: a direct memory offset") != NULL, 1);
	c = !expect("control (must fail): a write on completion stops the run", sub_run("apr-completion", out, sizeof out), 9);
	g_bad -= c;
	controls &= c;
	expect("l7 the control's run reached its end", strstr(out, "[sub] apr-completion ran to the end, target 1") != NULL, 1);

	/* the clean-room rewrite's checks (research/clean-room/kernel_apr.md section 5) */
	expect("l7 fields: the 16-bit halves compare as signed 16-bit numbers, a mask outside the difference holds",
	       sub_run("apr-fields", out, sizeof out) == 0 && strstr(out, "[sub] apr-fields stage 4 ") != NULL, 1);
	expect("l7 fields: add on byte 0 wraps without touching byte 1", strstr(out, "counter 11 0x1200\n") != NULL, 1);
	expect("l7 masked wait: a difference inside the mask holds the run",
	       sub_run("apr-mask-held", out, sizeof out) == 0 && strstr(out, "[sub] apr-mask-held stage 0") != NULL, 1);
	expect("l7 stop: a gather in a second buffer with no read before it",
	       sub_run("apr-gather-fresh", out, sizeof out) == 9 &&
	       strstr(out, "[stop] APR: ReadFileGather with no read before it in this buffer's run") != NULL &&
	       strstr(out, "first buffer read \"012389ab\"") != NULL, 1);
	expect("l7 gather after a read in its own buffer runs (the stop's control)",
	       sub_run("apr-gather-same", out, sizeof out) == 0 && strstr(out, "ran to the end, read \"012389ab\"") != NULL, 1);
	expect("l7 stop: a 64-bit wait on counter 255", sub_run("apr-counter-255", out, sizeof out) == 9 &&
	       strstr(out, "[stop] APR: WaitOnCounter of counter 255 (access 0): a 64-bit read of counter 255") != NULL, 1);
	expect("l7 a 64-bit wait on counter 254 runs (the stop's control)", sub_run("apr-counter-254", out, sizeof out) == 0 &&
	       strstr(out, "[sub] apr-counter-254 ran to the end, target 1") != NULL, 1);
	return controls;
}

/* title F: the AMM command buffer (ampr.c, research/libkernel-spec/apr.md "Title F"); 1 when every
 * control failed as it must */
static int apr_amm(void)
{
	uint8_t ob[0x18], pat[0x18], zero[0x18] = { 0 }, other[0x18];
	int controls = 1, c;
	char out[2048];

	/* the constructor writes none of the object's 0x18 bytes (AnyPS5 1891347 Export.cpp:893-897; the
	 * stand-in at 0x2b0a0) */
	memset(pat, 0xA5, sizeof pat);
	memcpy(ob, pat, sizeof ob);
	expect("amm constructor 0", sceAmprAmmCommandBufferConstructor(ob), 0);
	expect("amm constructor: the 24 bytes unchanged", memcmp(ob, pat, sizeof ob), 0);
	c = !expect("control (must fail): the AMM constructor zeroed the object as the generic one does",
		    memcmp(ob, zero, sizeof ob), 0);
	g_bad -= c;
	controls &= c;
	expect("amm: a member of the set", ampr_is_amm_buffer((void *)ob), 1);
	expect("amm destructor 0", sceAmprAmmCommandBufferDestructor(ob), 0);
	expect("amm destructor: the 24 bytes unchanged", memcmp(ob, pat, sizeof ob), 0);
	expect("amm destroyed: no longer a member", ampr_is_amm_buffer((void *)ob), 0);

	/* the assumed sequence (research/libkernel-spec/apr.md, not sourced): generic constructor,
	 * then the AMM one: type 0, every field 0 */
	sceAmprCommandBufferConstructor(ob);
	expect("amm after the generic constructor 0", sceAmprAmmCommandBufferConstructor(ob), 0);
	expect("amm after the generic constructor: 24 zero bytes", memcmp(ob, zero, sizeof ob), 0);
	expect("amm buffer's type 0", sceAmprCommandBufferGetType(ob), 0);
	expect("amm constructed twice, destroyed once: not a member",
	       sceAmprAmmCommandBufferConstructor(ob) == 0 && sceAmprAmmCommandBufferDestructor(ob) == 0 &&
	       ampr_is_amm_buffer((void *)ob) == 0, 1);
	expect("amm: another object is not a member", ampr_is_amm_buffer((void *)other), 0);
	expect("amm destructor of an object never constructed 0", sceAmprAmmCommandBufferDestructor(other), 0);

	/* null: EINVAL from the constructor (AnyPS5 :894), 0 from the destructor (:900-903) */
	expect("amm constructor null EINVAL", sceAmprAmmCommandBufferConstructor(NULL), EINVAL7);
	expect("amm destructor null 0", sceAmprAmmCommandBufferDestructor(NULL), 0);

	/* an AMM buffer submitted to APR stops by name; one past the stand-in's 8192 stops by name */
	expect("amm stop: submitted to APR", sub_run("apr-amm", out, sizeof out) == 9 &&
	       strstr(out, "[stop] APR: an AMM command buffer (sceAmprAmmCommandBufferConstructor) submitted") != NULL, 1);
	expect("amm stop: 8193 live at once", sub_run("apr-amm-full", out, sizeof out) == 9 &&
	       strstr(out, "[stop] sceAmprAmmCommandBufferConstructor: 8192 AMM command buffers live") != NULL, 1);
	c = !expect("control (must fail): the same buffer, its AMM destructor run before the submit, stops the run",
		    sub_run("apr-amm-destroyed", out, sizeof out), 9);
	g_bad -= c;
	controls &= c;
	expect("amm the control's run reached its end", strstr(out, "[sub] apr-amm-destroyed ran to the end, target 1") != NULL, 1);
	return controls;
}

/* the descriptor unmount_faults holds open across the unmount (unmount_closes_files closes it) */
static int g_temp0_open_fd = -1;

/* TemporaryDataUnmount (title E; research/libSceAppContent-spec.md): the faults of one
 * implementation against AnyPS5 5e58891 Export.cpp:392-402, run with /temp0 mounted at `mp` and
 * its Linux folder at `host`. It leaves /temp0 mounted again, with /temp0/keep.bin. 0 for a correct
 * one */
static int unmount_faults(int (*fn)(const void *), const uint8_t *mp, const char *host)
{
	uint8_t other[16] = "/temp1";
	char kept[1200], opened[1200];
	struct ps5_stat st;
	struct stat ls;
	int faults = 0, fd = sceKernelOpen("/temp0/keep.bin", 0x601, 0644);
	faults += fd < 3;
	sceKernelClose(fd);
	snprintf(kept, sizeof kept, "%s/keep.bin", host);
	snprintf(opened, sizeof opened, "%s/open.bin", host);
	/* a file the title holds open across the unmount (O_WRONLY | O_CREAT | O_TRUNC) */
	g_temp0_open_fd = sceKernelOpen("/temp0/open.bin", 0x601, 0644);
	faults += g_temp0_open_fd < 3;
	faults += fn(NULL) != AC(2);
	faults += fn(other) != AC(4);                           /* another name: NOT_MOUNTED */
	faults += fn(mp) != 0;
	faults += sceKernelStat("/temp0/keep.bin", &st) != S(2);  /* its paths gone */
	faults += stat(kept, &ls) != 0;                         /* its files kept */
	/* the descriptor opened before the unmount still writes, and closes, after it */
	faults += sceKernelWrite(g_temp0_open_fd, "abc", 3) != 3;
	faults += sceKernelClose(g_temp0_open_fd) != 0;
	g_temp0_open_fd = -1;
	faults += stat(opened, &ls) != 0 || ls.st_size != 3;
	faults += fn(mp) != AC(4);                              /* twice: NOT_MOUNTED */
	size_t kb = 5;
	faults += sceAppContentTemporaryDataGetAvailableSpaceKb(mp, &kb) != AC(4) || kb != 5;
	faults += sceAppContentTemporaryDataFormat(mp) != AC(4);
	faults += sceAppContentTemporaryDataMount2(0, (void *)mp) != 0;   /* mounted again ... */
	faults += sceKernelStat("/temp0/keep.bin", &st) != 0;             /* ... the file there */
	if (sceKernelStat("/temp0/keep.bin", &st)) {            /* restore it for the next run */
		fd = sceKernelOpen("/temp0/keep.bin", 0x601, 0644);
		sceKernelClose(fd);
	}
	return faults;
}
/* four defective stand-ins the control runs: success with nothing unmounted, an unmount that
 * empties the folder (a format first), one that does not compare the name, and one that closes the
 * title's open files under /temp0 */
static int unmount_silent(const void *mp)
{
	return mp ? 0 : AC(2);
}
static int unmount_formats(const void *mp)
{
	if (mp && !memcmp(mp, "/temp0", 7))
		sceAppContentTemporaryDataFormat(mp);
	return sceAppContentTemporaryDataUnmount(mp);
}
static int unmount_any_name(const void *mp)
{
	static const uint8_t t0[16] = "/temp0";
	return sceAppContentTemporaryDataUnmount(mp ? t0 : NULL);
}
static int unmount_closes_files(const void *mp)
{
	int r = sceAppContentTemporaryDataUnmount(mp);
	if (r == 0 && g_temp0_open_fd >= 0)
		sceKernelClose(g_temp0_open_fd);
	return r;
}

/* WriteThrottlingStatus (title E; research/libkernel-spec/write-throttling.md): the faults of one
 * implementation against AnyPS5 5e58891 File/src/Stdio.cpp:1438-1443; 0 for a correct one */
static int throttle_faults(int (*fn)(uint64_t *))
{
	uint64_t v[5] = { 1, 2, 3, 4, 0x5555 };
	int faults = fn(v) != 0;
	faults += v[0] != 0xffffffffu || v[1] || v[2] || v[3];
	faults += v[4] != 0x5555;                       /* 32 bytes, not one more */
	faults += fn(NULL) != S(22);                    /* EINVAL */
	return faults;
}
/* two defective stand-ins: the first qword left 0 (a budget of nothing, what title E would read as
 * the lowest tier), and a null status taken as success */
static int throttle_zero(uint64_t *s)
{
	if (!s)
		return S(22);
	memset(s, 0, 32);
	return 0;
}
static int throttle_null_ok(uint64_t *s)
{
	if (s)
		return sceKernelWriteThrottlingStatus(s);
	return 0;
}

/* sceAppContentInitialize from two threads released together; how many answered 0. The library's
 * hook between its BUSY check and its initialized flag set waits 1 ms, so a check and a set made
 * under two lock takes let both threads through (the control: the split lock, on a copy) */
void ariel_app_content_init_hook(void)
{
	usleep(1000);
}
static pthread_barrier_t g_init_gate;
static const uint8_t *g_init_param;
static void *init_racer(void *out)
{
	uint8_t boot[40] = { 0 };
	pthread_barrier_wait(&g_init_gate);
	*(int *)out = sceAppContentInitialize(g_init_param, boot);
	return NULL;
}
static int init_race(const uint8_t *init)
{
	pthread_t th[2];
	int r[2] = { -1, -1 };
	g_init_param = init;
	pthread_barrier_init(&g_init_gate, NULL, 2);
	for (int i = 0; i < 2; i++)
		pthread_create(&th[i], NULL, init_racer, &r[i]);
	for (int i = 0; i < 2; i++)
		pthread_join(th[i], NULL);
	return (r[0] == 0) + (r[1] == 0);
}

/* sceKernelCheckReachability through ".." (research/clean-room/lot6-tests.md, section 9): each target is
 * there, so only a lookup of the names before the ".." can refuse. The number of wrong answers */
#define DOTDOT_CASES 6
static int dotdot_faults(int (*reach)(const char *), int report)
{
	static const struct { const char *what, *path; int want; } row[DOTDOT_CASES] = {
		{ "reach: a missing folder/..", "/app0/attic/../Data/Level0.txt", 2 },
		{ "reach: a missing folder/.., one level down", "/app0/Data/attic/../Level0.txt", 2 },
		{ "reach: two missing folders and two ..", "/app0/sce_sys/attic/box/../../param.json", 2 },
		{ "reach: a file/..", "/app0/sce_sys/param.json/../param.json", 20 },
		{ "reach: one level below a file, climbed out", "/app0/Data/Level0.txt/a/../../Level0.txt", 20 },
		{ "reach: three levels below a file, climbed out", "/app0/Data/Level0.txt/a/b/c/../../../../../sce_sys", 20 },
	};
	int faults = 0;
	for (int k = 0; k < DOTDOT_CASES; k++) {
		int r = reach(row[k].path);
		faults += r != S(row[k].want);
		if (report)
			expect(row[k].what, r, S(row[k].want));
	}
	return faults;
}
/* the stand-in: each "name/.." taken out of the text, the rest asked of the library */
static int reach_by_text(const char *path)
{
	char out[256] = "", in[256], *save = NULL;
	snprintf(in, sizeof in, "%s", path);
	for (char *name = strtok_r(in, "/", &save); name; name = strtok_r(NULL, "/", &save)) {
		if (!strcmp(name, "..")) {
			*strrchr(out, '/') = 0;
		} else {
			strcat(out, "/");
			strcat(out, name);
		}
	}
	return sceKernelCheckReachability(out);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc == 2 && !strncmp(argv[1], "apr-", 4)) {
		g_last_check = argv[1];
		watchdog_arm(WATCHDOG_CHILD_S);
		return apr_sub_run(argv[1]);
	}
	watchdog_arm(WATCHDOG_S);
	char base[] = "/tmp/ariel-files-XXXXXX", app0[256], p[512];
	if (!mkdtemp(base))
		return 1;
	snprintf(app0, sizeof app0, "%s/app0", base);
	mkdir(app0, 0755);
	snprintf(p, sizeof p, "%s/Data", app0);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/Data/Level0.txt", app0);
	put(p, "level zero");
	/* a title id and no download data: /data is made, /download0 is not */
	snprintf(p, sizeof p, "%s/sce_sys", app0);
	mkdir(p, 0755);
	snprintf(p, sizeof p, "%s/sce_sys/param.json", app0);
	put(p, "{\n  \"titleId\": \"TEST00001\",\n  \"contentVersion\": \"01.000.000\",\n  \"userDefinedParam2\": 42\n}\n");
	/* the system root (sdk/PROPOSAL-storage-layout.md); XDG_DATA_HOME is set too, so the
	 * control below sees the old per-title layout if it came back */
	snprintf(p, sizeof p, "%s/xdg", base);
	setenv("XDG_DATA_HOME", p, 1);
	snprintf(p, sizeof p, "%s/root", base);
	setenv("ARIEL_ROOT", p, 1);
	/* under sudo (euid 0 with SUDO_UID) what Ariel makes in the root goes to the owner; the
	 * container runs the tests as root, so the variables are set before the root is first read */
	const int as_root = geteuid() == 0;
	if (as_root) {
		setenv("SUDO_UID", "4321", 1);
		setenv("SUDO_GID", "4322", 1);
	}
	snprintf(p, sizeof p, "%s/outside.txt", base);
	put(p, "outside");
	g_ariel.app0_dir = app0;

	/* control: the check must see a read through a path that leaves /app0 succeed if it did */
	int fd = sceKernelOpen("/app0/../outside.txt", 0, 0);
	int control_ok = !expect("control (must fail): '..' out of /app0 opens", fd >= 0, 1);
	g_bad -= control_ok;
	if (fd >= 0)
		sceKernelClose(fd);

	char buf[32] = { 0 };
	fd = sceKernelOpen("/app0/Data/Level0.txt", 0, 0);
	expect("open exact", fd >= 3, 1);
	expect("read", sceKernelRead(fd, buf, sizeof buf - 1), 10);
	expect("content", !strcmp(buf, "level zero"), 1);
	expect("close", sceKernelClose(fd), 0);
	expect("close again EBADF", sceKernelClose(fd), S(9));
	fd = sceKernelOpen("/app0/data/LEVEL0.TXT", 0, 0);
	expect("open case-insensitive", fd >= 3, 1);
	sceKernelClose(fd);
	fd = sceKernelOpen("\\app0\\Data\\Level0.txt", 0, 0);
	expect("backslashes read as slashes", fd >= 3, 1);
	sceKernelClose(fd);
	expect("missing file ENOENT", sceKernelOpen("/app0/Data/none.txt", 0, 0), S(2));
	expect("unmounted prefix ENOENT", sceKernelOpen("/download0/x.bin", 0, 0), S(2));
	expect("missing file under /data ENOENT", sceKernelOpen("/data/save.bin", 0, 0), S(2));
	expect("relative path ENOENT", sceKernelOpen("Data/Level0.txt", 0, 0), S(2));
	expect("empty path ENOENT", sceKernelOpen("", 0, 0), S(2));
	expect("null path EFAULT", sceKernelOpen(NULL, 0, 0), S(14));
	expect("write open under /app0 EROFS", sceKernelOpen("/app0/Data/Level0.txt", 2, 0), S(30));
	expect("create under /app0 EROFS", sceKernelOpen("/app0/new.txt", 0x201, 0644), S(30));
	expect("access mode 3 EINVAL", sceKernelOpen("/app0/Data/Level0.txt", 3, 0), S(22));
	expect("unknown flag bit EINVAL", sceKernelOpen("/app0/Data/Level0.txt", 0x40000000, 0), S(22));
	char longname[300];
	memset(longname, 'a', sizeof longname);
	memcpy(longname, "/app0/", 6);
	longname[299] = 0;
	expect("component over 255 ENAMETOOLONG", sceKernelOpen(longname, 0, 0), S(63));
	fd = sceKernelOpen("/app0/Data", 0x20000, 0);
	expect("directory open (O_DIRECTORY)", fd >= 3, 1);
	expect("read of a directory EISDIR", sceKernelRead(fd, buf, 4), S(21));
	sceKernelClose(fd);
	expect("close of stdout EPERM", sceKernelClose(1), S(1));
	ariel_thread()->errno_bsd = 0;
	expect("POSIX open of a missing file -1", ariel_open("/app0/none", 0, 0), -1);
	expect("POSIX errno ENOENT 2", ariel_thread()->errno_bsd, 2);
	expect("POSIX close of stdin -1", ariel_close(0), -1);
	expect("POSIX errno EPERM 1", ariel_thread()->errno_bsd, 1);
	/* lseek and stat */
	struct ps5_stat st;
	fd = sceKernelOpen("/app0/Data/Level0.txt", 0, 0);
	expect("lseek to the end = size", sceKernelLseek(fd, 0, 2), 10);
	expect("lseek whence 3 EINVAL", sceKernelLseek(fd, 0, 3), S(22));
	expect("lseek back to 5", sceKernelLseek(fd, 5, 0), 5);
	/* pread: at an offset, the position untouched */
	memset(buf, 0, sizeof buf);
	expect("pread 4 at 6", sceKernelPread(fd, buf, 4, 6), 4);
	expect("pread content", !strcmp(buf, "zero"), 1);
	expect("pread left the position at 5", sceKernelLseek(fd, 0, 1), 5);
	expect("pread past the end reads 0", sceKernelPread(fd, buf, 4, 100), 0);
	expect("pread negative offset EINVAL", sceKernelPread(fd, buf, 4, -1), S(22));
	expect("pread null buffer EFAULT", sceKernelPread(fd, NULL, 4, 0), S(14));
	/* control: a plain read from here gives the bytes at 5, not at 6 */
	memset(buf, 0, sizeof buf);
	sceKernelRead(fd, buf, 4);
	g_checks++;
	if (!strcmp(buf, "zero")) {
		printf("[bad] control: a read from the position gave the pread's bytes\n");
		g_bad++;
	} else {
		printf("[files] control (must differ): a read from the position gives \"%s\", not \"zero\": seen\n", buf);
	}
	sceKernelLseek(fd, 5, 0);
	expect("fstat", sceKernelFstat(fd, &st), 0);
	expect("fstat size", st.st_size, 10);
	expect("fstat mode: a file, read only under /app0", st.st_mode, 0100444);
	expect("fstat null sb EFAULT", sceKernelFstat(fd, NULL), S(14));
	sceKernelClose(fd);
	expect("fstat closed EBADF", sceKernelFstat(fd, &st), S(9));
	expect("POSIX fstat closed -1", ariel_fstat(fd, NULL), -1);
	expect("POSIX fstat: EBADF before EFAULT", ariel_thread()->errno_bsd, 9);
	expect("POSIX fstat of stdout", ariel_fstat(1, &st), 0);
	expect("POSIX fstat null sb -1", ariel_fstat(1, NULL), -1);
	expect("POSIX fstat errno EFAULT", ariel_thread()->errno_bsd, 14);
	expect("stat a folder", sceKernelStat("/app0/data", &st), 0);
	expect("stat folder mode 0555", st.st_mode, 040555);
	expect("stat folder blksize 0x10000", st.st_blksize, 0x10000);
	expect("stat missing ENOENT", sceKernelStat("/app0/none", &st), S(2));
	expect("stat trailing slash on a file ENOTDIR", sceKernelStat("/app0/Data/Level0.txt/", &st), S(20));
	expect("POSIX stat null sb -1", ariel_stat("/app0/Data", NULL), -1);
	expect("POSIX stat errno EFAULT", ariel_thread()->errno_bsd, 14);

	/* /data and mkdir (files.md, sceKernelMkdir) */
	expect("mkdir /data/saves", sceKernelMkdir("/data/saves", 0777), 0);
	snprintf(p, sizeof p, "%s/root/data/saves", base);
	struct stat ls;
	expect("made in the title's folder outside the dump", stat(p, &ls) == 0 && S_ISDIR(ls.st_mode), 1);
	/* /data/homebrew, the homebrew install folder (sdk/PROPOSAL-homebrew-install.md 1A): made with
	 * /data, 0777 past the umask; the title sees a folder (title H's transaction.cpp:573) */
	snprintf(p, sizeof p, "%s/root/data/homebrew", base);
	expect("/data/homebrew made, mode 0777", stat(p, &ls) == 0 && S_ISDIR(ls.st_mode) && (ls.st_mode & 07777) == 0777, 1);
	expect("the title sees /data/homebrew as a folder",
	       ariel_stat("/data/homebrew", &st) == 0 && S_ISDIR(st.st_mode), 1);
	expect("mkdir again EEXIST", sceKernelMkdir("/data/saves", 0777), S(17));
	expect("mkdir trailing slash EEXIST", sceKernelMkdir("/data/saves/", 0777), S(17));
	expect("mkdir the mount root EEXIST", sceKernelMkdir("/data", 0777), S(17));
	expect("mkdir missing parent ENOENT", sceKernelMkdir("/data/a/b", 0777), S(2));

	/* batch 3 (research/libkernel-spec/batch3.md): lstat, access, pread, _fstatfs, pipe, terminals */
	{
		snprintf(p, sizeof p, "%s/root/data/link", base);
		expect("host symlink made", symlink("saves", p), 0);
		struct ps5_stat st;
		expect("lstat /data/link", ariel_lstat("/data/link", &st), 0);
		expect("lstat sees the link itself", st.st_mode & S_IFMT, S_IFLNK);
		expect("stat follows it", ariel_stat("/data/link", &st) == 0 && S_ISDIR(st.st_mode), 1);
		expect("lstat null sb -1", ariel_lstat("/data/link", NULL), -1);
		expect("lstat null sb EFAULT", ariel_thread()->errno_bsd, 14);
		expect("access read under /app0", ariel_access("/app0/Data/Level0.txt", 4), 0);
		expect("access exists", ariel_access("/app0/Data/Level0.txt", 0), 0);
		expect("access write under /app0 -1", ariel_access("/app0/Data/Level0.txt", 2), -1);
		expect("access write under /app0 EROFS", ariel_thread()->errno_bsd, 30);
		expect("access write under /data", ariel_access("/data/saves", 2), 0);
		expect("access execute a directory", ariel_access("/data/saves", 1), 0);
		expect("access mode 8 EINVAL", ariel_access("/data/saves", 8) == -1 && ariel_thread()->errno_bsd == 22, 1);
		expect("access \"\" ENOENT", ariel_access("", 0) == -1 && ariel_thread()->errno_bsd == 2, 1);
		expect("access null EFAULT", ariel_access(NULL, 0) == -1 && ariel_thread()->errno_bsd == 14, 1);
		expect("access missing ENOENT", ariel_access("/data/none", 0) == -1 && ariel_thread()->errno_bsd == 2, 1);
		int d = sceKernelOpen("/app0/Data/Level0.txt", 0, 0);
		char b4[4] = { 0 };
		expect("pread 3 at 1", ariel_pread(d, b4, 3, 1), 3);
		expect("pread bytes", memcmp(b4, "eve", 3), 0);
		expect("pread negative offset EINVAL", ariel_pread(d, b4, 1, -1) == -1 && ariel_thread()->errno_bsd == 22, 1);
		expect("pread bad descriptor EBADF", ariel_pread(-1, b4, 1, 0) == -1 && ariel_thread()->errno_bsd == 9, 1);
		struct ps5_statfs fs;
		memset(&fs, 0xAA, sizeof fs);
		expect("fstatfs /app0 file", ariel_fstatfs(d, &fs), 0);
		expect("fstatfs version", fs.f_version, 0x20030518);
		expect("fstatfs read only under /app0", fs.f_flags & 1, 1);
		expect("fstatfs block size set", fs.f_bsize != 0 && fs.f_blocks != 0, 1);
		expect("fstatfs names zero", fs.f_fstypename[0], 0);
		expect("fstatfs bad descriptor EBADF", ariel_fstatfs(-1, &fs) == -1 && ariel_thread()->errno_bsd == 9, 1);
		expect("tcgetattr a file ENOTTY", ariel_tcgetattr(d, b4) == -1 && ariel_thread()->errno_bsd == 25, 1);
		expect("tcgetattr bad descriptor EBADF", ariel_tcgetattr(-1, b4) == -1 && ariel_thread()->errno_bsd == 9, 1);
		expect("tcsetattr action 5 EINVAL", ariel_tcsetattr(d, 5, b4) == -1 && ariel_thread()->errno_bsd == 22, 1);
		expect("tcsetattr null EFAULT", ariel_tcsetattr(d, 0x10, NULL) == -1 && ariel_thread()->errno_bsd == 14, 1);
		expect("tcsetattr a file ENOTTY", ariel_tcsetattr(d, 0, b4) == -1 && ariel_thread()->errno_bsd == 25, 1);
		sceKernelClose(d);
		int pf[2];
		expect("pipe", ariel_pipe(pf), 0);
		expect("pipe write end", write(pf[1], "ab", 2), 2);
		expect("pipe read end", read(pf[0], b4, 2) == 2 && b4[0] == 'a' && b4[1] == 'b', 1);
		expect("fstatfs a pipe EINVAL", ariel_fstatfs(pf[0], &fs) == -1 && ariel_thread()->errno_bsd == 22, 1);
		close(pf[0]), close(pf[1]);
		/* a character device: FreeBSD devfs_statfs + kern_do_statfs (clean-room spec C2) */
		int dn = sceKernelOpen("/dev/null", 0, 0);
		memset(&fs, 0xAA, sizeof fs);
		expect("fstatfs /dev/null", ariel_fstatfs(dn, &fs), 0);
		expect("fstatfs /dev/null: devfs's values (bsize 512, iosize 512, blocks 2, namemax 255, flags 0)",
		       fs.f_version == 0x20030518 && fs.f_bsize == 512 && fs.f_iosize == 512 && fs.f_blocks == 2 &&
		       fs.f_bfree == 0 && fs.f_bavail == 0 && fs.f_files == 0 && fs.f_ffree == 0 &&
		       fs.f_namemax == 255 && fs.f_flags == 0, 1);
		int fctl = !expect("control (must fail): /dev/null's f_bsize read as 4096", fs.f_bsize, 4096);
		g_bad -= fctl;
		control_ok &= fctl;
		expect("fstatfs null buffer EFAULT", ariel_fstatfs(dn, NULL) == -1 && ariel_thread()->errno_bsd == 14, 1);
		sceKernelClose(dn);
		/* tcsetattr: the attributes pointer is copied in before the descriptor is looked up */
		expect("tcsetattr null on a closed descriptor EFAULT",
		       ariel_tcsetattr(dn, 0, NULL) == -1 && ariel_thread()->errno_bsd == 14, 1);
		fctl = !expect("control (must fail): tcsetattr null on a closed descriptor EBADF",
			       ariel_tcsetattr(dn, 0, NULL) == -1 && ariel_thread()->errno_bsd == 9, 1);
		g_bad -= fctl;
		control_ok &= fctl;
		expect("pipe null EFAULT", ariel_pipe(NULL) == -1 && ariel_thread()->errno_bsd == 14, 1);
	}
	expect("mkdir under /app0 EROFS", sceKernelMkdir("/app0/newdir", 0777), S(30));
	expect("mkdir unmounted ENOENT", sceKernelMkdir("/temp0/x", 0777), S(2));
	expect("mkdir .. out of /data refused", sceKernelMkdir("/data/../escape", 0777) != 0, 1);
	snprintf(p, sizeof p, "%s/root/escape", base);
	expect("nothing made outside /data", stat(p, &ls), -1);
	expect("POSIX mkdir EEXIST -1", ariel_mkdir("/data/saves", 0777), -1);
	expect("POSIX mkdir errno EEXIST", ariel_thread()->errno_bsd, 17);
	fd = sceKernelOpen("/data/saves/slot0.bin", 0x601, 0644);
	expect("create under /data", fd >= 3, 1);
	expect("write under /data", sceKernelWrite(fd, "abc", 3), 3);
	/* the POSIX face (libScePosix write, title A's Il2cppUserAssemblies.prx): bytes, or -1 and errno */
	expect("POSIX write", ariel_write(fd, "de", 2), 2);
	ariel_thread()->errno_bsd = 0;
	expect("POSIX write null buffer -1", ariel_write(fd, NULL, 2), -1);
	expect("POSIX write errno EFAULT", ariel_thread()->errno_bsd, 14);
	sceKernelClose(fd);
	expect("POSIX write to a closed fd -1", ariel_write(fd, "x", 1), -1);
	expect("POSIX write errno EBADF", ariel_thread()->errno_bsd, 9);
	fd = sceKernelOpen("/data/saves/slot0.bin", 0x601, 0644);   /* truncated again: 3 bytes below */
	sceKernelWrite(fd, "abc", 3);
	sceKernelClose(fd);
	expect("stat under /data", sceKernelStat("/data/saves/slot0.bin", &st), 0);
	expect("stat size 3, writable mode kept", st.st_size == 3 && (st.st_mode & 0200), 1);

	/* sudo ownership: the file, the folder and the mount Ariel made are the owner's; control: a
	 * file made beside them without Ariel is root's, so the stat check sees an unowned file */
	if (as_root) {
		struct stat os;
		snprintf(p, sizeof p, "%s/root/data/saves/slot0.bin", base);
		expect("sudo: a file the title created is the owner's",
		       !stat(p, &os) && os.st_uid == 4321 && os.st_gid == 4322, 1);
		snprintf(p, sizeof p, "%s/root/data/saves", base);
		expect("sudo: a folder the title made is the owner's", !stat(p, &os) && os.st_uid == 4321, 1);
		snprintf(p, sizeof p, "%s/root/data", base);
		expect("sudo: the /data mount Ariel made is the owner's", !stat(p, &os) && os.st_uid == 4321, 1);
		snprintf(p, sizeof p, "%s/root/data/homebrew", base);
		expect("sudo: /data/homebrew Ariel made is the owner's", !stat(p, &os) && os.st_uid == 4321, 1);
		snprintf(p, sizeof p, "%s/root/data/saves/plain.bin", base);
		put(p, "x");
		int seen = !stat(p, &os) && os.st_uid == 4321;
		expect("sudo control (must fail): a file made without Ariel is the owner's", seen, 1);
		g_bad -= !seen;
		if (seen)
			control_ok = 0;
		unlink(p);
	} else {
		printf("[files] not root: the sudo ownership checks skipped\n");
	}
	/* the root's rule (ariel_root_resolve): under sudo the owner's home from the password
	 * database, not $HOME; uid 0's entry stands in for the owner's lookup (the container's only
	 * certain entry) in the last check, with $HOME pointing elsewhere */
	{
		char r[512], want[512];
		uid_t ou = 0;
		gid_t og = 0;
		expect("root: $ARIEL_ROOT wins",
		       ariel_root_resolve("/x/r", "/h", NULL, NULL, 1000, r, sizeof r, &ou, &og) == 0 &&
		       !strcmp(r, "/x/r"), 1);
		expect("root: no sudo, $HOME",
		       ariel_root_resolve(NULL, "/h", NULL, NULL, 1000, r, sizeof r, &ou, &og) == 0 &&
		       !strcmp(r, "/h/ariel-lab/root"), 1);
		expect("root: SUDO_UID without euid 0 is ignored",
		       ariel_root_resolve(NULL, "/h", "4321", "4322", 1000, r, sizeof r, &ou, &og) == 0 &&
		       !strcmp(r, "/h/ariel-lab/root"), 1);
		expect("root: SUDO_UID 0 is not a sudo owner",
		       ariel_root_resolve(NULL, "/h", "0", "0", 0, r, sizeof r, &ou, &og) == 0, 1);
		expect("root: a malformed SUDO_UID is not sudo",
		       ariel_root_resolve(NULL, "/h", "43x", NULL, 0, r, sizeof r, &ou, &og) == 0 &&
		       !strcmp(r, "/h/ariel-lab/root"), 1);
		expect("root: sudo with a uid the database lacks keeps $HOME, owner set",
		       ariel_root_resolve(NULL, "/h", "4321", "4322", 0, r, sizeof r, &ou, &og) == 1 &&
		       !strcmp(r, "/h/ariel-lab/root") && ou == 4321 && og == 4322, 1);
		struct passwd *pw = getpwnam("nobody");
		if (pw && pw->pw_uid != 0 && pw->pw_dir[0] == '/') {
			char uid[16];
			snprintf(uid, sizeof uid, "%u", (unsigned)pw->pw_uid);
			snprintf(want, sizeof want, "%s/ariel-lab/root", pw->pw_dir);
			expect("root: under sudo, the owner's home from the database, not $HOME",
			       ariel_root_resolve(NULL, "/root", uid, NULL, 0, r, sizeof r, &ou, &og) == 1 &&
			       !strcmp(r, want) && og == pw->pw_gid, 1);
		} else {
			printf("[files] no \"nobody\" entry: the database home check skipped\n");
		}
	}

	/* sceKernelGetdents / Getdirentries (files-sce.md): /data/saves holds slot0.bin and the folder sub */
	expect("mkdir /data/saves/sub", sceKernelMkdir("/data/saves/sub", 0777), 0);
	{
		char db[1024];
		int64_t dbase = -1;
		int dd = sceKernelOpen("/data/saves", 0x20000, 0);
		expect("open a folder for listing", dd >= 3, 1);
		int dn = sceKernelGetdirentries(dd, db, sizeof db, &dbase);
		expect("getdirentries base 0 at the start", dbase, 0);
		/* walk the records: u32 fileno, u16 reclen, u8 type, u8 namlen, name, 0, packed to 4 */
		int seen = 0, recs_ok = 1;
		unsigned slot_type = 0, sub_type = 0;
		for (int o = 0; o < dn;) {
			uint16_t rl;
			memcpy(&rl, db + o + 4, 2);
			unsigned t = (uint8_t)db[o + 6], nl = (uint8_t)db[o + 7];
			const char *nm = db + o + 8;
			if (rl != ((8 + nl + 1 + 3) & ~3u) || strlen(nm) != nl)
				recs_ok = 0;
			if (!strcmp(nm, "slot0.bin")) slot_type = t;
			if (!strcmp(nm, "sub")) sub_type = t;
			seen++;
			o += rl ? rl : dn;
		}
		expect("getdirentries four records (., .., slot0.bin, sub)", seen, 4);
		expect("records packed, namlen and the 0 right", recs_ok, 1);
		expect("slot0.bin DT_REG", slot_type, 8);
		expect("sub DT_DIR", sub_type, 4);
		int ctl = !expect("control (must fail): slot0.bin read as DT_DIR", slot_type, 4);
		g_bad -= ctl;
		control_ok &= ctl;
		expect("getdents at the end 0", sceKernelGetdents(dd, db, sizeof db), 0);
		/* a 20-byte buffer holds one record (12 or 20 bytes) per call; the position goes on */
		sceKernelLseek(dd, 0, 0);
		int calls = 0, names = 0, last;
		while ((last = sceKernelGetdents(dd, db, 20)) > 0 && calls < 10) {
			calls++;
			names += !strcmp(db + 8, "slot0.bin") && last == 20;
		}
		expect("20-byte buffer: four calls of one record, then 0", calls == 4 && last == 0, 1);
		expect("20-byte buffer: slot0.bin in a 20-byte record", names, 1);
		/* basep: the position from before the call (FreeBSD kern_getdirentries) */
		sceKernelLseek(dd, 0, 0);
		sceKernelGetdirentries(dd, db, 20, &dbase);
		int64_t before = sceKernelLseek(dd, 0, 1), base2 = -1;
		expect("a partial read", sceKernelGetdirentries(dd, db, 20, &base2) > 0, 1);
		int64_t after = sceKernelLseek(dd, 0, 1);
		expect("basep after a partial read: the position before that call", base2, before);
		ctl = !expect("control (must fail): basep is the position after the call", base2, after);
		g_bad -= ctl;
		control_ok &= ctl;
		sceKernelLseek(dd, 0, 0);
		expect("8-byte buffer EINVAL", sceKernelGetdents(dd, db, 8), S(22));
		expect("null buffer EFAULT", sceKernelGetdents(dd, NULL, 64), S(14));
		expect("zero bytes EINVAL", sceKernelGetdents(dd, db, 0), S(22));
		/* getdents, the POSIX row: the same records, -1 and errno for a failure */
		sceKernelLseek(dd, 0, 0);
		int pr = ariel_getdents(dd, db, sizeof db);
		expect("POSIX getdents: the four records' bytes", pr > 0 && pr == 12 + 12 + 20 + 12, 1);
		expect("POSIX getdents at the end 0", ariel_getdents(dd, db, sizeof db), 0);
		ariel_thread()->errno_bsd = 0;
		sceKernelLseek(dd, 0, 0);
		expect("POSIX getdents 8 bytes: -1, errno 22", ariel_getdents(dd, db, 8) == -1 &&
		       ariel_thread()->errno_bsd == 22, 1);
		/* control: the sce row answers the code, not -1, so the check above sees it bound by mistake */
		expect("control: sceKernelGetdents gives the code, not -1", sceKernelGetdents(dd, db, 8) == -1, 0);
		sceKernelClose(dd);
		expect("closed folder EBADF", sceKernelGetdents(dd, db, sizeof db), S(9));
		/* decision D1 (a): FreeBSD's order, the descriptor before the buffer */
		expect("null buffer on a closed folder EBADF (FreeBSD's order)", sceKernelGetdents(dd, NULL, 64), S(9));
		ctl = !expect("control (must fail): null buffer on a closed folder EFAULT", sceKernelGetdents(dd, NULL, 64), S(14));
		g_bad -= ctl;
		control_ok &= ctl;
		dd = sceKernelOpen("/data/saves/slot0.bin", 0, 0);
		expect("a file, not a folder, EINVAL", sceKernelGetdents(dd, db, sizeof db), S(22));
		sceKernelClose(dd);
	}

	/* the tree changes (files.md): pwrite, ftruncate, fsync, truncate, chmod, utimes, rename,
	 * unlink, rmdir; /data/saves holds slot0.bin ("abc") and the empty folder sub */
	{
		struct ps5_stat ts;
		int wd = sceKernelOpen("/data/saves/slot0.bin", 0x2, 0);           /* O_RDWR */
		expect("pwrite 2 bytes at 5", sceKernelPwrite(wd, "XY", 2, 5), 2);
		expect("pwrite negative offset EINVAL", sceKernelPwrite(wd, "X", 1, -1), S(22));
		expect("pwrite null buffer EFAULT", sceKernelPwrite(wd, NULL, 1, 0), S(14));
		/* pwrite, the POSIX row: the same write, -1 and errno for a failure */
		expect("POSIX pwrite 2 bytes at 5", ariel_pwrite(wd, "XY", 2, 5), 2);
		ariel_thread()->errno_bsd = 0;
		expect("POSIX pwrite negative offset: -1, errno 22", ariel_pwrite(wd, "X", 1, -1) == -1 &&
		       ariel_thread()->errno_bsd == 22, 1);
		/* control: the sce row answers the code, not -1 */
		expect("control: sceKernelPwrite gives the code, not -1", sceKernelPwrite(wd, "X", 1, -1) == -1, 0);
		char rb[8] = { 0 };
		expect("pwrite left the position (read from 0)", sceKernelRead(wd, rb, 7), 7);
		expect("pwrite data: abc, two zeros, XY", !memcmp(rb, "abc\0\0XY", 7), 1);
		expect("ftruncate to 4", sceKernelFtruncate(wd, 4), 0);
		expect("ftruncate negative EINVAL", sceKernelFtruncate(wd, -1), S(22));
		expect("fsync", sceKernelFsync(wd), 0);
		expect("POSIX fsync", ariel_fsync(wd), 0);
		expect("fdatasync", sceKernelFdatasync(wd), 0);
		sceKernelFstat(wd, &ts);
		expect("size 4 after ftruncate", ts.st_size, 4);
		expect("fchmod 0600", sceKernelFchmod(wd, 0600), 0);
		sceKernelFstat(wd, &ts);
		expect("mode 0600", ts.st_mode & 07777, 0600);
		struct { int64_t s, us; } tv[2] = { { 1000000000, 5 }, { 1200000000, 7 } }, bad[2] = { { 1, 0 }, { 1, 1000000 } };
		expect("POSIX futimes", ariel_futimes(wd, tv), 0);
		sceKernelClose(wd);
		expect("ftruncate on a closed fd EBADF", sceKernelFtruncate(wd, 0), S(9));
		expect("fdatasync on a closed fd EBADF", sceKernelFdatasync(wd), S(9));
		/* control: the refusal belongs to the closed descriptor (the open one answered 0 above) */
		expect("control: fdatasync on a closed fd is not 0", sceKernelFdatasync(wd) == 0, 0);
		expect("truncate by path to 1", sceKernelTruncate("/data/saves/slot0.bin", 1), 0);
		expect("truncate negative EINVAL", sceKernelTruncate("/data/saves/slot0.bin", -5), S(22));
		expect("truncate a folder EISDIR", sceKernelTruncate("/data/saves/sub", 0), S(21));
		ariel_thread()->errno_bsd = 0;
		expect("POSIX truncate a folder: -1, errno 21", ariel_truncate("/data/saves/sub", 0) == -1 &&
		       ariel_thread()->errno_bsd == 21, 1);
		expect("POSIX truncate by path to 1", ariel_truncate("/data/saves/slot0.bin", 1), 0);
		/* flock (AnyPS5 Stdio.cpp:1102, FreeBSD's order and the kept shared lock) */
		int l1 = sceKernelOpen("/data/saves/slot0.bin", 0, 0), l2 = sceKernelOpen("/data/saves/slot0.bin", 0, 0),
		    l3 = sceKernelOpen("/data/saves/slot0.bin", 0, 0);
		ariel_thread()->errno_bsd = 0;
		expect("flock with no operation: -1, EBADF", ariel_flock(l1, 4) == -1 && ariel_thread()->errno_bsd == 9, 1);
		expect("flock shared on 1", ariel_flock(l1, 1), 0);
		expect("flock shared on 2", ariel_flock(l2, 1), 0);
		expect("flock upgrade of 1, busy: -1, EWOULDBLOCK 35", ariel_flock(l1, 2 | 4) == -1 &&
		       ariel_thread()->errno_bsd == 35, 1);
		expect("flock unlock 2", ariel_flock(l2, 8), 0);
		expect("the failed upgrade kept 1's shared lock: 3 exclusive busy", ariel_flock(l3, 2 | 4), -1);
		expect("unlock wins over exclusive (8 | 2)", ariel_flock(l1, 8 | 2), 0);
		expect("then 3 exclusive", ariel_flock(l3, 2 | 4), 0);
		ariel_flock(l3, 8);
		/* control: the host's flock drops the shared lock in a failed upgrade */
		flock(l1, LOCK_SH);
		flock(l2, LOCK_SH);
		flock(l1, LOCK_EX | LOCK_NB);
		flock(l2, LOCK_UN);
		expect("control: the host's failed upgrade dropped 1's lock, 3 exclusive taken (the kept-lock "
		       "check above would see a host stand-in)", flock(l3, LOCK_EX | LOCK_NB), 0);
		flock(l3, LOCK_UN);
		int pf[2];
		pipe(pf);
		expect("flock on a pipe: EOPNOTSUPP 45", ariel_flock(pf[0], 1) == -1 && ariel_thread()->errno_bsd == 45, 1);
		close(pf[0]);
		close(pf[1]);
		expect("flock unlock of a lock not held: 0", ariel_flock(l1, 8), 0);
		int fctl = !expect("control (must fail): unlock of a lock not held answers -1", ariel_flock(l1, 8), -1);
		g_bad -= fctl;
		control_ok &= fctl;
		int sk = socket(AF_UNIX, SOCK_STREAM, 0);
		expect("flock on a socket: EOPNOTSUPP 45", ariel_flock(sk, 1) == -1 && ariel_thread()->errno_bsd == 45, 1);
		fctl = !expect("control (must fail): flock on a socket answers 0", ariel_flock(sk, 1), 0);
		g_bad -= fctl;
		control_ok &= fctl;
		close(sk);
		/* an unreadable /proc/self/fdinfo stops by name, never "no shared lock": a child with no
		 * descriptor left (RLIMIT_NOFILE 3) asks a non-blocking upgrade; the control child keeps
		 * its limit and answers without a stop */
		for (int lowered = 1; lowered >= 0; lowered--) {
			int sp[2];
			char out[2048] = "";
			(void)!pipe(sp);
			pid_t c = fork();
			if (!c) {
				dup2(sp[1], 1);
				setvbuf(stdout, NULL, _IONBF, 0);
				struct rlimit rl = { 3, 3 };
				if (lowered)
					setrlimit(RLIMIT_NOFILE, &rl);
				ariel_flock(l1, 2 | 4);
				_exit(0);
			}
			close(sp[1]);
			size_t got = 0;
			for (ssize_t k; (k = read(sp[0], out + got, sizeof out - 1 - got)) > 0;)
				got += (size_t)k;
			out[got] = 0;
			close(sp[0]);
			int ws = 0;
			waitpid(c, &ws, 0);
			int stopped = WIFEXITED(ws) && WEXITSTATUS(ws) == 9 && strstr(out, "[stop] flock(") &&
				      strstr(out, "/proc/self/fdinfo/");
			if (lowered) {
				expect("flock: an unreadable fdinfo is a named stop", stopped, 1);
			} else {
				fctl = !expect("control (must fail): flock with its descriptors stops", stopped, 1);
				g_bad -= fctl;
				control_ok &= fctl;
			}
		}
		ariel_flock(l1, 8);
		sceKernelClose(l1);
		sceKernelClose(l2);
		sceKernelClose(l3);
		expect("chmod 0644", sceKernelChmod("/data/saves/slot0.bin", 0644), 0);
		expect("POSIX chmod missing -1", ariel_chmod("/data/saves/none", 0644), -1);
		expect("POSIX chmod errno ENOENT", ariel_thread()->errno_bsd, 2);
		expect("utimes", sceKernelUtimes("/data/saves/slot0.bin", tv), 0);
		expect("utimes usec 1000000 EINVAL", sceKernelUtimes("/data/saves/slot0.bin", bad), S(22));
		sceKernelStat("/data/saves/slot0.bin", &ts);
		expect("stat: size 1, mode 0644, mtime 1200000000.000007",
		       ts.st_size == 1 && (ts.st_mode & 07777) == 0644 && ts.st_mtim.tv_sec == 1200000000 &&
		       ts.st_mtim.tv_nsec == 7000, 1);
		expect("utimes null = now", ariel_utimes("/data/saves/slot0.bin", NULL), 0);
		sceKernelStat("/data/saves/slot0.bin", &ts);
		expect("mtime now (after 2020)", ts.st_mtim.tv_sec > 1577836800, 1);
		/* rename */
		expect("rename to slot1.bin", sceKernelRename("/data/saves/slot0.bin", "/data/saves/slot1.bin"), 0);
		expect("the old name is gone", sceKernelStat("/data/saves/slot0.bin", &ts), S(2));
		expect("the new name is there", sceKernelStat("/data/saves/slot1.bin", &ts), 0);
		expect("rename null source EFAULT", sceKernelRename(NULL, "/data/x"), S(14));
		expect("rename missing ENOENT", sceKernelRename("/data/saves/none", "/data/saves/x"), S(2));
		expect("rename to /app0 EROFS", sceKernelRename("/data/saves/slot1.bin", "/app0/x"), S(30));
		expect("rename last component .. EINVAL", sceKernelRename("/data/saves/..", "/data/x"), S(22));
		expect("POSIX rename", ariel_rename("/data/saves/slot1.bin", "/data/saves/sub/slot2.bin"), 0);
		expect("rename .. out of /data refused", sceKernelRename("/data/saves/sub/slot2.bin", "/data/../x") != 0, 1);
		/* rmdir and unlink */
		expect("rmdir not empty ENOTEMPTY", sceKernelRmdir("/data/saves/sub"), S(66));
		expect("unlink a folder EPERM", sceKernelUnlink("/data/saves/sub"), S(1));
		expect("unlink", sceKernelUnlink("/data/saves/sub/slot2.bin"), 0);
		expect("unlink again ENOENT", sceKernelUnlink("/data/saves/sub/slot2.bin"), S(2));
		expect("POSIX unlink -1", ariel_unlink("/data/saves/sub/slot2.bin"), -1);
		expect("POSIX unlink errno ENOENT", ariel_thread()->errno_bsd, 2);
		expect("unlink under /app0 EROFS", sceKernelUnlink("/app0/Data/Level0.txt"), S(30));
		expect("the dump file is still there", sceKernelStat("/app0/Data/Level0.txt", &ts), 0);
		expect("rmdir", sceKernelRmdir("/data/saves/sub"), 0);
		expect("POSIX rmdir again -1", ariel_rmdir("/data/saves/sub"), -1);
		expect("rmdir the mount root EBUSY", sceKernelRmdir("/data"), S(16));
		expect("rmdir unmounted ENOENT", sceKernelRmdir("/temp0/x"), S(2));
	}

	/* libSceAppContent (research/libSceAppContent-spec.md); a procparam with a PS5 SDK of 11.00 */
	static uint8_t procparam[0x40];
	uint32_t sdk = 0x11000040;
	memcpy(procparam + 0x14, &sdk, 4);
	g_ariel.procparam = procparam;
	uint8_t init[32] = { 0 }, boot[40], mp[16], label[20] = "TESTADDON000000AA";
	int32_t iv = -1;
	size_t kb = 1;
	expect("appcontent: param before init", sceAppContentAppParamGetInt(0, &iv), AC(1));
	expect("appcontent: init null boot", sceAppContentInitialize(init, NULL), AC(2));
	memset(boot, 0, sizeof boot);
	init[3] = 1;
	expect("appcontent: init reserved byte set", sceAppContentInitialize(init, boot), AC(2));
	init[3] = 0;
	boot[4] = 0x55;
	/* two first calls at once (research/clean-room/misc.md 3.3: a second call is BUSY): in each of
	 * 1000 children two threads released by a barrier; exactly one must answer 0 */
	{
		int split = 0;
		for (int t = 0; t < 1000 && !split; t++) {
			fflush(stdout);
			pid_t c = fork();
			if (c == 0)
				_exit(init_race(init));
			int st = 0;
			waitpid(c, &st, 0);
			split = !WIFEXITED(st) || WEXITSTATUS(st) != 1;
		}
		expect("appcontent: two first inits at once, exactly one answers 0 (1000 tries)", split, 0);
	}
	expect("appcontent: init", sceAppContentInitialize(init, boot), 0);
	expect("appcontent: boot record zeroed", boot[4], 0);
	expect("appcontent: init again BUSY", sceAppContentInitialize(init, boot), AC(3));
	expect("appcontent: SKU flag", sceAppContentAppParamGetInt(0, &iv) == 0 && iv == 3, 1);
	expect("appcontent: userDefinedParam2", sceAppContentAppParamGetInt(2, &iv) == 0 && iv == 42, 1);
	expect("appcontent: userDefinedParam1 absent -> 0", sceAppContentAppParamGetInt(1, &iv) == 0 && iv == 0, 1);
	expect("appcontent: param id 5", sceAppContentAppParamGetInt(5, &iv), AC(2));
	expect("appcontent: add-on not installed", sceAppContentAddcontMount(0, label, mp), AC(5));
	label[18] = 1;
	expect("appcontent: padded label", sceAppContentAddcontMount(0, label, mp), AC(2));
	memset(mp, 0, sizeof mp);
	memcpy(mp, "/download0", 10);
	expect("appcontent: download space, none declared", sceAppContentDownloadDataGetAvailableSpaceKb(mp, &kb) == 0 && kb == 0, 1);
	memcpy(mp, "/temp0\0\0\0\0", 10);
	expect("appcontent: temp space before mount", sceAppContentTemporaryDataGetAvailableSpaceKb(mp, &kb), AC(4));
	expect("appcontent: temp option 2", sceAppContentTemporaryDataMount2(2, mp), AC(2));
	memset(mp, 0x7f, sizeof mp);
	expect("appcontent: temp mount", sceAppContentTemporaryDataMount2(0, mp), 0);
	expect("appcontent: mount point \"/temp0\" zero-filled", !memcmp(mp, "/temp0\0\0\0\0\0\0\0\0\0", 16), 1);
	expect("appcontent: temp mount again BUSY", sceAppContentTemporaryDataMount2(0, mp), AC(3));
	fd = sceKernelOpen("/temp0/cache.bin", 0x601, 0644);
	expect("appcontent: a file under /temp0", fd >= 3, 1);
	sceKernelClose(fd);
	snprintf(p, sizeof p, "%s/root/user/temp/TEST00001/cache.bin", base);
	expect("appcontent: /temp0 beside /data, outside the dump", stat(p, &ls), 0);
	expect("appcontent: temp space", sceAppContentTemporaryDataGetAvailableSpaceKb(mp, &kb) == 0 && kb > 0, 1);
	expect("appcontent: temp format", sceAppContentTemporaryDataFormat(mp), 0);
	expect("appcontent: format emptied it", stat(p, &ls), -1);
	snprintf(p, sizeof p, "%s/root/user/temp/TEST00001", base);
	expect("appcontent: format kept the folder", stat(p, &ls), 0);
	/* TemporaryDataUnmount (title E) */
	{
		char temp_host[1100];
		snprintf(temp_host, sizeof temp_host, "%s", p);
		expect("appcontent: unmount, no fault", unmount_faults(sceAppContentTemporaryDataUnmount, mp, temp_host), 0);
		/* control: the same checks run on three defective implementations must see them */
		g_checks++;
		int uf1 = unmount_faults(unmount_silent, mp, temp_host);
		int uf2 = unmount_faults(unmount_formats, mp, temp_host);
		int uf3 = unmount_faults(unmount_any_name, mp, temp_host);
		int uf4 = unmount_faults(unmount_closes_files, mp, temp_host);
		if (!uf1 || !uf2 || !uf3 || !uf4) {
			printf("[bad] control: a defective TemporaryDataUnmount went unseen (%d, %d, %d, %d faults)\n", uf1,
			       uf2, uf3, uf4);
			g_bad++;
		} else {
			printf("[files] control (must fail): Unmount silent %d, formats %d, any name %d, closes open files %d "
			       "fault(s): seen\n", uf1, uf2, uf3, uf4);
		}
		expect("appcontent: still mounted after the controls", sceAppContentTemporaryDataMount2(0, mp), AC(3));
	}
	/* WriteThrottlingStatus (title E, library libkernel_write_throttling) */
	expect("throttling: no fault", throttle_faults(sceKernelWriteThrottlingStatus), 0);
	g_checks++;
	{
		int tf1 = throttle_faults(throttle_zero), tf2 = throttle_faults(throttle_null_ok);
		if (!tf1 || !tf2) {
			printf("[bad] control: a defective WriteThrottlingStatus went unseen (%d, %d faults)\n", tf1, tf2);
			g_bad++;
		} else {
			printf("[files] control (must fail): WriteThrottlingStatus zero %d, null ok %d fault(s): seen\n",
			       tf1, tf2);
		}
	}
	/* control: nothing of the old layout ($XDG_DATA_HOME/ariel/<title id>/) was made */
	snprintf(p, sizeof p, "%s/xdg/ariel", base);
	expect("control: no $XDG_DATA_HOME/ariel folder", stat(p, &ls), -1);
	/* /data is the root's one /data, not a folder named after the title */
	snprintf(p, sizeof p, "%s/root/data/saves", base);
	expect("/data is <root>/data (shared)", stat(p, &ls), 0);
	snprintf(p, sizeof p, "%s/root/user/download", base);
	expect("no download data declared: no <root>/user/download", stat(p, &ls), -1);

	/* APR file ids (kernel_apr.c; AnyPS5 Apr.cpp:118-160, 846-948) */
	snprintf(p, sizeof p, "%s/Data/Big.bin", app0);
	put(p, "0123456789abcdef0123");
	const char *ap[3] = { "/app0/Data/Level0.txt", "/app0/Data/big.bin", "/app0/data/LEVEL0.TXT" };
	uint32_t ids[3] = { 7, 7, 7 }, ei = 99;
	uint64_t sz[3] = { 0 };
	expect("apr resolve 3", sceKernelAprResolveFilepathsToIdsAndFileSizes(ap, 3, ids, sz, &ei), 0);
	expect("apr ids from 0 in order", ids[0] == 0 && ids[1] == 1, 1);
	expect("apr same file, same id (case variant)", ids[2], ids[0]);
	expect("apr sizes", sz[0] == 10 && sz[1] == 20 && sz[2] == 10, 1);
	uint64_t one = 0;
	expect("apr get size", sceKernelAprGetFileSize(1, &one) == 0 && one == 20, 1);
	ariel_thread()->errno_bsd = 0;
	expect("apr unknown id -1", sceKernelAprGetFileSize(50, &one), -1);
	/* a payload on a PS5 11.60 got 45 (research/clean-room/lot5-ampr.md, A3) */
	expect("apr unknown id errno 45, the size left alone", ariel_thread()->errno_bsd == 45 && one == 20, 1);
	const char *bad[3] = { "/app0/Data/Level0.txt", "/app0/Data/none.bin", "/app0/Data/Big.bin" };
	ids[1] = 7;
	expect("apr missing path -1", sceKernelAprResolveFilepathsToIdsAndFileSizes(bad, 3, ids, sz, &ei), -1);
	expect("apr ENOENT", ariel_thread()->errno_bsd, 2);
	expect("apr error index 1", ei, 1);
	expect("apr failed id 0xffffffff, size 0", ids[1] == 0xFFFFFFFFu && sz[1] == 0, 1);
	expect("apr null ids EINVAL", sceKernelAprResolveFilepathsToIdsAndFileSizes(ap, 1, NULL, sz, &ei), -1);
	const char *rel[2] = { "Level0.txt", "Big.bin" };
	expect("apr prefix", sceKernelAprResolveFilepathsWithPrefixToIds("/app0/Data/", rel, 2, ids, &ei), 0);
	expect("apr prefix ids", ids[0] == 0 && ids[1] == 1, 1);
	int res[3] = { 5, 5, 5 };
	expect("apr for-each counts the resolved", sceKernelAprResolveFilepathsToIdsForEach(bad, 3, ids, res), 2);
	expect("apr for-each results", res[0] == 0 && res[1] == (int)0x80020002u && res[2] == 0, 1);
	const char *outside[1] = { "/app0/../outside.txt" };
	expect("apr cannot leave /app0", sceKernelAprResolveFilepathsToIdsForEach(outside, 1, ids, res), 0);

	/* sceKernelAprGetFileStat: what sceKernelStat answers for the same path, all 120 bytes
	 * (research/clean-room/title-i-libkernel.md, section 3; its refusals are test_ampr.c's) */
	{
		struct ps5_stat by_path, by_id;
		const char *dp[1] = { "/data/apr_stat.bin" };
		uint32_t did = 7;
		memset(&by_id, 0xFF, sizeof by_id);
		expect("apr stat: big.bin's path", sceKernelStat(ap[1], &by_path), 0);
		expect("apr stat: big.bin's id", sceKernelAprGetFileStat(1, &by_id), 0);
		expect("apr stat: big.bin, the 120 bytes of its path", memcmp(&by_id, &by_path, 120), 0);
		expect("apr stat: big.bin, 20 bytes", by_id.st_size, 20);
		expect("apr stat: big.bin, mode 0100444", by_id.st_mode, 0100444);
		memset(&by_id, 0xFF, sizeof by_id);
		expect("apr stat: Level0.txt's path", sceKernelStat(ap[0], &by_path), 0);
		expect("apr stat: Level0.txt's id", sceKernelAprGetFileStat(0, &by_id), 0);
		expect("apr stat: Level0.txt, the 120 bytes of its path", memcmp(&by_id, &by_path, 120), 0);
		expect("apr stat: Level0.txt, 10 bytes", by_id.st_size, 10);

		/* a file under /data keeps its own mode, also on the descriptor number an /app0 file resolved
		 * a second time has just given back */
		fd = sceKernelOpen(dp[0], 0x601, 0640);
		expect("apr stat: a file under /data", sceKernelWrite(fd, "1234567", 7), 7);
		sceKernelClose(fd);
		expect("apr stat: its mode set", sceKernelChmod(dp[0], 0640), 0);
		expect("apr stat: an /app0 file again", sceKernelAprResolveFilepathsToIdsForEach(ap, 1, ids, res), 1);
		expect("apr stat: the /data file resolved", sceKernelAprResolveFilepathsToIdsForEach(dp, 1, &did, res), 1);
		memset(&by_id, 0xFF, sizeof by_id);
		expect("apr stat: /data, the path", sceKernelStat(dp[0], &by_path), 0);
		expect("apr stat: /data, the id", sceKernelAprGetFileStat(did, &by_id), 0);
		expect("apr stat: /data, the 120 bytes of its path", memcmp(&by_id, &by_path, 120), 0);
		expect("apr stat: /data, mode 0100640", by_id.st_mode, 0100640);

		/* the read-only mark of /app0 follows the open file, not the number: each opener below gets the
		 * number an /app0 file resolved again has just given back, and answers its own mode */
		{
			struct ps5_stat s;
			int pf[2] = { -1, -1 }, w, a, n;
			sceKernelAprResolveFilepathsToIdsForEach(ap, 1, ids, res);
			w = sceKernelOpen("/dev/null", 2, 0);
			expect("app0 mark: /dev/null after an /app0 file, 020666", (sceKernelFstat(w, &s), s.st_mode), 020666);
			sceKernelClose(w);
			sceKernelAprResolveFilepathsToIdsForEach(ap, 1, ids, res);
			ariel_pipe(pf);
			expect("app0 mark: a pipe after an /app0 file, 0600", (sceKernelFstat(pf[0], &s), s.st_mode & 0777), 0600);
			sceKernelClose(pf[0]);
			sceKernelClose(pf[1]);
			w = sceKernelOpen(dp[0], 2, 0);
			a = sceKernelOpen(ap[0], 0, 0);
			n = ariel_fcntl(a, 0, 0);
			expect("app0 mark: F_DUPFD of an /app0 file, 0100444", (sceKernelFstat(n, &s), s.st_mode), 0100444);
			sceKernelClose(n);
			n = ariel_fcntl(a, 17, 0);
			expect("app0 mark: F_DUPFD_CLOEXEC of an /app0 file, 0100444", (sceKernelFstat(n, &s), s.st_mode), 0100444);
			expect("app0 mark: a /data file over it (F_DUP2FD)", ariel_fcntl(w, 10, n), n);
			expect("app0 mark: ... 0100640", (sceKernelFstat(n, &s), s.st_mode), 0100640);
			expect("app0 mark: ... and its mode can be set", sceKernelFchmod(n, 0640), 0);
			expect("app0 mark: an /app0 file over it (F_DUP2FD), 0100444",
			       (ariel_fcntl(a, 10, n), sceKernelFstat(n, &s), s.st_mode), 0100444);
			sceKernelClose(n);
			sceKernelClose(a);
			sceKernelClose(w);
		}

		/* read at the call, from the id's own descriptor (3.2): the present size, a deleted file too */
		expect("apr stat: the file cut to 3 bytes", sceKernelTruncate(dp[0], 3), 0);
		expect("apr stat: ... and deleted", sceKernelUnlink(dp[0]), 0);
		expect("apr stat: the id still answers, 3 bytes", sceKernelAprGetFileStat(did, &by_id) == 0 && by_id.st_size == 3, 1);
	}

	/* libSceAmpr records, the kernel runs them (ampr.c, kernel_apr.c; AnyPS5 Export.cpp, Apr.cpp) */
	uint8_t cbobj[0x18], cbmem[256], dst1[16], dst2[8];
	uint64_t gs = 9, ss = 9;
	memset(cbobj, 0xAA, sizeof cbobj);
	expect("ampr constructor", sceAmprCommandBufferConstructor(cbobj), 0);
	expect("ampr constructor zeroes", cbobj[0] == 0 && cbobj[0x17] == 0, 1);
	expect("ampr apr constructor", sceAmprAprCommandBufferConstructor(cbobj, &gs, &ss), 0);
	expect("ampr apr type 1, states 0", cbobj[0] == 1 && gs == 0 && ss == 0, 1);
	expect("ampr read without memory EPERM", sceAmprAprCommandBufferReadFile(cbobj, &gs, &ss, 1, dst1, 4, 0),
	       (int)0x80020001u);
	expect("ampr set buffer", sceAmprCommandBufferSetBuffer(cbobj, cbmem, sizeof cbmem), 0);
	expect("ampr read size 0 EINVAL", sceAmprAprCommandBufferReadFile(cbobj, &gs, &ss, 1, dst1, 0, 0), S(22));
	memset(dst1, 0x55, sizeof dst1);
	memset(dst2, 0x55, sizeof dst2);
	/* Big.bin is id 1: 16 bytes from offset 2, then 8 bytes from offset 16 (4 past the end: zero) */
	expect("ampr read 1", sceAmprAprCommandBufferReadFile(cbobj, &gs, &ss, 1, dst1, 16, 2), 0);
	expect("ampr read 2", sceAmprAprCommandBufferReadFile(cbobj, &gs, &ss, 1, dst2, 8, 16), 0);
	expect("ampr two records, 64 bytes", *(uint32_t *)(cbobj + 4) == 64 && *(uint32_t *)(cbobj + 8) == 2, 1);
	uint32_t cres = 7, cid = 0;
	expect("apr submit", sceKernelAprSubmitCommandBufferAndGetResult(cbobj, 0, &cres, &cid), 0);
	expect("apr first id 1, result 0", cid == 1 && cres == 0, 1);
	expect("apr wait", sceKernelAprWaitCommandBuffer(cid), 0);
	expect("apr read 1 data", !memcmp(dst1, "23456789abcdef01", 16), 1);
	expect("apr read 2 data, zero past the end", !memcmp(dst2, "0123\0\0\0\0", 8), 1);
	/* control: the check must see a read taken from the wrong offset */
	int apr_control_ok = !expect("control (must fail): read 1 from offset 0", !memcmp(dst1, "0123456789abcdef", 16), 1);
	g_bad -= apr_control_ok;
	control_ok &= apr_control_ok;
	expect("ampr reset", sceAmprCommandBufferReset(cbobj) == 0 && *(uint32_t *)(cbobj + 4) == 0, 1);
	expect("apr wait on an id not issued returns", sceKernelAprWaitCommandBuffer(99), 0);

	/* the rest title C uses: sizes, offsets, an event the run triggers, unbinding (AnyPS5
	 * Export.cpp:294-298, 456-522, 663-731; Apr.cpp:663-667) */
	{
		struct kev { uintptr_t ident; int16_t filter; uint16_t flags; uint32_t fflags; intptr_t data; void *udata; };
		uint64_t eq = 0;
		struct kev ev[2];
		int got = -1;
		const unsigned zero = 0;
		expect("ampr measure read file = Ariel's record", sceAmprMeasureCommandSizeReadFile(), 32);
		expect("ampr measure event = Ariel's record", (int)sceAmprMeasureCommandSizeWriteKernelEventQueue_04_00(1, 2, 3),
		       24);
		expect("ampr get size", sceAmprCommandBufferGetSize(cbobj), (int)sizeof cbmem);
		expect("ampr get size of null 0", sceAmprCommandBufferGetSize(NULL), 0);
		expect("ampr offset after reset 0", sceAmprCommandBufferGetCurrentOffset(cbobj), 0);
		expect("equeue", sceKernelCreateEqueue(&eq, "ampr"), 0);
		expect("ampr event add", sceKernelAddAmprEvent(eq, 0x7501, (void *)0x1234), 0);
		expect("ampr event null queue EINVAL", sceAmprCommandBufferWriteKernelEventQueue_04_00(cbobj, 0, 1, 2, 0),
		       S(22));
		expect("ampr read before the event", sceAmprAprCommandBufferReadFile(cbobj, &gs, &ss, 1, dst2, 8, 0), 0);
		expect("ampr event record", sceAmprCommandBufferWriteKernelEventQueue_04_00(cbobj, eq, 0x7501, 0xBEEF, 0), 0);
		expect("ampr offset = the two measures", sceAmprCommandBufferGetCurrentOffset(cbobj), 32 + 24);
		expect("apr event: nothing before the submit",
		       sceKernelWaitEqueue(eq, (void *)ev, 2, &got, &zero) == (int)0x8002003Cu && got == 0, 1);
		expect("apr submit with an event", sceKernelAprSubmitCommandBufferAndGetResult(cbobj, 0, &cres, &cid), 0);
		expect("apr wait", sceKernelAprWaitCommandBuffer(cid), 0);
		expect("apr event: one", sceKernelWaitEqueue(eq, (void *)ev, 2, &got, &zero) == 0 && got == 1, 1);
		expect("apr event: ident, filter -25, data, udata", ev[0].ident == 0x7501 && ev[0].filter == -25 &&
		       ev[0].data == 0xBEEF && ev[0].udata == (void *)0x1234, 1);
		expect("apr event: the read ran first", !memcmp(dst2, "01234567", 8), 1);
		int ev_control_ok = !expect("control (must fail): the event's data as udata", ev[0].data == 0x1234, 1);
		g_bad -= ev_control_ok;
		control_ok &= ev_control_ok;
		expect("apr event cleared after the wait",
		       sceKernelWaitEqueue(eq, (void *)ev, 2, &got, &zero) == (int)0x8002003Cu, 1);
		expect("ampr clear buffer returns the memory", sceAmprCommandBufferClearBuffer(cbobj) == (void *)cbmem, 1);
		expect("ampr cleared: no memory, size 0", sceAmprCommandBufferGetSize(cbobj) == 0 &&
		       sceAmprAprCommandBufferReadFile(cbobj, &gs, &ss, 1, dst1, 4, 0) == (int)0x80020001u, 1);
		expect("ampr apr destructor", sceAmprAprCommandBufferDestructor(cbobj, &gs, &ss), 0);
		expect("ampr destructor", sceAmprCommandBufferDestructor(cbobj), 0);
		sceKernelDeleteEqueue(eq);
	}
	expect("apr null result EINVAL", sceKernelAprSubmitCommandBufferAndGetResult(cbobj, 0, NULL, &cid), -1);
	control_ok &= apr_lot7();
	control_ok &= apr_amm();

	fd = sceKernelOpen("/dev/null", 1, 0);
	expect("/dev/null for writing", fd >= 3, 1);
	sceKernelClose(fd);

	/* AIO (libs/kernel_aio.c, research/clean-room/kernel_equeue_aio.md, 3.2): two reads in one
	 * batch, run at once, one id, Completed (3), then reported (| 0x10000), then deleted */
	{
		struct aio_result { int64_t ret; uint32_t state, pad; } res[2];
		struct aio_req { int64_t off; size_t n; void *buf; struct aio_result *r; int32_t fd, pad; } rq[2];
		char a[8] = { 0 }, b2[8] = { 0 };
		int32_t id = 0, st = 0, ret = -1, ids[2], sts[2];
		int ctl;
		fd = sceKernelOpen("/app0/Data/Level0.txt", 0, 0);
		rq[0] = (struct aio_req){ 0, 5, a, &res[0], fd, 0 };
		rq[1] = (struct aio_req){ 6, 4, b2, &res[1], fd, 0 };
		expect("aio submit 2 reads", sceKernelAioSubmitReadCommands(rq, 2, 1, &id), 0);
		expect("aio id from 1", id >= 1, 1);
		expect("aio read 0 bytes", res[0].ret, 5);
		expect("aio read 0 data", !strcmp(a, "level"), 1);
		expect("aio read 1 at offset 6", !strcmp(b2, "zero"), 1);
		expect("aio result state Completed", res[1].state, 3);
		ids[0] = id, ids[1] = id + 1000;
		expect("aio poll answers 0", sceKernelAioPollRequests(ids, 2, sts), 0);
		expect("aio poll: completed", sts[0], 3);
		expect("aio poll: unknown id ESRCH", sts[1], S(3));
		expect("aio wait answers 0", sceKernelAioWaitRequest(id, &st, NULL), 0);
		expect("aio wait: completed and reported", st, 3 | 0x10000);
		/* control (must fail): the second report of the same id reads 0x10003, so a check that
		 * wanted a plain 3 again would be seen */
		ctl = !expect("control (must fail): a second report reads 3", st, 3);
		g_bad -= ctl;
		control_ok &= ctl;
		expect("aio delete", sceKernelAioDeleteRequest(id, &ret) == 0 && ret == 0, 1);
		expect("aio delete again ESRCH", sceKernelAioDeleteRequest(id, &ret) == 0 && ret == S(3), 1);
		rq[0].fd = 9999;
		expect("aio bad fd: the call answers 0", sceKernelAioSubmitReadCommands(rq, 1, 3, &id), 0);
		expect("aio bad fd: EBADF in the result", res[0].ret, S(9));
		expect("aio priority 4 EINVAL", sceKernelAioSubmitReadCommands(rq, 1, 4, &id), S(22));
		expect("aio 129 requests EINVAL", sceKernelAioSubmitReadCommands(rq, 129, 1, &id), S(22));
		expect("aio bad fd: its id deleted", sceKernelAioDeleteRequest(id, &ret) == 0 && ret == 0, 1);
		rq[0].r = NULL;
		expect("aio null result EFAULT", sceKernelAioSubmitReadCommands(rq, 1, 1, &id), S(14));
		sceKernelClose(fd);

		/* a write batch: the bytes reach the file at the offset (spec 3.2, "Submit") */
		char wpath[] = "/tmp/ariel-aio-XXXXXX";
		int wf = mkstemp(wpath);
		expect("aio write: file", wf >= 3 && write(wf, "0123456789", 10) == 10, 1);
		char back[11] = { 0 };
		rq[0] = (struct aio_req){ 4, 3, "xyz", &res[0], wf, 0 };
		expect("aio write: submit answers 0", sceKernelAioSubmitWriteCommands(rq, 1, 2, &id), 0);
		expect("aio write: 3 bytes, state 3", res[0].ret == 3 && res[0].state == 3, 1);
		expect("aio write: the file reads 0123xyz789", pread(wf, back, 10, 0) == 10 && !strcmp(back, "0123xyz789"), 1);
		expect("aio write: delete", sceKernelAioDeleteRequest(id, &ret) == 0 && ret == 0, 1);
		close(wf);
		unlink(wpath);

		/* a failed request's code is the file layer's own, passed through unchanged (spec section 4,
		 * item 8): a positioned read from a socket is ESPIPE (29), an error none of a short list of
		 * codes would hold */
		int sp[2];
		expect("aio socket: socketpair", socketpair(AF_UNIX, SOCK_STREAM, 0, sp), 0);
		rq[0] = (struct aio_req){ 0, 4, a, &res[0], sp[0], 0 };
		expect("aio socket: submit answers 0", sceKernelAioSubmitReadCommands(rq, 1, 1, &id), 0);
		expect("aio socket: ESPIPE in the result", res[0].ret, S(29));
		/* control (must fail): a code filtered to EIO would be seen */
		ctl = !expect("control (must fail): the socket's read answers EIO", res[0].ret, S(5));
		g_bad -= ctl;
		control_ok &= ctl;
		sceKernelAioDeleteRequest(id, &ret);
		close(sp[0]), close(sp[1]);

		/* InitializeParam: three records, splitting in the first two (spec section 4, item 9); the
		 * fourth record past them untouched */
		uint32_t prm[4][5];
		memset(prm, 0xAB, sizeof prm);
		sceKernelAioInitializeParam(prm);
		expect("aio param 0", prm[0][0] == 32 && prm[0][1] == 32 && prm[0][2] == 1 && prm[0][3] == 0x100000 &&
		       prm[0][4] == 0x100000, 1);
		expect("aio param 1 as 0", !memcmp(prm[1], prm[0], sizeof prm[0]), 1);
		expect("aio param 2 without split", prm[2][0] == 32 && prm[2][1] == 32 && !prm[2][2] && !prm[2][3] &&
		       !prm[2][4], 1);
		expect("aio param: nothing past the third", prm[3][0], 0xABABABAB);

		/* the id limit (spec section 4, item 7): no id is live here, so 512 submits without a
		 * delete answer 0 and the 513th is a named stop, in a child that must end with
		 * ariel_stop's status 9 (1: one of the 512 failed, 2: the 513th answered). With one
		 * delete before it, the 513th answers (child 2): the limit counts live ids */
		int lf = sceKernelOpen("/app0/Data/Level0.txt", 0, 0);
		for (int del = 0; del < 2; del++) {
			pid_t pid = fork();
			if (pid == 0) {
				int32_t lid = 0, first = 0, lret = 0;
				struct aio_result lr;
				struct aio_req one = { 0, 1, a, &lr, lf, 0 };
				for (int i = 0; i < 512; i++) {
					if (sceKernelAioSubmitReadCommands(&one, 1, 1, &lid))
						_exit(1);
					if (!i)
						first = lid;
				}
				if (del)
					sceKernelAioDeleteRequest(first, &lret);
				sceKernelAioSubmitReadCommands(&one, 1, 1, &lid);
				_exit(2);
			}
			int lst = -1;
			waitpid(pid, &lst, 0);
			int code = WIFEXITED(lst) ? WEXITSTATUS(lst) : -1;
			if (!del)
				expect("aio limit: 512 live, the 513th stops (child 9)", code, 9);
			else
				expect("aio limit: after a delete the 513th answers (child 2)", code, 2);
		}
		sceKernelClose(lf);
	}

	/* title E's libkernel lot 2 (research/libkernel-spec/title-e-lot2.md) */
	{
		/* sceKernelCheckReachability: stat's answer through the same resolver */
		expect("reach: an /app0 file", sceKernelCheckReachability("/app0/Data/Level0.txt"), 0);
		expect("reach: an /app0 file, case-insensitive", sceKernelCheckReachability("/app0/data/LEVEL0.TXT"), 0);
		expect("reach: an /app0 folder", sceKernelCheckReachability("/app0/Data"), 0);
		expect("reach: a missing /app0 file ENOENT", sceKernelCheckReachability("/app0/Data/Missing.txt"), S(2));
		/* a file's child: it does not exist, ENOENT, where stat says ENOTDIR */
		expect("reach: a file's child ENOENT", sceKernelCheckReachability("/app0/Data/Level0.txt/x"), S(2));
		int ctl;
		ctl = !expect("control (must fail): a file's child answers stat's ENOTDIR",
			      sceKernelCheckReachability("/app0/Data/Level0.txt/x"), S(20));
		g_bad -= ctl;
		control_ok &= ctl;
		expect("control: stat itself answers ENOTDIR there", sceKernelStat("/app0/Data/Level0.txt/x", &st), S(20));
		/* every name before a ".." must be there and be a folder, even when the ".." cancels it: POSIX
		 * pathname resolution, stat()'s ENOENT and ENOTDIR; FreeBSD stat(2) */
		expect("reach: the names before \"..\" are looked up", dotdot_faults(sceKernelCheckReachability, 1), 0);
		expect("control: \"name/..\" removed from the text fails every case", dotdot_faults(reach_by_text, 0), DOTDOT_CASES);
		/* the same in the forms that end at the name, and through folders that are there */
		expect("reach: file/. ENOTDIR", sceKernelCheckReachability("/app0/Data/Level0.txt/."), S(20));
		expect("reach: file/ ENOTDIR", sceKernelCheckReachability("/app0/Data/Level0.txt/"), S(20));
		expect("reach: missing/ ENOENT", sceKernelCheckReachability("/app0/Data/none/"), S(2));
		expect("reach: folder/.. then a file", sceKernelCheckReachability("/app0/Data/../Data/Level0.txt"), 0);
		expect("reach: folder/", sceKernelCheckReachability("/app0/Data/"), 0);
		/* ".." is taken by name before the path is looked up: a climb out of a mount and back, and a
		 * ".." above the root (dropped) */
		expect("reach: /app0/../app0/<file>", sceKernelCheckReachability("/app0/../app0/Data/Level0.txt"), 0);
		expect("reach: /../app0/<file>", sceKernelCheckReachability("/../app0/Data/Level0.txt"), 0);
		expect("reach: /../app0/x ENOENT", sceKernelCheckReachability("/../app0/x"), S(2));
		ctl = !expect("control (must fail): /app0/../app0/<file> as stat answers it (ENOENT)",
			      sceKernelCheckReachability("/app0/../app0/Data/Level0.txt"), S(2));
		g_bad -= ctl;
		control_ok &= ctl;
		expect("control: stat itself refuses /app0/../app0/<file>",
		       sceKernelStat("/app0/../app0/Data/Level0.txt", &st) != 0, 1);
		expect("reach: an unmounted prefix ENOENT", sceKernelCheckReachability("/download0/x.bin"), S(2));
		expect("reach: \"\" ENOENT (:1505)", sceKernelCheckReachability(""), S(2));
		expect("reach: null EINVAL", sceKernelCheckReachability(NULL), S(22));
		char lp[300];
		memset(lp, 'a', sizeof lp);
		memcpy(lp, "/app0/", 6);
		for (int i = 60; i < 299; i += 60)
			lp[i] = '/';
		lp[256] = 0;               /* 256 bytes, every component short */
		expect("reach: a path over 255 bytes ENAMETOOLONG", sceKernelCheckReachability(lp), S(63));
		expect("control: stat takes the same 256-byte path (its limit is 1023)", sceKernelStat(lp, &st), S(2));
		lp[255] = 0;
		expect("reach: 255 bytes is the path as stat finds it", sceKernelCheckReachability(lp), S(2));
		int wd = sceKernelOpen("/data/reach.bin", 0x201, 0644);
		sceKernelClose(wd);
		expect("reach: a file made under /data", sceKernelCheckReachability("/data/reach.bin"), 0);
		/* decision C4: the lookup's errno passes through unfiltered; a link loop gives ELOOP 62 */
		{
			char lk[1200];
			snprintf(lk, sizeof lk, "%s/reach_loop", ariel_mount_host("/data"));
			expect("reach: a link loop made", symlink("reach_loop", lk), 0);
			expect("reach: loop/.. ELOOP passes through",
			       sceKernelCheckReachability("/data/reach_loop/../reach.bin"), S(62));
			ctl = !expect("control (must fail): loop/.. filtered to EIO",
				      sceKernelCheckReachability("/data/reach_loop/../reach.bin"), S(5));
			g_bad -= ctl;
			control_ok &= ctl;
			unlink(lk);
		}
		expect("reach: unlinked", sceKernelUnlink("/data/reach.bin"), 0);
		expect("reach: gone ENOENT (GuestFilesystem.cpp:540-542)", sceKernelCheckReachability("/data/reach.bin"), S(2));
		/* control: a missing file answered as reachable would be seen */
		ctl = !expect("control (must fail): a missing file reachable", sceKernelCheckReachability("/app0/none"), 0);
		g_bad -= ctl;
		control_ok &= ctl;

		/* sceKernelSync: the host's sync(2) (Process.cpp:984-986); the link wraps sync to count it */
		int before = g_syncs;
		sceKernelSync();
		expect("sync: the host's sync ran once", g_syncs - before, 1);
		/* control: a call that does not sync leaves the count alone, so a sceKernelSync that did
		 * nothing would be seen */
		before = g_syncs;
		sceKernelStat("/app0/Data", &st);
		ctl = !expect("control (must fail): a stat counted as a sync", g_syncs - before, 1);
		g_bad -= ctl;
		control_ok &= ctl;

		/* close drops the descriptor's read / write events (FreeBSD knote_fdclose;
		 * research/clean-room/kernel_equeue_aio.md, section 5) */
		uint64_t q = 0;
		sceKernelCreateEqueue(&q, "close");
		int a = sceKernelOpen("/app0/Data/Level0.txt", 0, 0), c = sceKernelOpen("/app0/Data/Level0.txt", 0, 0);
		expect("close: add read", sceKernelAddReadEvent(q, a, 0, NULL), 0);
		expect("close: add write", sceKernelAddWriteEvent(q, a, 0, NULL), 0);
		expect("close: add read on the other", sceKernelAddReadEvent(q, c, 0, NULL), 0);
		expect("close: sceKernelClose", sceKernelClose(a), 0);
		expect("close: the read event gone ENOENT", sceKernelDeleteReadEvent(q, a), S(2));
		expect("close: the write event gone ENOENT", sceKernelDeleteWriteEvent(q, a), S(2));
		/* control: the open descriptor's event is still there (the ENOENT above is the close's) */
		expect("close: control: the open one's event deletes", sceKernelDeleteReadEvent(q, c), 0);
		/* control (must fail): a closed descriptor's event that were still in the queue is seen */
		ctl = !expect("control (must fail): the closed one's event deletes", sceKernelDeleteReadEvent(q, a), 0);
		g_bad -= ctl;
		control_ok &= ctl;
		/* fcntl F_DUP2FD (10) onto a watched descriptor drops its events (the dup2 closes the target:
		 * knote_fdclose; spec section 5) */
		int d1 = sceKernelOpen("/app0/Data/Level0.txt", 0, 0);
		expect("dup2: add read on the target", sceKernelAddReadEvent(q, c, 0, NULL), 0);
		expect("dup2: F_DUP2FD onto it", ariel_fcntl(d1, 10, c), c);
		expect("dup2: the target's event gone ENOENT", sceKernelDeleteReadEvent(q, c), S(2));
		expect("dup2: add read on the source", sceKernelAddReadEvent(q, d1, 0, NULL), 0);
		expect("dup2: F_DUP2FD onto itself", ariel_fcntl(d1, 10, d1), d1);
		/* control (must fail): the source's own event is kept by a dup2 onto itself */
		ctl = !expect("control (must fail): a dup2 onto itself dropped the event", sceKernelDeleteReadEvent(q, d1), S(2));
		g_bad -= ctl;
		control_ok &= ctl;
		/* a dup2 the host refuses keeps the target's events (the target was never closed; spec
		 * section 5: the hook runs only after the host's dup2 succeeded). In a child: the target's
		 * number is put at the descriptor limit, so the host's dup2 answers EBADF after Ariel's own
		 * checks */
		{
			int c2 = sceKernelOpen("/app0/Data/Level0.txt", 0, 0);
			pid_t pid = fork();
			if (pid == 0) {
				int code = 0;
				if (sceKernelAddReadEvent(q, c2, 0, NULL))
					_exit(1);
				struct rlimit rl;
				getrlimit(RLIMIT_NOFILE, &rl);
				rl.rlim_cur = (rlim_t)c2;
				if (setrlimit(RLIMIT_NOFILE, &rl))
					_exit(2);
				if (ariel_fcntl(d1, 10, c2) != -1)
					_exit(3);
				int del = sceKernelDeleteReadEvent(q, c2);
				code = del == 0 ? 10 : del == S(2) ? 11 : 12;
				_exit(code);
			}
			int st = -1;
			waitpid(pid, &st, 0);
			int code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
			expect("dup2 refused by the host: the target's event kept (child 10)", code, 10);
			/* control (must fail): the event gone after the refused dup2 (Ariel before the fix) */
			ctl = !expect("control (must fail): a refused dup2 dropped the target's event", code, 11);
			g_bad -= ctl;
			control_ok &= ctl;
			sceKernelClose(c2);
		}
		sceKernelClose(d1);
		sceKernelClose(c);
		/* shutdown SHUT_RD marks the socket: its read event answers data 0, EV_EOF with bytes
		 * queued (FreeBSD soshutdown -> sorflush; spec 3.1 and section 5) */
		{
			struct { uintptr_t ident; int16_t filter; uint16_t flags; uint32_t fflags; intptr_t data; void *udata; } ke[2];
			int sv[2], kn = 0;
			unsigned t1 = 1000000;
			expect("shut: socketpair", socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
			expect("shut: 4 bytes queued", write(sv[1], "abcd", 4), 4);
			expect("shut: add read", sceKernelAddReadEvent(q, sv[0], 0, NULL), 0);
			expect("shut: before, data 4", sceKernelWaitEqueue(q, ke, 2, &kn, &t1) == 0 && kn == 1 && ke[0].data == 4, 1);
			expect("shut: ariel_shutdown SHUT_RD", ariel_shutdown(sv[0], 0), 0);
			expect("shut: after, data 0 and EV_EOF",
			       sceKernelWaitEqueue(q, ke, 2, &kn, &t1) == 0 && kn == 1 && ke[0].data == 0 && (ke[0].flags & 0x8000), 1);
			/* control (must fail): the queued bytes as data are seen */
			ctl = !expect("control (must fail): shut answers the 4 queued bytes", ke[0].data, 4);
			g_bad -= ctl;
			control_ok &= ctl;
			sceKernelClose(sv[0]);
			sceKernelClose(sv[1]);
		}
		sceKernelDeleteEqueue(q);
	}

	/* the title's own package under /mnt/sandbox (sdk/PROPOSAL-install.md, 1D corrected, and 4): the
	 * alias of /app0 for the own id (TEST00001 above), with /app0's rules, in the file calls and the
	 * module lookup; the folders it passes through are read-only folders for stat / lstat / access;
	 * listings, other names under <id>_000 and another id stay ENOENT. Controls (planted builds,
	 * run 2026-11-16): no alias fails the first check, an alias that accepts any id fails the last,
	 * no parent folders fails their checks, parents for any id fail the other-id folder check, and
	 * a module lookup without the alias fails its check. */
	{
		char sb[32] = { 0 };
		fd = sceKernelOpen("/mnt/sandbox/TEST00001_000/app0/Data/Level0.txt", 0, 0);
		expect("sandbox alias: own id opens", fd >= 3, 1);
		expect("sandbox alias: read", sceKernelRead(fd, sb, sizeof sb - 1), 10);
		expect("sandbox alias: the bytes of /app0", !strcmp(sb, "level zero"), 1);
		sceKernelClose(fd);
		expect("sandbox alias: stat", sceKernelStat("/mnt/sandbox/TEST00001_000/app0/Data/Level0.txt", &st), 0);
		expect("sandbox alias: stat size as /app0", st.st_size, 10);
		expect("sandbox alias: lstat of app0", ariel_lstat("/mnt/sandbox/TEST00001_000/app0", &st), 0);
		expect("sandbox alias: app0 is a folder", st.st_mode & S_IFMT, S_IFDIR);
		expect("sandbox alias: a create EROFS", sceKernelOpen("/mnt/sandbox/TEST00001_000/app0/new.txt", 0x201, 0644), S(30));
		expect("sandbox alias: a write open EROFS", sceKernelOpen("/mnt/sandbox/TEST00001_000/app0/Data/Level0.txt", 2, 0), S(30));
		expect("sandbox alias: mkdir EROFS", sceKernelMkdir("/mnt/sandbox/TEST00001_000/app0/d", 0777), S(30));
		expect("sandbox: app0x is not the alias", sceKernelOpen("/mnt/sandbox/TEST00001_000/app0x", 0x20000, 0), S(2));
		expect("sandbox: the folder itself ENOENT", sceKernelOpen("/mnt/sandbox", 0x20000, 0), S(2));
		expect("sandbox parent: lstat of own id's folder", ariel_lstat("/mnt/sandbox/TEST00001_000", &st), 0);
		expect("sandbox parent: own id's folder read only", st.st_mode, 040555);
		expect("sandbox parent: own id's folder/ too", sceKernelStat("/mnt/sandbox/TEST00001_000/", &st), 0);
		st.st_mode = 0;
		expect("sandbox parent: stat /mnt/sandbox", ariel_stat("/mnt/sandbox", &st), 0);
		expect("sandbox parent: /mnt/sandbox read only", st.st_mode, 040555);
		st.st_mode = 0;
		expect("sandbox parent: stat /mnt", sceKernelStat("/mnt", &st), 0);
		expect("sandbox parent: /mnt read only", st.st_mode, 040555);
		expect("sandbox parent: access W EROFS", ariel_access("/mnt/sandbox/TEST00001_000", 2), -1);
		expect("sandbox parent: access W errno EROFS", ariel_thread()->errno_bsd, 30);
		expect("sandbox parent: access R", ariel_access("/mnt/sandbox", 4), 0);
		expect("sandbox parent: /mnt/sandboxx ENOENT", sceKernelStat("/mnt/sandboxx", &st), S(2));
		expect("sandbox parent: /mnt/sandbox/x ENOENT", sceKernelStat("/mnt/sandbox/x", &st), S(2));
		expect("sandbox parent: listing own id's folder ENOENT", sceKernelOpen("/mnt/sandbox/TEST00001_000", 0x20000, 0), S(2));
		expect("sandbox: own id's /data ENOENT", sceKernelStat("/mnt/sandbox/TEST00001_000/data", &st), S(2));
		{
			char host[1024], want[1024];
			snprintf(want, sizeof want, "%s/Data/Level0.txt", app0);
			expect("sandbox alias: module lookup resolves",
			       ariel_app0_path("/mnt/sandbox/TEST00001_000/app0/Data/Level0.txt", host, sizeof host), 0);
			expect("sandbox alias: module lookup gives /app0's file", !strcmp(host, want), 1);
		}
		expect("sandbox parent: another id's folder ENOENT", sceKernelStat("/mnt/sandbox/TEST00002_000", &st), S(2));
		expect("sandbox: another id ENOENT", sceKernelOpen("/mnt/sandbox/TEST00002_000/app0/Data/Level0.txt", 0, 0), S(2));
	}

	snprintf(p, sizeof p, "rm -rf %s", base);
	(void)!system(p);
	printf("[files] %d expectations, %d wrong; control %s\n", g_checks - 1, g_bad,
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok;
}
