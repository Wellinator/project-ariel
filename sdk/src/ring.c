// SPDX-License-Identifier: MIT
/* Project Ariel SDK - submission ring. See ariel/ring.h. */
#include <stdio.h>
#include <string.h>

#include "ariel/ring.h"

#define ALIGN_UP(x, a) (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))

static volatile uint32_t *fence_word(struct ariel_ring *r, unsigned slot)
{
	return (volatile uint32_t *)((uint8_t *)r->fences.cpu + slot * ARIEL_RING_FENCE_STRIDE);
}

/* Fence values only grow (with wrap-around): "reached" if have - want >= 0. */
static bool reached(uint32_t have, uint32_t want)
{
	return (int32_t)(have - want) >= 0;
}

static int wait_value(struct ariel_ring *r, unsigned slot, uint32_t want, uint64_t timeout_ns)
{
	volatile uint32_t *w = fence_word(r, slot);
	if (reached(*w, want))
		return 0;
	uint64_t t0 = ariel_now_ns();
	while (!reached(*w, want)) {
		if (ariel_now_ns() - t0 > timeout_ns) {
			int k = ariel_wait_gfx(r->dev, r->kseq[slot], 0);
			fprintf(stderr, "[ERROR] ring slot %u: fence %u not reached (have %u) after %.0f ms; "
				"kernel fence %s\n", slot, want, *w, timeout_ns / 1e6,
				k == 0 ? "signaled (user fence write lost?)" : "pending (GPU hang?)");
			return 2;
		}
		__builtin_ia32_pause();
	}
	r->waits++;
	r->wait_ns += ariel_now_ns() - t0;
	return 0;
}

static int wait_slot(struct ariel_ring *r, unsigned slot, uint64_t timeout_ns)
{
	uint32_t want = r->pending[slot];
	if (!want || r->unsafe)
		return 0;
	return wait_value(r, slot, want, timeout_ns);
}

int ariel_ring_wait_frame(struct ariel_ring *r, const struct ariel_frame *f, uint64_t timeout_ns)
{
	return wait_value(r, f->slot, f->value, timeout_ns);
}

bool ariel_ring_frame_done(struct ariel_ring *r, const struct ariel_frame *f)
{
	return reached(*fence_word(r, f->slot), f->value);
}

int ariel_ring_init(struct ariel_ring *r, struct ariel_device *d, struct ariel_heap *upload,
		    struct ariel_heap *readback, unsigned nframes, uint64_t slot_bytes,
		    amdgpu_bo_list_handle list)
{
	memset(r, 0, sizeof *r);
	if (!nframes || nframes > ARIEL_RING_MAX) {
		fprintf(stderr, "[error] ring: nframes must be 1..%d\n", ARIEL_RING_MAX);
		return -1;
	}
	r->dev = d;
	r->list = list;
	r->nframes = nframes;
	r->slot_bytes = ALIGN_UP(slot_bytes, 4096);
	for (unsigned i = 0; i < nframes; i++)
		if (!ariel_heap_alloc(upload, r->slot_bytes, 4096, &r->slot[i])) {
			fprintf(stderr, "[error] ring: upload heap too small for %u x %llu bytes\n",
				nframes, (unsigned long long)r->slot_bytes);
			return -1;
		}
	if (!ariel_heap_alloc(readback, (uint64_t)nframes * ARIEL_RING_FENCE_STRIDE,
			      ARIEL_RING_FENCE_STRIDE, &r->fences)) {
		fprintf(stderr, "[error] ring: readback heap too small for the fences\n");
		return -1;
	}
	memset(r->fences.cpu, 0, r->fences.size);
	return 0;
}

int ariel_ring_begin(struct ariel_ring *r, struct ariel_frame *f, uint64_t timeout_ns)
{
	unsigned slot = (unsigned)(r->frame % r->nframes);
	int w = wait_slot(r, slot, timeout_ns);
	if (w)
		return w;
	r->frame++;
	memset(f, 0, sizeof *f);
	f->slot = slot;
	f->value = ++r->counter ? r->counter : ++r->counter;   /* never 0 (0 means "free") */

	struct ariel_alloc cmd = r->slot[slot], scr = r->slot[slot];
	cmd.size = r->slot_bytes / 2;
	scr.offset += cmd.size;
	scr.va += cmd.size;
	scr.cpu = (uint8_t *)scr.cpu + cmd.size;
	scr.size = r->slot_bytes - cmd.size;
	f->scratch = scr;
	ariel_cmd_begin(&f->cb, &cmd);
	/* CPU wrote new data into this slot: make sure the GPU does not use stale L2 lines. */
	ariel_cmd_acquire_mem_all(&f->cb, ARIEL_GCR_ACQUIRE_ALL);
	return 0;
}

bool ariel_frame_alloc(struct ariel_frame *f, uint64_t size, uint64_t align, struct ariel_alloc *out)
{
	if (!size || !align || (align & (align - 1)))
		return false;
	uint64_t off = ALIGN_UP(f->scratch_head, align);
	/* off < head: the align-up wrapped; then size against what is left, so off + size cannot wrap */
	if (off < f->scratch_head || off > f->scratch.size || size > f->scratch.size - off)
		return false;
	f->scratch_head = off + size;
	out->offset = f->scratch.offset + off;
	out->size = size;
	out->va = f->scratch.va + off;
	out->cpu = (uint8_t *)f->scratch.cpu + off;
	return true;
}

int ariel_ring_submit(struct ariel_ring *r, struct ariel_frame *f)
{
	uint64_t fence_va = r->fences.va + f->slot * ARIEL_RING_FENCE_STRIDE;
	/* sdk/PROPOSAL-htile.md 5A: the DB's HTILE cache flushed before the frame's end-of-pipe
	 * event, in every frame (RADV ends a command buffer that used HTILE with this event; on GFX10
	 * it is an EVENT_WRITE of its own, radv_cs.c) */
	ariel_cmd_event_write(&f->cb, ARIEL_EVENT_FLUSH_AND_INV_DB_META);
	ariel_cmd_signal(&f->cb, fence_va, f->value);
	int ndw = ariel_cmd_end(&f->cb, r->dev->ib_pad_dw);
	if (ndw < 0) {
		fprintf(stderr, "[error] ring: frame command buffer overflow (slot %u)\n", f->slot);
		return -1;
	}
	uint64_t seq;
	int s = ariel_submit_gfx(r->dev, f->cb.va, (unsigned)ndw, r->list, &seq);
	if (s)
		return s;
	r->pending[f->slot] = f->value;
	r->kseq[f->slot] = seq;
	return 0;
}

int ariel_ring_drain(struct ariel_ring *r, uint64_t timeout_ns)
{
	bool unsafe = r->unsafe;
	r->unsafe = false;               /* draining always waits */
	int rc = 0;
	for (unsigned i = 0; i < r->nframes && !rc; i++)
		rc = wait_slot(r, i, timeout_ns);
	r->unsafe = unsafe;
	return rc;
}
