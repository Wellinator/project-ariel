// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAmpr: the command buffers of the PS5's asynchronous file and memory unit. A
 * title binds memory to a 0x18-byte object, records commands into it with the calls below and
 * submits it to libkernel (kernel_apr.c), which runs them. The object, the records and their
 * layouts: apr_cmd.h. Specification and evidence: research/clean-room/lot5-ampr.md; what the
 * records do when they run: research/clean-room/kernel_apr.md. Nothing here was measured on a PS5
 * by the project.
 *
 * - A command has one function that makes its record (draft_*). The recording call stores what it
 *   made and the measure answers its length, so the size a title reserves is the size it uses
 *   (markers share marker_words the same way; the Nops are counts of words).
 * - What a refused call answers, in this order: an argument out of range EINVAL, a write "on
 *   completion" or a second map while a map is open EPERM, a null buffer EINVAL, no bound memory
 *   EPERM. The three Nop calls look at the buffer and its memory before their arguments. A refused
 *   call changes neither the object nor the memory.
 * - A record that does not fit stops the run by name, with the sizes.
 *
 * AMPR_MUTATION n (test_ampr.c's controls, never in a real build) breaks one rule:
 *   1 WaitOnAddress measured a word short       6 an address off the 8-byte grid accepted
 *   2 the open map looked at before arguments   7 WriteCounter's value not cut to its field
 *   3 a write on completion accepted in a map   8 a marker in several records counted once
 *   4 ReadFile does not allow gather reads      9 MapEnd leaves the map open
 *   5 the reset still allows gather reads      10 Nop's count looked at before the memory
 *  11 ReadFile's offset kept in 32 bits        15 a one-word WaitOnCounter without its reference
 *  12 ReadFile's file id kept in 16 bits       16 MapDirectBegin's size a page short
 *  13 an event's data kept in 32 bits          17 only the low 32 bits of at_start looked at
 *  14 an event's ident kept in 16 bits         18 an event at start stops with a null buffer too
 *                                              19 a direct offset of 2^63 stops with no memory too
 */
#ifndef AMPR_MUTATION
#define AMPR_MUTATION 0
#endif

#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "apr_cmd.h"
#include "process.h"

#define SCE_EPERM  ((int)0x80020001u)
#define SCE_ENOMEM ((int)0x8002000c)
#define SCE_EINVAL ((int)0x80020016u)
#define MEASURE_INVALID ((uint64_t)0x80020016u) /* Export.cpp:168; the stand-in answers the same 32 bits */

int sceAmprCommandBufferConstructor(struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (void *)b);
	if (!b)
		return SCE_EINVAL;
	memset(b, 0, sizeof *b);
	return 0;
}

int sceAmprAprCommandBufferConstructor(struct apr_cmdbuf *b, uint64_t *gather, uint64_t *scatter)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)b, (void *)gather, (void *)scatter);
	if (!b || !gather || !scatter)
		return SCE_EINVAL;
	b->type = 1;
	*gather = 0;
	*scatter = 0;
	return 0;
}

/* b's memory from now on, nothing recorded in it yet */
static void bind_memory(struct apr_cmdbuf *b, void *mem, uint32_t size)
{
	b->num_commands = b->offset = 0;
	b->size = size;
	b->base = mem;
}

int sceAmprCommandBufferSetBuffer(struct apr_cmdbuf *b, void *mem, uint32_t size)
{
	ARIEL_CALL_HOT("%p, %p, %#x", (void *)b, mem, size);
	if (b)
		bind_memory(b, mem, size);
	return b ? 0 : SCE_EINVAL;
}

int sceAmprCommandBufferDestructor(struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (void *)b);
	return 0;
}

int sceAmprAprCommandBufferDestructor(struct apr_cmdbuf *b, uint64_t *gather, uint64_t *scatter)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)b, (void *)gather, (void *)scatter);
	return 0;
}

/*
 * Title F: the AMM command buffer (research/libkernel-spec/apr.md, "Title F"). Both sources leave
 * the object's 0x18 bytes as they are: AnyPS5 1891347 Export.cpp:893-903 touches only its own
 * expansion state, and the dump's stand-in module (level 4, read statically: 0x2b0a0 and 0x2b330)
 * writes nothing to the object, it adds the object's address to a set of 8192 addresses the module
 * keeps, and the destructor takes it out. Ariel keeps the same set, here, so that a path that
 * assumes an APR buffer (kernel_apr.c's submit) can stop by name on an AMM one: no source says what
 * the console does with it.
 * A null object: AnyPS5 answers EINVAL (:894), the stand-in 0; AnyPS5 is followed, as for the other
 * two constructors. The destructor answers 0 in both, null included.
 */
#define AMM_SET_SIZE 8192 /* the stand-in's set (its probe count 0x2000) */
static const struct apr_cmdbuf *g_amm_set[AMM_SET_SIZE]; /* NULL free, AMM_GONE removed */
#define AMM_GONE ((const struct apr_cmdbuf *)1)
static uint32_t g_amm_count; /* members, read without the lock by ampr_is_amm_buffer */
static pthread_mutex_t g_amm_lock = PTHREAD_MUTEX_INITIALIZER;

static uint32_t amm_slot(const struct apr_cmdbuf *b)
{
	return (uint32_t)(((uintptr_t)b >> 3) * 0x9E3779B97F4A7C15ull >> 51); /* 13 bits */
}

/* the slot holding b, or -1 */
static int amm_find(const struct apr_cmdbuf *b)
{
	for (uint32_t k = 0, i = amm_slot(b); k < AMM_SET_SIZE; k++, i = (i + 1) % AMM_SET_SIZE) {
		if (g_amm_set[i] == b)
			return (int)i;
		if (!g_amm_set[i])
			return -1;
	}
	return -1;
}

int ampr_is_amm_buffer(const struct apr_cmdbuf *b)
{
	if (!__atomic_load_n(&g_amm_count, __ATOMIC_ACQUIRE))
		return 0;
	pthread_mutex_lock(&g_amm_lock);
	int r = amm_find(b) >= 0;
	pthread_mutex_unlock(&g_amm_lock);
	return r;
}

int sceAmprAmmCommandBufferConstructor(struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (void *)b);
	if (!b)
		return SCE_EINVAL;
	pthread_mutex_lock(&g_amm_lock);
	if (amm_find(b) < 0) {
		int free_at = -1;
		for (uint32_t k = 0, i = amm_slot(b); k < AMM_SET_SIZE && free_at < 0; k++, i = (i + 1) % AMM_SET_SIZE)
			if (!g_amm_set[i] || g_amm_set[i] == AMM_GONE)
				free_at = (int)i;
		if (free_at < 0) {
			pthread_mutex_unlock(&g_amm_lock);
			ariel_stop("sceAmprAmmCommandBufferConstructor: 8192 AMM command buffers live at once, the "
				   "size of the stand-in module's set; what the console does past it is unknown "
				   "(research/libkernel-spec/apr.md, \"Title F\")\n");
			return SCE_EINVAL; /* not reached */
		}
		g_amm_set[free_at] = b;
		__atomic_add_fetch(&g_amm_count, 1, __ATOMIC_RELEASE);
	}
	pthread_mutex_unlock(&g_amm_lock);
	return 0;
}

int sceAmprAmmCommandBufferDestructor(struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (void *)b);
	if (!b)
		return 0;
	pthread_mutex_lock(&g_amm_lock);
	int i = amm_find(b);
	if (i >= 0) {
		g_amm_set[i] = AMM_GONE;
		__atomic_sub_fetch(&g_amm_count, 1, __ATOMIC_RELEASE);
	}
	pthread_mutex_unlock(&g_amm_lock);
	return 0;
}

void *sceAmprCommandBufferClearBuffer(struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (void *)b);
	void *const had = b->base;
	bind_memory(b, NULL, 0);
	return had;
}

uint32_t sceAmprCommandBufferGetSize(const struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (const void *)b);
	return b ? b->size : 0;
}

uint32_t sceAmprCommandBufferGetCurrentOffset(const struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (const void *)b);
	return b->offset;
}

/* the type the constructors set (Export.cpp:524-526). The stand-in reads the 32 bits at +0, the
 * recording flags with it, and its APR constructor leaves the type 0: AnyPS5 is followed */
uint32_t sceAmprCommandBufferGetType(const struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (const void *)b);
	return b->type;
}

/* Export.cpp:508-510, 516-518; the stand-in reads the same two fields */
void *sceAmprCommandBufferGetBufferBaseAddress(const struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (const void *)b);
	return b->base;
}

uint32_t sceAmprCommandBufferGetNumCommands(const struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (const void *)b);
	return b->num_commands;
}

uint32_t sceAmprMeasureCommandSizeReadFile(void)
{
	ARIEL_CALL_HOT("");
	/* the compact 6-word ReadFile record the buffer writes (ampr.c) */
	return 24u;
}

uint64_t sceAmprMeasureCommandSizeWriteKernelEventQueue_04_00(uint64_t equeue, int32_t ident, uint64_t data)
{
	ARIEL_CALL_HOT("%#llx, %d, %#llx", (unsigned long long)equeue, ident, (unsigned long long)data);
	return sizeof(struct apr_write_equeue);
}

