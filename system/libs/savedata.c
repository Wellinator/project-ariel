// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceSaveData: a title's saves, its save-data memory, their parameters and icons,
 * written from research/clean-room/savedata.md (the behaviour a title sees, its sources and ranks;
 * "the spec" below, its sections as section N / item N). Every function is reached from title code
 * through nid_table.c, library libSceSaveData_native.
 *
 * Where things live (spec section 2, sdk/PROPOSAL-storage-layout.md 4A):
 *   a save        <root>/user/home/<user %08x>/savedata_prospero/<title id>/<dir name>/
 *   a memory area <root>/user/home/<user %08x>/savedata_prospero_memory/<title id>/slot<slot id>/
 * Ariel's own format inside them (spec item F, decided 2026-12-21):
 *   a save:  the title's files, and sce_sys/param.txt (the metadata file: declared blocks and the
 *            parameters, its grammar in savedata_param.h) and sce_sys/icon0.png (the icon, as given)
 *   an area: memory.bin (the area's bytes, its size the area's size), sce_sys/param.txt (the
 *            parameters, the record's reserved bytes kept), sce_sys/icon0.png, and while a write is
 *            in flight memory.journal (below)
 *   names holding ':' (refused as save names, spec section 2) are Ariel's work names: <name>:new while
 *   a save or an area is being made (renamed into place when whole), <name>:del while one is deleted;
 *   a file's replacement is written as <file>:tmp and renamed over it.
 *
 * memory.journal, one Set's ranges before they reach memory.bin (little-endian, the host's order):
 *   "ARIELSDJ" | u32 version 1 | u32 count | count x (u64 offset | u64 length | length bytes) |
 *   u64 FNV-1a 64 of every byte before it (offset basis 0xcbf29ce484222325, prime 0x100000001b3,
 *   the published Fowler-Noll-Vo constants)
 * A Set writes it whole and flushes it, then writes the ranges into memory.bin, flushes, and removes
 * it. Before an area is read or written, a journal left behind is applied when it is whole (size,
 * ranges inside the area, checksum) and removed either way: a crash leaves the old bytes or the new.
 * Applying one twice gives the same bytes, so its removal need not be flushed.
 *
 * Durability (spec section 2): metadata and icons are replaced by writing <file>:tmp, fsync, rename,
 * fsync of the folder; a new save or area is made as <name>:new and renamed whole; Umount2 flushes
 * every file and folder of the save (the title's writes through the mount are on disk when it
 * returns).
 *
 * Sizes (spec section 4, decided): a block is 64 KiB. A save's content is counted per regular file
 * in whole blocks (each file at least its bytes rounded up to 64 KiB; the metadata file and the icon
 * count, folders do not); GetMountInfo's freeBlocks is the declared size less that, never below 0.
 * A save that declared no size reports 16384 blocks. No cap on a memory area: a size the storage
 * cannot hold answers NO_SPACE_FS (the area's file is allocated with posix_fallocate).
 *
 * Host errors (implementer's choice): ENOSPC, EDQUOT and EFBIG answer NO_SPACE_FS, any other
 * failure of the host INTERNAL. A title with no id (ariel_title_id() NULL) has no saves: probes
 * answer NOT_FOUND / MEMORY_NOT_READY, making one INTERNAL.
 *
 * One lock guards every call (titles call from several threads, spec section 2); the files are read
 * at each call, nothing of a save is cached across calls but the mount table.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "process.h"
#include "savedata_param.h"

/* ---- error codes (spec section 2, rank 5) ---- */
#define SD_OK                0
#define SD_E_PARAMETER       ((int)0x809F0000u)
#define SD_E_NOT_INITIALIZED ((int)0x809F0001u)
#define SD_E_BUSY            ((int)0x809F0003u)
#define SD_E_NOT_MOUNTED     ((int)0x809F0004u)
#define SD_E_EXISTS          ((int)0x809F0007u)
#define SD_E_NOT_FOUND       ((int)0x809F0008u)
#define SD_E_NO_SPACE_FS     ((int)0x809F000Au)
#define SD_E_INTERNAL        ((int)0x809F000Bu)
#define SD_E_MOUNT_FULL      ((int)0x809F000Cu)
#define SD_E_INVALID_USER    ((int)0x809F0011u)
#define SD_E_MEMORY_NOT_READY ((int)0x809F0012u)

/* mount modes, parameter types, search keys and orders, event types (spec section 2, rank 5) */
enum { MODE_RDONLY = 0x1, MODE_RDWR = 0x2, MODE_CREATE = 0x4, MODE_DESTRUCT_OFF = 0x8, MODE_COPY_ICON = 0x10,
       MODE_CREATE2 = 0x20 };
enum { PT_ALL = 0, PT_TITLE = 1, PT_SUB_TITLE = 2, PT_DETAIL = 3, PT_USER_PARAM = 4, PT_MTIME = 5 };
enum { KEY_DIRNAME = 0, KEY_USER_PARAM = 1, KEY_BLOCKS = 2, KEY_MTIME = 3, KEY_FREE_BLOCKS = 5 };
enum { ORDER_ASCENT = 0, ORDER_DESCENT = 1 };
enum { EV_BACKUP = 2, EV_CONVERT = 5 };

#define BLOCK_BYTES     65536u           /* section 4, decided */
#define BLOCKS_UNKNOWN  16384u           /* a save with no declared size, section 4, decided */
#define NAME_BYTES      32u
#define MP_BYTES        16u
#define TITLE_ID_CMP    10u              /* a title-id block's characters, section 2 */
#define EVENTS_MAX      32u              /* the queue's bound (implementer's choice) */
#define WALK_DEPTH_MAX  64u
#define PATH_BYTES      4400u

/* ---- the records a title shares (spec section 2, "Records a title shares") ---- */
struct dir_name { char s[NAME_BYTES]; };
struct mount_point { char s[MP_BYTES]; };
struct icon_rec { void *buf; uint64_t buf_size; uint64_t data_size; uint8_t reserved[32]; };
struct mem_data { void *buf; uint64_t buf_size; int64_t offset; uint8_t reserved[40]; };
struct mem_get2 { int32_t user; uint32_t pad; struct mem_data *data; struct sd_param *param; struct icon_rec *icon;
		  uint32_t slot; uint8_t reserved[28]; };
struct mem_set2 { int32_t user; uint32_t pad; const struct mem_data *data; const struct sd_param *param;
		  const struct icon_rec *icon; uint32_t data_num; uint32_t slot; uint8_t reserved[24]; };
struct mem_setup2 { uint32_t option; int32_t user; uint64_t memory_size; uint64_t icon_memory_size;
		    const struct sd_param *init_param; const struct icon_rec *init_icon; uint32_t slot;
		    uint8_t reserved[20]; };
struct mem_setup_result { uint64_t existed; uint8_t reserved[16]; };
struct mem_sync { int32_t user; uint32_t slot; uint32_t option; uint8_t reserved[28]; };
struct mount3 { int32_t user; uint32_t pad; const struct dir_name *dir; uint64_t blocks; uint64_t system_blocks;
		uint32_t mode; uint32_t pad2; int32_t resource; uint8_t reserved[32]; };
struct mount_result { struct mount_point mp; uint64_t required_blocks; uint32_t unused; uint32_t status;
		      uint8_t reserved[32]; };
struct mount_info { uint64_t blocks; uint64_t free_blocks; uint8_t reserved[32]; };
struct prep_param { int32_t resource; uint32_t mode; uint8_t reserved[32]; };
struct search_cond { int32_t user; uint32_t pad; const char *title_id; const struct dir_name *pattern; uint32_t key;
		     uint32_t order; uint8_t reserved[32]; };
struct search_result { uint32_t hit_num; uint32_t pad; struct dir_name *names; uint32_t names_num; uint32_t set_num;
		       struct sd_param *params; struct mount_info *infos; uint8_t reserved[16]; };
struct delete_rec { int32_t user; uint32_t pad; const char *title_id; const struct dir_name *dir; uint32_t unused;
		    uint8_t reserved[36]; };
struct backup_rec { int32_t user; uint32_t pad; const char *title_id; const struct dir_name *dir; const void *fingerprint;
		    uint8_t reserved[32]; };
struct convert_rec { int32_t user; uint32_t pad; const struct dir_name *dir; uint8_t unread[48]; };
struct event_rec { uint32_t type; int32_t error; int32_t user; uint32_t pad; char title_id[16]; char dir[NAME_BYTES];
		   uint8_t reserved[40]; };

_Static_assert(sizeof(struct icon_rec) == 0x38, "Icon");
_Static_assert(sizeof(struct mem_data) == 0x40, "MemoryData");
_Static_assert(sizeof(struct mem_get2) == 0x40 && offsetof(struct mem_get2, slot) == 0x20, "MemoryGet2");
_Static_assert(sizeof(struct mem_set2) == 0x40 && offsetof(struct mem_set2, data_num) == 0x20 &&
	       offsetof(struct mem_set2, slot) == 0x24, "MemorySet2");
_Static_assert(sizeof(struct mem_setup2) == 0x40 && offsetof(struct mem_setup2, init_icon) == 0x20 &&
	       offsetof(struct mem_setup2, slot) == 0x28, "MemorySetup2");
_Static_assert(sizeof(struct mem_setup_result) == 0x18, "MemorySetupResult");
_Static_assert(sizeof(struct mem_sync) == 0x28 && offsetof(struct mem_sync, option) == 8, "MemorySync");
_Static_assert(sizeof(struct mount3) == 0x50 && offsetof(struct mount3, mode) == 0x20 &&
	       offsetof(struct mount3, resource) == 0x28 && offsetof(struct mount3, reserved) == 0x2C, "Mount3");
_Static_assert(sizeof(struct mount_result) == 0x40 && offsetof(struct mount_result, status) == 0x1C, "MountResult");
_Static_assert(sizeof(struct mount_info) == 0x30, "MountInfo");
_Static_assert(sizeof(struct prep_param) == 0x28, "PrepareParam");
_Static_assert(sizeof(struct search_cond) == 0x40 && offsetof(struct search_cond, key) == 0x18, "DirNameSearchCond");
_Static_assert(sizeof(struct search_result) == 0x38 && offsetof(struct search_result, params) == 0x18 &&
	       offsetof(struct search_result, infos) == 0x20, "DirNameSearchResult");
_Static_assert(sizeof(struct delete_rec) == 0x40 && offsetof(struct delete_rec, unused) == 0x18, "Delete");
_Static_assert(sizeof(struct backup_rec) == 0x40 && offsetof(struct backup_rec, fingerprint) == 0x18, "Backup");
_Static_assert(sizeof(struct convert_rec) == 0x40, "Convert");
_Static_assert(sizeof(struct event_rec) == 0x68 && offsetof(struct event_rec, title_id) == 0x10 &&
	       offsetof(struct event_rec, dir) == 0x20 && offsetof(struct event_rec, reserved) == 0x40, "Event");

/* ---- the library's state, all under g_lock ---- */
struct mount_slot {
	bool used;
	int32_t user;
	char name[NAME_BYTES];
	char dir[PATH_BYTES];
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_inits;
static struct mount_slot g_mounts[ARIEL_SAVE_MOUNTS];
static struct event_rec g_events[EVENTS_MAX];
static unsigned g_ev_head, g_ev_count;
static int32_t g_next_resource = 1;
static float g_convert_progress;

unsigned ariel_savedata_inits(void)
{
	pthread_mutex_lock(&g_lock);
	const unsigned n = g_inits;
	pthread_mutex_unlock(&g_lock);
	return n;
}

/* ================================ host helpers ================================ */

static int host_error(int e)
{
	return e == ENOSPC || e == EDQUOT || e == EFBIG ? SD_E_NO_SPACE_FS : SD_E_INTERNAL;
}

static int path_join(char *out, size_t n, const char *dir, const char *rel)
{
	const int w = snprintf(out, n, "%s/%s", dir, rel);
	return w > 0 && (size_t)w < n ? 0 : -1;
}

static int fsync_path(const char *path, bool dir)
{
	const int fd = open(path, (dir ? O_RDONLY | O_DIRECTORY : O_RDONLY) | O_CLOEXEC);
	if (fd < 0)
		return -1;
	const int r = fsync(fd);
	close(fd);
	return r;
}

static void fsync_parent(const char *path)
{
	char p[PATH_BYTES];
	snprintf(p, sizeof p, "%s", path);
	char *s = strrchr(p, '/');
	if (!s || s == p)
		return;
	*s = 0;
	fsync_path(p, true);
}

/* a folder made (and given to the tree's owner), or already there: 0, else errno */
static int make_dir(const char *path)
{
	if (mkdir(path, 0755)) {
		struct stat st;
		if (errno == EEXIST && !stat(path, &st) && S_ISDIR(st.st_mode))
			return 0;
		return errno ? errno : EIO;
	}
	const int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd >= 0) {
		ariel_root_own_fd(fd);
		close(fd);
	}
	return 0;
}

static int write_all(int fd, const void *b, size_t n)
{
	const char *p = b;
	while (n) {
		const ssize_t w = write(fd, p, n);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0)
			return w < 0 ? errno : EIO;
		p += w;
		n -= (size_t)w;
	}
	return 0;
}

static int pwrite_all(int fd, const void *b, size_t n, uint64_t off)
{
	const char *p = b;
	while (n) {
		const ssize_t w = pwrite(fd, p, n, (off_t)off);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0)
			return w < 0 ? errno : EIO;
		p += w;
		n -= (size_t)w;
		off += (uint64_t)w;
	}
	return 0;
}

