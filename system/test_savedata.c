// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/savedata.c against research/clean-room/savedata.md: every
 * call before an initialize, the initialize, the save-data memory (set up, read, write, sync, its
 * icon and parameters, a write left unfinished), mounting, a mounted save's parameters, icon and
 * size, Ariel's metadata file (savedata_param.h), search, delete, events, backup, conversion, the
 * PS4 and transfer entries, terminate; in a root of its own under /tmp. Run by
 * `make -C system check`. Exit 0 = every expectation held and every control failed as it must.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"
#include "savedata_param.h"

struct ariel_process g_ariel;

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}
/* the system root and the title id, as kernel_file.c gives them: a root of the test's own */
static const char *g_test_root;
const char *ariel_title_id(void) { return "TEST00001"; }
int ariel_root_path(char *out, size_t n, const char *console_path)
{
	int l = snprintf(out, n, "%s%s", g_test_root, console_path);
	return l < 0 || (size_t)l >= n ? -1 : 0;
}
int ariel_param_string(const char *key, char *out, size_t outsz) { (void)key; (void)out; (void)outsz; return -1; }
void ariel_root_own_fd(int fd) { (void)fd; }      /* the sudo owner: test_files checks it */
int ariel_mkdir_p(const char *path)
{
	char t[4096];
	snprintf(t, sizeof t, "%s", path);
	for (char *c = t + 1; *c; c++)
		if (*c == '/') {
			*c = 0;
			mkdir(t, 0755);
			*c = '/';
		}
	return mkdir(t, 0755) && access(t, F_OK) ? -1 : 0;
}

/* kernel_file.c's save mounts, recorded: the Linux folder behind each /savedata<N> */
static char g_mount_host[ARIEL_SAVE_MOUNTS][4096];
int ariel_save_mount(unsigned slot, const char *host)
{
	if (slot >= ARIEL_SAVE_MOUNTS || g_mount_host[slot][0])
		return -1;
	snprintf(g_mount_host[slot], sizeof g_mount_host[slot], "%s", host);
	return 0;
}
void ariel_save_umount(unsigned slot)
{
	if (slot < ARIEL_SAVE_MOUNTS)
		g_mount_host[slot][0] = 0;
}

/* fsync seen: the files the library flushes while g_watch is set (the durability check), then the
 * system's own fsync */
#define SYNCED_MAX 256
static char g_synced[SYNCED_MAX][512];
static int g_nsynced, g_watch;
int fsync(int fd)
{
	if (g_watch && g_nsynced < SYNCED_MAX) {
		char l[64];
		snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
		const ssize_t n = readlink(l, g_synced[g_nsynced], sizeof g_synced[0] - 1);
		if (n > 0)
			g_synced[g_nsynced++][n] = 0;
	}
	return (int)syscall(SYS_fsync, fd);
}
static int synced(const char *path)
{
	for (int i = 0; i < g_nsynced; i++)
		if (!strcmp(g_synced[i], path))
			return 1;
	return 0;
}

struct dir_name { char data[32]; };
struct mount_point { char data[16]; };
struct mount3 { int32_t user_id; int32_t pad; const struct dir_name *dir_name; uint64_t blocks; uint64_t system_blocks;
		uint32_t mount_mode; int32_t pad2; int32_t resource; uint8_t reserved[32]; };
struct mount_result { struct mount_point mount_point; uint64_t required_blocks; uint32_t unused; uint32_t mount_status;
		      uint8_t reserved[28]; int32_t pad; };
int sceSaveDataMount3(const struct mount3 *m, struct mount_result *r);
int sceSaveDataUmount2(uint32_t mode, const struct mount_point *mp);
int sceSaveDataCreateTransactionResource(uint32_t size);
int sceSaveDataPrepare(const struct mount_point *mp, const void *p);
int sceSaveDataGetEventResult(const void *param, void *ev);
struct search_info { uint64_t blocks; uint64_t free_blocks; uint8_t reserved[32]; };
struct search_cond { int32_t user_id; int32_t pad; const void *title_id; const struct dir_name *dir_name; uint32_t key;
		     uint32_t order; uint8_t reserved[32]; };
struct param;
struct search_result { uint32_t hit_num; int32_t pad; struct dir_name *dir_names; uint32_t dir_names_num; uint32_t set_num;
		       struct param *params; struct search_info *infos; uint8_t reserved[12]; int32_t pad2; };
struct del { int32_t user_id; int32_t pad; const void *title_id; const struct dir_name *dir_name; uint32_t unused;
	     uint8_t reserved[32]; int32_t pad2; };
struct icon;
int sceSaveDataSetParam(const struct mount_point *mp, uint32_t type, const void *buf, size_t size);
int sceSaveDataGetParam(const struct mount_point *mp, uint32_t type, void *buf, size_t size, size_t *got);
int sceSaveDataSaveIcon(const struct mount_point *mp, const struct icon *icon);
int sceSaveDataLoadIcon(const struct mount_point *mp, struct icon *icon);
int sceSaveDataSaveIconByPath(const struct mount_point *mp, const char *path);
int sceSaveDataGetMountInfo(const struct mount_point *mp, struct search_info *info);
int sceSaveDataDirNameSearch(const struct search_cond *c, struct search_result *r);
int sceSaveDataDirNameSearchPs4(const struct search_cond *c, struct search_result *r);
int sceSaveDataDelete(const struct del *d);
int sceSaveDataCommit(const void *p);
int sceSaveDataDeleteTransactionResource(int32_t resource);
int sceSaveDataTerminate(void);
int sceSaveDataBackup(const void *b);
int sceSaveDataConvert(const void *c);
int sceSaveDataGetConvertProgress(float *p);
int sceSaveDataTransferringMountPs4(const void *m, struct mount_result *r);
#define E_BUSY        ((int)0x809f0003u)
#define E_NOT_MOUNTED ((int)0x809f0004u)
#define E_EXISTS      ((int)0x809f0007u)
#define E_NOT_FOUND   ((int)0x809f0008u)
#define E_NO_SPACE    ((int)0x809f000au)
#define E_MOUNT_FULL  ((int)0x809f000cu)
#define E_BAD_USER    ((int)0x809f0011u)

int sceSaveDataInitialize3(const void *init);
int sceSaveDataSetupSaveDataMemory2(const void *s, void *result);
int sceSaveDataGetSaveDataMemory2(void *g);
int sceSaveDataSetSaveDataMemory2(const void *s);
int sceSaveDataSyncSaveDataMemory(const void *sync);
unsigned ariel_savedata_inits(void);

#define E_PARAM     ((int)0x809f0000u)
#define E_NOT_INIT  ((int)0x809f0001u)
#define E_NOT_READY ((int)0x809f0012u)

struct mem_data { void *buf; size_t buf_size; size_t offset; uint8_t reserved[40]; };
struct param { char title[128]; char sub_title[128]; char detail[1024]; uint32_t user_param; int32_t pad;
	       int64_t mtime; uint8_t reserved[32]; };
struct icon { void *buf; size_t buf_size; size_t data_size; uint8_t reserved[32]; };
struct get2 { int32_t user_id; uint8_t padding[4]; struct mem_data *data; struct param *param; struct icon *icon;
	      uint32_t slot_id; uint8_t reserved[28]; };