int sceAmprCommandBufferReset(struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (void *)b);
	if (!b)
		return SCE_EINVAL;
	b->offset = 0;
	b->num_commands = 0;
	return 0;
}

/* room for n more bytes: 0 with *at where they go, EPERM with no bound memory */
static int reserve(struct apr_cmdbuf *b, uint32_t n, uint8_t **at, uint32_t head)
{
	if (!b->base)
		return SCE_EPERM;
	if (b->offset > b->size || n > b->size - b->offset) {
		char why[320];
		snprintf(why, sizeof why, "libSceAmpr: a %u-byte record does not fit: the title bound %u bytes and "
			 "%u are used (b %p base %p type %u flags %#x cmds %u, record head %#x op %u)\n", n, b->size,
			 b->offset, (void *)b, (void *)b->base, (unsigned)b->type, (unsigned)b->recording,
			 b->num_commands, head, head & 0x3Fu);
		ariel_stop(why);
	}
	*at = b->base + b->offset;
	return 0;
}

static void advance(struct apr_cmdbuf *b, uint32_t bytes, uint32_t records)
{
	b->offset += bytes;
	b->num_commands += records;
}

static int append(struct apr_cmdbuf *b, const void *rec, uint32_t n)
{
	uint8_t *to = NULL;
	uint32_t head = 0;
	memcpy(&head, rec, n < 4 ? n : 4);
	const int refused = reserve(b, n, &to, head);
	if (!refused) {
		advance(b, n, 1);
		memcpy(to, rec, n);
	}
	return refused;
}

/* ======================================== lot 7: sizes ======================================== */

/* Each answers a record's length in words for the arguments, as the stand-in module measures it. */

static uint32_t sz_write_address(uint64_t value)
{
	return value < 4 ? 2 : value >> 34 ? 4 : 3;
}

static uint32_t sz_wait_on_address(uint64_t reference)
{
	return !reference ? 2 : reference >> 32 ? 4 : 3;
}

static uint32_t sz_from_counter(uint8_t counter)
{
	return counter > 3 ? 3 : 2;
}

/* what the field a counter access names keeps of `value`: the largest number each field holds
 * (kernel_apr.md 2.1), by access */
static uint64_t fit_field(uint8_t access, uint64_t value)
{
	static const uint64_t largest[8] = {
		[0] = UINT64_MAX, [1] = UINT32_MAX, [2 ... 3] = UINT16_MAX, [4 ... 7] = UINT8_MAX,
	};
	return AMPR_MUTATION == 7 ? value : value & largest[access];
}

/* `value` already fits its field */
static uint32_t sz_write_counter(uint8_t access, uint64_t value, uint8_t operation)
{
	if (access == 1 && !operation && value <= 0xFFF)
		return 1;
	return value >> 32 ? 3 : 2;
}

static uint32_t sz_wait_on_counter(uint8_t access, uint64_t reference, bool masked, uint64_t mask)
{
	if (!masked)
		return access == 1 && reference <= 0xFF ? 1 : reference >> 32 ? 3 : 2;
	if (reference < 0x10000 && mask < 0x10000)
		return 2;
	return reference >> 32 || mask >> 32 ? 5 : 3;
}

static uint32_t sz_read_gather(uint64_t offset)
{
	return offset > 0x3FFFF ? 3 : 2;
}

static uint32_t sz_read_gather_scatter(uint64_t offset)
{
	return offset >> 32 ? 5 : 4;
}

/*
 * A marker: the head, the colour if one is given, then the text and its terminator padded to a
 * word. A record holds 64 bytes at most, so a text of 60 bytes or more (56 with a colour) goes on in
 * records of a head and up to 60 bytes each; the stand-in counts every one of them as a command.
 * 0 when the text is null or too long for the 32-bit sizes (the stand-in's EINVAL).
 */
static uint64_t marker_words(const char *text, bool color, uint32_t *records)
{
	if (!text)
		return 0;
	uint64_t len = strlen(text), first = color ? 56 : 60, words, n = 1;
	if (len > 0xFFFFFFFEull)
		return 0;
	if (len < first) {
		words = 1 + color + (len + 4) / 4;
	} else {
		uint64_t rest = len - first + 1, tail = rest % 60;
		words = 16 + rest / 60 * 16 + (tail ? 1 + (tail + 3) / 4 : 0);
		n += rest / 60 + (tail != 0);
	}
	if (words > 0x3FFFFFFF)
		return 0;
	*records = (uint32_t)n;
	return words;
}

/* ===================================== making the records ===================================== */

/* A command's record, ready to store; words 0 when an argument is out of range */
struct draft {
	uint32_t words, w[5];
};

/* an address the unit writes or waits on */
static bool target_ok(uint64_t address)
{
	const uint64_t grid = AMPR_MUTATION == 6 ? 1 : 8;
	return address && address <= APR_ADDRESS_MAX && address % grid == 0;
}

static struct draft draft_write_address(uint64_t address, uint64_t value, bool at_start)
{
	const uint32_t n = target_ok(address) ? sz_write_address(value) : 0;
	const uint32_t low = (uint32_t)(value & 3) << 1 | at_start;
	return (struct draft){ n, { APR_HEAD_W(APR_OP_WRITE_ADDRESS, n, APR_ADDR_OWN(address, low)),
				    APR_ADDR_W1(address), (uint32_t)(value >> 2), (uint32_t)(value >> 34) } };
}

static struct draft draft_time_counter(uint64_t address, bool at_start)
{
	const uint32_t n = target_ok(address) ? 2 : 0;
	return (struct draft){ n, { APR_HEAD_W(APR_OP_WRITE_ADDRESS_FROM_TIME_COUNTER, n, APR_ADDR_OWN(address, at_start)),
				    APR_ADDR_W1(address) } };
}

/* one counter or a pair, into an address. A counter of 128 or more has a record here because the
 * measures answer its size; the recording calls refuse it */
static struct draft draft_from_counter(uint32_t op, uint64_t address, uint8_t counter, bool at_start)
{
	const bool odd_pair = op == APR_OP_WRITE_ADDRESS_FROM_COUNTER_PAIR && counter & 1;
	const uint32_t n = target_ok(address) && !odd_pair ? sz_from_counter(counter) : 0;
	const uint32_t low = n == 2 ? (uint32_t)counter << 1 | at_start : at_start;
	return (struct draft){ n, { APR_HEAD_W(op, n, APR_ADDR_OWN(address, low)), APR_ADDR_W1(address), counter } };
}

static struct draft draft_write_counter(uint8_t counter, uint8_t access, uint64_t value, uint8_t operation, bool at_start)
{
	if (counter > 127 || access > 7 || operation > 4)
		return (struct draft){ 0 };
	value = fit_field(access, value);
	const uint32_t n = sz_write_counter(access, value, operation);
	const uint32_t detail = n == 1 ? (uint32_t)value : access | (uint32_t)operation << 3;
	return (struct draft){ n, { APR_HEAD_W(APR_OP_WRITE_COUNTER, n, detail << 8 | (uint32_t)counter << 1 | at_start),
				    (uint32_t)value, (uint32_t)(value >> 32) } };
}

static struct draft draft_wait_address(uint64_t address, uint64_t reference, uint8_t compare, uint8_t flush)
{
	const uint32_t n = target_ok(address) && compare <= 6 && flush <= 1 ? sz_wait_on_address(reference) : 0;
	return (struct draft){ n, { APR_HEAD_W(APR_OP_WAIT_ON_ADDRESS, n, APR_ADDR_OWN(address, compare)),
				    APR_ADDR_W1(address), (uint32_t)reference, (uint32_t)(reference >> 32) } };
}

static struct draft draft_wait_counter(uint8_t counter, uint8_t access, uint64_t reference, uint8_t compare,
				       uint8_t mask_op, uint64_t mask, uint8_t flush)
{
	if (access > 7 || compare > 6 || mask_op > 1 || flush > 1)
		return (struct draft){ 0 };
	const uint32_t n = sz_wait_on_counter(access, reference, mask_op, mask);
	const uint32_t in_head = AMPR_MUTATION == 15 ? 0 : (uint32_t)reference;
	const uint32_t detail = n == 1 ? in_head : access | (uint32_t)mask_op << 3;
	struct draft d = { n, { APR_HEAD_W(APR_OP_WAIT_ON_COUNTER, n, detail << 11 | (uint32_t)compare << 8 | counter),
				(uint32_t)reference, (uint32_t)(reference >> 32), (uint32_t)mask, (uint32_t)(mask >> 32) } };
	if (mask_op && n == 2)
		d.w[1] |= (uint32_t)mask << 16;
	else if (mask_op && n == 3)
		d.w[2] = (uint32_t)mask;
	return d;
}

/* the ranges of a read: 1 byte to 4 GiB, a file offset of 40 bits, a destination in user memory */
static bool size_ok(uint64_t size)
{
	return size && size <= 1ull << 32;
}

static bool offset_ok(uint64_t offset)
{
	return offset < 1ull << 40;
}

static bool room_ok(const void *dst, uint64_t size)
{
	const uint64_t start = (uintptr_t)dst;
	return size_ok(size) && start <= APR_USER_LIMIT && size <= APR_USER_LIMIT - start;
}

