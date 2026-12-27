// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAcm: the PS5's batch interface to its audio processor. Six functions:
 * contexts (create, destroy), two job builders (the panner, the convolution reverb with shared
 * input), the batch start and the wait. Titles D and E import them (research/libSceAcm-spec.md).
 *
 * Ariel's own code, written from the facts recorded in research/libSceAcm-spec.md (its tables of
 * checks, codes, job words and descriptor fields), not from any other implementation.
 *
 * The model (spec, "The model"): a title reserves a buffer, the builders append job words to it,
 * the title starts the batch and waits for it, and the console's audio processor does the work.
 * What a job computes is in no source. BC-250: the builders write their words exactly (as the
 * AnyPS5 model does), and a batch is accepted and reported as done whether or not it holds jobs;
 * nothing computes audio (the BC-250 has no audio processor), so a title's audio-processor effects
 * stay silent instead of stopping the run.
 */
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "process.h"

/* the codes (spec: each function's checks) */
#define ACM_E_CONTEXT ((int)0x81940002)
#define ACM_E_POINTER ((int)0x81940006)
#define ACM_E_FULL    ((int)0x81940009)
#define ACM_E_ALIGN   ((int)0x8194000A)

/* the batch buffer as the title describes it to a builder and to the start (spec, sceAcm_Panner:
 * "{ void *buffer; u64 offset; u64 size; }"): job words grow from offset, descriptors are taken
 * off the end of size */
struct acm_batch_info {
	void *buffer;
	uint64_t offset;
	uint64_t size;
};
/* the start's error record: 32 bytes (spec, sceAcmBatchStartBuffers) */
struct acm_batch_error {
	uint8_t bytes[32];
};
_Static_assert(sizeof(struct acm_batch_info) == 24, "batch info: 24 bytes");
_Static_assert(sizeof(struct acm_batch_error) == 32, "batch error: 32 bytes");

static inline int off_by(const void *p, uintptr_t bytes) { return ((uintptr_t)p & (bytes - 1)) != 0; }
static inline void store64(uint8_t *at, uint64_t v) { memcpy(at, &v, 8); }
static inline void store32(uint8_t *at, uint32_t v) { memcpy(at, &v, 4); }
static inline uint64_t load64(const uint8_t *at) { uint64_t v; memcpy(&v, at, 8); return v; }
static inline uint32_t load32(const uint8_t *at) { uint32_t v; memcpy(&v, at, 4); return v; }
/* room for n more bytes of words: offset <= size and size - offset >= n (spec, the room rule;
 * an offset past the size has no room) */
static inline int has_room(const struct acm_batch_info *b, uint64_t n)
{
	return b->offset <= b->size && b->size - b->offset >= n;
}

#define ACM_LIVE_CONTEXTS 256    /* Ariel's table; the console's limit is not known (spec) */

static pthread_mutex_t acm_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t acm_live[ACM_LIVE_CONTEXTS];    /* live context numbers; 0 = a free slot */
static uint32_t acm_last_context;               /* numbers are handed out from 1 and never reused */
static uint32_t acm_last_batch;                 /* batch numbers likewise */
/* permissive notes (BC-250): each kind is printed a few times, never stops the run */
static unsigned acm_noted_jobs, acm_noted_odd, acm_noted_wait;

/* BC-250 diagnostics: every ACM batch is classified, each new job-word signature is printed once
 * with its first words, and totals are printed every 512 batches. FFT batches execute above; the
 * other job families are counted and logged so their arithmetic can be implemented. */
static pthread_mutex_t acm_diag_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned acm_batch_total, acm_fft_batches, acm_fft_jobs, acm_pan_batches, acm_rev_batches,
	acm_other_batches;
struct acm_sig_seen { uint64_t w0, w1; unsigned count; };
static struct acm_sig_seen acm_sigs[32];
static unsigned acm_nsigs;

/* the slot of a live context, or -1; 0 is never a context */
static int live_slot(uint32_t context)
{
	if (context == 0)
		return -1;
	for (int s = 0; s < ACM_LIVE_CONTEXTS; s++)
		if (acm_live[s] == context)
			return s;
	return -1;
}

/* sceAcmContextCreate(u32 *context): a null pointer answers 0x81940006; otherwise a number that
 * is not 0 is written and 0 answered. Title D creates one and reads no result; title E's FMOD
 * creates one when its convolution reverb DSP is first registered. */
int sceAcmContextCreate(uint32_t *context)
{
	ARIEL_CALL("%p", (void *)context);
	if (context == NULL)
		return ACM_E_POINTER;
	pthread_mutex_lock(&acm_lock);
	int free_slot = -1;
	for (int s = ACM_LIVE_CONTEXTS - 1; s >= 0; s--)
		if (acm_live[s] == 0)
			free_slot = s;
	if (free_slot < 0) {
		pthread_mutex_unlock(&acm_lock);
		if (acm_noted_odd++ < 4)
			printf("[acm] sceAcmContextCreate: %d contexts are live, Ariel's table is full\n", ACM_LIVE_CONTEXTS);
		return ACM_E_FULL;
	}
	if (acm_last_context == UINT32_MAX) {
		pthread_mutex_unlock(&acm_lock);
		return ACM_E_FULL;
	}
	uint32_t number = ++acm_last_context;
	acm_live[free_slot] = number;
	pthread_mutex_unlock(&acm_lock);
	*context = number;
	printf("[acm] context %u\n", number);
	return 0;
}

/* sceAcmContextDestroy(u32 context): 0 or a number that is not live answers 0x81940002; otherwise
 * the context is removed and 0 answered. Its slot is free again (a create afterwards succeeds,
 * with a new number). No batch of Ariel's is ever running (each is finished when its start
 * returns), so there is nothing to wait for or cancel. Title E's FMOD destroys its context when
 * the last registration of its convolution reverb DSP goes away and keeps it on an error. */
int sceAcmContextDestroy(uint32_t context)
{
	ARIEL_CALL("%u", context);
	pthread_mutex_lock(&acm_lock);
	int s = live_slot(context);
	if (s >= 0)
		acm_live[s] = 0;
	pthread_mutex_unlock(&acm_lock);
	if (s < 0)
		return ACM_E_CONTEXT;
	printf("[acm] context %u destroyed\n", context);
	return 0;
}

/* ------------------------------------------------------------------------------------------ */
/* The panner job (spec, sceAcm_Panner)                                                         */

#define PAN_SOURCES_MAX     65535
#define PAN_SOURCE_MODE_MAX 2
#define PAN_OUTPUT_MODE_MAX 1
#define PAN_CHANNELS_MAX    36
#define PAN_SELECTOR_MAX    1           /* a parameter record's first u32 */
#define PAN_SOURCES_IN_WORD 255         /* word 0 carries min(sources, 255) */
#define PAN_ALIGN           128

/* the job: four u64 at buffer + offset */
#define PAN_WORDS_BYTES     32
#define PAN_WORD0_KIND      0x300ull
#define PAN_WORD1           0x008000000000000Dull
#define PAN_WORD3           10ull
/* its 128-byte descriptor at buffer + size - 128, field by field */
#define PAN_DESC_BYTES      128
#define PAN_D_SOURCES       0           /* u64 */
#define PAN_D_INPUTS        8
#define PAN_D_OUTPUTS       16
#define PAN_D_SOURCE_LIST   24
#define PAN_D_SOURCE_MODE   32          /* u32 */
#define PAN_D_OUTPUT_MODE   36          /* u32 */
#define PAN_D_CHANNELS      40          /* u64 */
#define PAN_D_PARAMETERS    48
#define PAN_D_MATRICES      56
#define PAN_D_ZERO          64          /* to 127: 0 */
/* the staged room checks: bytes left that each stage needs */
#define PAN_ROOM_FIRST_WORD 8
#define PAN_ROOM_DESCRIPTOR 152
#define PAN_ROOM_WHOLE      160

static uint64_t panner_word0(uint32_t channels, uint32_t sources, uint32_t source_mode, uint32_t output_mode)
{
	uint64_t in_word = sources < PAN_SOURCES_IN_WORD ? sources : PAN_SOURCES_IN_WORD;
	return (uint64_t)channels << 24 | in_word << 16 | 1ull << (32 + source_mode) | 1ull << (35 + output_mode) |
	       PAN_WORD0_KIND;
}