struct setup2 { uint32_t option; int32_t user_id; size_t memory_size; size_t icon_memory_size;
		const struct param *init_param; const void *init_icon; uint32_t slot_id; uint8_t reserved[20]; };
struct setup_result { size_t existed_memory_size; uint8_t reserved[16]; };
struct set2 { int32_t user_id; uint8_t padding[4]; const struct mem_data *data; const struct param *param;
	      const void *icon; uint32_t data_num; uint32_t slot_id; uint8_t reserved[24]; };

/* ---- title E: TransferringMount and PrepareForTransferring ---- */
int sceSaveDataTransferringMount(const void *m, struct mount_result *r);
int sceSaveDataPrepareForTransferring(const struct mount_point *mp, const void *p);
typedef int (*transfer_fn)(const void *m, struct mount_result *r);
typedef int (*prepare_fn)(const struct mount_point *mp, const void *p);

static int mounts_now(void)
{
	int n = 0;
	for (int i = 0; i < ARIEL_SAVE_MOUNTS; i++)
		n += g_mount_host[i][0] != 0;
	return n;
}

/* TransferringMount's faults: NOT_FOUND with or without a result, the result zeroed, nothing
 * mounted; 0 for a correct implementation. m names an existing save of this title. */
static int transfer_faults(transfer_fn fn, const void *m)
{
	static const struct mount_result zero;
	struct mount_result r;
	int before = mounts_now(), faults = 0;
	memset(&r, 0x5a, sizeof r);
	faults += fn(m, &r) != E_NOT_FOUND;
	faults += memcmp(&r, &zero, sizeof r) != 0;
	if (mounts_now() != before) {
		faults++;
		sceSaveDataUmount2(0, &r.mount_point);
	}
	faults += fn(m, NULL) != E_NOT_FOUND;
	faults += fn(NULL, NULL) != E_NOT_FOUND;
	faults += mounts_now() != before;
	return faults;
}

/* two defective stand-ins the control runs: the save mounted as Mount3 would (the record's user id
 * at +0, its name at +0x10), and the result left untouched */
static int transfer_as_mount(const void *m, struct mount_result *r)
{
	if (!m)
		return E_NOT_FOUND;
	struct mount3 mm = { .user_id = *(const int32_t *)m, .mount_mode = 2 };
	memcpy(&mm.dir_name, (const char *)m + 0x10, sizeof mm.dir_name);
	return sceSaveDataMount3(&mm, r);
}
static int transfer_untouched(const void *m, struct mount_result *r)
{
	(void)m;
	(void)r;
	return E_NOT_FOUND;
}