static struct draft draft_gather(uint64_t size, uint64_t offset)
{
	const uint32_t n = size_ok(size) && offset_ok(offset) ? sz_read_gather(offset) : 0;
	const uint32_t own = (uint32_t)(n == 3 ? offset >> 32 : offset);
	return (struct draft){ n, { APR_HEAD_W(APR_OP_READ_FILE_GATHER, n, own), (uint32_t)(size - 1), (uint32_t)offset } };
}

/* a read with a destination of its own; own_offset: from its own place in the file too */
static struct draft draft_scatter(const void *dst, uint64_t size, bool own_offset, uint64_t offset)
{
	const uint64_t to = (uintptr_t)dst;
	const uint32_t op = own_offset ? APR_OP_READ_FILE_GATHER_SCATTER : APR_OP_READ_FILE_SCATTER;
	const uint32_t n = !room_ok(dst, size) || !offset_ok(offset) ? 0 : own_offset ? sz_read_gather_scatter(offset) : 3;
	return (struct draft){ n, { APR_HEAD_W(op, n, (uint32_t)(to >> 32)), (uint32_t)to, (uint32_t)(size - 1),
				    (uint32_t)offset, (uint32_t)(offset >> 32) } };
}

#define MAP_PAGE 0x4000u
#define MAP_PROTECTION 0x3F3u /* the protection bits a map may ask for */

/* a map, from offset 0 when it is not of direct memory. An offset of 2^63 or more passes, as the
 * measure answers it, but does not fit the record: the recording call stops on it */
static struct draft draft_map(uint32_t op, uint64_t address, uint64_t size, uint64_t offset, uint32_t protection)
{
	const bool good = address && size && (address | size | offset) % MAP_PAGE == 0 && size <= APR_USER_LIMIT &&
			  address <= APR_USER_LIMIT - size && !(protection & ~MAP_PROTECTION);
	const uint32_t n = !good ? 0 : op == APR_OP_MAP_DIRECT_BEGIN ? 4 : 3;
	const uint64_t page = address / MAP_PAGE, from = offset / MAP_PAGE;
	const uint64_t pages = size / MAP_PAGE - (AMPR_MUTATION == 16 && n == 4);
	const uint32_t high = (uint32_t)(page >> 32) | (uint32_t)(pages >> 32) << 2 | (uint32_t)(from >> 32) << 4;
	return (struct draft){ n, { APR_HEAD_W(op, n, high), (uint32_t)page, (uint32_t)pages, (uint32_t)from } };
}

/* a command that is only its head */
static struct draft draft_bare(uint32_t op)
{
	return (struct draft){ 1, { APR_HEAD_W(op, 1, 0) } };
}

/* ========================================= recording ========================================= */

/* Stores a record of `bytes` bytes (0: an argument was out of range) after the refusals the
 * recording calls share. outside_map: a command an open map does not take */
static int store(struct apr_cmdbuf *b, const void *rec, uint32_t bytes, bool outside_map)
{
	const int in_map = b && outside_map && b->recording & APR_REC_MAP_ACTIVE ? SCE_EPERM : 0;
	if (AMPR_MUTATION == 2 && in_map)
		return in_map;
	if (!bytes)
		return SCE_EINVAL;
	if (in_map)
		return in_map;
	return b ? append(b, rec, bytes) : SCE_EINVAL;
}

static int store_draft(struct apr_cmdbuf *b, struct draft d, bool outside_map)
{
	return store(b, d.w, d.words * 4, outside_map);
}

/* the at_start of a write: any value but 0 means "at start" */
static bool starts(uint64_t at_start)
{
	return (AMPR_MUTATION == 17 ? (uint32_t)at_start : at_start) != 0;
}

/* a write: one "on completion" (at_start 0) is not taken while a map is open */
static int store_write(struct apr_cmdbuf *b, struct draft d, bool at_start)
{
	return store_draft(b, d, !at_start && AMPR_MUTATION != 3);
}

/* a read that goes on from the one before it: there must be one */
static int store_continued(struct apr_cmdbuf *b, struct draft d)
{
	if (!b || !(b->recording & APR_REC_SCATTER_GATHER))
		return SCE_EINVAL;
	return store_draft(b, d, false);
}

static int store_map(struct apr_cmdbuf *b, struct draft d)
{
	const int r = store_draft(b, d, true);
	if (!r)
		b->recording |= APR_REC_MAP_ACTIVE;
	return r;
}

/* a marker's text in as many records as it takes, all of them or none */
static int store_marker(struct apr_cmdbuf *b, uint32_t op, const char *text, const uint32_t *color)
{
	if (!b)
		return SCE_EINVAL; /* before the text is read */
	uint32_t records = 0;
	const uint32_t words = (uint32_t)marker_words(text, color != NULL, &records);
	if (!words)
		return SCE_EINVAL;
	uint8_t *at;
	const int r = reserve(b, words * 4, &at, APR_HEAD_W(op, words < APR_MAX_WORDS ? words : APR_MAX_WORDS, 0));
	if (r)
		return r;
	size_t left = strlen(text) + 1;
	for (uint32_t k = 0; k < records; k++) {
		uint32_t rec[APR_MAX_WORDS] = { 0 }, lead = 1;
		const uint32_t rest = words - k * APR_MAX_WORDS, n = rest < APR_MAX_WORDS ? rest : APR_MAX_WORDS;
		if (!k && color)
			rec[lead++] = *color;
		rec[0] = APR_HEAD_W(op, n, (k ? 2u : 0u) | (lead - 1));
		const size_t space = (n - lead) * 4, part = left < space ? left : space;
		memcpy(rec + lead, text, part);
		text += part;
		left -= part;
		memcpy(at + k * sizeof rec, rec, n * 4);
	}
	advance(b, words * 4, AMPR_MUTATION == 8 ? 1 : records);
	return 0;
}

/* the Nop calls look at the buffer first: 0, or what they answer without one */
static int nop_buffer(const struct apr_cmdbuf *b)
{
	return !b ? SCE_EINVAL : !b->base ? SCE_EPERM : 0;
}

/* a Nop of `words` words: the head, `given` words of body; the others keep what the memory held */
static int store_nop(struct apr_cmdbuf *b, uint32_t type, uint32_t words, const uint32_t *body, uint32_t given)
{
	const uint32_t head = APR_HEAD_W(APR_OP_NOP, words, type);
	uint8_t *at;
	const int r = reserve(b, words * 4, &at, head);
	if (r)
		return r;
	memcpy(at, &head, sizeof head);
	if (given)
		memcpy(at + sizeof head, body, given * 4);
	advance(b, words * 4, 1);
	return 0;
}

/* ==================================== the recording calls ==================================== */

/* The marker calls trace the text's address, not the text: a call that is refused for its buffer
 * must not read it */

int sceAmprAprCommandBufferReadFile(struct apr_cmdbuf *b, uint64_t *gather, uint64_t *scatter, uint32_t file_id,
				    void *dst, uint64_t size, uint64_t offset)
{
	ARIEL_CALL_HOT("%p, %p, %p, %u, %p, %#llx, %#llx", (void *)b, (void *)gather, (void *)scatter, file_id, dst,
		       (unsigned long long)size, (unsigned long long)offset);
	/* compact 6-word ReadFile record (24 bytes, as the console's 20/24): file_id, dst lo,
	 * size-1, dst hi 16 | offset low 16, offset >> 16 (24 bits for the 40-bit offset) */
	uint32_t rec[6];
	const bool valid = room_ok(dst, size) && offset_ok(offset);
	const uint32_t fid = AMPR_MUTATION == 12 ? (uint16_t)file_id : file_id;
	const uint64_t off = AMPR_MUTATION == 11 ? (uint32_t)offset : offset;
	rec[0] = APR_HEAD_W(APR_OP_READ_FILE, 6, 0);
	rec[1] = fid;
	rec[2] = (uint32_t)(uintptr_t)dst;
	rec[3] = (uint32_t)(size - 1);
	rec[4] = (uint32_t)(((uintptr_t)dst >> 32) & 0xffffu) | ((uint32_t)off << 16);
	rec[5] = (uint32_t)(off >> 16);
	const int r = store(b, rec, valid ? sizeof rec : 0, false);
	if (!r && AMPR_MUTATION != 4)
		b->recording |= APR_REC_SCATTER_GATHER;
	return r;
}

int sceAmprAprCommandBufferReadFileGather(struct apr_cmdbuf *b, uint64_t *gather, uint64_t *scatter, uint64_t size,
					  uint64_t offset)
{
	ARIEL_CALL_HOT("%p, %p, %p, %#llx, %#llx", (void *)b, (void *)gather, (void *)scatter, (unsigned long long)size,
		       (unsigned long long)offset);
	return store_continued(b, draft_gather(size, offset));
}

int sceAmprAprCommandBufferReadFileScatter(struct apr_cmdbuf *b, uint64_t *gather, uint64_t *scatter, void *dst,
					   uint64_t size)
{
	ARIEL_CALL_HOT("%p, %p, %p, %p, %#llx", (void *)b, (void *)gather, (void *)scatter, dst, (unsigned long long)size);
	return store_continued(b, draft_scatter(dst, size, false, 0));
}

