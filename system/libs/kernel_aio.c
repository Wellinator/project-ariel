// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel AIO: the seven calls title C imports, written from
 * research/clean-room/kernel_equeue_aio.md, 3.2 (layouts, states, answers and their sources there).
 *
 * The model (research/libkernel-spec/batch2.md's design, restated in the spec): a submit performs
 * its requests at once, on the caller's thread, each as a positioned read or write through the file
 * layer (sceKernelPread / sceKernelPwrite, kernel_file.c), so a batch is completed (state 3) before
 * the submit returns. One id names the whole batch; poll and wait answer its state, with the
 * "reported" bit 0x10000 from its second report on; delete frees the id. Ids are never reused.
 *
 * Every call answers 0 or 0x80020000 | the FreeBSD errno and does not set the title's errno.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "process.h"

#define SCE_ESRCH       ((int)0x80020003u)
#define SCE_EIO         ((int)0x80020005u)
#define SCE_EBADF       ((int)0x80020009u)
#define SCE_EFAULT      ((int)0x8002000Eu)
#define SCE_EISDIR      ((int)0x80020015u)
#define SCE_EINVAL      ((int)0x80020016u)
#define SCE_ENOMEM      ((int)0x8002000Cu)

int64_t sceKernelPread(int d, void *buf, size_t n, int64_t off);
int64_t sceKernelPwrite(int d, const void *buf, size_t n, int64_t off);

struct aio_result { int64_t ret; uint32_t state; uint32_t pad; };
struct aio_rw_request {
	int64_t offset;
	size_t nbyte;
	void *buf;
	struct aio_result *result;
	int32_t fd;
	int32_t pad;
};
_Static_assert(sizeof(struct aio_result) == 16, "KernelAioResult");
_Static_assert(sizeof(struct aio_rw_request) == 0x28, "KernelAioRwRequest");
struct aio_sched_param {
	int32_t window, delayed_limit;
	uint32_t enable_split, split_size, split_chunk_size;
};
_Static_assert(sizeof(struct aio_sched_param) == 20, "KernelAioSchedulingParam");

/* the states a title reads (spec 3.2, "States"): 3 completed; the bit 0x10000 once reported before */
#define AIO_STATE_DONE          3
#define AIO_STATE_SEEN_BIT      0x10000u
/* live ids at once: 512 (shadPS4's ORBIS_KERNEL_AIO_MAX_QUEUES; no console source; spec section 4,
 * item 7); a submit past it is a named stop */
#define AIO_LIVE_IDS            512
/* requests in one submit and ids in one poll: 1..128; priority 1..3 (AnyPS5, rank 6; spec 4, item 9) */
#define AIO_BATCH_MAX           128
#define AIO_PRIO_MIN            1
#define AIO_PRIO_MAX            3

/* the live ids: a fixed table (no allocation on the per-frame path), a free slot has id 0. Shared
 * by every title thread; the requests themselves run outside the lock */
struct aio_batch {
	int32_t id;
	bool reported;
};
static pthread_mutex_t g_aio_lk = PTHREAD_MUTEX_INITIALIZER;
static struct aio_batch g_aio_live[AIO_LIVE_IDS];
static int g_aio_live_n;
static int64_t g_aio_id_next = 1;       /* ids from 1, one more per batch */

/* under g_aio_lk */
static struct aio_batch *aio_lookup(int32_t id)
{
	if (id <= 0)
		return NULL;
	for (int i = 0; i < AIO_LIVE_IDS; i++)
		if (g_aio_live[i].id == id)
			return &g_aio_live[i];
	return NULL;
}

/* under g_aio_lk: the state poll and wait answer, then the batch counts as reported; an id with no
 * live batch gets ESRCH */
static int32_t aio_report(int32_t id)
{
	struct aio_batch *b = aio_lookup(id);
	if (!b)
		return SCE_ESRCH;
	int32_t state = (int32_t)(AIO_STATE_DONE | (b->reported ? AIO_STATE_SEEN_BIT : 0u));
	b->reported = true;
	return state;
}

int sceKernelAioInitializeImpl(void *param, int size)
{
	ARIEL_CALL("%p, %d", param, size);
	return 0;                       /* changes nothing (AnyPS5, rank 6; spec 3.2) */
}

/* three scheduling records, the first two with splitting, the third without (AnyPS5, rank 6; spec
 * section 4, item 9). Nothing in Ariel reads them */
void sceKernelAioInitializeParam(struct aio_sched_param *param)
{
	ARIEL_CALL("%p", (void *)param);
	if (!param) {                   /* the console's answer is unknown: Ariel writes nothing */
		printf("[warn] sceKernelAioInitializeParam: a null parameter; nothing written\n");
		return;
	}
	const struct aio_sched_param split = { 32, 32, 1, 0x100000, 0x100000 };
	const struct aio_sched_param whole = { 32, 32, 0, 0, 0 };
	param[0] = split;
	param[1] = split;
	param[2] = whole;
}

static int aio_submit(const char *fn, struct aio_rw_request *req, int size, int prio, int32_t *id,
		      bool writing)
{
	if (!req || !id)
		return SCE_EFAULT;
	if (size < 1 || size > AIO_BATCH_MAX || prio < AIO_PRIO_MIN || prio > AIO_PRIO_MAX)
		return SCE_EINVAL;
	for (int i = 0; i < size; i++)
		if (!req[i].result)
			return SCE_EFAULT;      /* before any request runs */

	pthread_mutex_lock(&g_aio_lk);
	const char *full = g_aio_live_n == AIO_LIVE_IDS ? "all 512 request ids are live"
			 : g_aio_id_next > INT32_MAX ? "the request id counter passed INT32_MAX" : NULL;
	if (full) {
		pthread_mutex_unlock(&g_aio_lk);
		char why[200];
		snprintf(why, sizeof why, "%s: %s; the console's answer is unknown "
			 "(research/clean-room/kernel_equeue_aio.md, section 4, item 7)\n", fn, full);
		ariel_stop(why);
		return SCE_EINVAL;              /* not reached: ariel_stop ends the run */
	}
	struct aio_batch *slot = NULL;  /* one is free: fewer than 512 are live */
	for (int i = 0; i < AIO_LIVE_IDS && !slot; i++)
		if (!g_aio_live[i].id)
			slot = &g_aio_live[i];
	int32_t batch = (int32_t)g_aio_id_next++;
	*slot = (struct aio_batch){ batch, false };
	g_aio_live_n++;
	pthread_mutex_unlock(&g_aio_lk);

	/* each request in array order; a failing one does not stop the others nor change the answer.
	 * Its code is the file layer's own, already 0x80020000 | FreeBSD errno sign-extended (spec
	 * section 4, item 8; as FreeBSD's aio_return reports the I/O's own error) */
	for (int i = 0; i < size; i++) {
		struct aio_rw_request *r = &req[i];
		r->result->ret = writing ? sceKernelPwrite(r->fd, r->buf, r->nbyte, r->offset)
					 : sceKernelPread(r->fd, r->buf, r->nbyte, r->offset);
		r->result->state = AIO_STATE_DONE;
	}
	*id = batch;                    /* after every result is written */
	return 0;
}

int sceKernelAioSubmitReadCommands(struct aio_rw_request *req, int size, int prio, int32_t *id)
{
	ARIEL_CALL_HOT("%p, %d, %d, %p", (void *)req, size, prio, (void *)id);
	return aio_submit("sceKernelAioSubmitReadCommands", req, size, prio, id, false);
}

int sceKernelAioSubmitWriteCommands(struct aio_rw_request *req, int size, int prio, int32_t *id)
{
	ARIEL_CALL_HOT("%p, %d, %d, %p", (void *)req, size, prio, (void *)id);
	return aio_submit("sceKernelAioSubmitWriteCommands", req, size, prio, id, true);
}

int sceKernelAioPollRequests(const int32_t *ids, int num, int32_t *states)
{
	ARIEL_CALL_HOT("%p, %d, %p", (const void *)ids, num, (void *)states);
	if (!ids || !states)
		return SCE_EFAULT;
	if (num < 1 || num > AIO_BATCH_MAX)
		return SCE_EINVAL;
	pthread_mutex_lock(&g_aio_lk);
	for (int i = 0; i < num; i++)
		states[i] = aio_report(ids[i]);
	pthread_mutex_unlock(&g_aio_lk);
	return 0;
}

/* nothing is ever in progress in this model, so the wait answers at once; usec is neither read as
 * a timeout nor written (spec 3.2) */
int sceKernelAioWaitRequest(int32_t id, int32_t *state, uint32_t *usec)
{
	ARIEL_CALL_HOT("%d, %p, %p", id, (void *)state, (void *)usec);
	if (!state)
		return SCE_EFAULT;
	pthread_mutex_lock(&g_aio_lk);
	*state = aio_report(id);
	pthread_mutex_unlock(&g_aio_lk);
	return 0;
}

int sceKernelAioDeleteRequest(int32_t id, int32_t *ret)
{
	ARIEL_CALL_HOT("%d, %p", id, (void *)ret);
	if (!ret)
		return SCE_EFAULT;
	pthread_mutex_lock(&g_aio_lk);
	struct aio_batch *b = aio_lookup(id);
	if (b) {
		*b = (struct aio_batch){ 0, false };
		g_aio_live_n--;
	}
	pthread_mutex_unlock(&g_aio_lk);
	*ret = b ? 0 : SCE_ESRCH;
	return 0;
}
