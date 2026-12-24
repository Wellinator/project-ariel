/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - submission ring with N frames in flight.
 *
 * The upload heap is split into N fixed slots, one per frame in flight. A frame
 * records its commands into the first half of its slot and sub-allocates CPU
 * data (constants, small uploads) from the second half. Each slot owns a
 * user-space fence word in the readback heap.
 *
 *   ariel_ring_begin()  - picks the next slot and, if the GPU has not finished
 *                         the frame that last used it, waits on that slot's
 *                         fence. Only then may the CPU overwrite the slot.
 *                         Starts the IB with ACQUIRE_MEM so the GPU does not
 *                         read stale L2 copies of the CPU's new data.
 *   ariel_ring_submit() - appends the slot's fence signal (RELEASE_MEM with
 *                         L2 write-back) and submits.
 *
 * With N >= 2 the CPU records frame k+1 while the GPU runs frame k: the GPU
 * never waits for the CPU, and the CPU waits only when it gets N frames ahead.
 * No kernel memory calls, no kernel fence waits in the steady state.
 */
#ifndef ARIEL_RING_H
#define ARIEL_RING_H

#include <stdbool.h>
#include <stdint.h>
#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/heap.h"

#define ARIEL_RING_MAX          4
#define ARIEL_RING_FENCE_STRIDE 64      /* one cache line per fence word */

struct ariel_ring {
	struct ariel_device *dev;
	amdgpu_bo_list_handle list;     /* NULL with always-valid heaps */
	unsigned nframes;
	uint64_t slot_bytes;
	struct ariel_alloc slot[ARIEL_RING_MAX];
	uint32_t pending[ARIEL_RING_MAX];   /* fence value the slot waits for (0 = free) */
	uint64_t kseq[ARIEL_RING_MAX];      /* kernel fence seq of that submit (hang diagnosis) */
	struct ariel_alloc fences;          /* readback heap: one word per slot */
	uint32_t counter;                   /* last fence value handed out */
	uint64_t frame;                     /* frames begun */
	bool unsafe;                        /* test only: never wait (shows the race) */
	/* statistics */
	uint64_t waits, wait_ns;
};

struct ariel_frame {
	unsigned slot;
	uint32_t value;                 /* fence value this frame will signal */
	struct ariel_cmdbuf cb;         /* commands: first half of the slot */
	struct ariel_alloc scratch;     /* CPU data: second half of the slot */
	uint64_t scratch_head;
};

/* Carves 'nframes' slots of 'slot_bytes' from 'upload' and the fence words from
 * 'readback'. 0 on success. */
int  ariel_ring_init(struct ariel_ring *r, struct ariel_device *d, struct ariel_heap *upload,
		     struct ariel_heap *readback, unsigned nframes, uint64_t slot_bytes,
		     amdgpu_bo_list_handle list);
/* 0 = ready to record; 2 = the slot's previous frame did not finish in time (hang). */
int  ariel_ring_begin(struct ariel_ring *r, struct ariel_frame *f, uint64_t timeout_ns);
/* Frame-local sub-allocation from the slot's scratch half. */
bool ariel_frame_alloc(struct ariel_frame *f, uint64_t size, uint64_t align, struct ariel_alloc *out);
/* 0 on success; <0 on overflow or submit error. */
int  ariel_ring_submit(struct ariel_ring *r, struct ariel_frame *f);
/* Waits until this submitted frame's fence is reached (all its GPU writes are in
 * memory). Use before presenting what the frame rendered. 0 = done, 2 = timeout.
 * The wait is counted in waits/wait_ns. */
int  ariel_ring_wait_frame(struct ariel_ring *r, const struct ariel_frame *f, uint64_t timeout_ns);
/* Non-blocking: has this submitted frame's fence been reached? */
bool ariel_ring_frame_done(struct ariel_ring *r, const struct ariel_frame *f);
/* Waits for every frame in flight. 0 = all done, 2 = timeout. */
int  ariel_ring_drain(struct ariel_ring *r, uint64_t timeout_ns);

#endif /* ARIEL_RING_H */