static int pread_all(int fd, void *b, size_t n, uint64_t off)
{
	char *p = b;
	while (n) {
		const ssize_t r = pread(fd, p, n, (off_t)off);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return r < 0 ? errno : EIO;
		p += r;
		n -= (size_t)r;
		off += (uint64_t)r;
	}
	return 0;
}

/* path replaced whole by the bytes given (<path>:tmp, fsync, rename, the folder flushed): 0 or errno */
static int replace_file(const char *path, const void *b, size_t n)
{
	char tmp[PATH_BYTES];
	if (snprintf(tmp, sizeof tmp, "%s:tmp", path) >= (int)sizeof tmp)
		return ENAMETOOLONG;
	const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
	if (fd < 0)
		return errno;
	ariel_root_own_fd(fd);
	int e = write_all(fd, b, n);
	if (!e && fsync(fd))
		e = errno;
	close(fd);
	if (!e && rename(tmp, path))
		e = errno;
	if (e) {
		unlink(tmp);
		return e;
	}
	fsync_parent(path);
	return 0;
}

/* a whole file into a new buffer (*n its size): 0, ENOENT, or another errno */
static int read_file(const char *path, char **out, size_t *n)
{
	*out = NULL;
	*n = 0;
	const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0)
		return errno;
	struct stat st;
	int e = 0;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		close(fd);
		return ENOENT;
	}
	char *b = malloc((size_t)st.st_size + 1);
	if (!b)
		e = ENOMEM;
	else if ((e = pread_all(fd, b, (size_t)st.st_size, 0)))
		free(b), b = NULL;
	close(fd);
	*out = b;
	*n = b ? (size_t)st.st_size : 0;
	return e;
}