int sceAmprAprCommandBufferReadFileGatherScatter(struct apr_cmdbuf *b, uint64_t *gather, uint64_t *scatter, void *dst,
						 uint64_t size, uint64_t offset)
{
	ARIEL_CALL_HOT("%p, %p, %p, %p, %#llx, %#llx", (void *)b, (void *)gather, (void *)scatter, dst,
		       (unsigned long long)size, (unsigned long long)offset);
	return store_continued(b, draft_scatter(dst, size, true, offset));
}

int sceAmprAprCommandBufferResetGatherScatterState(struct apr_cmdbuf *b, uint64_t *gather, uint64_t *scatter)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)b, (void *)gather, (void *)scatter);
	const int r = store_draft(b, draft_bare(APR_OP_RESET_GATHER_SCATTER_STATE), false);
	if (!r && AMPR_MUTATION != 5)
		b->recording &= (uint16_t)~APR_REC_SCATTER_GATHER;
	return r;
}

int sceAmprCommandBufferWriteKernelEventQueue_04_00(struct apr_cmdbuf *b, uint64_t queue, int32_t ident, uint64_t data,
						    uint64_t at_start)
{
	ARIEL_CALL_HOT("%p, %#llx, %d, %#llx, %llu", (void *)b, (unsigned long long)queue, ident, (unsigned long long)data,
		       (unsigned long long)at_start);
	if ((b || AMPR_MUTATION == 18) && queue && starts(at_start))
		ariel_stop("sceAmprCommandBufferWriteKernelEventQueue_04_00: an event recorded at_start: no title seen asks "
			   "for one and no source runs it (research/clean-room/lot5-ampr.md)\n");
	const struct apr_write_equeue rec = {
		.head = APR_HEAD(APR_OP_WRITE_KERNEL_EVENT_QUEUE, struct apr_write_equeue),
		.ident = AMPR_MUTATION == 14 ? (int16_t)ident : ident,
		.equeue = queue,
		.data = AMPR_MUTATION == 13 ? (uint32_t)data : data,
	};
	return store(b, &rec, queue ? sizeof rec : 0, AMPR_MUTATION != 3);
}

int sceAmprCommandBufferWriteAddress_04_00(struct apr_cmdbuf *b, uint64_t address, uint64_t value, uint64_t at_start)
{
	ARIEL_CALL_HOT("%p, %#llx, %#llx, %llu", (void *)b, (unsigned long long)address, (unsigned long long)value,
		       (unsigned long long)at_start);
	return store_write(b, draft_write_address(address, value, starts(at_start)), starts(at_start));
}

int sceAmprCommandBufferWriteAddressFromTimeCounter_04_00(struct apr_cmdbuf *b, uint64_t address, uint64_t at_start)
{
	ARIEL_CALL_HOT("%p, %#llx, %llu", (void *)b, (unsigned long long)address, (unsigned long long)at_start);
	return store_write(b, draft_time_counter(address, starts(at_start)), starts(at_start));
}

static int write_from_counter(struct apr_cmdbuf *b, uint32_t op, uint64_t address, uint8_t counter, bool at_start)
{
	struct draft d = draft_from_counter(op, address, counter, at_start);
	if (counter > 127)
		d.words = 0;
	return store_write(b, d, at_start);
}

int sceAmprCommandBufferWriteAddressFromCounter_04_00(struct apr_cmdbuf *b, uint64_t address, uint8_t counter,
						      uint64_t at_start)
{
	ARIEL_CALL_HOT("%p, %#llx, %u, %llu", (void *)b, (unsigned long long)address, counter, (unsigned long long)at_start);
	return write_from_counter(b, APR_OP_WRITE_ADDRESS_FROM_COUNTER, address, counter, starts(at_start));
}

int sceAmprCommandBufferWriteAddressFromCounterPair_04_00(struct apr_cmdbuf *b, uint64_t address, uint8_t counter,
							  uint64_t at_start)
{
	ARIEL_CALL_HOT("%p, %#llx, %u, %llu", (void *)b, (unsigned long long)address, counter, (unsigned long long)at_start);
	return write_from_counter(b, APR_OP_WRITE_ADDRESS_FROM_COUNTER_PAIR, address, counter, starts(at_start));
}

int sceAmprCommandBufferWriteCounter_04_00(struct apr_cmdbuf *b, uint8_t counter, uint8_t access, uint64_t value,
					   uint8_t operation, uint8_t at_start)
{
	ARIEL_CALL_HOT("%p, %u, %u, %#llx, %u, %u", (void *)b, counter, access, (unsigned long long)value, operation, at_start);
	return store_write(b, draft_write_counter(counter, access, value, operation, starts(at_start)), starts(at_start));
}

int sceAmprCommandBufferWaitOnAddress_04_00(struct apr_cmdbuf *b, uint64_t address, uint64_t reference, uint8_t compare,
					    uint8_t flush)
{
	ARIEL_CALL_HOT("%p, %#llx, %#llx, %u, %u", (void *)b, (unsigned long long)address, (unsigned long long)reference,
		       compare, flush);
	return store_draft(b, draft_wait_address(address, reference, compare, flush), false);
}

int sceAmprCommandBufferWaitOnCounter_04_00(struct apr_cmdbuf *b, uint8_t counter, uint8_t access, uint64_t reference,
					    uint8_t compare, uint8_t mask_op, uint64_t mask, uint8_t flush)
{
	ARIEL_CALL_HOT("%p, %u, %u, %#llx, %u, %u, %#llx, %u", (void *)b, counter, access, (unsigned long long)reference,
		       compare, mask_op, (unsigned long long)mask, flush);
	if (counter & 1) {
		static unsigned noted_odd;
		if (noted_odd++ < 16)
			printf("[ampr] WaitOnCounter_04_00 call with odd counter %u: buffer %p base %p offset %u "
			       "access %u ref %#llx compare %u mask_op %u mask %#llx flush %u\n", counter,
			       (void *)b, b ? (void *)b->base : NULL, b ? b->offset : 0, access,
			       (unsigned long long)reference, compare, mask_op, (unsigned long long)mask, flush);
	}
	return store_draft(b, draft_wait_counter(counter, access, reference, compare, mask_op, mask, flush), false);
}

int sceAmprCommandBufferNop(struct apr_cmdbuf *b, uint32_t dwords)
{
	ARIEL_CALL_HOT("%p, %u", (void *)b, dwords);
	const bool counted = dwords && dwords <= APR_MAX_WORDS;
	if (AMPR_MUTATION == 10 && !counted)
		return SCE_EINVAL;
	const int r = nop_buffer(b);
	if (r)
		return r;
	return counted ? store_nop(b, 0, dwords, NULL, 0) : SCE_EINVAL;
}

int sceAmprCommandBufferNopWithData(struct apr_cmdbuf *b, uint32_t dwords, const uint32_t *data)
{
	ARIEL_CALL_HOT("%p, %u, %p", (void *)b, dwords, (const void *)data);
	const int r = nop_buffer(b);
	if (r)
		return r;
	return dwords < APR_MAX_WORDS ? store_nop(b, 0, dwords + 1, data, data ? dwords : 0) : SCE_EINVAL;
}

int sceAmprCommandBufferConstructNop(struct apr_cmdbuf *b, int16_t type, const void *payload, uint32_t bytes,
				     const uint32_t *word)
{
	ARIEL_CALL_HOT("%p, %d, %p, %u, %p", (void *)b, type, payload, bytes, (const void *)word);
	const int r = nop_buffer(b);
	if (r)
		return r;
	uint32_t body[APR_MAX_WORDS - 1] = { 0 };
	const uint32_t lead = word ? 1 : 0;
	if (bytes > sizeof body - lead * 4)
		return SCE_EINVAL;
	if (bytes && !payload) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[ampr] sceAmprCommandBufferConstructNop: null payload with %u bytes; EINVAL\n", bytes);
		return SCE_EINVAL;
	}
	if (word)
		body[0] = *word;
	if (bytes)
		memcpy(body + lead, payload, bytes);
	const uint32_t given = lead + (bytes + 3) / 4;
	return store_nop(b, (uint32_t)type & 0xF, 1 + given, body, given);
}

int sceAmprCommandBufferSetMarker(struct apr_cmdbuf *b, const char *text)
{
	ARIEL_CALL_HOT("%p, %p", (void *)b, (const void *)text);
	return store_marker(b, APR_OP_SET_MARKER, text, NULL);
}

int sceAmprCommandBufferSetMarkerWithColor(struct apr_cmdbuf *b, const char *text, const uint32_t *color)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)b, (const void *)text, (const void *)color);
	return color ? store_marker(b, APR_OP_SET_MARKER, text, color) : SCE_EINVAL;
}

int sceAmprCommandBufferPushMarker(struct apr_cmdbuf *b, const char *text)
{
	ARIEL_CALL_HOT("%p, %p", (void *)b, (const void *)text);
	return store_marker(b, APR_OP_PUSH_MARKER, text, NULL);
}

int sceAmprCommandBufferPushMarkerWithColor(struct apr_cmdbuf *b, const char *text, uint32_t color)
{
	ARIEL_CALL_HOT("%p, %p, %#x", (void *)b, (const void *)text, color);
	return store_marker(b, APR_OP_PUSH_MARKER, text, &color);
}