/* the first check that refuses the arguments, as a code; 0 when all pass (spec, checks 1 and 2) */
static int panner_refusal(const struct acm_batch_info *info, uint32_t sources, const void *const *source,
			  uint32_t source_mode, uint32_t output_mode, uint32_t channels, const void *const *parameters,
			  const void *const *matrices, const void *const *inputs, void *const *outputs)
{
	/* 1: pointers and ranges, 0x81940006 */
	if (info == NULL || sources == 0 || sources > PAN_SOURCES_MAX || source_mode > PAN_SOURCE_MODE_MAX ||
	    output_mode > PAN_OUTPUT_MODE_MAX || channels == 0 || channels > PAN_CHANNELS_MAX)
		return ACM_E_POINTER;
	if (source == NULL || parameters == NULL || matrices == NULL || outputs == NULL)
		return ACM_E_POINTER;
	for (uint32_t s = 0; s < sources; s++) {
		if (source[s] == NULL || parameters[s] == NULL || matrices[s] == NULL)
			return ACM_E_POINTER;
		if (load32(parameters[s]) > PAN_SELECTOR_MAX)
			return ACM_E_POINTER;
	}
	for (uint32_t c = 0; c < channels; c++)
		if (outputs[c] == NULL)
			return ACM_E_POINTER;
	/* 2: 128-byte alignment, 0x8194000A: the five lists, then every element looked at (the
	 * inputs' over the first `channels`, where a null element is allowed) */
	int off = off_by(source, PAN_ALIGN) || off_by(parameters, PAN_ALIGN) || off_by(matrices, PAN_ALIGN) ||
		  off_by(outputs, PAN_ALIGN) || off_by(inputs, PAN_ALIGN);
	for (uint32_t s = 0; !off && s < sources; s++)
		off = off_by(source[s], PAN_ALIGN) || off_by(parameters[s], PAN_ALIGN) || off_by(matrices[s], PAN_ALIGN);
	for (uint32_t c = 0; !off && c < channels; c++)
		off = off_by(outputs[c], PAN_ALIGN) || (inputs != NULL && off_by(inputs[c], PAN_ALIGN));
	if (off)
		return ACM_E_ALIGN;
	return 0;
}

/*
 * sceAcm_Panner(info, sources, *source[], source mode, output mode, channels, *parameters[],
 * *matrices[], *inputs[], *outputs[]): appends one panner job. Title D calls it per 256-sample
 * block with source mode 0, output mode 0 and no inputs, over a 0x400-byte buffer.
 *
 * The room is checked in three stages, and what a stage wrote stays when a later stage refuses
 * (spec, check 3). A buffer under 128 bytes always has under 152 bytes left, so the spec's
 * "size < 128" refusal is the second stage's and needs no test of its own.
 */
int sceAcm_Panner(struct acm_batch_info *info, uint32_t sources, const void *const *source, uint32_t source_mode,
		  uint32_t output_mode, uint32_t channels, const void *const *parameters, const void *const *matrices,
		  const void *const *inputs, void *const *outputs)
{
	ARIEL_CALL_HOT("%p, %u, %p, %u, %u, %u, %p, %p, %p, %p", (void *)info, sources, (void *)source, source_mode,
		       output_mode, channels, (void *)parameters, (void *)matrices, (void *)inputs, (void *)outputs);
	int refused = panner_refusal(info, sources, source, source_mode, output_mode, channels, parameters, matrices,
				     inputs, outputs);
	if (refused)
		return refused;

	if (!has_room(info, PAN_ROOM_FIRST_WORD))
		return ACM_E_FULL;
	if (info->buffer == NULL)
		return ACM_E_POINTER;
	uint8_t *words = (uint8_t *)info->buffer + info->offset;
	store64(words, panner_word0(channels, sources, source_mode, output_mode));
	if (!has_room(info, PAN_ROOM_DESCRIPTOR))
		return ACM_E_FULL;

	uint8_t *desc = (uint8_t *)info->buffer + info->size - PAN_DESC_BYTES;
	store64(desc + PAN_D_SOURCES, sources);
	store64(desc + PAN_D_INPUTS, (uint64_t)(uintptr_t)inputs);
	store64(desc + PAN_D_OUTPUTS, (uint64_t)(uintptr_t)outputs);
	store64(desc + PAN_D_SOURCE_LIST, (uint64_t)(uintptr_t)source);
	store32(desc + PAN_D_SOURCE_MODE, source_mode);
	store32(desc + PAN_D_OUTPUT_MODE, output_mode);
	store64(desc + PAN_D_CHANNELS, channels);
	store64(desc + PAN_D_PARAMETERS, (uint64_t)(uintptr_t)parameters);
	store64(desc + PAN_D_MATRICES, (uint64_t)(uintptr_t)matrices);
	memset(desc + PAN_D_ZERO, 0, PAN_DESC_BYTES - PAN_D_ZERO);
	store64(words + 8, PAN_WORD1);
	store64(words + 16, (uint64_t)(uintptr_t)desc);
	if (!has_room(info, PAN_ROOM_WHOLE))
		return ACM_E_FULL;

	store64(words + 24, PAN_WORD3);
	info->offset += PAN_WORDS_BYTES;
	info->size -= PAN_DESC_BYTES;
	return 0;
}

/* ------------------------------------------------------------------------------------------ */
/* The convolution reverb with shared input (spec, sceAcm_ConvReverb_SharedInput)               */

/* the title's records, as the spec lays them out */
struct acm_ring {
	void *samples;
	const void *block_metadata;
};
struct acm_reverb_input {
	uint32_t block_size, block_count, channel_count, sample_format, current_block, available_blocks;
	struct acm_ring *const *history;        /* per channel */
	const void *const *input_channels;      /* per channel */
	uint32_t pending_blocks;                /* not read by the builder */
};
struct acm_reverb_filter {
	uint32_t block_size, block_count, channel_count, sample_format;
	const void *block_metadata;
	struct acm_ring *const *channels;       /* per filter channel */
};
struct acm_reverb_output {
	uint32_t block_size, channel_count;
	void *const *workspace;                 /* +8: per output channel, tail/state buffer */
	void *const *samples;                   /* +16: per output channel, output block */
	float gain, previous_gain;              /* not read by the builder */
	void *const *previous_samples;          /* not read by the builder */
};
_Static_assert(sizeof(struct acm_ring) == 16, "ring: 16 bytes");
_Static_assert(offsetof(struct acm_reverb_input, history) == 24, "input: history at 24");
_Static_assert(offsetof(struct acm_reverb_input, input_channels) == 32, "input: channel list at 32");
_Static_assert(offsetof(struct acm_reverb_input, pending_blocks) == 40, "input: pending at 40");
_Static_assert(offsetof(struct acm_reverb_filter, block_metadata) == 16, "filter: metadata at 16");
_Static_assert(offsetof(struct acm_reverb_filter, channels) == 24, "filter: channels at 24");
_Static_assert(sizeof(struct acm_reverb_filter) == 32, "filter: 32 bytes");
_Static_assert(offsetof(struct acm_reverb_output, workspace) == 8, "output: workspace at 8");
_Static_assert(offsetof(struct acm_reverb_output, samples) == 16, "output: samples at 16");
_Static_assert(offsetof(struct acm_reverb_output, gain) == 24, "output: gain at 24");
_Static_assert(offsetof(struct acm_reverb_output, previous_samples) == 32, "output: previous samples at 32");

#define RV_MODE            1            /* the only mode accepted */
#define RV_CHANNELS_MAX    256
#define RV_FORMAT_MAX      1            /* 0: 8 bytes a slot sample, else 4 */
#define RV_ALIGN           128
#define RV_META_ALIGN      4
#define RV_ENTRIES_PER_JOB 8
#define RV_FILTERS_IN_HEADER 15         /* the header carries min(n - 1, 15) */
#define RV_LENGTH_IN_HEADER  7          /* and min(smallest block count, 7) */

/* the FFT input stage (spec, point 5): two words, then seven per transform */
#define FFT_HEAD_BYTES      16
#define FFT_IN_RECORD       40          /* the transform's first five words */
#define FFT_OUT_RECORD      16          /* its last two */
#define FFT_WORD_INPUT_KIND 0x00Aull

