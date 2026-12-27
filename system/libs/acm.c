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
 * What a job computes is in no source. So the builders write their words exactly, and a batch
 * that holds a job stops the run by name at sceAcmBatchStartBuffers; a batch with no job is
 * started (it has nothing to compute) and is finished when the start returns.
 *
 * Where the spec records no answer (the console's, or the library's), the path is a named stop
 * (the spec's "Gaps"). Every stop goes through acm_stop(), which relies on ariel_stop() not
 * returning (it ends the run; system/loader/trap.c).
 */
#include <pthread.h>
#include <stdarg.h>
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

/* Stops the run with a formatted reason. ariel_stop() does not return; abort() is only there so
 * that no caller can ever run on past a stop if that changed. */
__attribute__((noreturn, format(printf, 1, 2))) static void acm_stop(const char *fmt, ...)
{
	static char why[768];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(why, sizeof why, fmt, ap);
	va_end(ap);
	ariel_stop(why);
	abort();
}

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

/* ------------------------------------------------------------------------------------------ */
/* Contexts (spec, sceAcmContextCreate / sceAcmContextDestroy)                                 */

#define ACM_LIVE_CONTEXTS 8     /* Ariel's table; the console's limit is not known (spec) */

static pthread_mutex_t acm_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t acm_live[ACM_LIVE_CONTEXTS];    /* live context numbers; 0 = a free slot */
static uint32_t acm_last_context;               /* numbers are handed out from 1 and never reused */
static uint32_t acm_last_batch;                 /* batch numbers likewise */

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
		acm_stop("sceAcmContextCreate: %d contexts are live, Ariel's table is full "
			 "(the console's limit is not known)\n", ACM_LIVE_CONTEXTS);
	}
	if (acm_last_context == UINT32_MAX) {
		pthread_mutex_unlock(&acm_lock);
		acm_stop("sceAcmContextCreate: every context number was handed out (numbers are not reused)\n");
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
		acm_stop("sceAcm_Panner: the batch info has room but no buffer (the library has no check for it "
			 "and writes through it; gap P2)\n");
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
	void *const *samples;                   /* per output channel */
	void *const *workspace;                 /* per output channel */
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
_Static_assert(offsetof(struct acm_reverb_output, samples) == 8, "output: samples at 8");
_Static_assert(offsetof(struct acm_reverb_output, workspace) == 16, "output: workspace at 16");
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
		acm_stop("sceAcm_ConvReverb_SharedInput: the batch info has room but no buffer (the library has no "
			 "check for it and writes through it; gap P2)\n");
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

	/* 2: the two guards one source revision has and the other not; the console's answer is
	 * unmeasured, so each is a stop */
	if (in->current_block > in->block_count && in->available_blocks != 0)
		acm_stop("sceAcm_ConvReverb_SharedInput: the ring's current block %u is past its %u blocks with %u "
			 "available (the console's answer is unmeasured; spec point 2)\n",
			 in->current_block, in->block_count, in->available_blocks);
	if ((uint64_t)in->block_count * slot_bytes(in->block_size, in->sample_format) > UINT32_MAX)
		acm_stop("sceAcm_ConvReverb_SharedInput: the ring (%u blocks of %u, format %u) is over 32 bits of "
			 "bytes (the console's answer is unmeasured; spec point 2)\n",
			 in->block_count, in->block_size, in->sample_format);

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

/* Names the first job in buffer `index` and stops the run. It relies on acm_stop (ariel_stop)
 * not returning: the caller's success path is never reached for a buffer with job words. */
__attribute__((noreturn)) static void stop_at_job(uint32_t index, const struct acm_batch_info *b)
{
	uint64_t nwords = b->offset / 8;
	const uint8_t *w = b->buffer;
	if (w == NULL)
		acm_stop("sceAcmBatchStartBuffers: buffer %u says %#llx bytes of job words but has no buffer\n", index,
			 (unsigned long long)b->offset);
	uint64_t w0 = nwords > 0 ? load64(w) : 0, w1 = nwords > 1 ? load64(w + 8) : 0;

	if (nwords >= 4 && (w0 & 0xFFFF) == PAN_WORD0_KIND && w1 == PAN_WORD1 && load64(w + 24) == PAN_WORD3 &&
	    load64(w + 16)) {
		const uint8_t *d = (const uint8_t *)(uintptr_t)load64(w + 16);
		const void *const *params = (const void *const *)(uintptr_t)load64(d + PAN_D_PARAMETERS);
		const void *const *mats = (const void *const *)(uintptr_t)load64(d + PAN_D_MATRICES);
		uint32_t selector = 0;
		float from = 0, to = 0;
		/* the first source's records: the u32 the builder checks, and title D's layout behind it
		 * (the target gains after the u32, the start gains in the matrix; spec, "Title D's use") */
		if (load64(d + PAN_D_SOURCES) && params && params[0] && mats && mats[0]) {
			selector = load32(params[0]);
			memcpy(&to, (const uint8_t *)params[0] + 4, 4);
			memcpy(&from, mats[0], 4);
		}
		acm_stop("sceAcmBatchStartBuffers: buffer %u holds a panner job (%#llx bytes of job words): %llu "
			 "sources (mode %u) to %llu channels (mode %u), inputs %p, outputs %p; source 0: parameter "
			 "word %u, first gain %g to %g (title D's record layout). What the audio processor computes "
			 "for it is in no source (research/libSceAcm-spec.md, \"What the panner would compute\")\n",
			 index, (unsigned long long)b->offset, (unsigned long long)load64(d + PAN_D_SOURCES),
			 load32(d + PAN_D_SOURCE_MODE), (unsigned long long)load64(d + PAN_D_CHANNELS),
			 load32(d + PAN_D_OUTPUT_MODE), (void *)(uintptr_t)load64(d + PAN_D_INPUTS),
			 (void *)(uintptr_t)load64(d + PAN_D_OUTPUTS), selector, (double)from, (double)to);
	}
	if (nwords >= 2 && (w0 == 0x700 || w0 == 0x800 || w0 == 0x900 || w0 == 0xA00) && (w1 == 0xD0A || w1 == 0x80A)) {
		uint32_t points = 256u << ((w0 >> 8) - 7);
		uint64_t at = 2, transforms = 0, jobs = 0;
		while (at + 7 <= nwords && (load64(w + 8 * at) & 0xFFFFFFFF) == 6) {
			transforms++;
			at += 7;
		}
		uint64_t header = at < nwords ? load64(w + 8 * at) : 0;
		at++;
		while (at + 5 <= nwords && load64(w + 8 * at) == RVJ_WORD0) {
			jobs++;
			at += 5;
		}
		acm_stop("sceAcmBatchStartBuffers: buffer %u holds a convolution reverb (%#llx bytes of job words): "
			 "an FFT stage of %llu transforms of %u points, header %#llx (blocks of %u samples), %llu "
			 "reverb jobs. What the audio processor computes for it is in no source "
			 "(research/libSceAcm-spec.md, \"What the reverb would compute\")\n",
			 index, (unsigned long long)b->offset, (unsigned long long)transforms, points,
			 (unsigned long long)header, points / 2, (unsigned long long)jobs);
	}
	acm_stop("sceAcmBatchStartBuffers: buffer %u holds %#llx bytes of job words that no builder of Ariel's "
		 "wrote (first word %#llx)\n", index, (unsigned long long)b->offset, (unsigned long long)w0);
}

/*
 * sceAcmBatchStartBuffers(context, count, *list[], *error, *batch): no batch pointer answers
 * 0x81940006, then context 0 or not live 0x81940002; otherwise the error record, when given, is
 * zeroed, a batch number that is not 0 is written and 0 answered.
 *
 * The buffers looked at: `count` of them, or the list's first when count is 0 and a list is given
 * (title D's and title E's call: count 0, a list of one; the spec covers both readings). A buffer
 * with job words stops the run, naming the job (stop_at_job); a count with no list and a null
 * buffer stop too (no source gives the console's answer). A batch with no job is finished here.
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

	if (count > 0 && list == NULL)
		acm_stop("sceAcmBatchStartBuffers: a count of %u with no list (the console's answer is not known)\n",
			 count);
	uint32_t looked_at = count > 0 ? count : (list != NULL ? 1 : 0);
	for (uint32_t i = 0; i < looked_at; i++) {
		if (list[i] == NULL)
			acm_stop("sceAcmBatchStartBuffers: buffer %u of the list is null (the console's answer is not "
				 "known)\n", i);
		if (list[i]->offset != 0)
			stop_at_job(i, list[i]);
	}

	pthread_mutex_lock(&acm_lock);
	if (acm_last_batch == UINT32_MAX) {
		pthread_mutex_unlock(&acm_lock);
		acm_stop("sceAcmBatchStartBuffers: every batch number was handed out (numbers are not reused)\n");
	}
	uint32_t number = ++acm_last_batch;
	pthread_mutex_unlock(&acm_lock);
	if (error)
		memset(error, 0, sizeof *error);
	*batch = number;
	return 0;
}

/* sceAcmBatchWait(context, batch, timeout): context 0 or not live answers 0x81940002; otherwise 0.
 * Every batch the start numbered was finished there, so 0 for each, however often; a number the
 * start never gave stops the run (the console's answer is not known). The timeout's unit is not
 * known and nothing waits. Title D waits with 0xffffffff; title E's FMOD before each new job. */
int sceAcmBatchWait(uint32_t context, uint32_t batch, uint32_t timeout)
{
	ARIEL_CALL_HOT("%u, %u, %#x", context, batch, timeout);
	pthread_mutex_lock(&acm_lock);
	int live = live_slot(context) >= 0;
	int given = batch != 0 && batch <= acm_last_batch;
	pthread_mutex_unlock(&acm_lock);
	if (!live)
		return ACM_E_CONTEXT;
	if (!given)
		acm_stop("sceAcmBatchWait: batch %u was never given by sceAcmBatchStartBuffers (the console's answer "
			 "is not known)\n", batch);
	return 0;
}