int sceAmprCommandBufferPopMarker(struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (void *)b);
	return store_draft(b, draft_bare(APR_OP_POP_MARKER), false);
}

int sceAmprCommandBufferConstructMarker(struct apr_cmdbuf *b, uint32_t type, const char *text, const uint32_t *color)
{
	ARIEL_CALL_HOT("%p, %u, %p, %p", (void *)b, type, (const void *)text, (const void *)color);
	switch (type) {
	case 1:
	case 2:
		color = NULL; /* these two have no colour, given or not */
		break;
	case 3:
		return store_draft(b, draft_bare(APR_OP_POP_MARKER), false);
	case 5:
	case 6:
		if (color)
			break;
		/* fall through */
	default:
		return SCE_EINVAL;
	}
	return store_marker(b, type == 1 || type == 5 ? APR_OP_SET_MARKER : APR_OP_PUSH_MARKER, text, color);
}

int sceAmprAprCommandBufferMapBegin(struct apr_cmdbuf *b, uint64_t address, uint64_t size, int32_t type,
				    int32_t protection)
{
	ARIEL_CALL_HOT("%p, %#llx, %#llx, %d, %#x", (void *)b, (unsigned long long)address, (unsigned long long)size, type,
		       (unsigned)protection);
	return store_map(b, draft_map(APR_OP_MAP_BEGIN, address, size, 0, (uint32_t)protection));
}

int sceAmprAprCommandBufferMapDirectBegin(struct apr_cmdbuf *b, uint64_t address, uint64_t offset, uint64_t size,
					  int32_t type, int32_t protection)
{
	ARIEL_CALL_HOT("%p, %#llx, %#llx, %#llx, %d, %#x", (void *)b, (unsigned long long)address,
		       (unsigned long long)offset, (unsigned long long)size, type, (unsigned)protection);
	const struct draft d = draft_map(APR_OP_MAP_DIRECT_BEGIN, address, size, offset, (uint32_t)protection);
	/* only a call that would be recorded stops: one that is refused anyway gets its answer */
	if (offset >> 63 && d.words && b && (b->base || AMPR_MUTATION == 19) && !(b->recording & APR_REC_MAP_ACTIVE))
		ariel_stop("sceAmprAprCommandBufferMapDirectBegin: a direct memory offset of 2^63 or more: Ariel's record "
			   "has no room for it (research/clean-room/lot5-ampr.md)\n");
	return store_map(b, d);
}

int sceAmprAprCommandBufferMapEnd(struct apr_cmdbuf *b)
{
	ARIEL_CALL_HOT("%p", (void *)b);
	if (b && !(b->recording & APR_REC_MAP_ACTIVE))
		return SCE_EPERM;
	const int r = store_draft(b, draft_bare(APR_OP_MAP_END), false);
	if (!r && AMPR_MUTATION != 9)
		b->recording &= (uint16_t)~APR_REC_MAP_ACTIVE;
	return r;
}

/* ===================================== AMM calls (title F) ===================================== */

/* title F's six libSceAmpr AMM imports. The map/unmap/allocate-PA records are Ariel's own (3, 4 and
 * 3 words: page numbers address >> 14 and size >> 14, high 2 bits and protection in own; the
 * earlier 5/7/5-word layout made the title's AMM command buffers overflow their bound size), stored in
 * the AMM command buffer with the same checks and answers as AnyPS5 libSceAmpr/Export.cpp:1048-1137: an invalid range EINVAL, no bound memory
 * EPERM. The submit checks priority 0..2 and a non-null base and is a no-op (Ariel has no AMM
 * page-table executor); GiveDirectMemory really allocates from libkernel's direct-memory pool,
 * and GetVirtualAddressRanges reserves a 512 GiB PROT_NONE window (480 GiB range + 32 GiB
 * multimap, the console's AnyPS5 Apr.cpp:1521-1524 split) once. */
#define AMM_RANGE_BYTES   (480ull << 30)
#define AMM_MULTIMAP_BYTES (32ull << 30)

static int amm_range_ok(uint64_t address, uint64_t size)
{
	return address && size && (address | size) % MAP_PAGE == 0 && size <= APR_USER_LIMIT &&
	       address <= APR_USER_LIMIT - size;
}

static int amm_append(struct apr_cmdbuf *b, const uint32_t *w, uint32_t words)
{
	return append(b, w, words * 4u);
}

int sceAmprAmmCommandBufferMapAsPrt(struct apr_cmdbuf *b, uint64_t address, uint64_t size)
{
	ARIEL_CALL_HOT("%p, %#llx, %#llx", (void *)b, (unsigned long long)address, (unsigned long long)size);
	if (!b || !amm_range_ok(address, size))
		return SCE_EINVAL;
	if (!b->base)
		return SCE_EPERM;
	const uint64_t ap = address >> 14, sp = size >> 14;
	const uint32_t own = (uint32_t)(ap >> 32) | (uint32_t)(sp >> 32) << 2;
	const uint32_t rec[3] = { APR_HEAD_W(APR_OP_AMM_MAP_AS_PRT, 3, own), (uint32_t)ap, (uint32_t)sp };
	return amm_append(b, rec, 3);
}

int sceAmprAmmCommandBufferAllocatePaForPrt(struct apr_cmdbuf *b, uint64_t address, uint64_t size,
					    int32_t type, int32_t protection)
{
	ARIEL_CALL_HOT("%p, %#llx, %#llx, %d, %#x", (void *)b, (unsigned long long)address,
		       (unsigned long long)size, type, (unsigned)protection);
	if (((uint32_t)protection & ~MAP_PROTECTION) || !amm_range_ok(address, size))
		return SCE_EINVAL;
	if (!b)
		return SCE_EINVAL;
	if (!b->base)
		return SCE_EPERM;
	const uint64_t ap = address >> 14, sp = size >> 14;
	const uint32_t own = ((uint32_t)(ap >> 32) & 3u) | (((uint32_t)(sp >> 32) & 3u) << 2) |
			     (((uint32_t)protection & 0x3FFu) << 4);
	const uint32_t rec[4] = { APR_HEAD_W(APR_OP_AMM_ALLOCATE_PA_FOR_PRT, 4, own), (uint32_t)ap, (uint32_t)sp,
				  (uint32_t)type };
	return amm_append(b, rec, 4);
}

int sceAmprAmmCommandBufferUnmapToPrt(struct apr_cmdbuf *b, uint64_t address, uint64_t size)
{
	ARIEL_CALL_HOT("%p, %#llx, %#llx", (void *)b, (unsigned long long)address, (unsigned long long)size);
	if (!b)
		return SCE_EINVAL;
	if (!b->base)
		return SCE_EPERM;
	if (!amm_range_ok(address, size))
		return SCE_EINVAL;
	const uint64_t ap = address >> 14, sp = size >> 14;
	const uint32_t own = (uint32_t)(ap >> 32) | (uint32_t)(sp >> 32) << 2;
	const uint32_t rec[3] = { APR_HEAD_W(APR_OP_AMM_UNMAP_TO_PRT, 3, own), (uint32_t)ap, (uint32_t)sp };
	return amm_append(b, rec, 3);
}

extern int sceKernelAllocateDirectMemory(int64_t, int64_t, size_t, size_t, int, int64_t *);
extern int sceKernelAvailableDirectMemorySize(int64_t, int64_t, size_t, int64_t *, size_t *);
extern int sceKernelMapDirectMemory(void **, size_t, int, int, int64_t, size_t);
extern int sceKernelMunmap(void *, size_t);
extern int sceKernelReserveVirtualRange(void **, size_t, int, size_t);
extern int ariel_direct_map_prt(uint64_t va, uint64_t len);

/* The AMM's physical pool: the direct-memory block title F gives it with
 * sceAmprAmmGiveDirectMemory(..., usage=1). AllocatePaForPrt takes chunks from it in order and
 * maps them into the PRT range with sceKernelMapDirectMemory (fixed, inside the 512 GiB
 * reservation). A few blocks are kept; the title gives one 6.09 GiB block at start. */
#define AMM_POOL_BLOCKS 8
#define AMM_PAGE 0x4000u
/* 512 GiB reserved inside kernel_direct.c's arena [64 GiB, 1008 GiB) so AllocatePaForPrt maps by
 * sceKernelMapDirectMemory; the title's own 64-70 GiB direct views and its 20 MiB reservation near
 * 1000 GiB are avoided by trying candidates with MAP_FIXED|NO_OVERWRITE. */
#define AMM_WINDOW_SIZE (AMM_RANGE_BYTES + AMM_MULTIMAP_BYTES)
static const uint64_t g_amm_window_candidates[] = {
	0x2000000000ull, 0x3000000000ull, 0x4000000000ull, 0x5000000000ull,
	0x6000000000ull, 0x7000000000ull, 0x7800000000ull, 0x1000000000ull,
};
struct amm_pool_block { int64_t off; uint64_t size, used; };
struct amm_pool_extent { int64_t off; uint64_t size; };
struct amm_pool_map { uint64_t va, size; int64_t off; int32_t type, protection; };
static pthread_mutex_t g_amm_pool_lock = PTHREAD_MUTEX_INITIALIZER;
/* BC-250: these tables grow on demand (title F maps thousands of PRT chunks; its UnmapToPrt
 * calls must find every map so their pool space is returned and reused). */