/* a reverb job (spec, "A job"): five words, a 0x280-byte descriptor off the end */
#define RVJ_WORDS_BYTES     40
#define RVJ_DESC_BYTES      0x280
#define RVJ_WORD0           0x028000000000000Dull
#define RVJ_WORD2_META      0x1000Aull  /* 1024-sample blocks or metadata */
#define RVJ_WORD2_PLAIN     0x1030Aull
#define RVJ_WORD3           0x10Aull
#define RVJ_WORD4           0x20Aull
#define RV_HEADER_BYTES     8
/* the descriptor's fields: per slot s (0 = the input's ring, 1-8 = the entries), per entry p */
#define RVD_SAMPLES(s)      (0x000 + 8 * (s))   /* u64 */
#define RVD_LENGTH(s)       (0x048 + 4 * (s))   /* u32, in blocks */
#define RVD_RING_META(s)    (0x080 + 8 * (s))   /* u64 */
#define RVD_START(s)        (0x0C8 + 4 * (s))   /* u32, bytes */
#define RVD_FILTER_META(s)  (0x100 + 8 * (s))   /* u64 */
#define RVD_TOTAL(s)        (0x148 + 4 * (s))   /* u32, bytes */
#define RVD_ORDER(i)        (0x16C + (i))       /* u8: the slot - 1 entry i went to */
#define RVD_POINTS          0x174               /* u32: 2 * block */
#define RVD_FORMAT0_SLOTS   0x178               /* u32: bit s per format-0 slot */
#define RVD_SLOTS_USED      0x17C               /* u32: entries + 1 */
#define RVD_WORKSPACE(p)    (0x180 + 8 * (p))   /* u64, position p = slot p + 1's entry */
#define RVD_GAIN(p)         (0x1C0 + 4 * (p))   /* f32, likewise */
#define RVD_OUTPUT(p)       (0x200 + 8 * (p))   /* u64, likewise */
#define RV_ENTRY_TOTAL      0xFFFFFFFFu
#define RV_NO_GAIN_LIST     1.0f

static int block_size_ok(uint32_t b) { return b == 128 || b == 256 || b == 512 || b == 1024; }
static uint32_t log2_of(uint32_t pow2) { return (uint32_t)__builtin_ctz(pow2); }
/* a ring slot sample is 8 bytes for format 0 and 4 for any other (spec, point 2) */
static uint32_t slot_bytes(uint32_t block_size, uint32_t format) { return block_size * (format == 0 ? 8u : 4u); }

/* where transform / slot 0 of channel c lives: the channel's ring at the current block */
static uint64_t ring_now(const struct acm_reverb_input *in, uint32_t c)
{
	return (uint64_t)(uintptr_t)in->history[c]->samples +
	       (uint64_t)in->current_block * slot_bytes(in->block_size, in->sample_format);
}

/*
 * The FFT stage (spec, point 5): one sceAcm_FFT job of `channels` transforms of 2 * block points,
 * into the copy of info. Room for the two head words first; then per transform, in transform
 * order: the input's alignment, room for its five words, the five words; the output's
 * alignment, room for its two words, the two words. What was written stays on a refusal. A null
 * input cannot reach here (point 4 refused it), so that check of the spec's is not repeated.
 */
static int fft_stage(struct acm_batch_info *copy, const struct acm_reverb_input *in)
{
	uint32_t points = 2 * in->block_size, format = in->sample_format, n = in->channel_count;
	int big = points == 2048;
	if (!has_room(copy, FFT_HEAD_BYTES))
		return ACM_E_FULL;
	if (copy->buffer == NULL)
		return ACM_E_POINTER;
	uint8_t *w = (uint8_t *)copy->buffer + copy->offset;
	store64(w, (uint64_t)(7 + log2_of(points / 256)) << 8);
	store64(w + 8, big ? 0x80Aull : 0xD0Aull);
	copy->offset += FFT_HEAD_BYTES;
	/* the output size in 256-byte units: one ring slot (block * 8 or block * 4 bytes) */
	uint64_t out_units = (uint64_t)points * (format == 0 ? 4 : 2) / 256;
	for (uint32_t t = 0; t < n; t++) {
		uint32_t c = format ? n - 1 - t : t;    /* format 1: reversed */
		if (off_by(in->input_channels[c], RV_ALIGN))
			return ACM_E_ALIGN;
		if (!has_room(copy, FFT_IN_RECORD))
			return ACM_E_FULL;
		w = (uint8_t *)copy->buffer + copy->offset;
		store64(w, 6 | (uint64_t)(points / 128) << 32);
		store64(w + 8, (uint64_t)(uintptr_t)in->input_channels[c]);
		store64(w + 16, FFT_WORD_INPUT_KIND);
		store64(w + 24, big ? 0x60Aull : 0xA0Aull);
		store64(w + 32, (big ? 0x40Aull : 0x80Aull) | (uint64_t)format << 8);
		copy->offset += FFT_IN_RECORD;
		if (ring_now(in, c) & (RV_ALIGN - 1))
			return ACM_E_ALIGN;
		if (!has_room(copy, FFT_OUT_RECORD))
			return ACM_E_FULL;
		w = (uint8_t *)copy->buffer + copy->offset;
		store64(w, 8 | out_units << 32);
		store64(w + 8, ring_now(in, c));
		copy->offset += FFT_OUT_RECORD;
	}
	return 0;
}

/* One filter channel paired with one input channel: what becomes an entry. */
struct rv_entry {
	const struct acm_ring *ring;            /* the filter channel's */
	const struct acm_reverb_filter *filter;
	void *workspace, *output;
	float gain;
	uint32_t length;                        /* min(available, the filter's block count) */
};

/* The filter channel k and output channel j of the u-th pair of input channel c with a filter of
 * fc channels: the same channel when the counts match, every filter channel for a mono input,
 * filter channel 0 for a mono filter. The output channel is the one that varies (the output has
 * max(input, filter) channels: one per pair). */
static uint32_t pairs_of(uint32_t in_channels, uint32_t fc) { return in_channels == fc ? 1 : (in_channels == 1 ? fc : 1); }
static void pair_at(uint32_t in_channels, uint32_t fc, uint32_t c, uint32_t u, uint32_t *k, uint32_t *j)
{
	if (in_channels == fc) {
		*k = c;
		*j = c;
	} else if (in_channels == 1) {
		*k = u;
		*j = u;
	} else {
		*k = 0;
		*j = c;
	}
}

/* point 7, a filter's own checks: 0 or the code */
static int filter_refusal(const struct acm_reverb_input *in, const struct acm_reverb_filter *f,
			  const struct acm_reverb_output *o)
{
	uint32_t ic = in->channel_count;
	if (f->channels == NULL || o == NULL || o->workspace == NULL || o->samples == NULL ||
	    f->block_size != in->block_size || o->block_size != in->block_size || f->channel_count == 0 ||
	    o->channel_count != (ic > f->channel_count ? ic : f->channel_count))
		return ACM_E_POINTER;
	if (f->channel_count != ic && f->channel_count != 1 && ic != 1)
		return ACM_E_POINTER;
	if (off_by(f->block_metadata, RV_META_ALIGN))
		return ACM_E_ALIGN;
	if (f->sample_format > RV_FORMAT_MAX)
		return ACM_E_POINTER;
	return 0;
}

/* point 7, a filter channel's checks: 0 or the code */
static int pair_refusal(const struct acm_reverb_filter *f, const struct acm_reverb_output *o, uint32_t k, uint32_t j)
{
	const struct acm_ring *r = f->channels[k];
	if (r == NULL || r->samples == NULL || o->workspace[j] == NULL || o->samples[j] == NULL)
		return ACM_E_POINTER;
	if (off_by(r->block_metadata, RV_META_ALIGN) || off_by(r->samples, RV_ALIGN) ||
	    off_by(o->workspace[j], RV_ALIGN) || off_by(o->samples[j], RV_ALIGN))
		return ACM_E_ALIGN;
	return 0;
}

/* Appends one job of `count` entries of input channel c to the copy (spec, "A job" and the
 * descriptor table): room for its words and descriptor, the descriptor zeroed whole, then its
 * fields. Slots 1-8 take the entries longest first, ties in entry order; the per-position
 * fields (workspace, gain, output) follow the slots. Word 2 says metadata when the job's own
 * entries have any. */