/* the exit status of a PrepareForTransferring-shaped call in a child: 7 when it stops the run */
static int prepare_status(prepare_fn fn, const struct mount_point *mp)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		struct { int32_t resource; uint32_t mode; uint8_t reserved[32]; } param = { 1, 0, { 0 } };
		_exit(fn(mp, &param) == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the exit status of a Mount3 in a child: 7 when it stops the run */
static int mount_status_in_child(const struct mount3 *m)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		struct mount_result r;
		_exit(sceSaveDataMount3(m, &r) == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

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

static int write_host(const char *path, const void *b, size_t n)
{
	const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return -1;
	const int ok = write(fd, b, n) == (ssize_t)n;
	close(fd);
	return ok ? 0 : -1;
}

/* memory.journal as savedata.c's comment defines it: one range, its checksum right or broken */
static int write_journal(const char *area, uint64_t off, const uint8_t *b, uint64_t len, int broken)
{
	uint8_t j[256];
	const uint32_t version = 1, count = 1;
	size_t at = 0;
	memcpy(j, "ARIELSDJ", 8);
	memcpy(j + 8, &version, 4);
	memcpy(j + 12, &count, 4);
	memcpy(j + 16, &off, 8);
	memcpy(j + 24, &len, 8);
	memcpy(j + 32, b, (size_t)len);
	at = 32 + (size_t)len;
	uint64_t h = 0xcbf29ce484222325ull;
	for (size_t i = 0; i < at; i++) {
		h ^= j[i];
		h *= 0x100000001b3ull;
	}
	h ^= (uint64_t)(broken != 0);
	memcpy(j + at, &h, 8);
	char p[4300];
	snprintf(p, sizeof p, "%s/memory.journal", area);
	return write_host(p, j, at + 8);
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	char dir[] = "/tmp/ariel-savedata-XXXXXX";
	if (!mkdtemp(dir))
		return 1;
	g_test_root = dir;

	struct setup2 su = { .option = 1, .user_id = 0x10000000, .memory_size = 4096, .slot_id = 0 };
	struct setup_result res;
	struct param ip = { .title = "Initial" };
	su.init_param = &ip;
	uint8_t buf[64];
	struct mem_data md = { .buf = buf, .buf_size = 16, .offset = 100 };
	struct get2 g = { .user_id = 0x10000000, .data = &md, .slot_id = 0 };
	int32_t sync[4] = { 0x10000000, 0, 0, 0 };

	/* before an initialize: NOT_INITIALIZED from every call, before its argument checks (item 1) */
	{
		struct dir_name pre = { "PRE" };
		struct mount3 pm = { .user_id = 0x10000000, .dir_name = &pre, .mount_mode = 0x20 };
		struct mount_result pr;
		struct mount_point mp0 = { "/savedata0" };
		struct search_info si;
		struct search_result sr = { 0 };
		struct search_cond sc = { .user_id = 0x10000000 };
		struct del dl = { .user_id = 0x10000000, .dir_name = &pre };
		struct { int32_t user_id; int32_t pad; const void *t; const struct dir_name *d; const void *f; uint8_t r[32]; }
			bk = { 0x10000000, 0, NULL, &pre, NULL, { 0 } };
		uint8_t ev[0x68], tbuf[128];
		float pg;
		expect("setup before init", sceSaveDataSetupSaveDataMemory2(&su, &res), E_NOT_INIT);
		expect("mount3 before init", sceSaveDataMount3(&pm, &pr), E_NOT_INIT);
		expect("mount3 with a null record before init", sceSaveDataMount3(NULL, NULL), E_NOT_INIT);
		expect("umount2 before init", sceSaveDataUmount2(0, &mp0), E_NOT_INIT);
		expect("setParam before init", sceSaveDataSetParam(&mp0, 1, "x", 2), E_NOT_INIT);
		expect("getParam before init", sceSaveDataGetParam(&mp0, 1, tbuf, sizeof tbuf, NULL), E_NOT_INIT);
		expect("getMountInfo before init", sceSaveDataGetMountInfo(&mp0, &si), E_NOT_INIT);
		expect("search before init", sceSaveDataDirNameSearch(&sc, &sr), E_NOT_INIT);
		expect("delete before init", sceSaveDataDelete(&dl), E_NOT_INIT);
		expect("backup before init", sceSaveDataBackup(&bk), E_NOT_INIT);
		expect("convert before init", sceSaveDataConvert(&bk), E_NOT_INIT);
		expect("getEventResult before init", sceSaveDataGetEventResult(NULL, ev), E_NOT_INIT);
		expect("prepare before init", sceSaveDataPrepare(&mp0, NULL), E_NOT_INIT);
		expect("commit before init", sceSaveDataCommit(NULL), E_NOT_INIT);
		expect("createTransactionResource before init", sceSaveDataCreateTransactionResource(0), E_NOT_INIT);
		expect("get before init", sceSaveDataGetSaveDataMemory2(&g), E_NOT_INIT);
		expect("sync before init", sceSaveDataSyncSaveDataMemory(sync), E_NOT_INIT);
		expect("getConvertProgress before init", sceSaveDataGetConvertProgress(&pg), E_NOT_INIT);
		expect("terminate before init", sceSaveDataTerminate(), E_NOT_INIT);
		char pre_dir[4200];
		snprintf(pre_dir, sizeof pre_dir, "%s/user/home/10000000/savedata_prospero/TEST00001/PRE", dir);
		expect("the mount before init made nothing", access(pre_dir, F_OK), -1);
	}
	expect("init", sceSaveDataInitialize3(NULL), 0);
	expect("init again (the plugin's)", sceSaveDataInitialize3(NULL), 0);
	expect("two counted", ariel_savedata_inits(), 2);
	expect("setup null", sceSaveDataSetupSaveDataMemory2(NULL, &res), E_PARAM);
	expect("get null", sceSaveDataGetSaveDataMemory2(NULL), E_PARAM);
	expect("get before setup: MEMORY_NOT_READY", sceSaveDataGetSaveDataMemory2(&g), E_NOT_READY);
	expect("sync before setup: MEMORY_NOT_READY", sceSaveDataSyncSaveDataMemory(sync), E_NOT_READY);
	struct setup2 big = su;
	big.memory_size = 0;
	expect("setup of 0 bytes", sceSaveDataSetupSaveDataMemory2(&big, &res), E_PARAM);
	/* no fixed cap (section 4, decided): above 32 MiB is made; a size the storage cannot hold is
	 * NO_SPACE_FS and leaves no area */
	big.memory_size = (33u << 20);
	big.slot_id = 6;
	big.init_param = NULL;
	memset(&res, 0xcc, sizeof res);
	expect("setup of 33 MiB (no cap)", sceSaveDataSetupSaveDataMemory2(&big, &res), 0);
	expect("its existed 0", res.existed_memory_size, 0);
	big.memory_size = 1ull << 62;
	big.slot_id = 5;
	expect("setup the storage cannot hold: NO_SPACE_FS", sceSaveDataSetupSaveDataMemory2(&big, &res), E_NO_SPACE);
	struct get2 g5 = { .user_id = 0x10000000, .slot_id = 5 };
	expect("... and no area left for it", sceSaveDataGetSaveDataMemory2(&g5), E_NOT_READY);

	/* the first setup: a new zero area, existed 0 */
	memset(&res, 0xcc, sizeof res);
	expect("setup", sceSaveDataSetupSaveDataMemory2(&su, &res), 0);
	expect("existed 0 (new)", res.existed_memory_size, 0);
	char area[4200], bin[4300];
	snprintf(area, sizeof area, "%s/user/home/10000000/savedata_prospero_memory/TEST00001/slot0", dir);
	snprintf(bin, sizeof bin, "%s/memory.bin", area);
	struct stat bst;
	expect("the area's bytes at savedata_prospero_memory/<title>/slot0/memory.bin, 4096 of them",
	       !stat(bin, &bst) && bst.st_size == 4096, 1);
	memset(buf, 0xee, sizeof buf);
	struct param gp;
	g.param = &gp;
	expect("get", sceSaveDataGetSaveDataMemory2(&g), 0);
	expect("zeros read", buf[0] | buf[15], 0);
	expect("only 16 bytes read", buf[16], 0xee);
	expect("the initial parameters kept", strcmp(gp.title, "Initial"), 0);
	struct get2 gn = { .user_id = 0x10000000, .param = &gp, .slot_id = 0 };
	expect("get with no data record: 0", sceSaveDataGetSaveDataMemory2(&gn), 0);

	/* a set, read back; ranges outside the area refused before anything is written */
	uint8_t w1[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, w2[4] = { 9, 9, 9, 9 };
	struct mem_data sd[2] = { { .buf = w1, .buf_size = 8, .offset = 100 }, { .buf = w2, .buf_size = 4, .offset = 4092 } };
	struct set2 s = { .user_id = 0x10000000, .data = sd, .data_num = 2, .slot_id = 0 };
	expect("set two ranges", sceSaveDataSetSaveDataMemory2(&s), 0);
	expect("get", sceSaveDataGetSaveDataMemory2(&g), 0);
	expect("first range read back", buf[0] == 1 && buf[7] == 8 && buf[8] == 0, 1);
	struct mem_data bad[2] = { { .buf = w2, .buf_size = 4, .offset = 0 }, { .buf = w2, .buf_size = 8, .offset = 4092 } };
	struct set2 sb = { .user_id = 0x10000000, .data = bad, .data_num = 2 };
	expect("a range past the end: PARAMETER", sceSaveDataSetSaveDataMemory2(&sb), E_PARAM);
	md.offset = 0;
	sceSaveDataGetSaveDataMemory2(&g);
	expect("nothing written by the refused set", buf[0], 0);
	md.offset = 4090, md.buf_size = 16;
	expect("get past the end: PARAMETER", sceSaveDataGetSaveDataMemory2(&g), E_PARAM);
	{
		/* dataNum 0 counts as one record */
		uint8_t w3[2] = { 0x31, 0x32 };
		struct mem_data one = { .buf = w3, .buf_size = 2, .offset = 300 };
		struct set2 s0 = { .user_id = 0x10000000, .data = &one, .data_num = 0 };
		expect("set with dataNum 0", sceSaveDataSetSaveDataMemory2(&s0), 0);
		md.offset = 300, md.buf_size = 2;
		sceSaveDataGetSaveDataMemory2(&g);
		expect("... its one record written", buf[0] == 0x31 && buf[1] == 0x32, 1);
	}
	uint8_t ev0[0x68];
	expect("sync", sceSaveDataSyncSaveDataMemory(sync), 0);
	expect("sync queues no event (item 9)", sceSaveDataGetEventResult(NULL, ev0), E_NOT_FOUND);

	/* a second setup keeps the area and reports its size, its parameters kept (item 7); a larger
	 * one keeps the bytes */
	struct param ip2 = { .title = "Other" };
	su.init_param = &ip2;
	expect("setup again", sceSaveDataSetupSaveDataMemory2(&su, &res), 0);
	expect("existed 4096", res.existed_memory_size, 4096);
	md.offset = 0, md.buf_size = 1;
	sceSaveDataGetSaveDataMemory2(&g);
	expect("an existing area keeps its parameters (item 7)", strcmp(gp.title, "Initial"), 0);
	su.memory_size = 8192;
	expect("setup larger", sceSaveDataSetupSaveDataMemory2(&su, &res), 0);
	md.offset = 100, md.buf_size = 8;
	sceSaveDataGetSaveDataMemory2(&g);
	expect("bytes kept across the growth", buf[0] == 1 && buf[7] == 8, 1);
	md.offset = 8000;
	expect("the new size readable", sceSaveDataGetSaveDataMemory2(&g), 0);

	/* the area's parameters replaced whole by a set (the reserved bytes and mtime as given) */
	{
		struct param sp = { .title = "Slot #1", .detail = "Chapter 2", .user_param = 42, .mtime = 1234 };
		sp.reserved[0] = 0x42;
		sp.reserved[31] = 0x24;
		struct set2 ps = { .user_id = 0x10000000, .param = &sp, .slot_id = 0 };
		expect("set parameters only", sceSaveDataSetSaveDataMemory2(&ps), 0);
		memset(&gp, 0x77, sizeof gp);
		sceSaveDataGetSaveDataMemory2(&gn);
		expect("... read back whole, reserved bytes and mtime included", memcmp(&gp, &sp, sizeof sp), 0);
	}
	/* the area's icon (item 8): Setup's initIcon on a new area, replaced by a Set, none: dataSize 0 */
	{
		uint8_t png[5] = { 0x89, 'P', 'N', 'G', 0x0d }, png2[3] = { 7, 8, 9 }, back[8];
		struct icon ii = { png, 5, 5, { 0 } }, ri = { back, sizeof back, 0, { 0 } };
		struct setup2 s7 = { .user_id = 0x10000000, .memory_size = 64, .init_icon = &ii, .slot_id = 7 };
		expect("setup slot 7 with an icon", sceSaveDataSetupSaveDataMemory2(&s7, &res), 0);
		struct get2 g7 = { .user_id = 0x10000000, .icon = &ri, .slot_id = 7 };
		memset(back, 0, sizeof back);
		expect("get its icon", sceSaveDataGetSaveDataMemory2(&g7), 0);
		expect("... dataSize 5, its bytes", ri.data_size == 5 && !memcmp(back, png, 5), 1);
		struct icon si3 = { png2, 3, 3, { 0 } };
		struct set2 s7s = { .user_id = 0x10000000, .icon = &si3, .slot_id = 7 };
		expect("set a new icon", sceSaveDataSetSaveDataMemory2(&s7s), 0);
		sceSaveDataGetSaveDataMemory2(&g7);
		expect("... dataSize 3, the new bytes", ri.data_size == 3 && !memcmp(back, png2, 3), 1);
		struct get2 g0i = { .user_id = 0x10000000, .icon = &ri, .slot_id = 0 };
		ri.data_size = 99;
		expect("get the icon of an area with none: 0", sceSaveDataGetSaveDataMemory2(&g0i), 0);
		expect("... dataSize 0", ri.data_size, 0);
	}
	/* a write left unfinished (memory.journal): a whole one is completed, a torn one discarded */
	{
		const uint8_t jb[4] = { 0xab, 0xcd, 0xef, 0x01 };
		char jp[4300];
		snprintf(jp, sizeof jp, "%s/memory.journal", area);
		expect("a whole journal written", write_journal(area, 500, jb, 4, 0), 0);
		md.offset = 500, md.buf_size = 4;
		expect("get after it", sceSaveDataGetSaveDataMemory2(&g), 0);
		expect("... the journal's bytes applied", !memcmp(buf, jb, 4), 1);
		expect("... the journal gone", access(jp, F_OK), -1);
		expect("a torn journal written", write_journal(area, 600, jb, 4, 1), 0);
		md.offset = 600;
		expect("get after it", sceSaveDataGetSaveDataMemory2(&g), 0);
		expect("... the area as before (zeros)", buf[0] | buf[1] | buf[2] | buf[3], 0);
		expect("... the journal gone", access(jp, F_OK), -1);
		/* a whole, checksum-valid journal whose range crosses the area's end: discarded */
		struct stat jst;
		expect("a journal with a range past the end written", write_journal(area, 8190, jb, 4, 0), 0);
		md.offset = 8188;
		expect("get after it", sceSaveDataGetSaveDataMemory2(&g), 0);
		expect("... the area's size kept (8192)", !stat(bin, &jst) && jst.st_size == 8192, 1);
		expect("... its last bytes as before (zeros)", buf[2] | buf[3], 0);
		expect("... the journal gone", access(jp, F_OK), -1);
	}

	/* mounted save data */
	struct dir_name dn = { "SAVEDATA00" }, other = { "other" }, bad1 = { "a/b" }, bad2 = { ".." };
	struct mount3 m = { .user_id = 0x10000000, .dir_name = &dn, .blocks = 1024, .mount_mode = 2 };
	struct mount_result mr;
	memset(&mr, 0x5a, sizeof mr);
	expect("mount3 RDWR of a save that does not exist: NOT_FOUND", sceSaveDataMount3(&m, &mr), E_NOT_FOUND);
	expect("the failed mount left the result as it was", mr.mount_status, 0x5a5a5a5a);
	expect("mount3 null result: PARAMETER", sceSaveDataMount3(&m, NULL), E_PARAM);
	m.dir_name = &bad1;
	expect("a name with '/': PARAMETER", sceSaveDataMount3(&m, &mr), E_PARAM);
	m.dir_name = &bad2;
	expect("the name '..': PARAMETER", sceSaveDataMount3(&m, &mr), E_PARAM);
	m.dir_name = &dn;
	{
		/* user ids 0 and -1: INVALID_LOGIN_USER (item 10); mode 0: PARAMETER, another mode with none of
		 * the four: a named stop (item 2) */
		struct mount3 bu = m;
		bu.user_id = 0;
		expect("user 0: INVALID_LOGIN_USER", sceSaveDataMount3(&bu, &mr), E_BAD_USER);
		bu.user_id = -1;
		expect("user -1: INVALID_LOGIN_USER", sceSaveDataMount3(&bu, &mr), E_BAD_USER);
		struct mount3 m0 = m;
		m0.mount_mode = 0;
		expect("mode 0: PARAMETER", sceSaveDataMount3(&m0, &mr), E_PARAM);
		m0.mount_mode = 0x8;
		expect("mode 0x8 (DESTRUCT_OFF alone) stops", mount_status_in_child(&m0), 7);
	}
	m.mount_mode = 0x20 | 0x2;              /* CREATE2 | RDWR */
	expect("mount3 CREATE2 makes it", sceSaveDataMount3(&m, &mr), 0);
	expect("at /savedata0", strcmp(mr.mount_point.data, "/savedata0"), 0);
	expect("mount_status 1 (made)", mr.mount_status, 1);
	char host[4200];
	snprintf(host, sizeof host, "%s/user/home/10000000/savedata_prospero/TEST00001/SAVEDATA00", dir);
	expect("the folder exists", access(host, F_OK), 0);
	{
		/* control: the old layout (decimal user under the title's folder) is not made */
		char old[4200];
		snprintf(old, sizeof old, "%s/savedata/u268435456/SAVEDATA00", dir);
		expect("control: the old decimal-user folder does not exist", access(old, F_OK), -1);
		/* another user's home has no such save: RDWR alone of it is NOT_FOUND */
		struct mount3 ou = m;
		struct mount_result our;
		ou.user_id = 0x10000001;
		ou.mount_mode = 0x2;
		expect("user 0x10000001 does not see it: NOT_FOUND", sceSaveDataMount3(&ou, &our), E_NOT_FOUND);
	}
	expect("/savedata0 is that folder", strcmp(g_mount_host[0], host), 0);
	{
		/* the new save's metadata: sce_sys/param.txt inside it, its declared blocks, no parameters */
		struct sd_meta meta;
		expect("its metadata file read by savedata_param.h", sd_meta_read(host, &meta), 0);
		expect("... blocks 1024 kept", meta.has_blocks && meta.blocks == 1024, 1);
		expect("... no parameters yet", meta.has_param, 0);
	}
	expect("the same save again: BUSY", sceSaveDataMount3(&m, &mr), E_BUSY);
	struct mount_result mr2;
	m.dir_name = &other;
	m.mount_mode = 0x4;                     /* CREATE */
	expect("a second save CREATE", sceSaveDataMount3(&m, &mr2), 0);
	expect("at /savedata1", strcmp(mr2.mount_point.data, "/savedata1"), 0);
	expect("unmount the second", sceSaveDataUmount2(0, &mr2.mount_point), 0);
	expect("CREATE of an existing save: EXISTS", sceSaveDataMount3(&m, &mr2), E_EXISTS);
	m.mount_mode = 0x4 | 0x20;
	expect("CREATE | CREATE2 of an existing save: EXISTS (item 3)", sceSaveDataMount3(&m, &mr2), E_EXISTS);
	{
		/* CREATE2 of an existing save opens it: status 0, its files kept */
		char f[4300];
		snprintf(f, sizeof f, "%s/user/home/10000000/savedata_prospero/TEST00001/other/progress.bin", dir);
		expect("a file in \"other\"", write_host(f, "abc", 3), 0);
		m.mount_mode = 0x20;
		memset(&mr2, 0x5a, sizeof mr2);
		expect("CREATE2 of an existing save", sceSaveDataMount3(&m, &mr2), 0);
		expect("... mount_status 0", mr2.mount_status, 0);
		expect("... its file kept", access(f, F_OK), 0);
		sceSaveDataUmount2(0, &mr2.mount_point);
	}
	m.mount_mode = 0x1;                     /* RDONLY */
	expect("RDONLY of an existing save", sceSaveDataMount3(&m, &mr2), 0);
	expect("mount_status 0 (existed)", mr2.mount_status, 0);
	expect("prepare", sceSaveDataPrepare(&mr.mount_point, NULL), 0);
	int t0 = sceSaveDataCreateTransactionResource(0x1000), t1 = sceSaveDataCreateTransactionResource(0);
	expect("transaction resources non-negative and different", t0 >= 0 && t1 >= 0 && t0 != t1, 1);
	uint8_t ev[128];
	expect("no save-data event: NOT_FOUND", sceSaveDataGetEventResult(NULL, ev), E_NOT_FOUND);
	expect("event result null: PARAMETER", sceSaveDataGetEventResult(NULL, NULL), E_PARAM);
	{
		/* durability: a file the title wrote through the mount is flushed before Umount2 returns */
		char f[4300];
		snprintf(f, sizeof f, "%s/slot.dat", host);
		expect("a file written in /savedata0's folder", write_host(f, "progress", 8), 0);
		g_nsynced = 0;
		g_watch = 1;
		expect("umount /savedata0", sceSaveDataUmount2(0, &mr.mount_point), 0);
		g_watch = 0;
		expect("... the file flushed by it", synced(f), 1);
	}
	expect("its mount gone", g_mount_host[0][0], 0);
	expect("umount it again: NOT_MOUNTED", sceSaveDataUmount2(0, &mr.mount_point), E_NOT_MOUNTED);
	struct mount_point unterminated;
	memset(unterminated.data, 'x', sizeof unterminated.data);
	expect("an unterminated mount point: PARAMETER", sceSaveDataUmount2(0, &unterminated), E_PARAM);
	sceSaveDataUmount2(0, &mr2.mount_point);
	/* a save made with blocks 0 reports 16384 blocks (section 4, decided), in GetMountInfo and the
	 * search's infos */
	{
		struct dir_name zn = { "NOBLOCKS" };
		struct mount3 zm = { .user_id = 0x10000000, .dir_name = &zn, .blocks = 0, .mount_mode = 0x4 };
		struct mount_result zr;
		struct search_info zi;
		expect("NOBLOCKS CREATE with 0 blocks", sceSaveDataMount3(&zm, &zr), 0);
		expect("getMountInfo of it", sceSaveDataGetMountInfo(&zr.mount_point, &zi), 0);
		expect("... blocks 16384", (long long)zi.blocks, 16384);
		struct dir_name zname[1];
		struct search_info zinfo[1];
		struct search_cond zc = { .user_id = 0x10000000, .dir_name = &zn };
		struct search_result zs = { .dir_names = zname, .dir_names_num = 1, .infos = zinfo };
		expect("search \"NOBLOCKS\"", sceSaveDataDirNameSearch(&zc, &zs) == 0 && zs.set_num == 1, 1);
		expect("... its infos blocks 16384", (long long)zinfo[0].blocks, 16384);
		sceSaveDataUmount2(0, &zr.mount_point);
		struct del zd = { .user_id = 0x10000000, .dir_name = &zn };
		sceSaveDataDelete(&zd);
	}
	/* a mounted save's parameters, icon and size; search and delete */
	{
		struct dir_name pn = { "PARAMS01" };
		struct mount3 pm = { .user_id = 0x10000000, .dir_name = &pn, .blocks = 200, .mount_mode = 0x4 };
		struct mount_result pr;
		expect("PARAMS01 CREATE with 200 blocks", sceSaveDataMount3(&pm, &pr), 0);
		const struct mount_point *p = &pr.mount_point;
		char phost[4200];
		snprintf(phost, sizeof phost, "%s/user/home/10000000/savedata_prospero/TEST00001/PARAMS01", dir);
		expect("setParam TITLE \"Hello\"", sceSaveDataSetParam(p, 1, "Hello", 6), 0);
		char title[128] = { 0 };
		size_t got = 0;
		expect("getParam TITLE", sceSaveDataGetParam(p, 1, title, sizeof title, &got), 0);
		expect("its text", strcmp(title, "Hello"), 0);
		expect("its size 128 (item 13: the field's size)", (long long)got, 128);
		expect("getParam TITLE into 127 bytes: PARAMETER (item 13)", sceSaveDataGetParam(p, 1, title, 127, &got),
		       E_PARAM);
		uint32_t up = 7;
		expect("setParam USER_PARAM 7", sceSaveDataSetParam(p, 4, &up, 4), 0);
		expect("setParam USER_PARAM with 2 bytes: PARAMETER", sceSaveDataSetParam(p, 4, &up, 2), E_PARAM);
		expect("setParam type 9: PARAMETER", sceSaveDataSetParam(p, 9, &up, 4), E_PARAM);
		int64_t mt = 1000;
		expect("setParam MTIME: PARAMETER (item 12)", sceSaveDataSetParam(p, 5, &mt, 8), E_PARAM);
		expect("setParam size 0: PARAMETER", sceSaveDataSetParam(p, 1, "x", 0), E_PARAM);
		char long_text[200];
		memset(long_text, 'a', sizeof long_text);
		expect("setParam SUB_TITLE of 200 bytes, no NUL", sceSaveDataSetParam(p, 2, long_text, sizeof long_text), 0);
		struct param all;
		expect("getParam ALL", sceSaveDataGetParam(p, 0, &all, sizeof all, &got), 0);
		expect("ALL: the title kept", strcmp(all.title, "Hello"), 0);
		expect("ALL: user param 7", all.user_param, 7);
		expect("ALL: the sub-title cut to 127 bytes", (long long)strnlen(all.sub_title, 128), 127);
		expect("ALL: mtime set", all.mtime > 0, 1);
		expect("getParam ALL into 100 bytes: PARAMETER", sceSaveDataGetParam(p, 0, &all, 100, &got), E_PARAM);
		{
			/* the metadata file: inside the save (sce_sys/param.txt), none beside it, read by the
			 * shared reader with the save's declared blocks */
			struct sd_meta meta;
			char beside[4300];
			snprintf(beside, sizeof beside, "%s.param", phost);
			expect("no record beside the folder", access(beside, F_OK), -1);
			expect("sd_meta_read of PARAMS01", sd_meta_read(phost, &meta), 0);
			expect("... its parameters whole", meta.has_param, 1);
			expect("... its title", strcmp(meta.p.title, "Hello"), 0);
			expect("... its user param", meta.p.user_param, 7);
			expect("... blocks 200", meta.has_blocks && meta.blocks == 200, 1);
			expect("sd_save_has(PARAMS01)", sd_save_has(dir, 0x10000000, "TEST00001", "PARAMS01", 8), 1);
			expect("sd_save_has(SAVEDATA00): no parameters, not whole",
			       sd_save_has(dir, 0x10000000, "TEST00001", "SAVEDATA00", 10), 0);
			/* a text with a newline, a tab and '%' kept exactly, the file holding them escaped */
			static const char tricky[] = "line1\nline2 %41\tend";
			expect("setParam DETAIL with a newline, a tab and '%'", sceSaveDataSetParam(p, 3, tricky, sizeof tricky), 0);
			char detail[1024];
			expect("getParam DETAIL", sceSaveDataGetParam(p, 3, detail, sizeof detail, &got), 0);
			expect("... the same text", strcmp(detail, tricky), 0);
			char mpath[4300], text[8192];
			snprintf(mpath, sizeof mpath, "%s/" SD_META_FILE, phost);
			FILE *mf = fopen(mpath, "rb");
			const size_t tn = mf ? fread(text, 1, sizeof text - 1, mf) : 0;
			if (mf)
				fclose(mf);
			text[tn] = 0;
			expect("... escaped in the file", strstr(text, "detail line1%0Aline2 %2541%09end\n") != NULL, 1);
		}
		struct mount_point nm = { "/savedata9" };
		expect("setParam on a mount point not mounted: NOT_MOUNTED", sceSaveDataSetParam(&nm, 1, "x", 2), E_NOT_MOUNTED);
		struct search_info si;
		expect("getMountInfo before the icon", sceSaveDataGetMountInfo(p, &si), 0);
		const long long free_before = (long long)si.free_blocks;
		expect("... blocks 200", (long long)si.blocks, 200);
		expect("... free blocks no more than 200", free_before <= 200, 1);
		uint8_t png[5] = { 0x89, 'P', 'N', 'G', 0x0d }, back[3] = { 0 };
		struct { void *buf; size_t buf_size; size_t data_size; uint8_t reserved[32]; } ic = { png, 5, 5, { 0 } },
			lc = { back, 3, 0, { 0 } };
		expect("loadIcon with none: NOT_FOUND", sceSaveDataLoadIcon(p, (struct icon *)&lc), E_NOT_FOUND);
		expect("saveIcon 5 bytes", sceSaveDataSaveIcon(p, (const struct icon *)&ic), 0);
		char ipath[4300];
		snprintf(ipath, sizeof ipath, "%s/" SD_ICON_FILE, phost);
		expect("... at sce_sys/icon0.png in the save", access(ipath, F_OK), 0);
		expect("loadIcon into 3 bytes", sceSaveDataLoadIcon(p, (struct icon *)&lc), 0);
		expect("data_size 5", (long long)lc.data_size, 5);
		expect("its first 3 bytes", memcmp(back, png, 3), 0);
		/* saveIconByPath (item 14, the old answer kept): PARAMETER only for the mount point itself;
		 * OK unmounted too; the path is not read, so the saved icon stays (title D's trap) */
		expect("saveIconByPath with no mount point: PARAMETER", sceSaveDataSaveIconByPath(NULL, "/app0/x.png"), E_PARAM);
		struct mount_point full;
		memset(full.data, 'a', sizeof full.data);
		expect("saveIconByPath with no NUL in the mount point: PARAMETER", sceSaveDataSaveIconByPath(&full, "/app0/x.png"),
		       E_PARAM);
		expect("saveIconByPath on a mount point not mounted: OK (no check)", sceSaveDataSaveIconByPath(&nm, "/app0/x.png"), 0);
		expect("saveIconByPath with a null path: OK (not read)", sceSaveDataSaveIconByPath(p, NULL), 0);
		expect("saveIconByPath: OK", sceSaveDataSaveIconByPath(p, "/app0/sce_sys/icon0.png"), 0);
		memset(back, 0, sizeof back);
		lc.data_size = 0;
		expect("the icon after it: still the 5 bytes saved", sceSaveDataLoadIcon(p, (struct icon *)&lc) == 0 &&
		       lc.data_size == 5 && !memcmp(back, png, 3), 1);
		expect("getMountInfo", sceSaveDataGetMountInfo(p, &si), 0);
		expect("blocks 200", (long long)si.blocks, 200);
		expect("free blocks below the declared 200 after the icon", (long long)si.free_blocks < 200, 1);
		struct dir_name pat = { "PARAMS0_" }, names[4];
		struct param params[4];
		struct search_info infos[4];
		struct search_cond sc = { .user_id = 0x10000000, .dir_name = &pat };
		struct search_result sr = { .dir_names = names, .dir_names_num = 4, .params = params, .infos = infos };
		expect("search \"PARAMS0_\"", sceSaveDataDirNameSearch(&sc, &sr), 0);
		expect("one hit", sr.hit_num, 1);
		expect("its name", strcmp(names[0].data, "PARAMS01"), 0);
		expect("its parameters", params[0].user_param, 7);
		expect("its blocks", (long long)infos[0].blocks, 200);
		struct dir_name pat2 = { "PARAMS0" }, lower = { "params0_" };
		sc.dir_name = &pat2;
		sceSaveDataDirNameSearch(&sc, &sr);
		expect("\"PARAMS0\" matches nothing", sr.hit_num, 0);
		sc.dir_name = &lower;
		sceSaveDataDirNameSearch(&sc, &sr);
		expect("\"params0_\" matches nothing (case-sensitive, item 15)", sr.hit_num, 0);
		sc.dir_name = NULL;
		sc.key = 1;
		sc.order = 1;
		sr.dir_names_num = 1;
		expect("search all by user param, descending", sceSaveDataDirNameSearch(&sc, &sr), 0);
		expect("at least 3 saves found", sr.hit_num >= 3, 1);
		expect("one set", sr.set_num, 1);
		expect("the highest user param first: PARAMS01", strcmp(names[0].data, "PARAMS01"), 0);
		{
			/* by name: the set entries are the first dirNamesNum of the whole list, hitNum all */
			sc.key = 0;
			sc.order = 0;
			sr.dir_names_num = 4;
			sceSaveDataDirNameSearch(&sc, &sr);
			const uint32_t all_hits = sr.hit_num;
			char first[2][32];
			memcpy(first[0], names[0].data, 32);
			memcpy(first[1], names[1].data, 32);
			sr.dir_names_num = 2;
			memset(names, 0, sizeof names);
			expect("search by name, two entries", sceSaveDataDirNameSearch(&sc, &sr), 0);
			expect("... hitNum counts all hits", sr.hit_num == all_hits && all_hits > 2, 1);
			expect("... setNum 2", sr.set_num, 2);
			expect("... the first two of the list, in order",
			       !strcmp(names[0].data, first[0]) && !strcmp(names[1].data, first[1]) &&
			       strcmp(names[0].data, names[1].data) < 0, 1);
			expect("... nothing past them", names[2].data[0], 0);
			sr.dir_names_num = 1;
		}
		sc.key = 4;
		expect("sort key 4: PARAMETER", sceSaveDataDirNameSearch(&sc, &sr), E_PARAM);
		sc.key = 0;
		expect("search PS4 saves: none", sceSaveDataDirNameSearchPs4(&sc, &sr) == 0 && sr.hit_num == 0, 1);
		struct del dl = { .user_id = 0x10000000, .dir_name = &pn };
		expect("delete while mounted: BUSY", sceSaveDataDelete(&dl), E_BUSY);
		expect("commit", sceSaveDataCommit(NULL), 0);
		expect("delete a transaction resource", sceSaveDataDeleteTransactionResource(0), 0);
		sceSaveDataUmount2(0, p);
		/* C5: another title's id stops the run and leaves this title's save of that name */
		static const char other[12] = "OTHER0001", own[12] = "TEST00001";
		dl.title_id = other;
		fflush(stdout);
		pid_t child = fork();
		if (child == 0)
			_exit(sceSaveDataDelete(&dl) == 0 ? 0 : 1);
		int st = 0;
		waitpid(child, &st, 0);
		expect("delete with another title's id stops", WIFEXITED(st) ? WEXITSTATUS(st) : -1, 7);
		expect("... and this title's PARAMS01 is still there", access(phost, F_OK), 0);
		dl.title_id = own;
		expect("delete PARAMS01 by its own title id", sceSaveDataDelete(&dl), 0);
		dl.title_id = NULL;
		expect("delete PARAMS01 again: 0 with none there", sceSaveDataDelete(&dl), 0);
		expect("its folder gone", access(phost, F_OK), -1);
		/* its parameters gone: a fresh save of that name reads zeros */
		pm.mount_mode = 0x20;
		expect("PARAMS01 made again", sceSaveDataMount3(&pm, &pr), 0);
		expect("... as a new save", pr.mount_status, 1);
		memset(&all, 0x77, sizeof all);
		sceSaveDataGetParam(p, 0, &all, sizeof all, &got);
		expect("... its parameters zero", all.title[0] | all.sub_title[0] | all.detail[0] | (int)all.user_param, 0);
		sceSaveDataUmount2(0, p);
		sceSaveDataDelete(&dl);
		sc.dir_name = &pat;
		sr.dir_names_num = 4;
		sceSaveDataDirNameSearch(&sc, &sr);
		expect("search \"PARAMS0_\" after: none", sr.hit_num, 0);
	}

	/* backup, PS4 transfer, conversion, and the event queue behind them */
	{
		struct ev { uint32_t type; int32_t error_code; int32_t user_id; uint8_t padding[4]; char title_id[16];
			    struct dir_name dir_name; uint8_t reserved[40]; } e;
		struct title_id { char data[10]; char pad[2]; } tid = { .data = "TEST00001" };
		struct dir_name bn = { "SAVEDATA00" }, missing = { "MISSING" }, unterm;
		memset(unterm.data, 'y', sizeof unterm.data);
		struct { int32_t user_id; int32_t pad; const struct title_id *title_id; const struct dir_name *dir_name;
			 const void *fingerprint; uint8_t reserved[32]; } bk = { .user_id = 0x10000000, .title_id = &tid, .dir_name = &bn };
		struct { int32_t user_id; int32_t pad; const struct dir_name *dir_name; uint8_t unknown[48]; }
			cv = { .user_id = 0x10000000, .dir_name = &bn };
		struct { int32_t user_id; const struct title_id *title_id; const struct dir_name *dir_name; const void *fingerprint;
			 uint8_t reserved[32]; } tm = { .user_id = 0x10000000, .dir_name = &bn };
		float pr = -1.0f;
		expect("backup null: PARAMETER", sceSaveDataBackup(NULL), E_PARAM);
		bk.dir_name = &unterm;
		expect("backup of an unterminated name: PARAMETER", sceSaveDataBackup(&bk), E_PARAM);
		bk.dir_name = &bn;
		expect("progress null: PARAMETER", sceSaveDataGetConvertProgress(NULL), E_PARAM);
		expect("progress before a conversion", sceSaveDataGetConvertProgress(&pr), 0);
		expect("is 0", pr == 0.0f, 1);
		cv.dir_name = &missing;
		expect("convert a save that does not exist: NOT_FOUND", sceSaveDataConvert(&cv), E_NOT_FOUND);
		expect("no event for it", sceSaveDataGetEventResult(NULL, &e), E_NOT_FOUND);
		cv.dir_name = NULL;
		expect("convert without a name: PARAMETER", sceSaveDataConvert(&cv), E_PARAM);
		cv.dir_name = &bn;
		expect("backup SAVEDATA00", sceSaveDataBackup(&bk), 0);
		expect("convert SAVEDATA00 (exists)", sceSaveDataConvert(&cv), 0);
		sceSaveDataGetConvertProgress(&pr);
		expect("progress 1 after it", pr == 1.0f, 1);
		/* control: the queue is oldest first, so the first event taken is not the conversion */
		memset(&e, 0, sizeof e);
		expect("first event taken", sceSaveDataGetEventResult(NULL, &e), 0);
		int before = g_bad;
		printf("[savedata] control (must fail):\n");
		expect("control: the first event is the conversion (type 5)", e.type, 5);
		if (g_bad == before + 1) {
			g_bad = before;
			printf("[savedata] control failed as it must\n");
		} else {
			printf("[bad] control: a wrong expectation was not seen\n");
			g_bad = before + 1;
		}
		expect("it is the backup (type 2)", e.type, 2);
		expect("its error 0", e.error_code, 0);
		expect("its user", e.user_id, 0x10000000);
		expect("its title id", strcmp(e.title_id, "TEST00001"), 0);
		expect("its name", strcmp(e.dir_name.data, "SAVEDATA00"), 0);
		memset(&e, 0, sizeof e);
		expect("second event taken", sceSaveDataGetEventResult(NULL, &e), 0);
		expect("the conversion (type 5)", e.type, 5);
		expect("its name", strcmp(e.dir_name.data, "SAVEDATA00"), 0);
		expect("then none: NOT_FOUND", sceSaveDataGetEventResult(NULL, &e), E_NOT_FOUND);
		cv.dir_name = &missing;
		sceSaveDataConvert(&cv);
		sceSaveDataGetConvertProgress(&pr);
		expect("progress back to 0 after a failed conversion", pr == 0.0f, 1);
		struct mount_result tr;
		memset(&tr, 0x5a, sizeof tr);
		expect("transferringMountPs4: NOT_FOUND", sceSaveDataTransferringMountPs4(&tm, &tr), E_NOT_FOUND);
		expect("its result zeroed", tr.mount_status | (uint32_t)tr.mount_point.data[0], 0);

		/* title E: TransferringMount of an existing save of this title: no transfer data, so
		 * NOT_FOUND, the result zeroed, nothing mounted */
		memset(&tr, 0x5a, sizeof tr);
		tm.title_id = &tid;
		int mounted = mounts_now();
		expect("transferringMount: NOT_FOUND", sceSaveDataTransferringMount(&tm, &tr), E_NOT_FOUND);
		expect("its result zeroed", tr.mount_status | (uint32_t)tr.mount_point.data[0] | (uint32_t)tr.required_blocks, 0);
		expect("nothing mounted", mounts_now(), mounted);
		expect("transferringMount, no result: NOT_FOUND", sceSaveDataTransferringMount(&tm, NULL), E_NOT_FOUND);
		expect("transferringMount, no record: NOT_FOUND", sceSaveDataTransferringMount(NULL, NULL), E_NOT_FOUND);
		expect("transferringMount: no fault", transfer_faults((transfer_fn)sceSaveDataTransferringMount, &tm), 0);
		/* control: the same checks run on two defective implementations must see them */
		g_checks++;
		int f1 = transfer_faults(transfer_as_mount, &tm), f2 = transfer_faults(transfer_untouched, &tm);
		if (!f1 || !f2 || mounts_now() != mounted) {
			printf("[bad] control: a defective TransferringMount went unseen (%d, %d faults)\n", f1, f2);
			g_bad++;
		} else {
			printf("[savedata] control (must fail): transferringMount as a mount %d fault(s), result untouched "
			       "%d fault(s): seen\n", f1, f2);
		}

		/* PrepareForTransferring: no transferring mount exists and no source gives the answer,
		 * so it stops, named, for a mounted save's mount point as for none */
		struct dir_name xn = { "XFER" };
		struct mount3 xm = { .user_id = 0x10000000, .dir_name = &xn, .mount_mode = 0x20 };
		struct mount_result xr;
		expect("mount XFER", sceSaveDataMount3(&xm, &xr), 0);
		expect("prepareForTransferring of a mounted save stops",
		       prepare_status((prepare_fn)sceSaveDataPrepareForTransferring, &xr.mount_point), 7);
		expect("prepareForTransferring of no mount point stops",
		       prepare_status((prepare_fn)sceSaveDataPrepareForTransferring, NULL), 7);
		/* control: Prepare's answer (0), the defect of answering it here, is seen as not stopping */
		g_checks++;
		int ps = prepare_status((prepare_fn)sceSaveDataPrepare, &xr.mount_point);
		if (ps == 7) {
			printf("[bad] control: Prepare's answer was taken for a stop\n");
			g_bad++;
		} else {
			printf("[savedata] control (must fail): prepare in a child exits %d, not 7: seen\n", ps);
		}
		sceSaveDataUmount2(0, &xr.mount_point);
	}

	/* 16 mounts, then MOUNT_FULL, after BUSY and EXISTS / NOT_FOUND (item 4) */
	struct dir_name many[17];
	struct mount_result mres[17];
	int full = 0;
	for (int i = 0; i < 17; i++) {
		snprintf(many[i].data, sizeof many[i].data, "s%d", i);
		struct mount3 mm = { .user_id = 0x10000000, .dir_name = &many[i], .mount_mode = 0x20 };
		full = sceSaveDataMount3(&mm, &mres[i]);
	}
	expect("the 17th mount: MOUNT_FULL", full, E_MOUNT_FULL);
	{
		struct dir_name nf = { "NOSUCH" };
		struct mount3 a = { .user_id = 0x10000000, .dir_name = &nf, .mount_mode = 0x2 };
		struct mount_result ar;
		expect("16 mounted, RDWR of a missing save: NOT_FOUND", sceSaveDataMount3(&a, &ar), E_NOT_FOUND);
		a.dir_name = &dn;
		a.mount_mode = 0x4;
		expect("16 mounted, CREATE of an existing save: EXISTS", sceSaveDataMount3(&a, &ar), E_EXISTS);
		a.dir_name = &many[0];
		a.mount_mode = 0x20;
		expect("16 mounted, one of them again: BUSY", sceSaveDataMount3(&a, &ar), E_BUSY);
	}
	for (int i = 0; i < 16; i++)
		sceSaveDataUmount2(0, &mres[i].mount_point);

	/* control: a read expected to see a value never written must fail */
	md.offset = 200, md.buf_size = 1;
	sceSaveDataGetSaveDataMemory2(&g);
	int before = g_bad;
	printf("[savedata] control (must fail):\n");
	expect("control: byte 200 = 0x55", buf[0], 0x55);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[savedata] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}
	/* terminate: BUSY for the last initialize while a save is mounted, then down to NOT_INITIALIZED */
	{
		struct dir_name tn = { "TERM" };
		struct mount3 tm = { .user_id = 0x10000000, .dir_name = &tn, .mount_mode = 0x20 };
		struct mount_result tr;
		sceSaveDataMount3(&tm, &tr);
		while (ariel_savedata_inits() > 1)
			sceSaveDataTerminate();
		expect("terminate the last with a save mounted: BUSY", sceSaveDataTerminate(), E_BUSY);
		sceSaveDataUmount2(0, &tr.mount_point);
		expect("terminate the last", sceSaveDataTerminate(), 0);
		expect("terminate again: NOT_INITIALIZED", sceSaveDataTerminate(), E_NOT_INIT);
		expect("delete a transaction resource now: NOT_INITIALIZED", sceSaveDataDeleteTransactionResource(0), E_NOT_INIT);
		float pr;
		expect("convert progress now: NOT_INITIALIZED", sceSaveDataGetConvertProgress(&pr), E_NOT_INIT);
	}
	/* a later run: the area set up earlier is ready before any Setup (item 6) */
	expect("initialize again (a later run)", sceSaveDataInitialize3(NULL), 0);
	md.offset = 100, md.buf_size = 8;
	memset(buf, 0, sizeof buf);
	expect("get with no setup in this run", sceSaveDataGetSaveDataMemory2(&g), 0);
	expect("... the bytes of the earlier run", buf[0] == 1 && buf[7] == 8, 1);
	sceSaveDataTerminate();

	char cmd[128];
	snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
	if (system(cmd))
		printf("[savedata] (could not remove %s)\n", dir);
	printf("[savedata] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