static struct amm_pool_block *g_amm_pool;
static int g_amm_pool_n, g_amm_pool_cap;
static struct amm_pool_extent *g_amm_free;
static int g_amm_free_n, g_amm_free_cap;
static struct amm_pool_map *g_amm_maps;
static int g_amm_maps_n, g_amm_maps_cap;

/* room for one more entry in a dynamic table (lock held); 0 when host memory is exhausted */
static int amm_reserve(void **p, int *cap, int n, size_t unit)
{
	if (n < *cap)
		return 1;
	int nc = *cap ? *cap * 2 : 256;
	while (nc <= n)
		nc *= 2;
	void *q = realloc(*p, (size_t)nc * unit);
	if (!q)
		return 0;
	*p = q;
	*cap = nc;
	return 1;
}

/* Take `size` bytes from the AMM pool: a freed extent first (first fit), then the rest of the
 * blocks GiveDirectMemory registered. -1 when the pool is exhausted. Under g_amm_pool_lock. */
static int64_t amm_pool_take_locked(uint64_t size)
{
	for (int i = 0; i < g_amm_free_n; i++) {
		struct amm_pool_extent *e = &g_amm_free[i];
		if (e->size >= size) {
			int64_t off = e->off;
			if (e->size == size)
				g_amm_free[i] = g_amm_free[--g_amm_free_n];
			else {
				e->off += (int64_t)size;
				e->size -= size;
			}
			return off;
		}
	}
	for (int i = 0; i < g_amm_pool_n; i++) {
		struct amm_pool_block *b = &g_amm_pool[i];
		if (b->size - b->used >= size) {
			int64_t off = b->off + (int64_t)b->used;
			b->used += size;
			return off;
		}
	}
	return -1;
}

/* Return [off, off + size) to the pool's free table, coalescing neighbours. Under
 * g_amm_pool_lock. */
static int amm_pool_give_locked(int64_t off, uint64_t size)
{
	if (!size)
		return 1;
	if (!amm_reserve((void **)&g_amm_free, &g_amm_free_cap, g_amm_free_n, sizeof *g_amm_free))
		return 0;
	struct amm_pool_extent e = { off, size };
	for (int k = 0; k < g_amm_free_n; k++) {
		struct amm_pool_extent *f = &g_amm_free[k];
		if (f->off + (int64_t)f->size == e.off) {
			e.off = f->off;
			e.size += f->size;
			g_amm_free[k] = g_amm_free[--g_amm_free_n];
			k = -1;
		} else if (e.off + (int64_t)e.size == f->off) {
			e.size += f->size;
			g_amm_free[k] = g_amm_free[--g_amm_free_n];
			k = -1;
		}
	}
	g_amm_free[g_amm_free_n++] = e;
	return 1;
}

/* Drop tracking of an AMM map entry, keeping the dynamic array compact. Under lock. */
static void amm_maps_drop_locked(int i)
{
	g_amm_maps[i] = g_amm_maps[--g_amm_maps_n];
}

/* Return the pool extents behind every tracked AMM map in [a, b). A map's pool extent is
 * contiguous, so partial and multi-map unmaps return exactly the matched slices. Under
 * g_amm_pool_lock. */
static void amm_release_range_locked(uint64_t a, uint64_t b)
{
	for (int i = 0; i < g_amm_maps_n;) {
		struct amm_pool_map *m = &g_amm_maps[i];
		uint64_t lo = m->va, hi = m->va + m->size;
		if (hi <= a || lo >= b) {
			i++;
			continue;
		}
		uint64_t ov_lo = lo > a ? lo : a, ov_hi = hi < b ? hi : b;
		int64_t ov_off = m->off + (int64_t)(ov_lo - lo);
		if (!amm_pool_give_locked(ov_off, ov_hi - ov_lo))
			printf("[ampr] AMM: out of host memory; %#llx bytes at %#llx not reusable\n",
			       (unsigned long long)(ov_hi - ov_lo), (unsigned long long)ov_lo);
		if (ov_lo == lo && ov_hi == hi) {
			amm_maps_drop_locked(i);
			continue;
		}
		if (ov_lo == lo) {              /* keep the tail */
			m->va = ov_hi;
			m->size = hi - ov_hi;
			m->off = ov_off + (int64_t)(ov_hi - ov_lo);
			i++;
		} else if (ov_hi == hi) {       /* keep the head */
			m->size = ov_lo - lo;
			i++;
		} else {                        /* split: keep the head, append the tail */
			uint64_t tail_va = ov_hi, tail_size = hi - ov_hi;
			int64_t tail_off = ov_off + (int64_t)(ov_hi - ov_lo);
			int32_t mtype = m->type, mprot = m->protection;
			m->size = ov_lo - lo;
			if (amm_reserve((void **)&g_amm_maps, &g_amm_maps_cap, g_amm_maps_n,
					sizeof *g_amm_maps))
				g_amm_maps[g_amm_maps_n++] = (struct amm_pool_map){ tail_va, tail_size, tail_off,
										    mtype, mprot };
			else
				printf("[ampr] AMM: out of host memory; %#llx bytes at %#llx no longer tracked\n",
				       (unsigned long long)tail_size, (unsigned long long)tail_va);
			i++;
		}
	}
}

/* Any tracked AMM map overlapping [a, b)? Under lock. */
static int amm_maps_overlap_locked(uint64_t a, uint64_t b)
{
	for (int i = 0; i < g_amm_maps_n; i++) {
		struct amm_pool_map *m = &g_amm_maps[i];
		if (m->va < b && m->va + m->size > a)
			return 1;
	}
	return 0;
}

int sceAmprAmmGiveDirectMemory(int64_t search_start, int64_t search_end, size_t size, size_t alignment,
			       int usage, int64_t *offset)
{
	ARIEL_CALL("%lld, %lld, %#zx, %#zx, %d, %p", (long long)search_start, (long long)search_end, size,
		   alignment, usage, (void *)offset);
	if (usage != 0 && usage != 1)
		return SCE_EINVAL;
	if (!offset)
		return SCE_EINVAL;
	int r = sceKernelAllocateDirectMemory(search_start, search_end, size, alignment, 0, offset);
	if (r != 0) {
		int64_t free_at = 0;
		size_t free_size = 0;
		int q = sceKernelAvailableDirectMemorySize(search_start, search_end,
							   alignment ? alignment : 0x4000, &free_at, &free_size);
		printf("[ampr] GiveDirectMemory: %#zx bytes in [%lld, %lld) alignment %#zx failed: %#x; "
		       "largest free run %#zx bytes at %#llx (query %d)\n", size, (long long)search_start,
		       (long long)search_end, alignment, (unsigned)r, free_size, (unsigned long long)free_at, q);
		return r;
	}
	if (usage == 1) {
		pthread_mutex_lock(&g_amm_pool_lock);
		if (amm_reserve((void **)&g_amm_pool, &g_amm_pool_cap, g_amm_pool_n, sizeof *g_amm_pool)) {
			g_amm_pool[g_amm_pool_n++] = (struct amm_pool_block){ *offset, size, 0 };
			printf("[ampr] GiveDirectMemory: AMM pool block %d: offset %#llx, %#zx bytes\n",
			       g_amm_pool_n - 1, (unsigned long long)*offset, size);
		} else {
			printf("[ampr] GiveDirectMemory: out of host memory; block at %#llx not kept\n",
			       (unsigned long long)*offset);
		}
		pthread_mutex_unlock(&g_amm_pool_lock);
	}
	return 0;
}

static pthread_mutex_t g_amm_ranges_lock = PTHREAD_MUTEX_INITIALIZER;
static uintptr_t g_amm_ranges_base;

/* The AMM virtual address window: 480 GiB PRT + 32 GiB multimap, reserved through
 * sceKernelReserveVirtualRange inside kernel_direct's arena so that the PRT mappings done by
 * AllocatePaForPrt are ordinary fixed direct-memory maps (CPU + GPU) and the reservation keeps
 * the title's other mappings out. AnyPS5 Apr.cpp:1521-1558 does the same through GuestArena. */
int sceAmprAmmGetVirtualAddressRanges(uint64_t *start, uint64_t *end, uint64_t *multimap_start,
				      uint64_t *multimap_end)
{
	ARIEL_CALL("%p, %p, %p, %p", (void *)start, (void *)end, (void *)multimap_start, (void *)multimap_end);
	if (!start || !end || !multimap_start || !multimap_end)
		return SCE_EINVAL;
	uintptr_t base = __atomic_load_n(&g_amm_ranges_base, __ATOMIC_ACQUIRE);
	if (!base) {
		pthread_mutex_lock(&g_amm_ranges_lock);
		if (!g_amm_ranges_base) {
			for (size_t i = 0; i < sizeof g_amm_window_candidates / sizeof g_amm_window_candidates[0]; i++) {
				uint64_t want_va = g_amm_window_candidates[i];
				void *want = (void *)(uintptr_t)want_va;
				int r = sceKernelReserveVirtualRange(&want, (size_t)AMM_WINDOW_SIZE, 0x10 | 0x80, 0x4000);
				if (r == 0 && (uintptr_t)want == want_va) {
					__atomic_store_n(&g_amm_ranges_base, (uintptr_t)want, __ATOMIC_RELEASE);
					printf("[ampr] AMM window reserved at %#llx, %#llx bytes\n",
					       (unsigned long long)want_va, (unsigned long long)AMM_WINDOW_SIZE);
					break;
				}
				printf("[ampr] AMM window candidate %#llx refused: %#x\n",
				       (unsigned long long)want_va, (unsigned)r);
			}
		}
		base = g_amm_ranges_base;
		pthread_mutex_unlock(&g_amm_ranges_lock);
	}
	if (!base)
		return -1;
	*start = (uint64_t)base;
	*end = *start + AMM_RANGE_BYTES;
	*multimap_start = *end;
	*multimap_end = *end + AMM_MULTIMAP_BYTES;
	return 0;
}