static int write_job(struct acm_batch_info *copy, const struct acm_reverb_input *in, uint32_t c,
		     const struct rv_entry *e, uint32_t count)
{
	if (!has_room(copy, RVJ_WORDS_BYTES + RVJ_DESC_BYTES))
		return ACM_E_FULL;
	uint8_t *d = (uint8_t *)copy->buffer + copy->size - RVJ_DESC_BYTES;
	memset(d, 0, RVJ_DESC_BYTES);
	uint32_t place[RV_ENTRIES_PER_JOB];     /* entry p goes to slot place[p] + 1 */
	uint32_t longest = 0;
	int has_meta = 0;
	for (uint32_t p = 0; p < count; p++) {
		uint32_t ahead = 0;
		for (uint32_t q = 0; q < count; q++)
			if (e[q].length > e[p].length || (e[q].length == e[p].length && q < p))
				ahead++;
		place[p] = ahead;
		if (e[p].length > longest)
			longest = e[p].length;
		if (e[p].ring->block_metadata || e[p].filter->block_metadata)
			has_meta = 1;
	}
	uint32_t in_slot = slot_bytes(in->block_size, in->sample_format);
	uint32_t format0 = in->sample_format == 0 ? 1u : 0u;
	store64(d + RVD_SAMPLES(0), (uint64_t)(uintptr_t)in->history[c]->samples);
	store32(d + RVD_LENGTH(0), longest);
	store32(d + RVD_START(0), in->current_block * in_slot);
	store32(d + RVD_TOTAL(0), in->block_count * in_slot);
	for (uint32_t p = 0; p < count; p++) {
		uint32_t pos = place[p], s = pos + 1;
		store64(d + RVD_SAMPLES(s), (uint64_t)(uintptr_t)e[p].ring->samples);
		store32(d + RVD_LENGTH(s), e[p].length);
		store64(d + RVD_RING_META(s), (uint64_t)(uintptr_t)e[p].ring->block_metadata);
		store64(d + RVD_FILTER_META(s), (uint64_t)(uintptr_t)e[p].filter->block_metadata);
		store32(d + RVD_TOTAL(s), RV_ENTRY_TOTAL);
		d[RVD_ORDER(p)] = (uint8_t)pos;
		if (e[p].filter->sample_format == 0)
			format0 |= 1u << s;
		store64(d + RVD_WORKSPACE(pos), (uint64_t)(uintptr_t)e[p].workspace);
		memcpy(d + RVD_GAIN(pos), &e[p].gain, 4);
		store64(d + RVD_OUTPUT(pos), (uint64_t)(uintptr_t)e[p].output);
	}
	store32(d + RVD_POINTS, 2 * in->block_size);
	store32(d + RVD_FORMAT0_SLOTS, format0);
	store32(d + RVD_SLOTS_USED, count + 1);

	uint8_t *w = (uint8_t *)copy->buffer + copy->offset;
	store64(w, RVJ_WORD0);
	store64(w + 8, (uint64_t)(uintptr_t)d);
	store64(w + 16, (in->block_size == 1024 || has_meta) ? RVJ_WORD2_META : RVJ_WORD2_PLAIN);
	store64(w + 24, RVJ_WORD3);
	store64(w + 32, RVJ_WORD4);
	copy->offset += RVJ_WORDS_BYTES;
	copy->size -= RVJ_DESC_BYTES;
	return 0;
}

/* point 8: the header. The filters' bits are OR'd over all of them; the smallest block count
 * starts at the input's and takes the min over the filters. */
static uint64_t reverb_header(const struct acm_reverb_input *in, uint32_t n, const struct acm_reverb_filter *const *filters,
			      int ring_meta)
{
	uint32_t ic = in->channel_count, smallest = in->block_count;
	uint64_t h = (uint64_t)(0xB + log2_of(in->block_size / 128)) << 8;
	h |= in->sample_format ? 1ull << 20 : 1ull << 21;
	if (ring_meta)
		h |= 1ull << 26;
	h |= (uint64_t)(n - 1 < RV_FILTERS_IN_HEADER ? n - 1 : RV_FILTERS_IN_HEADER) << 29;
	h |= 1ull << (64 - __builtin_clz(ic));
	for (uint32_t f = 0; f < n; f++) {
		const struct acm_reverb_filter *flt = filters[f];
		uint32_t fc = flt->channel_count;
		if (ic == 1 && fc > 1)
			h |= 1ull << 17;
		if (fc == 1 && ic > 1)
			h |= 1ull << 18;
		if (fc == ic)
			h |= 1ull << 19;
		h |= flt->sample_format ? 1ull << 22 : 1ull << 23;
		if (flt->block_metadata)
			h |= 1ull << 27;
		h |= fc == 1 ? 1ull << 39 : 1ull << (71 - __builtin_clz(fc - 1));
		if (flt->block_count < smallest)
			smallest = flt->block_count;
	}
	h |= (uint64_t)(smallest < RV_LENGTH_IN_HEADER ? smallest : RV_LENGTH_IN_HEADER) << 45;
	return h;
}

/*
 * sceAcm_ConvReverb_SharedInput(info, mode, *input, n, *filters[], gains[], *outputs[]): moves the
 * input's ring by one block, appends an FFT stage that transforms each input channel into its
 * ring slot, then a header and one reverb job per eight entries of each input channel. The
 * spec's points 1 to 8, in order. Title E's FMOD calls it with mode 1, one filter, one output and
 * gain 0.2, and starts the batch when it answers 0.
 */
int sceAcm_ConvReverb_SharedInput(struct acm_batch_info *info, uint32_t mode, struct acm_reverb_input *in, uint32_t n,
				  const struct acm_reverb_filter *const *filters, const float *gains,
				  const struct acm_reverb_output *const *outputs)
{
	ARIEL_CALL_HOT("%p, %u, %p, %u, %p, %p, %p", (void *)info, mode, (void *)in, n, (void *)filters, (void *)gains,
		       (void *)outputs);
	/* 1: nothing changes on these refusals */
	if (info == NULL || mode != RV_MODE || in == NULL || filters == NULL)
		return ACM_E_POINTER;
	if (!block_size_ok(in->block_size))
		return ACM_E_POINTER;
	for (uint32_t f = 0; f < n; f++)
		if (filters[f] == NULL || filters[f]->block_count == 0)
			return ACM_E_POINTER;
	if (in->history == NULL || in->block_count == 0)
		return ACM_E_POINTER;

	/* 2: the two guards one source revision has and the other not; permissive on the BC-250:
	 * noted once, then worked out with the fields as given */
	static unsigned reverb_noted;
	if ((in->current_block > in->block_count && in->available_blocks != 0) ||
	    (uint64_t)in->block_count * slot_bytes(in->block_size, in->sample_format) > UINT32_MAX) {
		if (reverb_noted++ < 4)
			printf("[acm] sceAcm_ConvReverb_SharedInput: ring current %u of %u blocks, %u available, "
			       "format %u; continuing\n", in->current_block, in->block_count, in->available_blocks,
			       in->sample_format);
	}

	/* 3: the ring moves one block back, and one more block is available (a u32: 0xffffffff + 1
	 * is 0, and the min keeps 0) */
	uint32_t now = (in->current_block == 0 || in->available_blocks == 0) ? in->block_count : in->current_block;
	in->current_block = now - 1;
	uint32_t avail = in->available_blocks + 1;
	in->available_blocks = avail < in->block_count ? avail : in->block_count;

	/* 4: refusals after the ring moved */
	uint32_t ic = in->channel_count;
	if (ic == 0 || ic > RV_CHANNELS_MAX || in->input_channels == NULL || in->sample_format > RV_FORMAT_MAX)
		return ACM_E_POINTER;
	for (uint32_t c = 0; c < ic; c++) {
		const struct acm_ring *r = in->history[c];
		if (r == NULL || r->block_metadata != NULL || r->samples == NULL || in->input_channels[c] == NULL)
			return ACM_E_POINTER;
	}

	/* 5: the FFT stage, into a copy of info */
	struct acm_batch_info copy = *info;
	int code = fft_stage(&copy, in);
	if (code)
		return code;

	/* 6: the header's place */
	if (n == 0 || outputs == NULL)
		return ACM_E_POINTER;
	if (!has_room(&copy, RV_HEADER_BYTES))
		return ACM_E_FULL;
	uint64_t header_at = copy.offset;
	copy.offset += RV_HEADER_BYTES;

	/* 7: per input channel, per filter: the filter's own checks, then each filter channel's,
	 * each passing channel appended as an entry; a job is written as soon as eight entries
	 * are held, and the rest at the end of the input channel. A refusal answers at once: the
	 * jobs written before it stay in the buffer, and info is not moved. */
	int ring_meta = 0;
	for (uint32_t c = 0; c < ic; c++) {
		struct rv_entry job[RV_ENTRIES_PER_JOB];
		uint32_t held = 0;
		for (uint32_t f = 0; f < n; f++) {
			const struct acm_reverb_filter *flt = filters[f];
			const struct acm_reverb_output *out = outputs[f];
			if ((code = filter_refusal(in, flt, out)))
				return code;
			for (uint32_t u = 0; u < pairs_of(ic, flt->channel_count); u++) {
				uint32_t k, j;
				pair_at(ic, flt->channel_count, c, u, &k, &j);
				if ((code = pair_refusal(flt, out, k, j)))
					return code;
				struct rv_entry *e = &job[held++];
				e->ring = flt->channels[k];
				e->filter = flt;
				e->workspace = out->workspace[j];
				e->output = out->samples[j];
				e->gain = gains ? gains[f] : RV_NO_GAIN_LIST;
				e->length = in->available_blocks < flt->block_count ? in->available_blocks
										    : flt->block_count;
				if (e->ring->block_metadata)
					ring_meta = 1;
				if (held == RV_ENTRIES_PER_JOB) {
					if ((code = write_job(&copy, in, c, job, held)))
						return code;
					held = 0;
				}
			}
		}
		if (held && (code = write_job(&copy, in, c, job, held)))
			return code;
	}

	/* 8: the header, then info takes the copy's offset and size */
	store64((uint8_t *)copy.buffer + header_at, reverb_header(in, n, filters, ring_meta));
	info->offset = copy.offset;
	info->size = copy.size;
	return 0;
}