/* the walk of a folder's tree (no links followed): fn on each entry, children before their folder */
typedef int (*walk_fn)(const char *path, const struct stat *st, void *ctx);
static int walk(const char *dir, unsigned depth, walk_fn fn, void *ctx)
{
	if (depth > WALK_DEPTH_MAX)
		return ELOOP;
	DIR *d = opendir(dir);
	if (!d)
		return errno;
	int e = 0;
	struct dirent *de;
	while (!e && (de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		char p[PATH_BYTES];
		struct stat st;
		if (path_join(p, sizeof p, dir, de->d_name)) {
			e = ENAMETOOLONG;
			break;
		}
		if (lstat(p, &st))
			continue;
		if (S_ISDIR(st.st_mode) && (e = walk(p, depth + 1, fn, ctx)))
			break;
		e = fn(p, &st, ctx);
	}
	closedir(d);
	return e;
}

static int remove_one(const char *path, const struct stat *st, void *ctx)
{
	(void)ctx;
	if ((S_ISDIR(st->st_mode) ? rmdir(path) : unlink(path)) && errno != ENOENT)
		return errno;
	return 0;
}

/* a folder and everything in it gone (absent: 0) */
static int remove_tree(const char *dir)
{
	struct stat st;
	if (lstat(dir, &st))
		return errno == ENOENT ? 0 : errno;
	if (!S_ISDIR(st.st_mode))
		return unlink(dir) ? errno : 0;
	int e = walk(dir, 0, remove_one, NULL);
	if (!e && rmdir(dir) && errno != ENOENT)
		e = errno;
	return e;
}

static int count_blocks(const char *path, const struct stat *st, void *ctx)
{
	(void)path;
	if (S_ISREG(st->st_mode))
		*(uint64_t *)ctx += ((uint64_t)st->st_size + BLOCK_BYTES - 1) / BLOCK_BYTES;
	return 0;
}

static int flush_one(const char *path, const struct stat *st, void *ctx)
{
	(void)ctx;
	if (S_ISREG(st->st_mode) || S_ISDIR(st->st_mode))
		fsync_path(path, S_ISDIR(st->st_mode));
	return 0;
}

/* ================================ where things are ================================ */

static bool name_of(const struct dir_name *d, size_t *len)
{
	if (!d)
		return false;
	const char *z = memchr(d->s, 0, NAME_BYTES);
	if (!z)
		return false;
	*len = (size_t)(z - d->s);
	return sd_name_ok(d->s, *len);
}

static int home_path(char *out, size_t n, int32_t user, const char *area, const char *rest)
{
	const char *id = ariel_title_id();
	if (!id || !id[0])
		return -1;
	char console[512];
	const int w = snprintf(console, sizeof console, "/user/home/%08x/%s/%s%s%s", (unsigned)user, area, id,
			       rest ? "/" : "", rest ? rest : "");
	if (w < 0 || (size_t)w >= sizeof console)
		return -1;
	return ariel_root_path(out, n, console);
}

static int title_dir(char *out, size_t n, int32_t user)
{
	return home_path(out, n, user, "savedata_prospero", NULL);
}

static int save_dir(char *out, size_t n, int32_t user, const char *name)
{
	return home_path(out, n, user, "savedata_prospero", name);
}

static int area_dir(char *out, size_t n, int32_t user, uint32_t slot)
{
	char rest[32];
	snprintf(rest, sizeof rest, "slot%" PRIu32, slot);
	return home_path(out, n, user, "savedata_prospero_memory", rest);
}

static bool is_dir(const char *path)
{
	struct stat st;
	return !lstat(path, &st) && S_ISDIR(st.st_mode);
}

/* a title-id block (10 characters, NUL-padded) against the running title's id */
static bool title_is_own(const char *tid)
{
	const char *own = ariel_title_id();
	return own && !strncmp(tid, own, TITLE_ID_CMP);
}

/* ================================ metadata and icons ================================ */

static void meta_load(const char *dir, struct sd_meta *m)
{
	if (sd_meta_read(dir, m))
		memset(m, 0, sizeof *m);
}

static int meta_store(const char *dir, const struct sd_meta *m)
{
	char p[PATH_BYTES], text[8192];
	const size_t n = sd_meta_format(text, sizeof text, m);
	if (!n || path_join(p, sizeof p, dir, SD_META_DIR))
		return SD_E_INTERNAL;
	int e = make_dir(p);
	if (!e && path_join(p, sizeof p, dir, SD_META_FILE))
		e = ENAMETOOLONG;
	if (!e)
		e = replace_file(p, text, n);
	if (e) {
		printf("[savedata] metadata of %s not written: %s\n", dir, strerror(e));
		return host_error(e);
	}
	return SD_OK;
}

static int icon_store(const char *dir, const void *buf, size_t n)
{
	char p[PATH_BYTES];
	if (path_join(p, sizeof p, dir, SD_META_DIR))
		return SD_E_INTERNAL;
	int e = make_dir(p);
	if (!e && path_join(p, sizeof p, dir, SD_ICON_FILE))
		e = ENAMETOOLONG;
	if (!e)
		e = replace_file(p, buf, n);
	if (e) {
		printf("[savedata] icon of %s not written: %s\n", dir, strerror(e));
		return host_error(e);
	}
	return SD_OK;
}

/* the icon into buf (up to cap bytes), *size its whole size: 0, ENOENT, or errno */
static int icon_load(const char *dir, void *buf, uint64_t cap, uint64_t *size)
{
	char p[PATH_BYTES], *b;
	size_t n;
	if (path_join(p, sizeof p, dir, SD_ICON_FILE))
		return ENOENT;
	const int e = read_file(p, &b, &n);
	if (e)
		return e;
	if (buf && cap)
		memcpy(buf, b, n < cap ? n : (size_t)cap);
	*size = n;
	free(b);
	return 0;
}

/* a save's record as GetParam and the search give it: zeros without parameters, the folder's
 * modification time when no mtime was kept (spec 3.4) */
static void save_record(const char *dir, struct sd_meta *m)
{
	meta_load(dir, m);
	if (!m->has_param)
		memset(&m->p, 0, sizeof m->p);
	memset(m->p.reserved, 0, sizeof m->p.reserved);
	m->p.pad = 0;
	struct stat st;
	if (!m->p.mtime && !stat(dir, &st))
		m->p.mtime = (int64_t)st.st_mtime;
}

static void save_size(const char *dir, const struct sd_meta *m, uint64_t *blocks, uint64_t *free_blocks)
{
	uint64_t used = 0;
	*blocks = m->has_blocks && m->blocks ? m->blocks : BLOCKS_UNKNOWN;
	walk(dir, 0, count_blocks, &used);
	*free_blocks = used < *blocks ? *blocks - used : 0;
}

/* a text parameter into its field: up to its NUL or size bytes, cut to the field less one, the rest
 * zero (spec 3.4) */
static void text_set(char *field, size_t fsize, const char *src, size_t size)
{
	size_t n = strnlen(src, size);
	if (n > fsize - 1)
		n = fsize - 1;
	memset(field, 0, fsize);
	memcpy(field, src, n);
}

/* ================================ the mount table ================================ */

static bool mp_ok(const struct mount_point *mp)
{
	return mp && memchr(mp->s, 0, MP_BYTES);
}

static int mp_slot(const struct mount_point *mp)
{
	for (unsigned i = 0; i < ARIEL_SAVE_MOUNTS; i++) {
		char s[MP_BYTES];
		snprintf(s, sizeof s, "/savedata%u", i);
		if (g_mounts[i].used && !strcmp(mp->s, s))
			return (int)i;
	}
	return -1;
}

static int mounted_by_name(int32_t user, const char *name)
{
	for (unsigned i = 0; i < ARIEL_SAVE_MOUNTS; i++)
		if (g_mounts[i].used && g_mounts[i].user == user && !strcmp(g_mounts[i].name, name))
			return (int)i;
	return -1;
}

static bool any_mounted(void)
{
	for (unsigned i = 0; i < ARIEL_SAVE_MOUNTS; i++)
		if (g_mounts[i].used)
			return true;
	return false;
}

/* ================================ events ================================ */

static void event_push(uint32_t type, int32_t user, const char *title_id, const char *name)
{
	if (g_ev_count == EVENTS_MAX) {
		printf("[savedata] event type %u for \"%s\" dropped: %u events wait\n", type, name, EVENTS_MAX);
		return;
	}
	struct event_rec *e = &g_events[(g_ev_head + g_ev_count++) % EVENTS_MAX];
	memset(e, 0, sizeof *e);
	e->type = type;
	e->user = user;
	if (title_id)
		strncpy(e->title_id, title_id, TITLE_ID_CMP);
	strncpy(e->dir, name, NAME_BYTES - 1);
}

/* ================================ lifetime ================================ */

int sceSaveDataInitialize3(const void *init)
{
	ARIEL_CALL("%p", init);
	pthread_mutex_lock(&g_lock);
	g_inits++;
	pthread_mutex_unlock(&g_lock);
	return SD_OK;
}

int sceSaveDataTerminate(void)
{
	ARIEL_CALL("");
	int ret = SD_OK;
	pthread_mutex_lock(&g_lock);
	if (!g_inits)
		ret = SD_E_NOT_INITIALIZED;
	else if (g_inits == 1 && any_mounted())
		ret = SD_E_BUSY;
	else if (!--g_inits)
		g_convert_progress = 0.0f;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* ================================ save-data memory ================================ */

static uint64_t fnv1a64(uint64_t h, const void *b, size_t n)
{
	const unsigned char *p = b;
	for (size_t i = 0; i < n; i++) {
		h ^= p[i];
		h *= 0x100000001b3ull;
	}
	return h;
}
#define FNV_BASIS 0xcbf29ce484222325ull
#define JOURNAL_MAGIC "ARIELSDJ"

/* a journal left in dir applied when whole, then removed (the file's comment) */
static void journal_settle(const char *dir, int fd, uint64_t size)
{
	char p[PATH_BYTES], *j;
	size_t n;
	if (path_join(p, sizeof p, dir, "memory.journal") || read_file(p, &j, &n))
		return;
	bool whole = n >= 8 + 4 + 4 + 8 && !memcmp(j, JOURNAL_MAGIC, 8);
	uint32_t version = 0, count = 0;
	if (whole) {
		memcpy(&version, j + 8, 4);
		memcpy(&count, j + 12, 4);
		uint64_t sum;
		memcpy(&sum, j + n - 8, 8);
		whole = version == 1 && sum == fnv1a64(FNV_BASIS, j, n - 8);
	}
	/* the ranges' framing must fill the file exactly and lie inside the area */
	size_t at = 16;
	for (uint32_t i = 0; whole && i < count; i++) {
		uint64_t off, len;
		if (n - 8 - at < 16) {
			whole = false;
			break;
		}
		memcpy(&off, j + at, 8);
		memcpy(&len, j + at + 8, 8);
		at += 16;
		whole = len <= n - 8 - at && off <= size && len <= size - off;
		at += whole ? (size_t)len : 0;
	}
	whole = whole && at == n - 8;
	if (whole) {
		at = 16;
		for (uint32_t i = 0; i < count && whole; i++) {
			uint64_t off, len;
			memcpy(&off, j + at, 8);
			memcpy(&len, j + at + 8, 8);
			whole = !pwrite_all(fd, j + at + 16, (size_t)len, off);
			at += 16 + (size_t)len;
		}
		if (whole && !fdatasync(fd))
			printf("[savedata] %s: an unfinished write of %u range(s) completed\n", dir, count);
		else
			whole = false;
	} else {
		printf("[savedata] %s: a torn write discarded (the area kept as before it)\n", dir);
	}
	free(j);
	unlink(p);
}

/* the area of (user, slot): its folder, its file open read-write, its size; MEMORY_NOT_READY
 * without one */
static int area_open(int32_t user, uint32_t slot, char *dir, size_t n, int *fd, uint64_t *size)
{
	char p[PATH_BYTES];
	struct stat st;
	*fd = -1;
	if (area_dir(dir, n, user, slot) || !is_dir(dir) || path_join(p, sizeof p, dir, "memory.bin"))
		return SD_E_MEMORY_NOT_READY;
	*fd = open(p, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
	if (*fd < 0)
		return errno == ENOENT ? SD_E_MEMORY_NOT_READY : SD_E_INTERNAL;
	if (fstat(*fd, &st)) {
		close(*fd);
		*fd = -1;
		return SD_E_INTERNAL;
	}
	*size = (uint64_t)st.st_size;
	journal_settle(dir, *fd, *size);
	return SD_OK;
}

static bool range_ok(const struct mem_data *d, uint64_t size)
{
	if (!d->buf_size)
		return true;
	return d->buf && d->offset >= 0 && (uint64_t)d->offset <= size && d->buf_size <= size - (uint64_t)d->offset;
}

static int area_create(const char *dir, uint64_t bytes, const struct mem_setup2 *s)
{
	char tmp[PATH_BYTES], p[PATH_BYTES], parent[PATH_BYTES];
	if (snprintf(tmp, sizeof tmp, "%s:new", dir) >= (int)sizeof tmp)
		return SD_E_INTERNAL;
	snprintf(parent, sizeof parent, "%s", dir);
	*strrchr(parent, '/') = 0;
	if (ariel_mkdir_p(parent))
		return SD_E_INTERNAL;
	remove_tree(tmp);
	int e = make_dir(tmp);
	if (!e && path_join(p, sizeof p, tmp, "memory.bin"))
		e = ENAMETOOLONG;
	if (!e) {
		const int fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
		if (fd < 0) {
			e = errno;
		} else {
			ariel_root_own_fd(fd);
			e = posix_fallocate(fd, 0, (off_t)bytes);
			if (!e && fsync(fd))
				e = errno;
			close(fd);
		}
	}
	if (e) {
		remove_tree(tmp);
		printf("[savedata] memory area %s of %" PRIu64 " bytes not made: %s\n", dir, bytes, strerror(e));
		return host_error(e);
	}
	struct sd_meta m;
	memset(&m, 0, sizeof m);
	if (s->init_param) {
		m.p = *s->init_param;
		m.p.pad = 0;
		m.has_param = true;
	}
	int ret = meta_store(tmp, &m);
	if (!ret && s->init_icon && s->init_icon->buf) {
		const uint64_t k = s->init_icon->buf_size < s->init_icon->data_size ? s->init_icon->buf_size
										     : s->init_icon->data_size;
		ret = icon_store(tmp, s->init_icon->buf, (size_t)k);
	}
	if (!ret && rename(tmp, dir))
		ret = SD_E_INTERNAL;
	if (ret) {
		remove_tree(tmp);
		return ret;
	}
	fsync_path(dir, true);
	fsync_path(parent, true);
	return SD_OK;
}

static int setup_locked(const struct mem_setup2 *s, struct mem_setup_result *r)
{
	char dir[PATH_BYTES];
	int fd;
	uint64_t size = 0;
	int ret = area_open(s->user, s->slot, dir, sizeof dir, &fd, &size);
	if (ret == SD_E_MEMORY_NOT_READY) {
		if (area_dir(dir, sizeof dir, s->user, s->slot))
			return SD_E_INTERNAL;
		ret = area_create(dir, s->memory_size, s);
		size = 0;
	} else if (ret == SD_OK) {
		/* an area kept: its bytes stay; a smaller one grows, the new bytes zero; never shrinks */
		if (size < s->memory_size) {
			int e = posix_fallocate(fd, 0, (off_t)s->memory_size);
			if (!e && fsync(fd))
				e = errno;
			if (e) {
				printf("[savedata] memory area %s not grown to %" PRIu64 " bytes: %s\n", dir,
				       (uint64_t)s->memory_size, strerror(e));
				ret = host_error(e);
				if (ftruncate(fd, (off_t)size))
					printf("[savedata] memory area %s: its size not restored\n", dir);
			}
		}
		close(fd);
	}
	if (ret == SD_OK && r) {
		memset(r, 0, sizeof *r);
		r->existed = size;
	}
	return ret;
}

int sceSaveDataSetupSaveDataMemory2(const void *setup, void *result)
{
	const struct mem_setup2 *s = setup;
	ARIEL_CALL("%p, %p: option %#x user %#x size %" PRIu64 " icon size %" PRIu64 " slot %u", setup, result,
		   s ? s->option : 0, s ? (unsigned)s->user : 0, s ? (uint64_t)s->memory_size : 0,
		   s ? (uint64_t)s->icon_memory_size : 0, s ? s->slot : 0);
	pthread_mutex_lock(&g_lock);
	int ret;
	if (!g_inits)
		ret = SD_E_NOT_INITIALIZED;
	else if (!s || !s->memory_size)
		ret = SD_E_PARAMETER;
	else
		ret = setup_locked(s, result);
	pthread_mutex_unlock(&g_lock);
	return ret;
}

static int get_locked(struct mem_get2 *g)
{
	char dir[PATH_BYTES];
	int fd;
	uint64_t size;
	int ret = area_open(g->user, g->slot, dir, sizeof dir, &fd, &size);
	if (ret)
		return ret;
	if (g->data && !range_ok(g->data, size)) {
		close(fd);
		return SD_E_PARAMETER;
	}
	if (g->data && g->data->buf_size && pread_all(fd, g->data->buf, (size_t)g->data->buf_size,
						      (uint64_t)g->data->offset))
		ret = SD_E_INTERNAL;
	close(fd);
	if (ret)
		return ret;
	if (g->param) {
		struct sd_meta m;
		meta_load(dir, &m);
		if (!m.has_param)
			memset(&m.p, 0, sizeof m.p);
		m.p.pad = 0;
		*g->param = m.p;
	}
	if (g->icon) {
		/* the area's icon as LoadIcon gives a save's; none kept: dataSize 0, nothing copied */
		uint64_t n = 0;
		const int e = icon_load(dir, g->icon->buf, g->icon->buf_size, &n);
		if (e && e != ENOENT)
			return SD_E_INTERNAL;
		g->icon->data_size = e ? 0 : n;
	}
	return SD_OK;
}

int sceSaveDataGetSaveDataMemory2(void *get)
{
	ARIEL_CALL_HOT("%p", get);
	pthread_mutex_lock(&g_lock);
	const int ret = !g_inits ? SD_E_NOT_INITIALIZED : !get ? SD_E_PARAMETER : get_locked(get);
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* the ranges (count records, those with bytes) into the area through the journal */
static int write_ranges(const char *dir, int fd, const struct mem_data *d, uint32_t count)
{
	size_t total = 16 + 8;
	uint32_t used = 0;
	for (uint32_t i = 0; i < count; i++)
		if (d[i].buf_size) {
			total += 16 + (size_t)d[i].buf_size;
			used++;
		}
	if (!used)
		return SD_OK;
	char *j = malloc(total), p[PATH_BYTES];
	if (!j)
		return SD_E_INTERNAL;
	const uint32_t version = 1;
	memcpy(j, JOURNAL_MAGIC, 8);
	memcpy(j + 8, &version, 4);
	memcpy(j + 12, &used, 4);
	size_t at = 16;
	for (uint32_t i = 0; i < count; i++)
		if (d[i].buf_size) {
			const uint64_t off = (uint64_t)d[i].offset, len = d[i].buf_size;
			memcpy(j + at, &off, 8);
			memcpy(j + at + 8, &len, 8);
			memcpy(j + at + 16, d[i].buf, (size_t)len);
			at += 16 + (size_t)len;
		}
	const uint64_t sum = fnv1a64(FNV_BASIS, j, at);
	memcpy(j + at, &sum, 8);
	int e = path_join(p, sizeof p, dir, "memory.journal") ? ENAMETOOLONG : 0;
	if (!e) {
		const int jf = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
		if (jf < 0) {
			e = errno;
		} else {
			ariel_root_own_fd(jf);
			e = write_all(jf, j, total);
			if (!e && fdatasync(jf))
				e = errno;
			close(jf);
		}
	}
	free(j);
	if (e) {
		unlink(p);
		printf("[savedata] %s: write not journalled: %s\n", dir, strerror(e));
		return host_error(e);
	}
	for (uint32_t i = 0; i < count && !e; i++)
		if (d[i].buf_size)
			e = pwrite_all(fd, d[i].buf, (size_t)d[i].buf_size, (uint64_t)d[i].offset);
	if (!e && fdatasync(fd))
		e = errno;
	if (e) {
		/* the journal stays: the next access completes the write */
		printf("[savedata] %s: write not finished: %s\n", dir, strerror(e));
		return host_error(e);
	}
	unlink(p);
	return SD_OK;
}

static int set_locked(const struct mem_set2 *s)
{
	char dir[PATH_BYTES];
	int fd;
	uint64_t size;
	int ret = area_open(s->user, s->slot, dir, sizeof dir, &fd, &size);
	if (ret)
		return ret;
	const uint32_t count = s->data_num ? s->data_num : 1;
	for (uint32_t i = 0; s->data && i < count; i++)
		if (!range_ok(&s->data[i], size)) {
			close(fd);
			return SD_E_PARAMETER;
		}
	if (s->data)
		ret = write_ranges(dir, fd, s->data, count);
	close(fd);
	if (!ret && s->param) {
		struct sd_meta m;
		meta_load(dir, &m);
		m.p = *s->param;
		m.p.pad = 0;
		m.has_param = true;
		ret = meta_store(dir, &m);
	}
	if (!ret && s->icon && s->icon->buf) {
		const uint64_t k = s->icon->buf_size < s->icon->data_size ? s->icon->buf_size : s->icon->data_size;
		ret = icon_store(dir, s->icon->buf, (size_t)k);
	}
	return ret;
}

int sceSaveDataSetSaveDataMemory2(const void *set)
{
	ARIEL_CALL_HOT("%p", set);
	pthread_mutex_lock(&g_lock);
	const int ret = !g_inits ? SD_E_NOT_INITIALIZED : !set ? SD_E_PARAMETER : set_locked(set);
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataSyncSaveDataMemory(const void *sync)
{
	const struct mem_sync *s = sync;
	ARIEL_CALL_HOT("%p", sync);
	pthread_mutex_lock(&g_lock);
	int ret;
	if (!g_inits) {
		ret = SD_E_NOT_INITIALIZED;
	} else if (!s) {
		ret = SD_E_PARAMETER;
	} else {
		/* Set is durable when it returns: nothing is left to flush, no event (item 9) */
		char dir[PATH_BYTES];
		int fd;
		uint64_t size;
		ret = area_open(s->user, s->slot, dir, sizeof dir, &fd, &size);
		if (!ret)
			close(fd);
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* ================================ mounting ================================ */

/* a new save at dir, whole or not at all: its folder and metadata made as <name>:new, renamed */
static int save_create(int32_t user, const char *dir, uint64_t blocks)
{
	char tdir[PATH_BYTES], tmp[PATH_BYTES];
	if (title_dir(tdir, sizeof tdir, user) || ariel_mkdir_p(tdir) ||
	    snprintf(tmp, sizeof tmp, "%s:new", dir) >= (int)sizeof tmp)
		return SD_E_INTERNAL;
	remove_tree(tmp);
	const int e = make_dir(tmp);
	if (e)
		return host_error(e);
	struct sd_meta m;
	memset(&m, 0, sizeof m);
	m.blocks = blocks;
	m.has_blocks = blocks != 0;
	int ret = meta_store(tmp, &m);
	if (!ret && rename(tmp, dir))
		ret = SD_E_INTERNAL;
	if (ret) {
		remove_tree(tmp);
		return ret;
	}
	fsync_path(tdir, true);
	return SD_OK;
}

static int mount_locked(const struct mount3 *m, const char *name, struct mount_result *r, unsigned *slot_out)
{
	if (mounted_by_name(m->user, name) >= 0)
		return SD_E_BUSY;
	char dir[PATH_BYTES];
	const bool create = m->mode & MODE_CREATE, create2 = m->mode & MODE_CREATE2;
	const bool have_path = !save_dir(dir, sizeof dir, m->user, name);
	const bool exists = have_path && is_dir(dir);
	/* CREATE (with or without CREATE2, item 3): a new save; CREATE2: open or make; else open */
	if (create && exists)
		return SD_E_EXISTS;
	if (!create && !create2 && !exists)
		return SD_E_NOT_FOUND;
	unsigned slot = 0;
	while (slot < ARIEL_SAVE_MOUNTS && g_mounts[slot].used)
		slot++;
	if (slot == ARIEL_SAVE_MOUNTS)
		return SD_E_MOUNT_FULL;     /* last (item 4) */
	if (!have_path)
		return SD_E_INTERNAL;
	bool made = false;
	if (!exists) {
		const int ret = save_create(m->user, dir, m->blocks);
		if (ret)
			return ret;
		made = true;
	} else if (m->blocks) {
		/* a save kept with no declared size takes the one a later mount names (spec 3.3) */
		struct sd_meta meta;
		const int rd = sd_meta_read(dir, &meta);
		if (rd != -2 && !meta.has_blocks) {
			meta.blocks = m->blocks;
			meta.has_blocks = true;
			meta_store(dir, &meta);
		}
	}
	if (ariel_save_mount(slot, dir)) {
		printf("[savedata] /savedata%u -> %s: the mount failed\n", slot, dir);
		return SD_E_INTERNAL;
	}
	g_mounts[slot].used = true;
	g_mounts[slot].user = m->user;
	snprintf(g_mounts[slot].name, sizeof g_mounts[slot].name, "%s", name);
	snprintf(g_mounts[slot].dir, sizeof g_mounts[slot].dir, "%s", dir);
	memset(r, 0, sizeof *r);
	snprintf(r->mp.s, sizeof r->mp.s, "/savedata%u", slot);
	r->status = made ? 1 : 0;
	*slot_out = slot;
	return SD_OK;
}

int sceSaveDataMount3(const void *mount, void *result)
{
	const struct mount3 *m = mount;
	ARIEL_CALL("%p, %p", mount, result);
	size_t len = 0;
	unsigned slot = 0;
	int ret;
	pthread_mutex_lock(&g_lock);
	if (!g_inits)
		ret = SD_E_NOT_INITIALIZED;     /* first (item 1) */
	else if (!m || !result || !name_of(m->dir, &len))
		ret = SD_E_PARAMETER;
	else if (m->user <= 0)
		ret = SD_E_INVALID_USER;        /* item 10 */
	else if (!(m->mode & (MODE_RDONLY | MODE_RDWR | MODE_CREATE | MODE_CREATE2))) {
		if (m->mode) {
			char why[160];
			snprintf(why, sizeof why, "sceSaveDataMount3: mount mode %#x has none of RDONLY, RDWR, CREATE, "
				 "CREATE2 (no source gives the console's answer)\n", m->mode);
			ariel_stop(why);
		}
		ret = SD_E_PARAMETER;           /* mode 0 (item 2) */
	} else
		ret = mount_locked(m, m->dir->s, result, &slot);
	pthread_mutex_unlock(&g_lock);
	char res[48] = "";
	if (!ret)
		snprintf(res, sizeof res, " (/savedata%u%s)", slot, ((struct mount_result *)result)->status ? ", made" : "");
	char name[NAME_BYTES + 1] = "";
	if (m && m->dir)
		snprintf(name, sizeof name, "%.*s", (int)NAME_BYTES, m->dir->s);
	printf("[savedata] mount3 user %#x dir \"%s\" blocks %" PRIu64 " system_blocks %#" PRIx64 " mode %#x "
	       "resource %d: %#x%s\n", m ? (unsigned)m->user : 0, name, m ? (uint64_t)m->blocks : 0,
	       m ? (uint64_t)m->system_blocks : 0, m ? m->mode : 0, m ? m->resource : 0, (unsigned)ret, res);
	return ret;
}

int sceSaveDataUmount2(uint32_t mode, const void *mount_point)
{
	const struct mount_point *mp = mount_point;
	ARIEL_CALL("%#x, %p", mode, mount_point);
	int ret = SD_OK;
	pthread_mutex_lock(&g_lock);
	int slot = -1;
	if (!g_inits)
		ret = SD_E_NOT_INITIALIZED;
	else if (!mp_ok(mp))
		ret = SD_E_PARAMETER;
	else if ((slot = mp_slot(mp)) < 0)
		ret = SD_E_NOT_MOUNTED;         /* item 11 */
	else {
		/* the title's writes through the mount flushed before it goes (spec section 2) */
		walk(g_mounts[slot].dir, 0, flush_one, NULL);
		fsync_path(g_mounts[slot].dir, true);
		ariel_save_umount((unsigned)slot);
		g_mounts[slot].used = false;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

static int init_gate(void)
{
	pthread_mutex_lock(&g_lock);
	const int ret = g_inits ? SD_OK : SD_E_NOT_INITIALIZED;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataPrepare(const void *mount_point, const void *param)
{
	const struct mount_point *mp = mount_point;
	const struct prep_param *p = param;
	ARIEL_CALL("%p, %p: \"%.16s\" resource %d mode %#x", mount_point, param, mp_ok(mp) ? mp->s : "",
		   p ? p->resource : 0, p ? p->mode : 0);
	return init_gate();
}

int sceSaveDataCommit(const void *param)
{
	const struct prep_param *p = param;
	ARIEL_CALL("%p: resource %d mode %#x", param, p ? p->resource : 0, p ? p->mode : 0);
	return init_gate();
}

int sceSaveDataCreateTransactionResource(uint32_t size)
{
	ARIEL_CALL("%#x", size);
	pthread_mutex_lock(&g_lock);
	int ret = SD_E_NOT_INITIALIZED;
	if (g_inits) {
		ret = g_next_resource;
		g_next_resource = g_next_resource == INT32_MAX ? 1 : g_next_resource + 1;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataDeleteTransactionResource(int32_t resource)
{
	ARIEL_CALL("%d", resource);
	return init_gate();
}

/* ================================ a mounted save ================================ */

/* the gate of 3.4: NOT_INITIALIZED, the pointer checks (PARAMETER), NOT_MOUNTED; the slot */
static int mounted_gate(const struct mount_point *mp, bool ptrs_ok, int *slot)
{
	if (!g_inits)
		return SD_E_NOT_INITIALIZED;
	if (!mp_ok(mp) || !ptrs_ok)
		return SD_E_PARAMETER;
	if ((*slot = mp_slot(mp)) < 0)
		return SD_E_NOT_MOUNTED;
	return SD_OK;
}

static int set_param_locked(const char *dir, uint32_t type, const void *buf, size_t size)
{
	if (!size || type > PT_MTIME || type == PT_MTIME || (type == PT_USER_PARAM && size < 4) ||
	    (type == PT_ALL && size < sizeof(struct sd_param)))
		return SD_E_PARAMETER;      /* MTIME refused (item 12) */
	struct sd_meta m;
	meta_load(dir, &m);
	if (!m.has_param)
		memset(&m.p, 0, sizeof m.p);
	switch (type) {
	case PT_ALL: {
		const struct sd_param *a = buf;
		text_set(m.p.title, sizeof m.p.title, a->title, sizeof a->title);
		text_set(m.p.sub_title, sizeof m.p.sub_title, a->sub_title, sizeof a->sub_title);
		text_set(m.p.detail, sizeof m.p.detail, a->detail, sizeof a->detail);
		m.p.user_param = a->user_param;
		break;
	}
	case PT_TITLE:
		text_set(m.p.title, sizeof m.p.title, buf, size);
		break;
	case PT_SUB_TITLE:
		text_set(m.p.sub_title, sizeof m.p.sub_title, buf, size);
		break;
	case PT_DETAIL:
		text_set(m.p.detail, sizeof m.p.detail, buf, size);
		break;
	case PT_USER_PARAM:
		memcpy(&m.p.user_param, buf, 4);
		break;
	}
	memset(m.p.reserved, 0, sizeof m.p.reserved);
	m.p.pad = 0;
	m.p.mtime = (int64_t)time(NULL);
	m.has_param = true;
	return meta_store(dir, &m);
}

int sceSaveDataSetParam(const void *mount_point, uint32_t type, const void *buf, size_t size)
{
	ARIEL_CALL("%p, %u, %p, %zu", mount_point, type, buf, size);
	int slot = -1;
	pthread_mutex_lock(&g_lock);
	int ret = mounted_gate(mount_point, buf != NULL, &slot);
	if (!ret)
		ret = set_param_locked(g_mounts[slot].dir, type, buf, size);
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataGetParam(const void *mount_point, uint32_t type, void *buf, size_t size, size_t *got)
{
	ARIEL_CALL("%p, %u, %p, %zu, %p", mount_point, type, buf, size, got);
	static const size_t field[] = { sizeof(struct sd_param), 128, 128, 1024, 4, 8 };
	int slot = -1;
	pthread_mutex_lock(&g_lock);
	int ret = mounted_gate(mount_point, buf != NULL, &slot);
	if (!ret && (type > PT_MTIME || size < field[type]))
		ret = SD_E_PARAMETER;       /* a buffer of the field's size (item 13) */
	if (!ret) {
		struct sd_meta m;
		save_record(g_mounts[slot].dir, &m);
		const void *src = &m.p;
		switch (type) {
		case PT_TITLE: src = m.p.title; break;
		case PT_SUB_TITLE: src = m.p.sub_title; break;
		case PT_DETAIL: src = m.p.detail; break;
		case PT_USER_PARAM: src = &m.p.user_param; break;
		case PT_MTIME: src = &m.p.mtime; break;
		}
		memcpy(buf, src, field[type]);
		if (got)
			*got = field[type];
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataSaveIcon(const void *mount_point, const void *icon)
{
	const struct icon_rec *ic = icon;
	ARIEL_CALL("%p, %p: %" PRIu64 " of %" PRIu64 " bytes", mount_point, icon, ic ? (uint64_t)ic->data_size : 0,
		   ic ? (uint64_t)ic->buf_size : 0);
	int slot = -1;
	pthread_mutex_lock(&g_lock);
	int ret = mounted_gate(mount_point, ic && ic->buf, &slot);
	if (!ret) {
		const uint64_t n = ic->buf_size < ic->data_size ? ic->buf_size : ic->data_size;
		ret = icon_store(g_mounts[slot].dir, ic->buf, (size_t)n);
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataSaveIconByPath(const void *mount_point, const char *path)
{
	const struct mount_point *mp = mount_point;
	ARIEL_CALL("%p, %p", mount_point, (const void *)path);
	const int ret = init_gate();
	if (ret)
		return ret;
	if (!mp_ok(mp))
		return SD_E_PARAMETER;
	/* item 14: what the console copies from the path is not known; nothing written */
	printf("[savedata] saveIconByPath %.16s \"%s\": not read, nothing written\n", mp->s, path ? path : "(null)");
	return SD_OK;
}

int sceSaveDataLoadIcon(const void *mount_point, void *icon)
{
	struct icon_rec *ic = icon;
	ARIEL_CALL("%p, %p", mount_point, icon);
	int slot = -1;
	pthread_mutex_lock(&g_lock);
	int ret = mounted_gate(mount_point, ic && ic->buf, &slot);
	if (!ret) {
		uint64_t n = 0;
		const int e = icon_load(g_mounts[slot].dir, ic->buf, ic->buf_size, &n);
		if (e)
			ret = e == ENOENT ? SD_E_NOT_FOUND : SD_E_INTERNAL;
		else
			ic->data_size = n;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataGetMountInfo(const void *mount_point, void *info)
{
	struct mount_info *mi = info;
	ARIEL_CALL("%p, %p", mount_point, info);
	int slot = -1;
	pthread_mutex_lock(&g_lock);
	const int ret = mounted_gate(mount_point, mi != NULL, &slot);
	if (!ret) {
		struct sd_meta m;
		meta_load(g_mounts[slot].dir, &m);
		memset(mi, 0, sizeof *mi);
		save_size(g_mounts[slot].dir, &m, &mi->blocks, &mi->free_blocks);
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* ================================ search and delete ================================ */

/* the whole of name matches pat: '%' any run (none included), '_' one character, the rest itself */
static bool pattern_match(const char *pat, const char *name)
{
	const char *star = NULL, *resume = NULL;
	while (*name) {
		if (*pat == '%') {
			star = pat++;
			resume = name;
		} else if (*pat && (*pat == '_' || *pat == *name)) {
			pat++;
			name++;
		} else if (star) {
			pat = star + 1;
			name = ++resume;
		} else {
			return false;
		}
	}
	while (*pat == '%')
		pat++;
	return !*pat;
}

struct hit {
	char name[NAME_BYTES];
	struct sd_param p;
	uint64_t blocks, free_blocks;
};

static uint32_t g_sort_key;
static int hit_cmp(const void *a, const void *b)
{
	const struct hit *x = a, *y = b;
	uint64_t kx = 0, ky = 0;
	int64_t tx = 0, ty = 0;
	switch (g_sort_key) {
	case KEY_USER_PARAM: kx = x->p.user_param, ky = y->p.user_param; break;
	case KEY_BLOCKS: kx = x->blocks, ky = y->blocks; break;
	case KEY_MTIME: tx = x->p.mtime, ty = y->p.mtime; break;
	case KEY_FREE_BLOCKS: kx = x->free_blocks, ky = y->free_blocks; break;
	}
	if (kx != ky)
		return kx < ky ? -1 : 1;
	if (tx != ty)
		return tx < ty ? -1 : 1;
	return strcmp(x->name, y->name);
}

static int search_locked(const struct search_cond *c, struct search_result *r)
{
	char tdir[PATH_BYTES];
	if ((c->title_id && !title_is_own(c->title_id)) || title_dir(tdir, sizeof tdir, c->user))
		return SD_OK;               /* another title's saves: none (spec 3.5) */
	DIR *d = opendir(tdir);
	if (!d)
		return errno == ENOENT ? SD_OK : SD_E_INTERNAL;
	struct hit *hits = NULL;
	size_t n = 0, cap = 0;
	int ret = SD_OK;
	struct dirent *de;
	while ((de = readdir(d))) {
		const size_t len = strlen(de->d_name);
		char dir[PATH_BYTES];
		if (len >= NAME_BYTES || !sd_name_ok(de->d_name, len) || path_join(dir, sizeof dir, tdir, de->d_name) ||
		    !is_dir(dir))
			continue;
		if (c->pattern && c->pattern->s[0] && !pattern_match(c->pattern->s, de->d_name))
			continue;
		if (n == cap) {
			cap = cap ? cap * 2 : 16;
			struct hit *nh = realloc(hits, cap * sizeof *hits);
			if (!nh) {
				ret = SD_E_INTERNAL;
				break;
			}
			hits = nh;
		}
		struct hit *h = &hits[n++];
		struct sd_meta m;
		memset(h->name, 0, sizeof h->name);
		memcpy(h->name, de->d_name, len);
		save_record(dir, &m);
		h->p = m.p;
		save_size(dir, &m, &h->blocks, &h->free_blocks);
	}
	closedir(d);
	if (ret) {
		free(hits);
		return ret;
	}
	g_sort_key = c->key;
	if (n > 1)
		qsort(hits, n, sizeof *hits, hit_cmp);
	if (c->order == ORDER_DESCENT)
		for (size_t i = 0; i < n / 2; i++) {
			const struct hit t = hits[i];
			hits[i] = hits[n - 1 - i];
			hits[n - 1 - i] = t;
		}
	r->hit_num = (uint32_t)n;
	r->set_num = r->names ? (n < r->names_num ? (uint32_t)n : r->names_num) : 0;
	for (uint32_t i = 0; i < r->set_num; i++) {
		memcpy(r->names[i].s, hits[i].name, NAME_BYTES);
		if (r->params)
			r->params[i] = hits[i].p;
		if (r->infos) {
			memset(&r->infos[i], 0, sizeof r->infos[i]);
			r->infos[i].blocks = hits[i].blocks;
			r->infos[i].free_blocks = hits[i].free_blocks;
		}
	}
	free(hits);
	return SD_OK;
}

int sceSaveDataDirNameSearch(const void *cond, void *result)
{
	const struct search_cond *c = cond;
	struct search_result *r = result;
	ARIEL_CALL("%p, %p: user %#x key %u order %u pattern \"%.32s\"", cond, result, c ? (unsigned)c->user : 0,
		   c ? c->key : 0, c ? c->order : 0, c && c->pattern ? c->pattern->s : "");
	int ret;
	pthread_mutex_lock(&g_lock);
	if (!g_inits) {
		ret = SD_E_NOT_INITIALIZED;
	} else if (!c || !r) {
		ret = SD_E_PARAMETER;
	} else {
		r->hit_num = 0;
		r->set_num = 0;
		const bool key_ok = c->key <= KEY_MTIME || c->key == KEY_FREE_BLOCKS;
		if (!key_ok || c->order > ORDER_DESCENT || (c->pattern && !memchr(c->pattern->s, 0, NAME_BYTES)))
			ret = SD_E_PARAMETER;
		else
			ret = search_locked(c, r);
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataDirNameSearchPs4(const void *cond, void *result)
{
	struct search_result *r = result;
	ARIEL_CALL("%p, %p", cond, result);
	int ret = init_gate();
	if (!ret && (!cond || !r))
		ret = SD_E_PARAMETER;
	if (!ret) {
		r->hit_num = 0;             /* Ariel keeps no PS4 saves */
		r->set_num = 0;
	}
	return ret;
}

int sceSaveDataDelete(const void *del)
{
	const struct delete_rec *d = del;
	ARIEL_CALL("%p", del);
	size_t len = 0;
	int ret = SD_OK;
	pthread_mutex_lock(&g_lock);
	if (!g_inits) {
		ret = SD_E_NOT_INITIALIZED;
	} else if (!d || !name_of(d->dir, &len)) {
		ret = SD_E_PARAMETER;
	} else if (d->title_id && !title_is_own(d->title_id)) {
		/* C5 (2026-11-13): another title's save; the console's answer is not known */
		char why[200];
		snprintf(why, sizeof why, "sceSaveDataDelete: the save \"%s\" of another title (%.10s); the console's "
			 "answer is not known\n", d->dir->s, d->title_id);
		ariel_stop(why);
	} else if (mounted_by_name(d->user, d->dir->s) >= 0) {
		ret = SD_E_BUSY;
	} else {
		char dir[PATH_BYTES], gone[PATH_BYTES];
		if (!save_dir(dir, sizeof dir, d->user, d->dir->s) &&
		    snprintf(gone, sizeof gone, "%s:del", dir) < (int)sizeof gone) {
			/* out of sight in one step, then removed; absent: 0 */
			remove_tree(gone);
			int e = 0;
			if (!rename(dir, gone)) {
				fsync_parent(dir);
				e = remove_tree(gone);
			} else if (errno != ENOENT) {
				e = errno;
			}
			if (e) {
				printf("[savedata] delete of %s: %s\n", dir, strerror(e));
				ret = host_error(e);
			}
		}
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* ================================ events, backup, conversion ================================ */

int sceSaveDataGetEventResult(const void *param, void *event)
{
	ARIEL_CALL_HOT("%p, %p", param, event);
	int ret = SD_OK;
	pthread_mutex_lock(&g_lock);
	if (!g_inits)
		ret = SD_E_NOT_INITIALIZED;
	else if (!event)
		ret = SD_E_PARAMETER;
	else if (!g_ev_count)
		ret = SD_E_NOT_FOUND;
	else {
		memcpy(event, &g_events[g_ev_head], sizeof g_events[0]);
		g_ev_head = (g_ev_head + 1) % EVENTS_MAX;
		g_ev_count--;
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataBackup(const void *backup)
{
	const struct backup_rec *b = backup;
	ARIEL_CALL("%p", backup);
	int ret = SD_OK;
	pthread_mutex_lock(&g_lock);
	if (!g_inits) {
		ret = SD_E_NOT_INITIALIZED;
	} else if (!b || !b->dir || !memchr(b->dir->s, 0, NAME_BYTES)) {
		ret = SD_E_PARAMETER;
	} else {
		/* nothing copied: where the console keeps a backup is not known (a deviation) */
		printf("[savedata] backup of \"%s\": not copied, its event queued\n", b->dir->s);
		event_push(EV_BACKUP, b->user, b->title_id, b->dir->s);
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataConvert(const void *convert)
{
	const struct convert_rec *c = convert;
	ARIEL_CALL("%p", convert);
	size_t len = 0;
	int ret = SD_OK;
	pthread_mutex_lock(&g_lock);
	if (!g_inits) {
		ret = SD_E_NOT_INITIALIZED;
	} else if (!c || !name_of(c->dir, &len)) {
		ret = SD_E_PARAMETER;
	} else {
		char dir[PATH_BYTES];
		g_convert_progress = 0.0f;
		if (save_dir(dir, sizeof dir, c->user, c->dir->s) || !is_dir(dir)) {
			ret = SD_E_NOT_FOUND;
		} else {
			g_convert_progress = 1.0f;  /* the save is left as it is */
			event_push(EV_CONVERT, c->user, NULL, c->dir->s);
		}
	}
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceSaveDataGetConvertProgress(float *progress)
{
	ARIEL_CALL_HOT("%p", (void *)progress);
	int ret = SD_OK;
	pthread_mutex_lock(&g_lock);
	if (!g_inits)
		ret = SD_E_NOT_INITIALIZED;
	else if (!progress)
		ret = SD_E_PARAMETER;
	else
		*progress = g_convert_progress;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* ================================ PS4 and transfer entries ================================ */

static int no_transfer(struct mount_result *r)
{
	const int ret = init_gate();
	if (ret)
		return ret;
	if (r)
		memset(r, 0, sizeof *r);
	return SD_E_NOT_FOUND;          /* no PS4 or transfer data exists on Ariel */
}

int sceSaveDataTransferringMountPs4(const void *mount, void *result)
{
	ARIEL_CALL("%p, %p", mount, result);
	return no_transfer(result);
}

int sceSaveDataTransferringMount(const void *mount, void *result)
{
	ARIEL_CALL("%p, %p", mount, result);
	return no_transfer(result);
}

int sceSaveDataPrepareForTransferring(const void *mount_point, const void *param)
{
	const struct mount_point *mp = mount_point;
	ARIEL_CALL("%p, %p", mount_point, param);
	const int ret = init_gate();
	if (ret)
		return ret;
	char why[160];
	snprintf(why, sizeof why, "sceSaveDataPrepareForTransferring(\"%.16s\"): a transferring mount never exists "
		 "on Ariel and no source gives the console's answer (2026-11-25)\n", mp_ok(mp) ? mp->s : "(none)");
	ariel_stop(why);
	return SD_E_INTERNAL;
}