/* AMM record execution, called synchronously by ariel_apr_run_amm (kernel_apr.c) from
 * sceAmprAmmSubmitCommandBuffer, or by the APR worker for an AMM command buffer. */
int ariel_amm_map_as_prt(uint64_t address, uint64_t size)
{
	printf("[ampr] AMM MapAsPrt [%#llx, +%#llx)\n", (unsigned long long)address, (unsigned long long)size);
	if (!address || !size || (address % AMM_PAGE) || (size % AMM_PAGE))
		return SCE_EINVAL;
	/* A range re-marked as PRT hands its backed pages back first (AnyPS5's _forgetPages). */
	pthread_mutex_lock(&g_amm_pool_lock);
	int backed = amm_maps_overlap_locked(address, address + size);
	pthread_mutex_unlock(&g_amm_pool_lock);
	if (backed) {
		int r = sceKernelMunmap((void *)(uintptr_t)address, (size_t)size);
		if (r)
			return r;
		pthread_mutex_lock(&g_amm_pool_lock);
		amm_release_range_locked(address, address + size);
		pthread_mutex_unlock(&g_amm_pool_lock);
	}
	/* GPU PRT entries: unbacked pages read as zero and drop writes instead of page-faulting. */
	int r = ariel_direct_map_prt(address, size);
	if (r) {
		printf("[ampr] AMM MapAsPrt: PRT mapping at %#llx (%#llx bytes) failed: %#x\n",
		       (unsigned long long)address, (unsigned long long)size, (unsigned)r);
		return r;
	}
	return 0;
}

/* Split a tracked AMM map that straddles cut: the head keeps [va, cut), a new entry owns
 * [cut, old_end) with the same pool extent offset shifted by the cut distance. Under lock. 0 when
 * out of host memory (the map is left whole). */
static int amm_split_at_locked(uint64_t cut)
{
	for (int i = 0; i < g_amm_maps_n; i++) {
		struct amm_pool_map *m = &g_amm_maps[i];
		uint64_t end = m->va + m->size;
		if (!(m->va < cut && cut < end))
			continue;
		if (!amm_reserve((void **)&g_amm_maps, &g_amm_maps_cap, g_amm_maps_n + 1, sizeof *g_amm_maps)) {
			printf("[ampr] AMM: out of host memory splitting a pool map at %#llx\n",
			       (unsigned long long)cut);
			return 0;
		}
		/* re-fetch m: amm_reserve may have moved the array */
		m = &g_amm_maps[i];
		struct amm_pool_map tail = *m;
		uint64_t d = cut - m->va;
		m->size = d;
		tail.va = cut;
		tail.size -= d;
		tail.off += (int64_t)d;
		g_amm_maps[g_amm_maps_n++] = tail;
		return 1;
	}
	return 1;
}

/* Back the parts of [a, b) that are not backed yet, preserving already backed pool slices and
 * updating their type/protection. [a, b) overlaps tracked maps. Under lock. */
static int amm_back_preserving_locked(uint64_t a, uint64_t b, int32_t type, int32_t protection)
{
	if (!amm_split_at_locked(a) || !amm_split_at_locked(b))
		return SCE_EINVAL;
	uint64_t pos = a;
	while (pos < b) {
		struct amm_pool_map *hit = NULL;
		uint64_t next_va = b;
		for (int i = 0; i < g_amm_maps_n; i++) {
			struct amm_pool_map *m = &g_amm_maps[i];
			if (m->va == pos && m->size) {
				hit = m;
				break;
			}
			if (m->va > pos && m->va < next_va)
				next_va = m->va;
		}
		if (hit) {
			if (hit->type != type || hit->protection != protection) {
				void *at = (void *)(uintptr_t)hit->va;
				int r = sceKernelMapDirectMemory(&at, (size_t)hit->size, protection, 0x10, hit->off, 0);
				if (r != 0) {
					printf("[ampr] AMM AllocatePaForPrt: remap of backed %#llx at %#llx (%#llx bytes, prot %#x) failed: %#x\n",
					       (unsigned long long)hit->off, (unsigned long long)hit->va,
					       (unsigned long long)hit->size, (unsigned)protection, (unsigned)r);
					return r;
				}
				hit->type = type;
				hit->protection = protection;
			}
			pos += hit->size;
			continue;
		}
		uint64_t end = next_va < b ? next_va : b;
		uint64_t n = end - pos;
		int64_t off = amm_pool_take_locked(n);
		if (off < 0) {
			printf("[ampr] AMM AllocatePaForPrt: no direct memory left in the AMM pool for %#llx bytes\n",
			       (unsigned long long)n);
			return SCE_EINVAL;
		}
		void *at = (void *)(uintptr_t)pos;
		int r = sceKernelMapDirectMemory(&at, (size_t)n, protection, 0x10, off, 0);
		if (r != 0) {
			printf("[ampr] AMM AllocatePaForPrt: map of direct %#llx at %#llx (%#llx bytes, prot %#x) failed: %#x\n",
			       (unsigned long long)off, (unsigned long long)pos, (unsigned long long)n,
			       (unsigned)protection, (unsigned)r);
			amm_pool_give_locked(off, n);
			return r;
		}
		if (!amm_reserve((void **)&g_amm_maps, &g_amm_maps_cap, g_amm_maps_n + 1, sizeof *g_amm_maps)) {
			printf("[ampr] AMM AllocatePaForPrt: out of host memory; %#llx at %#llx not tracked\n",
			       (unsigned long long)off, (unsigned long long)pos);
			return SCE_EINVAL;
		}
		g_amm_maps[g_amm_maps_n++] = (struct amm_pool_map){ pos, n, off, type, protection };
		pos = end;
	}
	return 0;
}

int ariel_amm_allocate_pa_for_prt(uint64_t address, uint64_t size, int32_t type, int32_t protection)
{
	printf("[ampr] AMM AllocatePaForPrt at %#llx, %#llx bytes, type %d, prot %#x\n",
	       (unsigned long long)address, (unsigned long long)size, type, (unsigned)protection);
	if (!address || !size || (address % AMM_PAGE) || (size % AMM_PAGE))
		return SCE_EINVAL;
	uint64_t a = address, b = address + size;
	if (b < a)
		return SCE_EINVAL;

	/* Fast, measured path (title F): [a, b) is not backed yet. One pool extent, one map. */
	pthread_mutex_lock(&g_amm_pool_lock);
	int overlap = amm_maps_overlap_locked(a, b);
	if (!overlap) {
		int64_t off = amm_pool_take_locked(size);
		pthread_mutex_unlock(&g_amm_pool_lock);
		if (off < 0) {
			printf("[ampr] AMM AllocatePaForPrt: no direct memory left in the AMM pool for %#llx bytes\n",
			       (unsigned long long)size);
			return SCE_EINVAL;
		}
		void *at = (void *)(uintptr_t)address;
		int r = sceKernelMapDirectMemory(&at, (size_t)size, protection, 0x10, off, 0);
		if (r != 0) {
			printf("[ampr] AMM AllocatePaForPrt: map of direct %#llx at %#llx (%#llx bytes, prot %#x) failed: %#x\n",
			       (unsigned long long)off, (unsigned long long)address, (unsigned long long)size,
			       (unsigned)protection, (unsigned)r);
			pthread_mutex_lock(&g_amm_pool_lock);
			amm_pool_give_locked(off, size);
			pthread_mutex_unlock(&g_amm_pool_lock);
			return r;
		}
		pthread_mutex_lock(&g_amm_pool_lock);
		if (amm_reserve((void **)&g_amm_maps, &g_amm_maps_cap, g_amm_maps_n, sizeof *g_amm_maps))
			g_amm_maps[g_amm_maps_n++] = (struct amm_pool_map){ address, size, off, type, protection };
		else
			printf("[ampr] AMM AllocatePaForPrt: out of host memory; %#llx at %#llx not tracked\n",
			       (unsigned long long)off, (unsigned long long)address);
		pthread_mutex_unlock(&g_amm_pool_lock);
		return 0;
	}

	/* Overlapping an already backed range: keep every backed page's physical memory and only
	 * allocate/map the unbacked gaps; backed subranges keep their data and get the requested
	 * type/protection. (title F does partial overlaps while streaming pages; unmapping the whole
	 * range would lose the old texture data and read as black.) */
	pthread_mutex_lock(&g_amm_pool_lock);
	int r = amm_back_preserving_locked(a, b, type, protection);
	pthread_mutex_unlock(&g_amm_pool_lock);
	return r;
}