/* ------------------------------------------------------------------------------------------ */
/* sceAcm_FFT(batch, transformSize, transformCount, inputFormat, inputs, outputFormat, outputs,
 * flags): a forward FFT job of transformCount transforms into the batch buffer (AnyPS5
 * libSceAcm/Export.cpp EncodeTransforms: 256/512/1024/2048 points, 0/1 input/output format,
 * real flag bit 0, paired inputs bit 1, paired outputs bit 2, raw-header flag bit 3). The words
 * are the transform job the console's audio processor reads; Ariel writes them and later stops
 * at the batch start naming the job, as with the panner and reverb jobs. */
int sceAcm_FFT(struct acm_batch_info *batch, int32_t transform_size, uint32_t transform_count,
	       int32_t input_format, const void *const *inputs, int32_t output_format,
	       void *const *outputs, int32_t flags)
{
	ARIEL_CALL("%p, %d, %u, %d, %p, %d, %p, %d", (void *)batch, transform_size, transform_count,
		   input_format, (const void *)inputs, output_format, (void *)outputs, flags);
	if (!batch || transform_count == 0 || transform_count > 0x7FFFFFFFu || !inputs || !outputs ||
	    (flags & 3) == 3 || input_format < 0 || input_format > 1 || output_format < 0 ||
	    output_format > 1)
		return ACM_E_POINTER;
	if (transform_size != 256 && transform_size != 512 && transform_size != 1024 &&
	    transform_size != 2048)
		return ACM_E_POINTER;
	const int is_real = (flags & 1) != 0;
	const int is_wide = transform_size == 2048;
	if (is_wide && !is_real)
		return ACM_E_POINTER;
	const uint32_t size_index = transform_size == 256 ? 0u : transform_size == 512 ? 1u :
				    transform_size == 1024 ? 2u : 3u;
	const uint32_t input_bytes = (uint32_t)transform_size * (input_format == 1 ? 2u : 4u);
	const uint32_t output_bytes = (uint32_t)transform_size * (output_format == 1 ? 2u : 4u);
	const uint64_t input_blocks = ((uint64_t)input_bytes >> 8) >> (is_real ? 1 : 0);
	const uint64_t output_blocks = (uint64_t)output_bytes >> 8;
	uint32_t input_command, transform_command, output_command;
	if (is_wide) {
		input_command = (uint32_t)(2 * input_format);
		transform_command = 6;
		output_command = 4u | (uint32_t)output_format;
	} else {
		input_command = (is_real ? 0u : 2u) | (uint32_t)input_format;
		transform_command = is_real ? 0xAu : 0xBu;
		output_command = 8u | (uint32_t)output_format;
	}
	uint64_t header = 0;
	if (!(flags & 8)) {
		const uint32_t encoded = transform_count < 64000u ? transform_count : 64000u;
		header = (uint64_t)1 << 16 | ((uint64_t)(flags & 6) << 20) |
			 (is_real ? (uint64_t)1 << 24 : 0) |
			 (uint64_t)1 << (input_format == 1 ? 25 : 27) |
			 (uint64_t)1 << (output_format == 1 ? 26 : 28) |
			 (uint64_t)1 << (17 + size_index) |
			 ((uint64_t)encoded << 29);
	}
	header |= (uint64_t)(7 + size_index) << 8;
	if (batch->buffer == NULL)
		return ACM_E_POINTER;
	uint8_t *base = batch->buffer;
	uint64_t offset = batch->offset, capacity = batch->size;
#define FFT_ROOM(n) (offset <= capacity && capacity - offset >= (uint64_t)(n))
	if (!FFT_ROOM(16))
		return ACM_E_FULL;
	store64(base + offset, header);
	offset += 8;
	store64(base + offset, 10ull | ((uint64_t)(is_wide ? 8u : 0xDu) << 8));
	offset += 8;
	const int paired_inputs = (flags & 2) != 0;
	const int paired_outputs = (flags & 4) != 0;
	for (uint32_t index = 0; index < transform_count; index++) {
		const size_t ii = (size_t)index * (paired_inputs ? 2 : 1);
		const void *in0 = inputs[ii];
		const void *in1 = paired_inputs ? inputs[ii + 1] : NULL;
		if (!paired_inputs && !in0)
			return ACM_E_POINTER;
		if (((uintptr_t)in0 | (uintptr_t)in1) & 127u)
			return ACM_E_ALIGN;
		if (!FFT_ROOM((paired_inputs ? 24 : 16) + 24))
			return ACM_E_FULL;
		store64(base + offset, (uint64_t)(paired_inputs ? 7 : 6) | (input_blocks << 32) |
					       (paired_inputs ? ((uint64_t)(input_bytes / 2) << 48) : 0));
		offset += 8;
		store64(base + offset, (uint64_t)(uintptr_t)in0);
		offset += 8;
		if (paired_inputs) {
			store64(base + offset, (uint64_t)(uintptr_t)in1);
			offset += 8;
		}
		store64(base + offset, 10ull | ((uint64_t)input_command << 8));
		offset += 8;
		store64(base + offset, 10ull | ((uint64_t)transform_command << 8));
		offset += 8;
		store64(base + offset, 10ull | ((uint64_t)output_command << 8));
		offset += 8;
		const size_t oi = (size_t)index * (paired_outputs ? 2 : 1);
		const void *out0 = outputs[oi];
		const void *out1 = paired_outputs ? outputs[oi + 1] : NULL;
		if (((uintptr_t)out0 | (uintptr_t)out1) & 127u)
			return ACM_E_ALIGN;
		if (!FFT_ROOM(paired_outputs ? 24 : 16))
			return ACM_E_FULL;
		store64(base + offset, (uint64_t)(paired_outputs ? 9 : 8) | (output_blocks << 32) |
					       (paired_outputs ? ((uint64_t)(output_bytes / 2) << 48) : 0));
		offset += 8;
		store64(base + offset, (uint64_t)(uintptr_t)out0);
		offset += 8;
		if (paired_outputs) {
			store64(base + offset, (uint64_t)(uintptr_t)out1);
			offset += 8;
		}
	}
#undef FFT_ROOM
	batch->offset = offset;
	return 0;
}

/* Batches (spec, sceAcmBatchStartBuffers / sceAcmBatchWait)                                    */

/* The sound processor is not on the BC-250; its forward real FFT jobs are computed here on the
 * CPU. title F calls sceAcm_FFT(size 512, count 10 or 3, input float32/half, output half/float,
 * flags 1): N/2 real input scalars are zero-padded to N points, transformed and packed as
 * DC, Nyquist, Re1, Im1, ..., Re(N/2-1), Im(N/2-1). title F's other ACM jobs stay permissive
 * no-ops until their arithmetic is implemented; a batch of those still completes. */
static float half_to_float(uint16_t h)
{
	const uint32_t sign = (uint32_t)(h & 0x8000u) << 16;
	uint32_t exp = (h >> 10) & 0x1fu, mant = h & 0x3ffu, bits;
	if (exp == 0) {
		if (!mant) {
			bits = sign;
		} else {
			exp = 1;
			while (!(mant & 0x400u)) {
				mant <<= 1;
				exp--;
			}
			mant &= 0x3ffu;
			bits = sign | ((exp + 127u - 15u) << 23) | (mant << 13);
		}
	} else if (exp == 31u) {
		bits = sign | 0x7f800000u | (mant << 13);
	} else {
		bits = sign | ((exp + 127u - 15u) << 23) | (mant << 13);
	}
	float f;
	memcpy(&f, &bits, 4);
	return f;
}

static uint16_t float_to_half(float f)
{
	uint32_t x;
	memcpy(&x, &f, 4);
	const uint16_t sign = (uint16_t)((x >> 16) & 0x8000u);
	const uint32_t exp = (x >> 23) & 0xffu, mant = x & 0x7fffffu;
	if (exp == 0xffu)
		return (uint16_t)(sign | 0x7c00u | (mant ? 0x200u | (uint16_t)(mant >> 13) : 0u));
	int e = (int)exp - 127 + 15;
	if (e >= 31)
		return (uint16_t)(sign | 0x7c00u);
	if (e <= 0) {
		if (e < -10)
			return sign;
		uint32_t m = mant | 0x800000u;
		const int shift = 14 - e;
		uint32_t half = m >> shift;
		const uint32_t rem = m & ((1u << shift) - 1u), mid = 1u << (shift - 1);
		if (rem > mid || (rem == mid && (half & 1u)))
			half++;
		return (uint16_t)(sign | half);
	}
	uint32_t half = (uint32_t)e << 10 | (mant >> 13);
	const uint32_t rem = mant & 0x1fffu;
	if (rem > 0x1000u || (rem == 0x1000u && (half & 1u)))
		half++;
	return (uint16_t)(sign | (uint16_t)half);
}