int ariel_amm_unmap_to_prt(uint64_t address, uint64_t size)
{
	printf("[ampr] AMM UnmapToPrt [%#llx, +%#llx)\n", (unsigned long long)address, (unsigned long long)size);
	if (!address || !size || (address % AMM_PAGE) || (size % AMM_PAGE))
		return SCE_EINVAL;
	int r = sceKernelMunmap((void *)(uintptr_t)address, (size_t)size);
	if (r != 0)
		return r;
	/* Return the exact pool slices of every allocation the range covered (a subrange of one
	 * allocation, or several allocations at once: title F does both). */
	pthread_mutex_lock(&g_amm_pool_lock);
	amm_release_range_locked(address, address + size);
	pthread_mutex_unlock(&g_amm_pool_lock);
	/* The pages go back to unbacked PRT pages, not to an unmapped hole: without this the GPU
	 * page-faults on the next access (seen on the BC-250 at a 0x249d22e000 fetch). */
	r = ariel_direct_map_prt(address, size);
	if (r) {
		printf("[ampr] AMM UnmapToPrt: PRT mapping at %#llx (%#llx bytes) failed: %#x\n",
		       (unsigned long long)address, (unsigned long long)size, (unsigned)r);
		return r;
	}
	return 0;
}

int sceAmprAmmSubmitCommandBuffer(void *base, uint32_t offset, uint32_t priority)
{
	ARIEL_CALL("%p, %u, %u", base, offset, priority);
	if (priority > 2u)
		return SCE_EINVAL;
	if (!base)
		return SCE_EPERM;
	/* Queued and run asynchronously on AMM's own worker (the console's AMM unit is asynchronous):
	 * an AMM buffer waits on counters the APR workers write, while those APR buffers wait on
	 * counters the AMM buffer writes. Running it synchronously on the title's thread blocked the
	 * thread from submitting the APR work, so the wait timed out early and unmapped a buffer
	 * before its ReadFile, which then hit EFAULT. */
	if (ariel_apr_run_amm(base, offset, priority) != 0)
		return SCE_ENOMEM;
	return 0;
}

/* ======================================== the measures ======================================== */

static uint64_t measured(struct draft d)
{
	const uint32_t missing = AMPR_MUTATION == 1 && APR_OP(d.w[0]) == APR_OP_WAIT_ON_ADDRESS;
	return d.words ? (d.words - missing) * 4ull : MEASURE_INVALID;
}

static uint64_t measured_marker(const char *text, bool color)
{
	uint32_t records;
	const uint64_t words = marker_words(text, color, &records);
	return words ? words * 4 : MEASURE_INVALID;
}

/* both Nop measures count the head (lot5-ampr.md, A5: the recording of NopWithData does not) */
static uint64_t measured_nop(uint32_t dwords)
{
	return dwords && dwords <= APR_MAX_WORDS ? dwords * 4ull : MEASURE_INVALID;
}

uint64_t sceAmprMeasureCommandSizeWriteAddress_04_00(uint64_t address, uint64_t value, uint64_t at_start)
{
	ARIEL_CALL_HOT("%#llx, %#llx, %llu", (unsigned long long)address, (unsigned long long)value,
		       (unsigned long long)at_start);
	return measured(draft_write_address(address, value, false));
}

uint64_t sceAmprMeasureCommandSizeWriteAddressFromTimeCounter_04_00(uint64_t address, uint64_t at_start)
{
	ARIEL_CALL_HOT("%#llx, %llu", (unsigned long long)address, (unsigned long long)at_start);
	return measured(draft_time_counter(address, false));
}

uint64_t sceAmprMeasureCommandSizeWriteAddressFromCounter_04_00(uint64_t address, uint8_t counter, uint64_t at_start)
{
	ARIEL_CALL_HOT("%#llx, %u, %llu", (unsigned long long)address, counter, (unsigned long long)at_start);
	return measured(draft_from_counter(APR_OP_WRITE_ADDRESS_FROM_COUNTER, address, counter, false));
}

uint64_t sceAmprMeasureCommandSizeWriteAddressFromCounterPair_04_00(uint64_t address, uint8_t counter, uint64_t at_start)
{
	ARIEL_CALL_HOT("%#llx, %u, %llu", (unsigned long long)address, counter, (unsigned long long)at_start);
	return measured(draft_from_counter(APR_OP_WRITE_ADDRESS_FROM_COUNTER_PAIR, address, counter, false));
}

uint64_t sceAmprMeasureCommandSizeWriteCounter_04_00(uint8_t counter, uint8_t access, uint64_t value, uint8_t operation,
						     uint8_t at_start)
{
	ARIEL_CALL_HOT("%u, %u, %#llx, %u, %u", counter, access, (unsigned long long)value, operation, at_start);
	return measured(draft_write_counter(counter, access, value, operation, false));
}

uint64_t sceAmprMeasureCommandSizeWaitOnAddress_04_00(uint64_t address, uint64_t reference, uint8_t compare, uint8_t flush)
{
	ARIEL_CALL_HOT("%#llx, %#llx, %u, %u", (unsigned long long)address, (unsigned long long)reference, compare, flush);
	return measured(draft_wait_address(address, reference, compare, flush));
}

uint64_t sceAmprMeasureCommandSizeWaitOnCounter_04_00(uint8_t counter, uint8_t access, uint64_t reference, uint8_t compare,
						      uint8_t mask_op, uint64_t mask, uint8_t flush)
{
	ARIEL_CALL_HOT("%u, %u, %#llx, %u, %u, %#llx, %u", counter, access, (unsigned long long)reference, compare, mask_op,
		       (unsigned long long)mask, flush);
	return measured(draft_wait_counter(counter, access, reference, compare, mask_op, mask, flush));
}

uint64_t sceAmprMeasureCommandSizeNop(uint32_t dwords)
{
	ARIEL_CALL_HOT("%u", dwords);
	return measured_nop(dwords);
}

uint64_t sceAmprMeasureCommandSizeNopWithData(uint32_t dwords)
{
	ARIEL_CALL_HOT("%u", dwords);
	return measured_nop(dwords);
}

uint64_t sceAmprMeasureCommandSizeSetMarker(const char *text)
{
	ARIEL_CALL_HOT("%p", (const void *)text);
	return measured_marker(text, false);
}

uint64_t sceAmprMeasureCommandSizeSetMarkerWithColor(const char *text, uint32_t color)
{
	ARIEL_CALL_HOT("%p, %#x", (const void *)text, color);
	return measured_marker(text, true);
}

uint64_t sceAmprMeasureCommandSizePushMarker(const char *text)
{
	ARIEL_CALL_HOT("%p", (const void *)text);
	return measured_marker(text, false);
}

uint64_t sceAmprMeasureCommandSizePushMarkerWithColor(const char *text, uint32_t color)
{
	ARIEL_CALL_HOT("%p, %#x", (const void *)text, color);
	return measured_marker(text, true);
}

uint64_t sceAmprMeasureCommandSizePopMarker(void)
{
	ARIEL_CALL_HOT("");
	return measured(draft_bare(APR_OP_POP_MARKER));
}

uint64_t sceAmprMeasureCommandSizeReadFileGather(uint64_t size, uint64_t offset)
{
	ARIEL_CALL_HOT("%#llx, %#llx", (unsigned long long)size, (unsigned long long)offset);
	return measured(draft_gather(size, offset));
}

uint64_t sceAmprMeasureCommandSizeReadFileScatter(void *dst, uint64_t size)
{
	ARIEL_CALL_HOT("%p, %#llx", dst, (unsigned long long)size);
	return measured(draft_scatter(dst, size, false, 0));
}

uint64_t sceAmprMeasureCommandSizeReadFileGatherScatter(void *dst, uint64_t size, uint64_t offset)
{
	ARIEL_CALL_HOT("%p, %#llx, %#llx", dst, (unsigned long long)size, (unsigned long long)offset);
	return measured(draft_scatter(dst, size, true, offset));
}

uint64_t sceAmprMeasureCommandSizeResetGatherScatterState(void)
{
	ARIEL_CALL_HOT("");
	return measured(draft_bare(APR_OP_RESET_GATHER_SCATTER_STATE));
}

uint64_t sceAmprMeasureCommandSizeMapBegin(uint64_t address, uint64_t size, uint32_t type, uint32_t protection)
{
	ARIEL_CALL_HOT("%#llx, %#llx, %u, %#x", (unsigned long long)address, (unsigned long long)size, type, protection);
	return measured(draft_map(APR_OP_MAP_BEGIN, address, size, 0, protection));
}

uint64_t sceAmprMeasureCommandSizeMapDirectBegin(uint64_t address, uint64_t offset, uint64_t size, uint32_t type,
						 uint32_t protection)
{
	ARIEL_CALL_HOT("%#llx, %#llx, %#llx, %u, %#x", (unsigned long long)address, (unsigned long long)offset,
		       (unsigned long long)size, type, protection);
	return measured(draft_map(APR_OP_MAP_DIRECT_BEGIN, address, size, offset, protection));
}

uint64_t sceAmprMeasureCommandSizeMapEnd(void)
{
	ARIEL_CALL_HOT("");
	return measured(draft_bare(APR_OP_MAP_END));
}