static double load_acm_scalar(const uint8_t *p, uint32_t fmt)
{
	if (fmt == 1) {
		uint16_t h;
		memcpy(&h, p, 2);
		return (double)half_to_float(h);
	}
	float f;
	memcpy(&f, p, 4);
	return (double)f;
}

static void store_acm_scalar(uint8_t *p, uint32_t fmt, double v)
{
	if (fmt == 1) {
		const uint16_t h = float_to_half((float)v);
		memcpy(p, &h, 2);
	} else {
		const float f = (float)v;
		memcpy(p, &f, 4);
	}
}

static void acm_fft_radix2(double *re, double *im, unsigned n)
{
	for (unsigned i = 1, j = 0; i < n; i++) {
		unsigned bit = n >> 1;
		for (; j & bit; bit >>= 1)
			j ^= bit;
		j ^= bit;
		if (i < j) {
			double t = re[i]; re[i] = re[j]; re[j] = t;
			t = im[i]; im[i] = im[j]; im[j] = t;
		}
	}
	for (unsigned len = 2; len <= n; len <<= 1) {
		const double ang = -2.0 * 3.14159265358979323846 / (double)len;
		const double wlr = cos(ang), wli = sin(ang);
		for (unsigned i = 0; i < n; i += len) {
			double wr = 1.0, wi = 0.0;
			for (unsigned k = 0; k < len / 2; k++) {
				const double ur = re[i + k], ui = im[i + k];
				const double vr = re[i + k + len / 2] * wr - im[i + k + len / 2] * wi;
				const double vi = re[i + k + len / 2] * wi + im[i + k + len / 2] * wr;
				re[i + k] = ur + vr;
				im[i + k] = ui + vi;
				re[i + k + len / 2] = ur - vr;
				im[i + k + len / 2] = ui - vi;
				const double nwr = wr * wlr - wi * wli;
				wi = wr * wli + wi * wlr;
				wr = nwr;
			}
		}
	}
}

/* Run one 56-byte real forward FFT transform record at `off` (the layout EncodeTransforms writes
 * for flags 1 and for the reverb builder's flags 9 stage). 1 when executed. */
static int acm_run_fft_record(const uint8_t *base, uint64_t off, uint64_t end, uint32_t points)
{
	if (off + 56 > end)
		return 0;
	const uint64_t in_rec = load64(base + off);
	const uint32_t in_kind = (uint32_t)(in_rec & 0xffu);
	if (in_kind != 6u)
		return 0;
	const uint64_t in_ptr = load64(base + off + 8);
	const uint64_t in_op = load64(base + off + 16);
	const uint64_t tr_op = load64(base + off + 24);
	const uint64_t out_op = load64(base + off + 32);
	const uint64_t out_rec = load64(base + off + 40);
	if ((in_op & 0xffu) != 0x0au || (tr_op & 0xffu) != 0x0au || (out_op & 0xffu) != 0x0au ||
	    (out_rec & 0xffu) != 8u)
		return 0;
	const uint64_t out_ptr = load64(base + off + 48);
	const uint32_t in_cmd = (uint32_t)((in_op >> 8) & 0xffu);
	const uint32_t tr_cmd = (uint32_t)((tr_op >> 8) & 0xffu);
	const uint32_t out_cmd = (uint32_t)((out_op >> 8) & 0xffu);
	const uint32_t in_fmt = in_cmd & 1u, out_fmt = out_cmd & 1u;
	if (tr_cmd != 0x0au || in_fmt > 1u || out_fmt > 1u || !in_ptr || !out_ptr)
		return 0;
	const uint32_t in_size = in_fmt ? 2u : 4u, out_size = out_fmt ? 2u : 4u;
	const uint32_t half = points / 2;
	double re[2048], im[2048];
	memset(re, 0, (size_t)points * sizeof(double));
	memset(im, 0, (size_t)points * sizeof(double));
	const uint8_t *src = (const uint8_t *)(uintptr_t)in_ptr;
	for (uint32_t i = 0; i < half; i++)
		re[i] = load_acm_scalar(src + (size_t)i * in_size, in_fmt);
	acm_fft_radix2(re, im, points);
	uint8_t *dst = (uint8_t *)(uintptr_t)out_ptr;
	store_acm_scalar(dst, out_fmt, re[0]);
	if (points > 1)
		store_acm_scalar(dst + out_size, out_fmt, re[points / 2]);
	for (uint32_t bin = 1; bin < points / 2; bin++) {
		store_acm_scalar(dst + (size_t)(2 * bin) * out_size, out_fmt, re[bin]);
		store_acm_scalar(dst + (size_t)(2 * bin + 1) * out_size, out_fmt, im[bin]);
	}
	return 1;
}

/* ---- Convolution reverb execution ---------------------------------------------------------
 * The title's reverb batches contain, in order, an FFT stage (flags 9: one real FFT of the new
 * input block, zero-padded from B to 2B, written as a packed spectrum into that input channel's
 * ring slot) and one or more reverb jobs. A job descriptor (0x280 bytes at the pointer in its
 * second word) names the ring (slot 0) and one to eight filter entries (slots 1..n), each with a
 * packed spectrum per partition in format 0 (complex float: 8 bytes a bin) or 1 (complex half: 4
 * bytes a bin), partition sizes (u16 bytes at 4*p) from its ring metadata, partition gains (f32 at
 * 4*p) from its filter metadata, and a per-entry job gain, workspace and output.
 *
 * The DSP's operation is uniformly partitioned overlap-add: with X_k the spectrum of input block
 * k and H_p the spectrum of impulse-response partition p, S_n = sum_p X_{n-p} * H_p; its inverse
 * transform's first half plus the previous step's second half (kept in the workspace) is the
 * output block, scaled by the job gain. The ring moves one block down a call, so an older block
 * p steps back is at (current + p) mod blocks. */
static pthread_mutex_t acm_conv_lock = PTHREAD_MUTEX_INITIALIZER;
static float acm_half_tab[65536];
static int acm_half_ready;
static double acm_conv_re[2048], acm_conv_im[2048];
static float acm_conv_acc[2048];
static uint64_t acm_rev_jobs, acm_rev_silent, acm_rev_fail;
static double acm_rev_sumsq;
static uint64_t acm_rev_samples;
static unsigned acm_rev_logged;

static inline void acm_rev_load(const uint8_t *p, int fmt0, float *r, float *i)
{
	if (fmt0) {
		float v[2];
		memcpy(v, p, 8);
		*r = v[0];
		*i = v[1];
	} else {
		uint16_t h[2];
		memcpy(h, p, 4);
		*r = acm_half_tab[h[0]];
		*i = acm_half_tab[h[1]];
	}
}

static int acm_execute_reverb_job(uint64_t desc_addr)
{
	const uint8_t *d = (const uint8_t *)(uintptr_t)desc_addr;
	pthread_mutex_lock(&acm_conv_lock);
	if (!acm_half_ready) {
		for (uint32_t i = 0; i < 65536; i++)
			acm_half_tab[i] = half_to_float((uint16_t)i);
		acm_half_ready = 1;
	}
	const uint32_t points = load32(d + RVD_POINTS);
	const uint32_t B = points / 2;
	const uint32_t slots = load32(d + RVD_SLOTS_USED);
	const uint32_t fmt_mask = load32(d + RVD_FORMAT0_SLOTS);
	const uint64_t ring = load64(d + RVD_SAMPLES(0));
	const uint32_t start = load32(d + RVD_START(0));
	const uint32_t total = load32(d + RVD_TOTAL(0));
	const int in_fmt0 = (fmt_mask & 1u) != 0;
	const uint32_t in_binbytes = in_fmt0 ? 8u : 4u;
	const uint32_t in_slotbytes = B * in_binbytes;
	if (points < 256 || points > 2048 || (points & (points - 1)) || slots < 2 || slots > 9 ||
	    !ring || !in_slotbytes || total < in_slotbytes || total % in_slotbytes) {
		acm_rev_fail++;
		pthread_mutex_unlock(&acm_conv_lock);
		return 0;
	}
	const uint32_t blocks = total / in_slotbytes;
	const uint32_t current = start / in_slotbytes;
	if (!blocks || current >= blocks) {
		acm_rev_fail++;
		pthread_mutex_unlock(&acm_conv_lock);
		return 0;
	}
	float *const ar = acm_conv_acc, *const ai = acm_conv_acc + 1024;
	int ran = 0;
	for (uint32_t s = 1; s < slots; s++) {
		uint32_t len = load32(d + RVD_LENGTH(s));
		if (len > blocks)
			len = blocks;
		const uint64_t fbase = load64(d + RVD_SAMPLES(s));
		const uint64_t rmeta = load64(d + RVD_RING_META(s));
		const uint64_t fmeta = load64(d + RVD_FILTER_META(s));
		const uint64_t ws = load64(d + RVD_WORKSPACE(s - 1));
		const uint64_t out = load64(d + RVD_OUTPUT(s - 1));
		float jgain;
		memcpy(&jgain, d + RVD_GAIN(s - 1), 4);
		const int f_fmt0 = ((fmt_mask >> s) & 1u) != 0;
		const uint32_t f_binbytes = f_fmt0 ? 8u : 4u;
		const uint32_t f_slotbytes = B * f_binbytes;
		if (!len || !fbase || !ws || !out || !isfinite(jgain))
			continue;
		memset(ar, 0, (size_t)B * sizeof(float));
		memset(ai, 0, (size_t)B * sizeof(float));
		for (uint32_t p = 0; p < len; p++) {
			float pgain = 1.0f;
			if (fmeta) {
				memcpy(&pgain, (const void *)(uintptr_t)(fmeta + 4ull * p), 4);
				if (!isfinite(pgain) || pgain == 0.0f)
					continue;
			}
			uint32_t bins = B;
			if (rmeta) {
				uint16_t bytes;
				memcpy(&bytes, (const void *)(uintptr_t)(rmeta + 4ull * p), 2);
				if (!bytes)
					continue;
				bins = bytes / f_binbytes;
				if (bins > B)
					bins = B;
			}
			const uint8_t *x = (const uint8_t *)(uintptr_t)(ring +
									 (uint64_t)((current + p) % blocks) * in_slotbytes);
			const uint8_t *h = (const uint8_t *)(uintptr_t)(fbase + (uint64_t)p * f_slotbytes);
			float xr, xi, hr, hi;
			acm_rev_load(x, in_fmt0, &xr, &xi);
			acm_rev_load(h, f_fmt0, &hr, &hi);
			ar[0] += xr * hr * pgain;
			ai[0] += xi * hi * pgain;
			for (uint32_t k = 1; k < bins; k++) {
				acm_rev_load(x + (size_t)k * in_binbytes, in_fmt0, &xr, &xi);
				acm_rev_load(h + (size_t)k * f_binbytes, f_fmt0, &hr, &hi);
				ar[k] += (xr * hr - xi * hi) * pgain;
				ai[k] += (xr * hi + xi * hr) * pgain;
			}
		}
		/* Inverse of the packed spectrum: build conj(X) of the full 2B complex array; its forward
		 * FFT's real part is 2B times the real output. */
		memset(acm_conv_re, 0, (size_t)points * sizeof(double));
		memset(acm_conv_im, 0, (size_t)points * sizeof(double));
		acm_conv_re[0] = ar[0];
		acm_conv_re[B] = ai[0];
		for (uint32_t k = 1; k < B; k++) {
			acm_conv_re[k] = ar[k];
			acm_conv_im[k] = -ai[k];
			acm_conv_re[points - k] = ar[k];
			acm_conv_im[points - k] = ai[k];
		}
		acm_fft_radix2(acm_conv_re, acm_conv_im, points);
		float *wsp = (float *)(uintptr_t)ws;
		float *outp = (float *)(uintptr_t)out;
		double rms = 0;
		for (uint32_t i = 0; i < B; i++) {
			const float cur = (float)(acm_conv_re[i] / (double)points) * jgain;
			const float nt = (float)(acm_conv_re[B + i] / (double)points) * jgain;
			float old = wsp[i];
			if (!isfinite(old))
				old = 0.0f;
			float v = cur + old;
			if (!isfinite(v))
				v = 0.0f;
			outp[i] = v;
			wsp[i] = isfinite(nt) ? nt : 0.0f;
			rms += (double)v * (double)v;
		}
		acm_rev_jobs++;
		if (rms == 0)
			acm_rev_silent++;
		acm_rev_sumsq += rms;
		acm_rev_samples += B;
		if (acm_rev_logged < 4) {
			acm_rev_logged++;
			uint16_t sz0 = 0, sz1 = 0;
			float g0 = 0, g1 = 0;
			if (rmeta) {
				memcpy(&sz0, (const void *)(uintptr_t)rmeta, 2);
				if (len > 1)
					memcpy(&sz1, (const void *)(uintptr_t)(rmeta + 4), 2);
			}
			if (fmeta) {
				memcpy(&g0, (const void *)(uintptr_t)fmeta, 4);
				if (len > 1)
					memcpy(&g1, (const void *)(uintptr_t)(fmeta + 4), 4);
			}
			printf("[acm] reverb job #%llu: block %u slots %u fmt0 %#x, slot %u: len %u f0 %d "
			       "in[%u/%u] jobgain %g, rmeta %#llx sz %u,%u fmeta %#llx g %g,%g, "
			       "ws %#llx out %#llx body rms %.5f\n",
			       (unsigned long long)acm_rev_jobs, B, slots, fmt_mask, s, len, f_fmt0,
			       current, blocks, (double)jgain, (unsigned long long)rmeta, sz0, sz1,
			       (unsigned long long)fmeta, (double)g0, (double)g1, (unsigned long long)ws,
			       (unsigned long long)out, sqrt(rms / (double)B));
		}
		ran = 1;
	}
	if ((acm_rev_jobs & 65535ull) == 0 && acm_rev_jobs) {
		printf("[acm] reverb jobs %llu: fail %llu silent %llu wet rms %.5f\n",
		       (unsigned long long)acm_rev_jobs, (unsigned long long)acm_rev_fail,
		       (unsigned long long)acm_rev_silent,
		       acm_rev_samples ? sqrt(acm_rev_sumsq / (double)acm_rev_samples) : 0.0);
		acm_rev_sumsq = 0;
		acm_rev_samples = 0;
	}
	pthread_mutex_unlock(&acm_conv_lock);
	return ran;
}

/* Execute the reverb batch: its FFT stage and each job's convolution. Returns the number of
 * reverb jobs run; *ffts gets the transforms executed. 0 when this is not a reverb batch. */
static unsigned acm_execute_reverb_batch(const struct acm_batch_info *b, unsigned *ffts)
{
	*ffts = 0;
	if (!b || !b->buffer || b->offset < 48 || (b->offset & 7u))
		return 0;
	const uint8_t *base = b->buffer;
	const uint64_t w0 = load64(base), w1 = load64(base + 8);
	if (!(w0 == 0x700 || w0 == 0x800 || w0 == 0x900 || w0 == 0xA00) ||
	    !(w1 == 0xD0A || w1 == 0x80A))
		return 0;
	const uint32_t size_code = (uint32_t)((w0 >> 8) & 0xffu);
	if (size_code < 7 || size_code > 10)
		return 0;
	const uint32_t points = 256u << (size_code - 7u);
	if (points == 2048)
		return 0; /* the 1024-block wide FFT stage is not needed by the title's reverb */
	uint64_t hdr_off = 0;
	unsigned ntrans = 0, jobs = 0;
	for (unsigned N = 1; N <= 256; N++) {
		const uint64_t ho = 16ull + 56ull * N;
		if (ho + 48 > b->offset)
			break;
		if (load64(base + ho + 8) != RVJ_WORD0)
			continue;
		const uint64_t rem = b->offset - ho - 8;
		if (rem % 40)
			continue;
		const unsigned J = (unsigned)(rem / 40);
		if (!J || J < N)
			continue;
		int ok = 1;
		for (unsigned j = 0; j < J; j++) {
			const uint8_t *jw = base + ho + 8 + 40ull * j;
			const uint64_t d = load64(jw + 8);
			const uint64_t m = load64(jw + 16);
			if (load64(jw) != RVJ_WORD0 || !d || (m != RVJ_WORD2_META && m != RVJ_WORD2_PLAIN) ||
			    load64(jw + 24) != RVJ_WORD3 || load64(jw + 32) != RVJ_WORD4) {
				ok = 0;
				break;
			}
		}
		if (ok) {
			hdr_off = ho;
			ntrans = N;
			jobs = J;
			break;
		}
	}
	if (!ntrans)
		return 0;
	unsigned fx = 0;
	for (unsigned t = 0; t < ntrans; t++)
		if (acm_run_fft_record(base, 16ull + 56ull * t, hdr_off, points))
			fx++;
	*ffts = fx;
	if (fx != ntrans)
		return 0;
	unsigned ran = 0;
	for (unsigned j = 0; j < jobs; j++) {
		const uint8_t *jw = base + hdr_off + 8 + 40ull * j;
		const uint64_t desc = load64(jw + 8);
		if (desc && acm_execute_reverb_job(desc))
			ran++;
	}
	return ran;
}

/* Execute the forward real/raw transform jobs of one FFT batch buffer; returns the number of
 * transforms computed (0 when this is not an FFT batch or the shape is not handled). */
static unsigned acm_execute_fft_buffer(const struct acm_batch_info *b)
{
	if (!b || !b->buffer || b->offset < 16 || (b->offset & 7u))
		return 0;
	const uint8_t *base = b->buffer;
	const uint64_t header = load64(base);
	const uint32_t size_code = (uint32_t)((header >> 8) & 0xffu);
	if (size_code < 7u || size_code > 10u || !((header >> 16) & 1u) || ((header >> 20) & 3u) ||
	    !((header >> 24) & 1u))
		return 0;
	const uint32_t size_index = size_code - 7u;
	const uint32_t points = 256u << size_index;
	if (size_index == 3u)
		return 0; // 2048-point wide format is complex-input only; not used by the title
	const uint64_t setup = load64(base + 8);
	if ((setup & 0xffu) != 0x0au || (((setup >> 8) & 0xffu) != 0x0du && ((setup >> 8) & 0xffu) != 0x08u))
		return 0;
	const uint64_t ntrans = header >> 29;
	if (!ntrans || ntrans > 64000u)
		return 0;
	unsigned executed = 0;
	for (uint64_t ti = 0; ti < ntrans; ti++) {
		const uint64_t off = 16ull + 56ull * ti;
		if (off + 56 > b->offset)
			break;
		if (acm_run_fft_record(base, off, b->offset, points))
			executed++;
	}
	return executed;
}

/* Notes a batch's job words, runs its FFT or reverb jobs and classifies/logs the rest. */
static void note_batch_job(uint32_t index, const struct acm_batch_info *b)
{
	unsigned reffts = 0, rejobs = 0;
	const uint64_t nwords = b ? b->offset / 8 : 0;
	const uint8_t *w = b ? b->buffer : NULL;
	const uint64_t w0 = nwords > 0 ? load64(w) : 0, w1 = nwords > 1 ? load64(w + 8) : 0;
	const int reverb = nwords >= 2 && (w0 == 0x700 || w0 == 0x800 || w0 == 0x900 || w0 == 0xA00) &&
			   (w1 == 0xD0A || w1 == 0x80A);
	unsigned ffts = 0;
	if (reverb)
		rejobs = acm_execute_reverb_batch(b, &reffts);
	else
		ffts = acm_execute_fft_buffer(b);
	const int panner = nwords >= 4 && (w0 & 0xFFFF) == PAN_WORD0_KIND && w1 == PAN_WORD1 &&
			   load64(w + 24) == PAN_WORD3;
	const int fftjob = ffts > 0, reverbjob = reverb;
	const char *what = panner ? "panner job" : reverbjob ? "convolution reverb" :
			   fftjob ? "FFT transform job" : "other job";
	pthread_mutex_lock(&acm_diag_lock);
	unsigned total = ++acm_batch_total;
	if (fftjob) {
		acm_fft_batches++;
		acm_fft_jobs += ffts;
	}
	if (reverbjob)
		acm_rev_batches++;
	if (panner)
		acm_pan_batches++;
	if (!fftjob && !panner && !reverbjob)
		acm_other_batches++;
	int known = 0;
	for (unsigned i = 0; i < acm_nsigs; i++)
		if (acm_sigs[i].w0 == w0 && acm_sigs[i].w1 == w1) {
			acm_sigs[i].count++;
			known = 1;
			break;
		}
	if (!known && acm_nsigs < sizeof acm_sigs / sizeof acm_sigs[0]) {
		acm_sigs[acm_nsigs].w0 = w0;
		acm_sigs[acm_nsigs].w1 = w1;
		acm_sigs[acm_nsigs].count = 1;
		acm_nsigs++;
	} else if (!known)
		known = 1;                              /* table full: do not log every batch */
	if (total <= 6 || !known || (total % 65536) == 0) {
		char words[160];
		size_t at = 0;
		words[0] = 0;
		for (uint64_t i = 0; i < nwords && i < 8 && at + 20 < sizeof words; i++)
			at += (size_t)snprintf(words + at, sizeof words - at, " %#llx",
					       (unsigned long long)load64(w + i * 8));
		if (total <= 6 || (total % 65536) == 0)
			printf("[acm] batch #%u buffer %u: %#llx bytes of %s; executed %u FFT transform(s), %u "
			       "reverb job(s)%s; counts: batches %u, FFT %u (%u transforms), reverb %u, panner %u, "
			       "other %u%s%s\n", total, index, (unsigned long long)(b ? b->offset : 0), what,
			       reverbjob ? reffts : ffts, rejobs, (!ffts && !rejobs && !reverbjob) ? " (no-op)" : "",
			       acm_batch_total, acm_fft_batches, acm_fft_jobs, acm_rev_batches, acm_pan_batches,
			       acm_other_batches, nwords ? "; words" : "", words);
		else
			printf("[acm] new job signature %s %#llx bytes: first words%s (signature #%u, batch #%u)\n",
			       what, (unsigned long long)b->offset, words, acm_nsigs, total);
	}
	acm_noted_jobs = acm_batch_total;
	pthread_mutex_unlock(&acm_diag_lock);
}

/*
 * sceAcmBatchStartBuffers(context, count, *list[], *error, *batch): no batch pointer answers
 * 0x81940006, then context 0 or not live 0x81940002; otherwise the error record, when given, is
 * zeroed, a batch number that is not 0 is written and 0 answered.
 *
 * BC-250 (permissive): jobs in a buffer are noted and accepted, a count with no list or a null
 * entry is skipped; every accepted batch is finished here (its wait answers 0).
 */
int sceAcmBatchStartBuffers(uint32_t context, uint32_t count, const struct acm_batch_info *const *list,
			    struct acm_batch_error *error, uint32_t *batch)
{
	ARIEL_CALL_HOT("%u, %u, %p, %p, %p", context, count, (void *)list, (void *)error, (void *)batch);
	if (batch == NULL)
		return ACM_E_POINTER;
	pthread_mutex_lock(&acm_lock);
	int live = live_slot(context) >= 0;
	pthread_mutex_unlock(&acm_lock);
	if (!live)
		return ACM_E_CONTEXT;

	if (count > 0 && list == NULL && acm_noted_odd++ < 4)
		printf("[acm] sceAcmBatchStartBuffers: a count of %u with no list; accepted as an empty batch\n",
		       count);
	uint32_t looked_at = count > 0 ? (list != NULL ? count : 0) : (list != NULL ? 1 : 0);
	for (uint32_t i = 0; i < looked_at; i++) {
		if (list[i] == NULL) {
			if (acm_noted_odd++ < 4)
				printf("[acm] sceAcmBatchStartBuffers: buffer %u of the list is null; skipped\n", i);
			continue;
		}
		if (list[i]->offset != 0)
			note_batch_job(i, list[i]);
	}

	pthread_mutex_lock(&acm_lock);
	if (acm_last_batch == UINT32_MAX) {
		pthread_mutex_unlock(&acm_lock);
		return ACM_E_FULL;
	}
	uint32_t number = ++acm_last_batch;
	pthread_mutex_unlock(&acm_lock);
	if (error)
		memset(error, 0, sizeof *error);
	*batch = number;
	return 0;
}

/* sceAcmBatchWait(context, batch, timeout): context 0 or not live answers 0x81940002; otherwise 0
 * (permissive: an unknown batch number also answers 0). Nothing waits. Title D waits with
 * 0xffffffff; title E's FMOD before each new job. */
int sceAcmBatchWait(uint32_t context, uint32_t batch, uint32_t timeout)
{
	ARIEL_CALL_HOT("%u, %u, %#x", context, batch, timeout);
	pthread_mutex_lock(&acm_lock);
	int live = live_slot(context) >= 0;
	int given = batch != 0 && batch <= acm_last_batch;
	pthread_mutex_unlock(&acm_lock);
	if (!live)
		return ACM_E_CONTEXT;
	if (!given && acm_noted_wait++ < 4)
		printf("[acm] sceAcmBatchWait: batch %u was never given by sceAcmBatchStartBuffers; answering 0\n",
		       batch);
	return 0;
}
