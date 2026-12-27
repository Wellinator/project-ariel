// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAudioOut2, the PS5's grain-based audio out (research/libSceAudioOut2-spec.md),
 * over the SDK's audio port (sdk/include/ariel/audio.h).
 *
 * The console model (AnyPS5 6c1efc7 src/AudioOut2Context.cpp, src/AudioOut2Port.cpp and its note
 * docs/dev/debt/libSceAudioOut.md, level 3): a title creates a context with a grain (num_grains
 * frames at 48000 Hz) and a queue depth, then ports on it, each with a data format. Every grain it
 * hands each port one buffer of PCM (port attribute 0, the buffer's address) and a gain per channel
 * (attribute 1); sceAudioOut2ContextAdvance completes a grain from every port, and
 * sceAudioOut2ContextPush queues it for the output. The console mixes the ports itself.
 *
 * Here (one mixer for every context, the author's decision of 2026-12-07; spec, "Several contexts:
 * one mixer"): the library, not a context, holds the process's one SDK audio port (decision 3A of
 * sdk/PROPOSAL-audio.md), opened stereo float with a block of AO2_BLOCK frames when the first
 * context is created and closed when the last one is destroyed; on the console the module is a
 * client of a system audio server that owns the output (AnyPS5's note libSceAudioOut.md:81, :137).
 * A buffer set on a port is copied at the set (AnyPS5's reading of titles: one clears its buffers
 * after the set), up to 16 per port; Advance mixes one copy of every port into a stereo grain,
 * folding wider formats to stereo (Ariel's fold from ITU-R BS.775-3, k_fold below; not the
 * console's downmix, which no source gives). Push writes
 * the oldest completed grain (or one it mixes when the title did not advance) into the context's
 * float stereo ring and waits while the ring holds 'depth' grains or more; one mixer thread takes
 * AO2_BLOCK frames from every ring (silence for an empty one), adds the system's speech, clamps and
 * writes the SDK port, whose write blocks until the device takes the block. So the device is the
 * one clock of every context, whatever its grain. The queue level counts the grains advanced and
 * not yet pushed plus the grains in the ring (the block the mixer is writing included), up to the
 * depth. Ariel's deviations (spec, "Deviations"): a non-blocking Push also waits; the contexts are
 * summed at unity gain, then clamped (no source gives the console's sum).
 *
 * Without a device (none named, busy) every context keeps time on its own clock, one grain per
 * Push, as before the mixer.
 *
 * The system's speech (libSceTextToSpeech2, sdk/PROPOSAL-text-to-speech.md amendment 1 (a)): with a
 * device the library is the consumer of the system audio source (system_audio.h), attached when it
 * opens the SDK port and detached when it closes it; the mixer adds the source's next frames into
 * each block outside g_lock, before the device write. Without a device the first context created
 * (while none holds it) is the consumer, takes the frames and drops them before its clock wait, so
 * the speech ends on the title's clock. The ring's lock is taken last; the speech follows the
 * title's pushes (a deviation: a console's system output does not depend on the title).
 *
 * What no source gives stops the run with a message.
 *
 * SPEECH_MUTATION (test builds only, system/Makefile): 0 in every real build; 1 the mixer does not
 * add the speech, 14 the clock path does not take it (system/test_tts2_engine.c).
 * AO2_MUTATION (the same): 1 the speaker report's arguments checked before the initialisation
 * (system/test_audio_out2.c).
 */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <ariel/audio.h>

#include "process.h"
#include "system_audio.h"

#ifndef SPEECH_MUTATION
#define SPEECH_MUTATION 0
#endif
#ifndef AO2_MUTATION
#define AO2_MUTATION 0
#endif

/* Error codes. 0x80260502 / 0x80260503: AnyPS5 AudioOut2Internal.hpp; 0x80268004, 0x80268001 and
 * 0x8026800E: PS5 firmware 13.60 measurements recorded in AnyPS5's note (Initialize repeat,
 * PortCreate format checks). */
#define AO2_ERROR_INVALID_ARGUMENT     ((int)0x80260502)
#define AO2_ERROR_INVALID_HANDLE       ((int)0x80260503)
#define AO2_ERROR_ALREADY_INITIALIZED  ((int)0x80268004)
#define AO2_ERROR_FORMAT_FLAG          ((int)0x80268001)  /* bit 7 without 8 channels */
#define AO2_ERROR_UNSUPPORTED_FORMAT   ((int)0x8026800E)

#define AO2_RATE           48000u
/* Ariel's own choices (research/clean-room/av-audio.md item 12, decided 2026-12-21; no source gives
 * the console's values): ContextResetParam's grain, the unit of the 13.60 module's low-latency path;
 * its 16 ports and depth of 1, the smallest that run titles A, D and F; QueryMemory's size, any
 * would do, since Ariel keeps nothing in the buffer */
#define AO2_DEFAULT_GRAIN  256u
#define AO2_DEFAULT_PORTS  16u
#define AO2_DEFAULT_DEPTH  1u
#define AO2_QUERY_MEMORY   0x10000u
#define AO2_MAX_CONTEXTS   32        /* the module's context table (AnyPS5's note on 4.03, rank 3) */
/* The bounds of the 13.60 module's low-latency path, as AnyPS5 reads it (1891347
 * src/AudioOut2Low.cpp:14-20, rank 4): max_ports <= 0x20, max_object_ports <= 0x80, queue_depth
 * <= 0x10 (0x80268001), num_grains 0x100..0x800 in steps of 0x100 (0x8026800d). The standard path's
 * checks have no source: Ariel answers no error from them, it sizes its tables from them and stops
 * the run on a context past them. */
#define AO2_MAX_BED_PORTS    0x20u
#define AO2_MAX_OBJECT_PORTS 0x80u
#define AO2_MAX_DEPTH        0x10u
#define AO2_GRAIN_UNIT       0x100u
#define AO2_MAX_GRAIN        0x800u
/* The mixer's block: 256 frames, the grain unit above, so it divides every grain a context may have
 * (256, 512 and 1024 seen: titles A, D and F) and a ring never splits a block. */
#define AO2_BLOCK            AO2_GRAIN_UNIT
/* A port handle: the context's slot in bits 8 and up, the port's slot in bits 0-7, plus 1 (a
 * context holds at most 0x20 + 0x80 = 160 ports) */
#define AO2_PORT_SHIFT     8
#define AO2_MAX_USERS      16
#define AO2_PORT_QUEUE     16        /* buffers kept per port between grains, the oldest dropped: Ariel's own choice (item 12) */
#define AO2_GRAIN_QUEUE    16        /* advanced grains not yet pushed */
#define AO2_CHANNELS_MAX   12

#define AO2_ATTR_DATA      0u
#define AO2_ATTR_VOLUME    1u

struct ao2_context_param {      /* AnyPS5 SceTypes.hpp AudioOut2ContextParam, 64 bytes */
	uint32_t max_ports;
	uint32_t max_object_ports;
	uint32_t guarantee_object_ports;
	uint32_t queue_depth;
	uint32_t num_grains;
	uint32_t flags;
	uint32_t reserved[10];
};

struct ao2_port_param {         /* AnyPS5 SceTypes.hpp AudioOut2PortParam, 64 bytes */
	uint16_t port_type;
	uint16_t pad;
	uint32_t data_format;
	uint32_t sampling_freq;
	uint32_t flags;
	uint64_t user_handle;
	uint32_t reserved[10];
};

struct ao2_attribute {          /* AnyPS5 SceTypes.hpp AudioOut2Attribute, 24 bytes */
	uint32_t attribute_id;
	int32_t reserved;
	const void *value;
	uint64_t value_size;
};

_Static_assert(sizeof(struct ao2_context_param) == 64, "AudioOut2ContextParam");
_Static_assert(sizeof(struct ao2_port_param) == 64, "AudioOut2PortParam");
_Static_assert(sizeof(struct ao2_attribute) == 24, "AudioOut2Attribute");

/* The stereo fold of a port, by its channel count (research/clean-room/av-audio.md 3.11; the
 * levels decided 2026-12-21). Channel orders: 8 = L R C LFE Ls Rs Lb Rb, 12 = the same and
 * Ltf Rtf Ltb Rtb. A mono port plays as it is on both sides (Ariel's own choice, as
 * libSceAudioOut's mono port). 8 channels: ITU-R BS.775-3 Annex 4, Table 2, the 3/2 to 2/0 rows
 * (L' = 1.0 L + 0.7071 C + 0.7071 Ls; R' = 1.0 R + 0.7071 C + 0.7071 Rs), the surround coefficient
 * on the back pair too (Ariel's own choice, BS.775 has no 7.1 source); ATSC A/52 (1995) 7.8.2 has
 * the same LoRo form with clev and slev 0.707 (code 00, Tables 5.4 and 5.5); the LFE left out
 * (BS.775-3 Annex 7 Appendix 1 section 5: "Typically, the LFE channel is not included in the
 * down-mix."). 12 channels:
 * each height channel at -3 dB into its own side (Ariel's own choice: no standard gives a 7.1.4
 * downmix). */
#define AO2_MINUS_3DB 0.70710678f
static const struct ao2_fold {
	uint32_t channels;
	float l[AO2_CHANNELS_MAX], r[AO2_CHANNELS_MAX];
} k_fold[] = {
	{ 1, { 1.0f }, { 1.0f } },
	{ 2, { 1.0f, 0.0f }, { 0.0f, 1.0f } },
	{ 8,
	  { 1.0f, 0.0f, AO2_MINUS_3DB, 0.0f, AO2_MINUS_3DB, 0.0f, AO2_MINUS_3DB, 0.0f },
	  { 0.0f, 1.0f, AO2_MINUS_3DB, 0.0f, 0.0f, AO2_MINUS_3DB, 0.0f, AO2_MINUS_3DB } },
	{ 12,
	  { 1.0f, 0.0f, AO2_MINUS_3DB, 0.0f, AO2_MINUS_3DB, 0.0f, AO2_MINUS_3DB, 0.0f,
	    AO2_MINUS_3DB, 0.0f, AO2_MINUS_3DB, 0.0f },
	  { 0.0f, 1.0f, AO2_MINUS_3DB, 0.0f, 0.0f, AO2_MINUS_3DB, 0.0f, AO2_MINUS_3DB,
	    0.0f, AO2_MINUS_3DB, 0.0f, AO2_MINUS_3DB } },
};

struct ao2_port;
struct ao2_context {
	int used;
	uint32_t grain, depth;
	uint32_t nports;                 /* max_ports + max_object_ports: the context's port slots */
	struct ao2_port *ports;
	float *done;                     /* AO2_GRAIN_QUEUE stereo grains completed by Advance */
	uint32_t done_head, done_count;
	/* with a device: the ring the mixer reads, (depth + 1) grains of float stereo frames */
	float *ring, *scratch;           /* scratch: one grain, Push's */
	uint32_t cap, head, count;       /* in frames; head and count move by AO2_BLOCK */
	int in_block;                    /* the mixer is writing the block at head */
	/* without a device: the clock */
	struct timespec next;
	uint32_t pushing;                /* grains a Push took and the clock has not let go yet */
	int speech;                      /* the consumer of the system's speech (system_audio.h) */
	uint64_t pushes, advances, empty_grains, vibration_grains, silent_blocks;
};

struct ao2_port {
	int used;
	uint32_t context;                /* index + 1 */
	uint16_t type;
	uint32_t format, channels, bytes;  /* bytes per sample */
	int fold;
	float volume[AO2_CHANNELS_MAX];
	uint8_t *queue;                  /* AO2_PORT_QUEUE grains as set */
	uint32_t head, count;
	uint64_t sets, dropped;
	uint32_t ignored;                /* attributes logged as ignored (the first 4 are printed) */
	unsigned dbg_printed;            /* ARIEL_AO2_DEBUG: set_data samples printed */
	int ambisonic;                   /* object port: ACN channel from attribute 8 (0x40 + index), -1 none */
	int is_object;                   /* port type's high byte 1: an AudioOut2 object port */
	double dbg_sq;                   /* ARIEL_AO2_DEBUG: sample energy in the current report second */
	uint64_t dbg_n;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_mix_cond = PTHREAD_COND_INITIALIZER;   /* the mixer waits: a ring has a block */
static pthread_cond_t g_room_cond = PTHREAD_COND_INITIALIZER;  /* Push and Destroy wait: a block written */
static pthread_cond_t g_out_cond = PTHREAD_COND_INITIALIZER;   /* ContextCreate waits: the output closed */
static int g_initialized;
static uint64_t g_users[AO2_MAX_USERS], g_next_user = 1;
static struct ao2_context g_ctx[AO2_MAX_CONTEXTS];
static unsigned g_ignored_log, g_attr9_log;
static uint32_t g_gen[AO2_MAX_CONTEXTS];      /* a slot's creations, so a waiting Push sees its context go */

/* The process's output: none while no context lives; the SDK port, or no device (every context on
 * its own clock) from the first context created to the last one destroyed; closing from the last
 * Destroy's start (while it waits for the mixer's write) until it has detached the speech and
 * closed the SDK port outside g_lock (the close drains the device),
 * so a ContextCreate in that time waits for the port instead of finding it still in use (the SDK
 * keeps one, sdk/src/audio.c ariel_audio_out_open's PORT_FULL). */
enum { OUT_NONE, OUT_DEVICE, OUT_CLOCK, OUT_CLOSING };
static int g_out_state;
static int32_t g_out = -1;
static int g_out_speech;                      /* the mixer is the consumer of the system's speech */
static int g_live;                            /* contexts alive */
static int g_writing;                         /* the mixer is in a device write */
static pid_t g_mixer_pid;                     /* the process whose mixer thread runs (0: none) */
static uint64_t g_blocks;

/* ARIEL_AO2_DEBUG=1: one [ao2dbg] summary a second (rates, ring, sample peak/RMS/clipping).
 * ARIEL_AO2_DUMP=FILE: raw float32 stereo at 48 kHz of the clamped mix the device is given. */
struct ao2_dbg {
	int on, fd;
	uint64_t last_ns;
	uint64_t n_blocks, n_pushes, n_advances, n_gets, n_sets_data, n_sets_vol;
	uint64_t n_clip, n_nan, n_samples, n_grains, n_ports_used, n_ports_max;
	double sum_sq, peak;
	uint64_t last_blocks, last_pushes, last_advances, last_gets, last_sets_data, last_sets_vol;
	uint64_t last_clip, last_nan, last_samples, last_grains, last_ports;
};
static struct ao2_dbg g_dbg = { .fd = -1 };
static pthread_once_t g_dbg_once = PTHREAD_ONCE_INIT;

static uint64_t mono_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static void dbg_init(void)
{
	const char *e = getenv("ARIEL_AO2_DEBUG");
	g_dbg.on = e && *e && strcmp(e, "0") != 0;
	const char *p = getenv("ARIEL_AO2_DUMP");
	if (p && *p) {
		g_dbg.fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (g_dbg.fd < 0)
			printf("[ao2dbg] cannot open dump %s: %s\n", p, strerror(errno));
		else
			g_dbg.on = 1;
	}
	g_dbg.last_ns = mono_ns();
	if (g_dbg.on)
		printf("[ao2dbg] on dump=%s\n", g_dbg.fd >= 0 ? p : "-");
}

static struct ao2_context *ctx_of(uint64_t handle)
{
	if (handle == 0 || handle > AO2_MAX_CONTEXTS || !g_ctx[handle - 1].used)
		return NULL;
	return &g_ctx[handle - 1];
}

static struct ao2_port *port_of(uint64_t handle)
{
	if (handle == 0)
		return NULL;
	uint64_t ci = (handle - 1) >> AO2_PORT_SHIFT, slot = (handle - 1) & ((1u << AO2_PORT_SHIFT) - 1);
	if (ci >= AO2_MAX_CONTEXTS || !g_ctx[ci].used || slot >= g_ctx[ci].nports || !g_ctx[ci].ports[slot].used)
		return NULL;
	return &g_ctx[ci].ports[slot];
}

/* ---- the mixer: one block from every context's ring, the speech, the SDK port ---- */

static void *mixer(void *arg)
{
	static float block[AO2_BLOCK * 2];
	pthread_mutex_lock(&g_lock);
	for (;;) {
		int any = 0;
		for (int i = 0; g_out >= 0 && i < AO2_MAX_CONTEXTS; i++)
			any |= g_ctx[i].used && g_ctx[i].ring && g_ctx[i].count >= AO2_BLOCK;
		if (!any) {
			pthread_cond_wait(&g_mix_cond, &g_lock);
			continue;
		}
		memset(block, 0, sizeof block);
		for (int i = 0; i < AO2_MAX_CONTEXTS; i++) {
			struct ao2_context *c = &g_ctx[i];
			if (!c->used || !c->ring)
				continue;
			if (c->count < AO2_BLOCK) {     /* nothing pushed: silence for this context */
				c->silent_blocks++;
				if (c->silent_blocks == 1 || (c->silent_blocks >= 4096 && !(c->silent_blocks & (c->silent_blocks - 1))))
					printf("[audioout2] context %d: %llu blocks of %u frames mixed as silence (its ring was empty)\n",
					       i + 1, (unsigned long long)c->silent_blocks, AO2_BLOCK);
				continue;
			}
			float *src = c->ring + (size_t)c->head * 2;   /* a block never wraps: cap and head are
				                                                     * multiples of AO2_BLOCK */
			for (uint32_t k = 0; k < AO2_BLOCK * 2; k++)
				block[k] += src[k];
			c->in_block = 1;
		}
		int32_t out = g_out;
		int speech = g_out_speech;
		g_writing = 1;
		pthread_mutex_unlock(&g_lock);

		if (speech && SPEECH_MUTATION != 1)
			ariel_sysaudio_mix(block, AO2_BLOCK);
		const bool dbg = g_dbg.on;
		float dbg_peak = 0;
		double dbg_sq = 0;
		uint64_t dbg_clip = 0, dbg_nan = 0;
		if (dbg) {
			for (uint32_t k = 0; k < AO2_BLOCK * 2; k++) {
				const float v = block[k];
				if (v != v) {
					dbg_nan++;
					continue;
				}
				const float a = v < 0 ? -v : v;
				if (a > dbg_peak)
					dbg_peak = a;
				if (a > 1.0f)
					dbg_clip++;
				dbg_sq += (double)v * (double)v;
			}
		}
		/* the sum's gain: unity, then a clamp (no source gives the console's; spec, "Deviations") */
		for (uint32_t k = 0; k < AO2_BLOCK * 2; k++)
			block[k] = block[k] > 1.0f ? 1.0f : block[k] < -1.0f ? -1.0f : block[k];
		if (g_dbg.fd >= 0) {
			const uint8_t *p = (const uint8_t *)block;
			size_t left = sizeof block;
			while (left > 0) {
				const ssize_t n = write(g_dbg.fd, p, left);
				if (n <= 0)
					break;
				p += n;
				left -= (size_t)n;
			}
		}
		int32_t r = ariel_audio_out_output(out, block);

		pthread_mutex_lock(&g_lock);
		g_writing = 0;
		if (r < 0) {
			pthread_mutex_unlock(&g_lock);
			ariel_stop("libSceAudioOut2's mixer: the SDK audio port failed\n");
		}
		for (int i = 0; i < AO2_MAX_CONTEXTS; i++) {
			struct ao2_context *c = &g_ctx[i];
			if (c->used && c->in_block) {   /* the device took it: room in the ring */
				c->head = (c->head + AO2_BLOCK) % c->cap;
				c->count -= AO2_BLOCK;
				c->in_block = 0;
			}
		}
		g_blocks++;
		if (dbg) {
			g_dbg.n_blocks++;
			g_dbg.n_samples += AO2_BLOCK * 2u;
			g_dbg.n_clip += dbg_clip;
			g_dbg.n_nan += dbg_nan;
			g_dbg.sum_sq += dbg_sq;
			if (dbg_peak > g_dbg.peak)
				g_dbg.peak = dbg_peak;
			const uint64_t now = mono_ns();
			if (now - g_dbg.last_ns >= 1000000000ull) {
				const double dt = (double)(now - g_dbg.last_ns) / 1e9;
				const uint64_t dsamp = g_dbg.n_samples - g_dbg.last_samples;
				printf("[ao2dbg] %.2fs blocks=%.1f/s pushes=%.1f/s advances=%.1f/s gets=%.1f/s "
				       "sets_data=%.1f/s sets_vol=%.1f/s grains=%.1f/s ports/grain=%.2f peak=%.3f "
				       "rms=%.4f clip=%.2f%% nan=%llu", dt,
				       (double)(g_dbg.n_blocks - g_dbg.last_blocks) / dt,
				       (double)(g_dbg.n_pushes - g_dbg.last_pushes) / dt,
				       (double)(g_dbg.n_advances - g_dbg.last_advances) / dt,
				       (double)(g_dbg.n_gets - g_dbg.last_gets) / dt,
				       (double)(g_dbg.n_sets_data - g_dbg.last_sets_data) / dt,
				       (double)(g_dbg.n_sets_vol - g_dbg.last_sets_vol) / dt,
				       (double)(g_dbg.n_grains - g_dbg.last_grains) / dt,
				       (g_dbg.n_grains - g_dbg.last_grains) ?
				       (double)(g_dbg.n_ports_used - g_dbg.last_ports) /
				       (double)(g_dbg.n_grains - g_dbg.last_grains) : 0.0,
				       (double)g_dbg.peak,
				       dsamp ? sqrt(g_dbg.sum_sq / (double)dsamp) : 0.0,
				       dsamp ? 100.0 * (double)(g_dbg.n_clip - g_dbg.last_clip) / (double)dsamp : 0.0,
				       (unsigned long long)(g_dbg.n_nan - g_dbg.last_nan));
				for (int i = 0; i < AO2_MAX_CONTEXTS; i++) {
					struct ao2_context *c = &g_ctx[i];
					if (!c->used)
						continue;
					int ambi = 0, ambi_nz = 0;
					double main_sq = 0, pad_sq = 0, ambi_sq = 0;
					uint64_t main_n = 0, pad_n = 0, ambi_n = 0;
					double ord_sq[6] = { 0 };
					uint64_t ord_n[6] = { 0 };
					for (uint32_t k = 0; k < c->nports; k++) {
						struct ao2_port *q = &c->ports[k];
						if (!q->used)
							continue;
						if (q->ambisonic >= 0) {
							ambi++;
							if (q->dbg_n && sqrt(q->dbg_sq / (double)q->dbg_n) > 0.0005)
								ambi_nz++;
							ambi_sq += q->dbg_sq;
							ambi_n += q->dbg_n;
							int acn = q->ambisonic, ord = 0;
							while (ord < 5 && acn >= (ord + 1) * (ord + 1))
								ord++;
							ord_sq[ord] += q->dbg_sq;
							ord_n[ord] += q->dbg_n;
						} else if (q->type == 0) {
							main_sq += q->dbg_sq;
							main_n += q->dbg_n;
						} else if (q->type == 3) {
							pad_sq += q->dbg_sq;
							pad_n += q->dbg_n;
						}
						q->dbg_sq = 0;
						q->dbg_n = 0;
					}
					printf(" ctx%d ring=%u/%u done=%u silent=%llu empty=%llu vib=%llu ambi=%d "
					       "pushes=%llu adv=%llu rms(main=%.4f pad=%.4f ambi=%.4f nz=%d) "
					       "o0=%.4f o1=%.4f o2=%.4f o3=%.4f o4=%.4f o5=%.4f",
					       i + 1, c->count, c->cap, c->done_count,
					       (unsigned long long)c->silent_blocks,
					       (unsigned long long)c->empty_grains,
					       (unsigned long long)c->vibration_grains, ambi,
					       (unsigned long long)c->pushes, (unsigned long long)c->advances,
					       main_n ? sqrt(main_sq / (double)main_n) : 0.0,
					       pad_n ? sqrt(pad_sq / (double)pad_n) : 0.0,
					       ambi_n ? sqrt(ambi_sq / (double)ambi_n) : 0.0, ambi_nz,
					       ord_n[0] ? sqrt(ord_sq[0] / (double)ord_n[0]) : 0.0,
					       ord_n[1] ? sqrt(ord_sq[1] / (double)ord_n[1]) : 0.0,
					       ord_n[2] ? sqrt(ord_sq[2] / (double)ord_n[2]) : 0.0,
					       ord_n[3] ? sqrt(ord_sq[3] / (double)ord_n[3]) : 0.0,
					       ord_n[4] ? sqrt(ord_sq[4] / (double)ord_n[4]) : 0.0,
					       ord_n[5] ? sqrt(ord_sq[5] / (double)ord_n[5]) : 0.0);
				}
				printf("\n");
				g_dbg.last_ns = now;
				g_dbg.last_blocks = g_dbg.n_blocks;
				g_dbg.last_pushes = g_dbg.n_pushes;
				g_dbg.last_advances = g_dbg.n_advances;
				g_dbg.last_gets = g_dbg.n_gets;
				g_dbg.last_sets_data = g_dbg.n_sets_data;
				g_dbg.last_sets_vol = g_dbg.n_sets_vol;
				g_dbg.last_clip = g_dbg.n_clip;
				g_dbg.last_nan = g_dbg.n_nan;
				g_dbg.last_samples = g_dbg.n_samples;
				g_dbg.last_grains = g_dbg.n_grains;
				g_dbg.last_ports = g_dbg.n_ports_used;
				g_dbg.peak = 0;
				g_dbg.sum_sq = 0;
			}
		}
		pthread_cond_broadcast(&g_room_cond);
	}
	return arg;
}

/* fork: the child has no mixer thread; the next call that needs one starts it (the tests fork) */
static void atfork_prepare(void) { pthread_mutex_lock(&g_lock); }
static void atfork_parent(void) { pthread_mutex_unlock(&g_lock); }
static void atfork_child(void)
{
	pthread_cond_init(&g_mix_cond, NULL);
	pthread_cond_init(&g_room_cond, NULL);
	pthread_cond_init(&g_out_cond, NULL);
	g_mixer_pid = 0;
	g_writing = 0;
	if (g_out_state == OUT_CLOSING)   /* the parent's last Destroy closes; nobody here would clear it */
		g_out_state = OUT_NONE;
	for (int i = 0; i < AO2_MAX_CONTEXTS; i++)
		g_ctx[i].in_block = 0;       /* a block the parent's mixer was writing is mixed again */
	pthread_mutex_unlock(&g_lock);
}
static pthread_once_t g_atfork_once = PTHREAD_ONCE_INIT;
static void atfork_register(void) { pthread_atfork(atfork_prepare, atfork_parent, atfork_child); }

/* the mixer thread, once per process; it outlives the SDK port and waits while there is none.
 * Under g_lock. */
static void ensure_mixer(void)
{
	if (g_mixer_pid == getpid())
		return;
	pthread_once(&g_atfork_once, atfork_register);
	pthread_t t;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	int r = pthread_create(&t, &a, mixer, NULL);
	pthread_attr_destroy(&a);
	if (r) {
		pthread_mutex_unlock(&g_lock);
		ariel_stop("libSceAudioOut2: the mixer thread could not be started\n");
	}
	g_mixer_pid = getpid();
}

/* sceAudioOut2Initialize(): a repeat answers 0x80268004 (firmware 13.60, AnyPS5's note). */
int sceAudioOut2Initialize(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int r = g_initialized ? AO2_ERROR_ALREADY_INITIALIZED : 0;
	g_initialized = 1;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* sceAudioOut2UserCreate(user id, *handle): handles from 1 (AnyPS5); a null pointer answers
 * 0x80260502. The user id is not checked (AnyPS5 ignores it; the console's check is not known). */
int sceAudioOut2UserCreate(uint32_t user_id, uint64_t *handle)
{
	ARIEL_CALL("%#x, %p", user_id, (void *)handle);
	if (!handle)
		return AO2_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_lock);
	int i;
	for (i = 0; i < AO2_MAX_USERS && g_users[i]; i++)
		;
	if (i == AO2_MAX_USERS) {
		/* table full: still hand out a fresh handle (UserGetSupportedAttributes takes any) */
		static bool said;
		if (!said) {
			said = true;
			printf("[audioout2] user: more than %d users; extra handles are not tracked\n", AO2_MAX_USERS);
		}
		*handle = g_next_user++;
		pthread_mutex_unlock(&g_lock);
		return 0;
	}
	g_users[i] = g_next_user++;
	*handle = g_users[i];
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* sceAudioOut2UserDestroy(handle): 0 whether or not the handle is known (AnyPS5). */
int sceAudioOut2UserDestroy(uint64_t handle)
{
	ARIEL_CALL("%#llx", (unsigned long long)handle);
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < AO2_MAX_USERS; i++)
		if (handle && g_users[i] == handle)
			g_users[i] = 0;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* sceAudioOut2ContextResetParam(*param): zero, 16 ports, queue depth 1, 256-frame grains
 * (Ariel's own choices, AO2_DEFAULT_*; the console's defaults are not known). */
int sceAudioOut2ContextResetParam(struct ao2_context_param *p)
{
	ARIEL_CALL("%p", (void *)p);
	if (!p)
		return AO2_ERROR_INVALID_ARGUMENT;
	memset(p, 0, sizeof(*p));
	p->max_ports = AO2_DEFAULT_PORTS;
	p->queue_depth = AO2_DEFAULT_DEPTH;
	p->num_grains = AO2_DEFAULT_GRAIN;
	return 0;
}

int sceAudioOut2ContextQueryMemory(const struct ao2_context_param *p, uint64_t *size)
{
	ARIEL_CALL("%p, %p", (const void *)p, (void *)size);
	if (!p || !size)
		return AO2_ERROR_INVALID_ARGUMENT;
	*size = AO2_QUERY_MEMORY;
	return 0;
}

/* sceAudioOut2ContextCreate(*param, buffer, size, *handle). The first context opens the process's
 * output (the SDK port, for the mixer); without a device (none named, busy) every context keeps
 * time with its own clock until the last one is destroyed. */
int sceAudioOut2ContextCreate(const struct ao2_context_param *p, void *buffer, uint64_t size,
                              uint64_t *handle)
{
	ARIEL_CALL("%p, %p, %#llx, %p", (const void *)p, buffer, (unsigned long long)size, (void *)handle);
	pthread_once(&g_dbg_once, dbg_init);
	if (!p || !handle)
		return AO2_ERROR_INVALID_ARGUMENT;
	printf("[audioout2] context: max_ports %u, object ports %u (%u guaranteed), queue depth %u, grain %u, flags %#x\n",
	       p->max_ports, p->max_object_ports, p->guarantee_object_ports, p->queue_depth, p->num_grains, p->flags);
	uint32_t grain = p->num_grains ? p->num_grains : AO2_DEFAULT_GRAIN;
	uint32_t depth = p->queue_depth ? p->queue_depth : 1;
	if (grain % AO2_GRAIN_UNIT || grain > AO2_MAX_GRAIN) {
		uint32_t want = grain;
		if (grain < AO2_GRAIN_UNIT)
			grain = AO2_GRAIN_UNIT;
		else if (grain > AO2_MAX_GRAIN)
			grain = AO2_MAX_GRAIN;
		else
			grain = (grain + AO2_GRAIN_UNIT - 1u) & ~(AO2_GRAIN_UNIT - 1u);
		printf("[audioout2] context: grain %u rounded to %u (accepted instead of refused)\n", want, grain);
	}
	if (p->max_ports > AO2_MAX_BED_PORTS || p->max_object_ports > AO2_MAX_OBJECT_PORTS || depth > AO2_MAX_DEPTH) {
		printf("[audioout2] context: limits beyond the low-latency path (%u/%u ports, depth %u): accepted\n",
		       p->max_ports, p->max_object_ports, depth);
		if (depth > 64u)
			depth = 64u;
	}
	/* Several contexts: the module keeps a table of 32 (AnyPS5's note on firmware 4.03, Terminate
	 * walks 32 slots, rank 3); one more has no source for its answer and stops. Every context's
	 * sound goes to the one mixer (the head of this file). */
	pthread_mutex_lock(&g_lock);
	while (g_out_state == OUT_CLOSING)      /* the last Destroy is closing the SDK port */
		pthread_cond_wait(&g_out_cond, &g_lock);
	int i;
	for (i = 0; i < AO2_MAX_CONTEXTS && g_ctx[i].used; i++)
		;
	if (i == AO2_MAX_CONTEXTS) {
		pthread_mutex_unlock(&g_lock);
		printf("[audioout2] context: all %d slots are in use; refusing the new context\n", AO2_MAX_CONTEXTS);
		*handle = (uint64_t)-1;
		return AO2_ERROR_INVALID_ARGUMENT;
	}
	if (g_out_state == OUT_NONE) {
		ariel_audio_out_init();
		g_out = ariel_audio_out_open(ARIEL_AUDIO_OUT_TYPE_MAIN, 0, AO2_BLOCK, AO2_RATE,
		                             ARIEL_AUDIO_OUT_FORMAT_FLOAT_STEREO);
		if (g_out >= 0) {
			g_out_state = OUT_DEVICE;
			g_out_speech = ariel_sysaudio_attach();
		} else {
			printf("[audioout2] no audio device (%#x): every context keeps time with its own clock, nothing is heard\n",
			       (unsigned)g_out);
			g_out_state = OUT_CLOCK;
			g_out = -1;
		}
	}
	struct ao2_context *c = &g_ctx[i];
	memset(c, 0, sizeof(*c));
	c->grain = grain;
	c->depth = depth;
	/* the ports: max_ports plus max_object_ports slots (the low-latency path's memory holds
	 * max_ports + max_object_ports ports, AudioOut2Low.cpp:23); which port type is an object
	 * port has no source, so any port takes a slot of the sum */
	c->nports = p->max_ports + p->max_object_ports;
	if (c->nports > 256u) {
		printf("[audioout2] context: %u ports clamped to 256\n", c->nports);
		c->nports = 256u;
	}
	c->done = calloc((size_t)AO2_GRAIN_QUEUE * grain * 2, sizeof(float));
	c->ports = c->nports ? calloc(c->nports, sizeof(*c->ports)) : NULL;
	if (g_out_state == OUT_DEVICE) {
		c->cap = (depth + 1) * grain;   /* a Push waits for a grain's room, then while 'depth' grains wait */
		c->ring = calloc((size_t)c->cap * 2, sizeof(float));
		c->scratch = calloc((size_t)grain * 2, sizeof(float));
	}
	if (!c->done || (c->nports && !c->ports) || (g_out_state == OUT_DEVICE && (!c->ring || !c->scratch))) {
		pthread_mutex_unlock(&g_lock);
		ariel_stop("sceAudioOut2ContextCreate: out of memory\n");
	}
	c->used = 1;
	g_gen[i]++;
	g_live++;
	if (g_out_state == OUT_DEVICE) {
		ensure_mixer();
	} else {
		int held = 0;
		for (int k = 0; k < AO2_MAX_CONTEXTS; k++)
			held |= k != i && g_ctx[k].used && g_ctx[k].speech;
		clock_gettime(CLOCK_MONOTONIC, &c->next);
		c->speech = held ? 0 : ariel_sysaudio_attach();
	}
	*handle = (uint64_t)i + 1;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

static void free_ports(struct ao2_context *c)
{
	for (uint32_t k = 0; k < c->nports; k++)
		free(c->ports[k].queue);
	free(c->ports);
}

int sceAudioOut2ContextDestroy(uint64_t handle)
{
	ARIEL_CALL("%#llx", (unsigned long long)handle);
	pthread_mutex_lock(&g_lock);
	struct ao2_context *c = ctx_of(handle);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_HANDLE;
	}
	printf("[audioout2] context destroyed after %llu pushes, %llu advances, %llu port grains without data, "
	       "%llu blocks mixed as silence\n", (unsigned long long)c->pushes, (unsigned long long)c->advances,
	       (unsigned long long)c->empty_grains, (unsigned long long)c->silent_blocks);
	int speech = c->speech;
	free_ports(c);
	free(c->done);
	free(c->ring);           /* the mixer reads a ring only under g_lock */
	free(c->scratch);
	memset(c, 0, sizeof(*c));
	g_live--;
	pthread_cond_broadcast(&g_room_cond);   /* a Push waiting on this context returns */
	int32_t sdk = -1;
	int last = g_live == 0;
	if (last) {             /* the last one: the output closes */
		int device = g_out_state == OUT_DEVICE;
		g_out_state = OUT_CLOSING;   /* before the wait below drops g_lock: a ContextCreate in it waits
		                              * too, it does not take the port about to close */
		if (device) {
			while (g_writing)
				pthread_cond_wait(&g_room_cond, &g_lock);
			sdk = g_out;
			speech |= g_out_speech;
		}
		g_out = -1;
		g_out_speech = 0;
	}
	pthread_mutex_unlock(&g_lock);
	if (speech)     /* a named stop while the system is speaking (system_audio.h) */
		ariel_sysaudio_detach("sceAudioOut2ContextDestroy");
	if (sdk >= 0)
		ariel_audio_out_close(sdk);
	if (last) {
		pthread_mutex_lock(&g_lock);
		g_out_state = OUT_NONE;
		pthread_cond_broadcast(&g_out_cond);
		pthread_mutex_unlock(&g_lock);
	}
	return 0;
}

/* sceAudioOut2PortCreate(context, *param, *handle). The format checks are firmware 13.60's for the
 * main type (AnyPS5's note): bits 8-11 the channels (1, 2, 8 or 12), bits 0-6 the sample type (0
 * or 1), bit 7 only with 8 channels; a refusal writes -1 to the handle. Type 0 float, type 1 S16
 * is AnyPS5's reading, not measured. Port types: 0 (main) and 1 play in the main mix, as AnyPS5
 * routes every type but its controller ones (3 speaker, 6 vibration); libSceAudioOut calls its type
 * 1 BGM (AnyPS5 AudioOut.cpp), whether AudioOut2's 1 is the same is not known. Type 1 takes the
 * main type's format checks (not measured for it). Other types stop the run. */
int sceAudioOut2PortCreate(uint64_t context, const struct ao2_port_param *p, uint64_t *handle)
{
	ARIEL_CALL("%#llx, %p, %p", (unsigned long long)context, (const void *)p, (void *)handle);
	pthread_mutex_lock(&g_lock);
	struct ao2_context *c = ctx_of(context);
	pthread_mutex_unlock(&g_lock);
	if (!c)
		return AO2_ERROR_INVALID_HANDLE;
	if (!p || !handle)
		return AO2_ERROR_INVALID_ARGUMENT;
	printf("[audioout2] port: type %#x, format %#x, %u Hz, flags %#x, user %#llx\n", p->port_type,
	       p->data_format, p->sampling_freq, p->flags, (unsigned long long)p->user_handle);
	uint32_t channels = p->data_format >> 8 & 0xf, type = p->data_format & 0x7f;
	int fold = -1;
	for (int k = 0; k < (int)(sizeof(k_fold) / sizeof(k_fold[0])); k++)
		if (k_fold[k].channels == channels)
			fold = k;
	/* the controller's ports (AnyPS5 src/AudioOut2PadMix.hpp:7-8, AudioOut2PadMix.cpp:50-54): type 3
	 * the pad's speaker, type 6 its vibration (the DualSense takes haptics as audio), each with 1 or
	 * 2 channels. Ariel has no output to the pad yet: the speaker plays in the main mix (AnyPS5's
	 * fallback with no pad device, gain 1), the vibration is taken from the queue and dropped (AnyPS5
	 * drops it with no pad device: AudioOut2Port.cpp:147-151) */
	/* port_type is a bitfield in practice: title F passes 0x100 for an object/mono port. The low
	 * byte names the kind (0 main, 1 BGM, 3 pad speaker, 6 pad vibration); every other kind and
	 * any flag bits play in the main stereo mix. */
	uint32_t ptype = p->port_type & 0xffu;
	bool pad_port = (ptype == 3 || ptype == 6) && (channels == 1 || channels == 2);
	if (p->port_type > 1 && !pad_port)
		printf("[audioout2] port type %#x: played in the main mix (low byte %u)\n", p->port_type, ptype);
	if (ptype == 6)
		printf("[audioout2] port type 6: the controller's vibration; no haptics output yet, its samples are "
		       "dropped\n");
	if ((p->data_format & 0x80) && channels != 8) {
		*handle = (uint64_t)-1;
		return AO2_ERROR_FORMAT_FLAG;
	}
	if (fold < 0 || type > 1) {
		*handle = (uint64_t)-1;
		return AO2_ERROR_UNSUPPORTED_FORMAT;
	}
	/* bit 7 with 8 channels (title F's Wwise port, 0x880): firmware 13.60 accepts it (AnyPS5 1891347
	 * tests/AudioOut2PortLayouts.cpp:366 and its note libSceAudioOut.md:120, rank 3), what it changes
	 * has no source. Ariel reads the plain 8-channel layout and folds it like any 8-channel port (the
	 * author's decision of 2026-12-07, a known deviation). The only hint is the PS4's "_8CH_Std"
	 * formats, the surround pairs 4-5 and 6-7 swapped (shadPS4 8317cf4
	 * src/core/libraries/audio/audioout.cpp:98-101): under this fold both pairs go to their own side
	 * at -3 dB, so that swap would not be heard. */
	if (p->data_format & 0x80)
		printf("[audioout2] format bit 7 with 8 channels: read as the plain 8-channel layout (no source "
		       "gives its meaning)\n");
	if (p->sampling_freq != AO2_RATE)
		printf("[audioout2] port: %u Hz accepted, played at the mixer's %u Hz (no resampling)\n", p->sampling_freq,
		       AO2_RATE);
	pthread_mutex_lock(&g_lock);
	if (ctx_of(context) != c) {     /* destroyed meanwhile */
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_HANDLE;
	}
	/* a slot of the context's max_ports + max_object_ports (ContextCreate) */
	uint32_t free_k;
	for (free_k = 0; free_k < c->nports && c->ports[free_k].used; free_k++)
		;
	if (free_k == c->nports) {
		/* grow the table past the declared port count, up to the handle's 8-bit slot space */
		if (c->nports >= 256u) {
			pthread_mutex_unlock(&g_lock);
			printf("[audioout2] port: all 256 slots in use; refusing the new port\n");
			*handle = (uint64_t)-1;
			return AO2_ERROR_INVALID_ARGUMENT;
		}
		struct ao2_port *np = realloc(c->ports, (size_t)(c->nports + 1u) * sizeof(*np));
		if (!np) {
			pthread_mutex_unlock(&g_lock);
			*handle = (uint64_t)-1;
			return AO2_ERROR_INVALID_ARGUMENT;
		}
		c->ports = np;
		memset(&c->ports[c->nports], 0, sizeof(c->ports[0]));
		printf("[audioout2] port: grown past the declared %u slots to %u\n", c->nports, c->nports + 1u);
		free_k = c->nports++;
	}
	struct ao2_port *q = &c->ports[free_k];
	memset(q, 0, sizeof(*q));
	q->bytes = type == 1 ? 2 : 4;
	q->queue = calloc((size_t)AO2_PORT_QUEUE * c->grain * channels, q->bytes);
	if (!q->queue) {
		pthread_mutex_unlock(&g_lock);
		ariel_stop("sceAudioOut2PortCreate: out of memory\n");
	}
	q->used = 1;
	q->context = (uint32_t)context;
	q->type = ptype;
	q->format = p->data_format;
	q->channels = channels;
	q->fold = fold;
	q->ambisonic = -1;
	q->is_object = (p->port_type >> 8) == 1u;
	for (uint32_t ch = 0; ch < AO2_CHANNELS_MAX; ch++)
		q->volume[ch] = 1.0f;
	*handle = ((context - 1) << AO2_PORT_SHIFT | free_k) + 1;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int sceAudioOut2PortDestroy(uint64_t handle)
{
	ARIEL_CALL("%#llx", (unsigned long long)handle);
	pthread_mutex_lock(&g_lock);
	struct ao2_port *q = port_of(handle);
	if (!q) {
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_HANDLE;
	}
	free(q->queue);
	memset(q, 0, sizeof(*q));
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* the port's state, 64 bytes (AnyPS5 SceTypes.hpp:553-562): output, channels, volume, reroute
 * counter, flags, reserved */
struct ao2_port_state {
	uint16_t output;
	uint8_t channels, pad1;
	int16_t volume;
	uint16_t reroute_counter;
	uint32_t flags, pad2;
	uint64_t reserved[6];
};
_Static_assert(sizeof(struct ao2_port_state) == 64, "SceAudioOut2PortState");
_Static_assert(offsetof(struct ao2_port_state, flags) == 8, "SceAudioOut2PortState.flags");

/* sceAudioOut2PortGetState(port, *state): the handle is checked before the pointer. The rule of
 * libSceAudioOut's port state (research/clean-room/av-audio.md 3.10 and item 8, decided
 * 2026-12-21): the main-mix ports (types 0, 1) output 1 (primary) with the channels of the port's
 * data format; the pad's speaker (type 3) and vibration (type 6) the controller's output 0x04 with
 * 1 channel; volume -1 (a payload on a PS5 read -1 on its main ports) except the pad speaker's 127;
 * reroute counter and flags 0, the rest zero. Title C reads flags bit 0 (call at
 * eboot+0x6878a36); what the bit means is not known. */
int sceAudioOut2PortGetState(uint64_t handle, struct ao2_port_state *state)
{
	ARIEL_CALL("%#llx, %p", (unsigned long long)handle, (void *)state);
	pthread_mutex_lock(&g_lock);
	struct ao2_port *q = port_of(handle);
	uint32_t channels = q ? q->channels : 0;
	int type = q ? q->type : -1;
	pthread_mutex_unlock(&g_lock);
	if (!q)
		return AO2_ERROR_INVALID_HANDLE;
	if (!state)
		return AO2_ERROR_INVALID_ARGUMENT;
	memset(state, 0, sizeof *state);
	bool pad = type == 3 || type == 6;
	state->output = pad ? 0x04 : 0x01;
	state->channels = (uint8_t)(pad ? 1 : channels);
	state->volume = type == 3 ? 127 : -1;
	return 0;
}

/* sceAudioOut2PortSetAttributes(port, *attributes, count): attribute 0's value holds the grain's
 * buffer address, copied now (a null address sets nothing); its size is 8 (titles A and D, AnyPS5,
 * rank 4) or the grain's bytes (title F's main sound, eboot.bin+0x68054e0: the address in an 8-byte
 * slot, the size the buffer's; rank 5, a shipped title's only main path, so the console takes that
 * size too). Another size has no source and stops. Attribute 1 one float gain
 * per channel. Other ids are logged and ignored, as AnyPS5 does. */
int sceAudioOut2PortSetAttributes(uint64_t handle, const struct ao2_attribute *a, uint32_t num)
{
	ARIEL_CALL_HOT("%#llx, %p, %u", (unsigned long long)handle, (const void *)a, num);
	pthread_mutex_lock(&g_lock);
	struct ao2_port *q = port_of(handle);
	if (!q) {
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_HANDLE;
	}
	if (!a && num) {
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_ARGUMENT;
	}
	struct ao2_context *c = ctx_of(q->context);
	size_t grain_bytes = (size_t)c->grain * q->channels * q->bytes;
	for (uint32_t n = 0; n < num; n++) {
		if (!a[n].value)
			continue;
		if (a[n].attribute_id == AO2_ATTR_DATA && a[n].value_size < 8) {
			if (q->ignored++ < 4)
				printf("[audioout2] port %llu: data attribute with %llu bytes ignored\n",
				       (unsigned long long)handle, (unsigned long long)a[n].value_size);
			continue;
		}
		if (a[n].attribute_id == AO2_ATTR_DATA) {
			const void *data;
			memcpy(&data, a[n].value, 8);
			if (!data)
				continue;
			if (q->count == AO2_PORT_QUEUE) {       /* the oldest goes (Ariel's own choice) */
				q->head = (q->head + 1) % AO2_PORT_QUEUE;
				q->count--;
				q->dropped++;
			}
			memcpy(q->queue + (size_t)((q->head + q->count) % AO2_PORT_QUEUE) * grain_bytes, data, grain_bytes);
			q->count++;
			q->sets++;
			g_dbg.n_sets_data++;
			if (g_dbg.on && q->dbg_printed < 2 && grain_bytes >= 16) {
				const uint8_t *bp = q->queue + (size_t)((q->head + q->count - 1) % AO2_PORT_QUEUE) * grain_bytes;
				float f[4];
				int16_t h[4];
				uint32_t u[4];
				memcpy(f, bp, sizeof f);
				memcpy(h, bp, sizeof h);
				memcpy(u, bp, sizeof u);
				printf("[ao2dbg] port %#llx set_data n=%llu ptr=%p vsize=%llu bytes=%u ch=%u "
				       "f=%g,%g,%g,%g s16=%d,%d,%d,%d u32=%08x,%08x\n",
				       (unsigned long long)handle, (unsigned long long)q->sets, data,
				       (unsigned long long)a[n].value_size, q->bytes, q->channels,
				       (double)f[0], (double)f[1], (double)f[2], (double)f[3],
				       h[0], h[1], h[2], h[3], u[0], u[1]);
				q->dbg_printed++;
			}
		} else if (a[n].attribute_id == AO2_ATTR_VOLUME && a[n].value_size % sizeof(float) == 0 &&
		           a[n].value_size >= q->channels * sizeof(float) &&
		           a[n].value_size <= AO2_CHANNELS_MAX * sizeof(float)) {
			/* title A gives 8 gains to a stereo port: the first 'channels' are taken (what the
			 * console does with the rest is not known; AnyPS5 takes exactly 'channels') */
			memcpy(q->volume, a[n].value, q->channels * sizeof(float));
			g_dbg.n_sets_vol++;
		} else if (a[n].attribute_id == 8 && q->is_object && a[n].value_size >= 4) {
			/* title F's 36 object ports carry a 5th-order ambisonic field, one ACN channel each:
			 * attribute 8 is 0x40 + ACN index (SN3D). Decode orders 0..3 to stereo below; higher
			 * orders are consumed and dropped. Attribute 9 (0 or 1) has no known meaning here. */
			uint32_t v;
			memcpy(&v, a[n].value, 4);
			if (v >= 0x40u && v < 0x40u + 36u) {
				if (q->ambisonic < 0)
					printf("[audioout2] port %llu: ambisonics ACN %u (attribute 8 value %#x)\n",
					       (unsigned long long)handle, v - 0x40u, v);
				q->ambisonic = (int)(v - 0x40u);
			} else if (q->ignored++ == 0)
				printf("[audioout2] port %llu: object ambisonics attribute %#x outside 0x40..0x63, ignored\n",
				       (unsigned long long)handle, v);
		} else if (a[n].attribute_id == 9 && q->is_object) {
			if (__atomic_fetch_add(&g_attr9_log, 1u, __ATOMIC_RELAXED) < 8) {
				uint32_t v = 0;
				if (a[n].value && a[n].value_size >= 4)
					memcpy(&v, a[n].value, 4);
				printf("[audioout2] port %llu: object attribute 9 = %#x (%llu bytes), not applied\n",
				       (unsigned long long)handle, v, (unsigned long long)a[n].value_size);
			}
		} else if (q->ignored++ == 0 && __atomic_fetch_add(&g_ignored_log, 1u, __ATOMIC_RELAXED) < 16) {
			printf("[audioout2] port %llu: attribute %#x, %llu bytes, ignored:", (unsigned long long)handle,
			       a[n].attribute_id, (unsigned long long)a[n].value_size);
			for (uint64_t w = 0; w < a[n].value_size / 4 && w < 8; w++) {
				uint32_t bits;
				float f;
				memcpy(&bits, (const uint8_t *)a[n].value + w * 4, 4);
				memcpy(&f, &bits, 4);
				printf(" %08x (%g)", bits, (double)f);
			}
			printf("\n");
		}
	}
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* Full 5th-order (36-channel ACN/SN3D) to stereo decode: least-squares projection of a
 * constant-power stereo pan law onto the 36 real spherical harmonics. The coefficients keep the
 * W-only gain at 0.853553 (the first-order decode's) and make a plane wave's power nearly
 * direction-independent (front/rear/height all audible), while side sources separate strongly.
 * The game's 36 object ports carry ACN 0..35 (l=0..5, m=-l..l; axis: ACN 1=Y left, 2=Z up, 3=X front).
 * ARIEL_AO2_DECODE=first keeps the old first-order decode for comparison. */
static const float k_ambi_dec_l[36] = {
	0.85355339f,
	0.670397593f, 0.0f, 0.0f,
	0.0f, 0.0f, 0.0f, 0.0f, 0.164283107f,
	-0.0795153661f, 0.0f, 0.239484615f, 0.0f, 0.0f, 0.0f, 0.0f,
	0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0763518885f, 0.0f, -0.0481118231f,
	0.0326812757f, 0.0f, -0.041324226f, 0.0f, 0.148772668f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
};
static const float k_ambi_dec_r[36] = {
	0.85355339f,
	-0.670397593f, 0.0f, 0.0f,
	0.0f, 0.0f, 0.0f, 0.0f, 0.164283107f,
	0.0795153661f, 0.0f, -0.239484615f, 0.0f, 0.0f, 0.0f, 0.0f,
	0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0763518885f, 0.0f, -0.0481118231f,
	-0.0326812757f, 0.0f, 0.041324226f, 0.0f, -0.148772668f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
};
static int ambi_first_order(void)
{
	static int v = -1;
	if (v < 0) {
		const char *e = getenv("ARIEL_AO2_DECODE");
		v = e && !strcmp(e, "first");
	}
	return v;
}

/* One stereo grain from the oldest buffer of every port of the context. Under g_lock. */
static void mix_grain(struct ao2_context *c, uint64_t handle, float *out)
{
	(void)handle;
	memset(out, 0, (size_t)c->grain * 2 * sizeof(float));
	unsigned used = 0;
	for (uint32_t k = 0; k < c->nports; k++) {
		struct ao2_port *q = &c->ports[k];
		if (!q->used)
			continue;
		if (!q->count) {
			c->empty_grains++;
			continue;
		}
		const uint8_t *src = q->queue + (size_t)q->head * c->grain * q->channels * q->bytes;
		q->head = (q->head + 1) % AO2_PORT_QUEUE;
		q->count--;
		if (q->type == 6) {             /* the pad's vibration: no output yet (PortCreate) */
			c->vibration_grains++;
			continue;
		}
		used++;
		if (q->ambisonic >= 0) {
			/* Full 5th-order decode (ACN 0..35, SN3D) to stereo; ARIEL_AO2_DECODE=first keeps
			 * the old first-order-only path for comparison (orders 2..5 dropped). */
			static const float w_l[4] = { 0.85355339f, 0.52100538f, 0.0f, 0.14644661f };
			static const float w_r[4] = { 0.85355339f, -0.52100538f, 0.0f, 0.14644661f };
			const int acn = q->ambisonic;
			if (q->channels == 1 && acn < 36) {
				float kl, kr;
				if (ambi_first_order()) {
					kl = acn < 4 ? w_l[acn] : 0.0f;
					kr = acn < 4 ? w_r[acn] : 0.0f;
				} else {
					kl = k_ambi_dec_l[acn];
					kr = k_ambi_dec_r[acn];
				}
				const float vol = q->volume[0];
				for (uint32_t f = 0; f < c->grain; f++) {
					float s;
					if (q->bytes == 2) {
						int16_t v;
						memcpy(&v, src + (size_t)f * 2, 2);
						s = v / 32768.0f;
					} else {
						memcpy(&s, src + (size_t)f * 4, 4);
					}
					s *= vol;
					if (g_dbg.on) {
						q->dbg_sq += (double)s * (double)s;
						q->dbg_n++;
					}
					out[2 * f] += s * kl;
					out[2 * f + 1] += s * kr;
				}
			}
			continue;
		}
		const float *fl = k_fold[q->fold].l, *fr = k_fold[q->fold].r;
		for (uint32_t f = 0; f < c->grain; f++) {
			float l = 0, r = 0;
			for (uint32_t ch = 0; ch < q->channels; ch++) {
				size_t i = (size_t)f * q->channels + ch;
				float s;
				if (q->bytes == 2) {
					int16_t v;
					memcpy(&v, src + i * 2, 2);
					s = v / 32768.0f;
				} else {
					memcpy(&s, src + i * 4, 4);
				}
				s *= q->volume[ch];
				if (g_dbg.on) {
					q->dbg_sq += (double)s * (double)s;
					q->dbg_n++;
				}
				l += s * fl[ch];
				r += s * fr[ch];
			}
			out[2 * f] += l;
			out[2 * f + 1] += r;
		}
	}
	if (g_dbg.on) {
		g_dbg.n_grains++;
		g_dbg.n_ports_used += used;
		if (used > g_dbg.n_ports_max)
			g_dbg.n_ports_max = used;
	}
}

/* sceAudioOut2ContextAdvance(context): the grain is complete; it waits for Push. A title is kept
 * from running ahead by the queue level, which counts these grains (GetQueueLevel below); one that
 * advances AO2_GRAIN_QUEUE grains regardless stops the run (AnyPS5 lets its backlog grow, its note
 * libSceAudioOut.md:96; the console's answer is not known). */
int sceAudioOut2ContextAdvance(uint64_t handle)
{
	ARIEL_CALL_HOT("%#llx", (unsigned long long)handle);
	pthread_mutex_lock(&g_lock);
	struct ao2_context *c = ctx_of(handle);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_HANDLE;
	}
	if (c->done_count == AO2_GRAIN_QUEUE) {
		static bool said;
		if (!said) {
			said = true;
			printf("[audioout2] context: %u advanced grains not pushed; the oldest is dropped\n",
			       AO2_GRAIN_QUEUE);
		}
		c->done_head = (c->done_head + 1u) % AO2_GRAIN_QUEUE;
		c->done_count--;
	}
	mix_grain(c, handle, c->done + (size_t)((c->done_head + c->done_count) % AO2_GRAIN_QUEUE) * c->grain * 2);
	c->done_count++;
	c->advances++;
	g_dbg.n_advances++;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

static void timespec_add_ns(struct timespec *t, long long ns)
{
	ns += t->tv_nsec;
	t->tv_sec += ns / 1000000000;
	t->tv_nsec = ns % 1000000000;
}

/* sceAudioOut2ContextPush(context, blocking): the oldest advanced grain (or one mixed now). With a
 * device it goes into the context's ring, after waiting for a grain's room; Push then waits while
 * the ring holds 'depth' grains or more, so the mixer's device writes pace every context. Without a
 * device, the clock: one grain's time per push, restarted when the title falls behind. 'blocking' 0
 * waits too (a deviation). */
int sceAudioOut2ContextPush(uint64_t handle, uint32_t blocking)
{
	ARIEL_CALL_HOT("%#llx, %u", (unsigned long long)handle, blocking);
	pthread_mutex_lock(&g_lock);
	struct ao2_context *c = ctx_of(handle);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_HANDLE;
	}
	uint32_t gen = g_gen[handle - 1];
#define SAME_CONTEXT() (c->used && g_gen[handle - 1] == gen)
	size_t n = (size_t)c->grain * 2;
	if (c->ring) {
		ensure_mixer();
		while (SAME_CONTEXT() && c->count + c->grain > c->cap)
			pthread_cond_wait(&g_room_cond, &g_lock);
		if (!SAME_CONTEXT()) {          /* destroyed while waiting */
			pthread_mutex_unlock(&g_lock);
			return 0;
		}
		float *grain = c->scratch;
		if (c->done_count) {
			memcpy(grain, c->done + (size_t)c->done_head * n, n * sizeof(float));
			c->done_head = (c->done_head + 1) % AO2_GRAIN_QUEUE;
			c->done_count--;
		} else {
			mix_grain(c, handle, grain);
		}
		uint32_t tail = (c->head + c->count) % c->cap, first = c->cap - tail;
		if (first > c->grain)
			first = c->grain;
		memcpy(c->ring + (size_t)tail * 2, grain, (size_t)first * 2 * sizeof(float));
		memcpy(c->ring, grain + (size_t)first * 2, (size_t)(c->grain - first) * 2 * sizeof(float));
		c->count += c->grain;
		c->pushes++;
		g_dbg.n_pushes++;
		pthread_cond_signal(&g_mix_cond);
		while (SAME_CONTEXT() && c->count >= c->depth * c->grain)
			pthread_cond_wait(&g_room_cond, &g_lock);
		pthread_mutex_unlock(&g_lock);
		return 0;
	}
	float *grain = malloc(n * sizeof(float));
	if (!grain) {
		pthread_mutex_unlock(&g_lock);
		ariel_stop("sceAudioOut2ContextPush: out of memory\n");
	}
	if (c->done_count) {
		memcpy(grain, c->done + (size_t)c->done_head * n, n * sizeof(float));
		c->done_head = (c->done_head + 1) % AO2_GRAIN_QUEUE;
		c->done_count--;
	} else {
		mix_grain(c, handle, grain);
	}
	free(grain);                    /* no device: nothing is heard */
	c->pushes++;
	g_dbg.n_pushes++;
	c->pushing++;
	uint32_t frames = c->grain;
	int speech = c->speech;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	if (c->next.tv_sec < now.tv_sec || (c->next.tv_sec == now.tv_sec && c->next.tv_nsec < now.tv_nsec))
		c->next = now;
	timespec_add_ns(&c->next, (long long)frames * 1000000000 / AO2_RATE);
	struct timespec until = c->next;
	pthread_mutex_unlock(&g_lock);

	/* the system's speech, taken and dropped on this clock outside g_lock (system_audio.h) */
	if (speech && SPEECH_MUTATION != 14)
		ariel_sysaudio_drop(frames);
	clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, NULL);
	pthread_mutex_lock(&g_lock);
	if (SAME_CONTEXT() && c->pushing)       /* the clock let it go (the context may be gone by now) */
		c->pushing--;
#undef SAME_CONTEXT
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* sceAudioOut2ContextGetQueueLevel(context, *level, *available): level = the grains Advance completed
 * that no Push has taken, plus the grains in the context's ring (rounded up: the mixer takes a ring
 * one block at a time, and the block it is writing is counted until the device took it), or without
 * a device the ones a Push is holding on the clock, at most the queue depth; available = the depth -
 * the level. Counting the completed grains is Ariel's own choice (research/clean-room/av-audio.md
 * item 12), from title D's need: counted, they keep a title whose renderer advances as many grains
 * as 'available' says, and pushes on another thread, at most the depth ahead of its pushes; while
 * they were not counted such a title (a Wwise sink) passed 16 completed grains. Title D is one: its
 * sink advances 'available' grains and signals a semaphore for each (eboot+0xc1ada0, +0xc1ae70),
 * and its "AK::AudioOutThread" waits on the semaphore and pushes one grain, blocking (+0xc1ad20).
 * Whether the console counts the completed grains is not known. What the device still holds after
 * the mixer's write returned is not counted: the SDK's write returns when the device took the block
 * (a deviation, the console counts grains not yet played). Either pointer may be null (AnyPS5). */
int sceAudioOut2ContextGetQueueLevel(uint64_t handle, uint32_t *level, uint32_t *available)
{
	ARIEL_CALL_HOT("%#llx, %p, %p", (unsigned long long)handle, (void *)level, (void *)available);
	pthread_mutex_lock(&g_lock);
	struct ao2_context *c = ctx_of(handle);
	uint32_t depth = c ? c->depth : 0;
	uint32_t held = !c ? 0 : c->done_count + (c->ring ? (c->count + c->grain - 1) / c->grain : c->pushing);
	g_dbg.n_gets++;
	pthread_mutex_unlock(&g_lock);
	if (!c)
		return AO2_ERROR_INVALID_HANDLE;
	if (held > depth)
		held = depth;
	if (level)
		*level = held;
	if (available)
		*available = depth - held;
	return 0;
}

/* ---- lot of 2026-11-22 (title D): context attributes, the speaker report, the 3D latency selector,
 * the mastering stage. Source: AnyPS5 5e58891 (level 3), whose note docs/dev/debt/libSceAudioOut.md
 * says what a console confirmed; spec section "The lot of 2026-11-22". ---- */

/* AnyPS5 5e58891 src/AudioOut2Mastering.cpp:12-17, src/AudioOut2SpeakerArray.cpp:174-176 */
#define AO2_ERROR_INVALID_PARAM               ((int)0x80268001)
#define AO2_ERROR_NOT_INITIALIZED             ((int)0x80268006)
#define AO2_ERROR_INVALID_POINTER             ((int)0x8026800C)
#define AO2_ERROR_MASTERING_INVALID_API_PARAM ((int)0x80268201)
#define AO2_ERROR_MASTERING_NOT_INITIALIZED   ((int)0x80268203)
#define AO2_ERROR_MASTERING_INVALID_FLAG      ((int)0x80268205)

struct ao2_speaker_info {       /* AnyPS5 5e58891 SceTypes.hpp:572-585 AudioOut2SpeakerInfo, 80 bytes */
	uint8_t type;
	uint8_t pad1;
	int16_t pad2;
	uint32_t available_bits;
	uint32_t flags;
	uint32_t pad3;
	struct { int16_t azimuth, elevation; } speaker_angle[16];
};
_Static_assert(sizeof(struct ao2_speaker_info) == 80, "AudioOut2SpeakerInfo");

struct ao2_mastering_params_header { uint32_t params_id; };   /* SceTypes.hpp:594-596 */

static int g_mastering;         /* the mastering stage is initialized */
static unsigned g_ctx_attr_seen;

/* sceAudioOut2ContextSetAttributes(context, *attributes, count): an unknown context answers
 * 0x80260503, a null list with a count 0x80260502; every attribute is taken and not applied (AnyPS5
 * 5e58891 src/AudioOut2Context.cpp:536-544); their effect on a console is not known (its note,
 * libSceAudioOut.md:80). Right after ContextCreate title D gives attribute 2 the value 1, in
 * 4 bytes (eboot+0xc1ac95), and does not read the result. The first ones are printed. */
int sceAudioOut2ContextSetAttributes(uint64_t handle, const struct ao2_attribute *a, uint32_t num)
{
	ARIEL_CALL("%#llx, %p, %u", (unsigned long long)handle, (const void *)a, num);
	pthread_mutex_lock(&g_lock);
	struct ao2_context *c = ctx_of(handle);
	if (!c) {
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_HANDLE;
	}
	if (!a && num) {
		pthread_mutex_unlock(&g_lock);
		return AO2_ERROR_INVALID_ARGUMENT;
	}
	for (uint32_t n = 0; n < num && g_ctx_attr_seen < 8; n++, g_ctx_attr_seen++) {
		printf("[audioout2] context %llu: attribute %#x, %llu bytes, not applied (its effect is not known):",
		       (unsigned long long)handle, a[n].attribute_id, (unsigned long long)a[n].value_size);
		if (a[n].value && a[n].value_size && a[n].value_size < 4) {
			for (uint64_t k = 0; k < a[n].value_size && k < 8; k++)
				printf(" %02x", ((const uint8_t *)a[n].value)[k]);
		} else {
			for (uint64_t w = 0; a[n].value && w < a[n].value_size / 4 && w < 8; w++) {
				uint32_t bits;
				memcpy(&bits, (const uint8_t *)a[n].value + w * 4, 4);
				printf(" %08x", bits);
			}
		}
		printf("\n");
	}
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* sceAudioOut2GetSpeakerInfo(*info, flags), the checks in AnyPS5's order (5e58891
 * src/AudioOut2SpeakerArray.cpp:173-194, its test AudioOut2DeviceState.cpp:108-160): before
 * sceAudioOut2Initialize 0x80268006, a null pointer 0x8026800C, flags above 1 0x80268001, nothing
 * written on an error. The answer is a stereo television, which is what Ariel's output is: type 0,
 * available bits 0x3, front left at +30 degrees and front right at -30, azimuth and elevation -360
 * in the 14 other slots, the rest zero. A console read exactly this with its HDMI device set to TV
 * and 2 channels (the note, libSceAudioOut.md:127-128). Not modelled, as in AnyPS5: on the console
 * flag 1 needs a certain minimum of a value libkernel holds for the process, and is refused under
 * it; what sets that value is not known. */
int sceAudioOut2GetSpeakerInfo(struct ao2_speaker_info *info, uint32_t flags)
{
	ARIEL_CALL("%p, %#x", (void *)info, flags);
	pthread_mutex_lock(&g_lock);
	int init = g_initialized;
	pthread_mutex_unlock(&g_lock);
	if (!init && !(AO2_MUTATION == 1 && (!info || flags > 1)))
		return AO2_ERROR_NOT_INITIALIZED;
	if (!info)
		return AO2_ERROR_INVALID_POINTER;
	if (flags > 1)
		return AO2_ERROR_INVALID_PARAM;
	memset(info, 0, sizeof *info);
	info->type = 0;
	info->available_bits = 0x3;
	for (int k = 0; k < 16; k++)
		info->speaker_angle[k].azimuth = info->speaker_angle[k].elevation = -360;
	info->speaker_angle[0].azimuth = 30;
	info->speaker_angle[0].elevation = 0;
	info->speaker_angle[1].azimuth = -30;
	info->speaker_angle[1].elevation = 0;
	return 0;
}

/* Speaker arrays (AnyPS5 src/AudioOut2SpeakerArray.cpp:17-28, 101-137): the title allocates
 * memory from sceAudioOut2GetSpeakerArrayMemorySize, SpeakerArrayCreate writes a magic, the
 * speaker count and up to 32 directions into it and returns that address as the handle;
 * SpeakerArrayDestroy clears the magic. title F's three imports. */
struct ao2_position { float x, y, z; };
struct ao2_speaker_array {
	uint32_t magic;
	uint32_t num_speakers;
	struct ao2_position directions[32];
};
struct ao2_vbap_params {
	const struct ao2_position *positions;
	uint32_t num_speakers;
	uint8_t is_3d;
	void *memory;
	size_t memory_size;
	uint32_t reserved;
};
_Static_assert(sizeof(struct ao2_position) == 12, "AudioOut2Position");
_Static_assert(sizeof(struct ao2_speaker_array) == 392, "AudioOut2SpeakerArray");
_Static_assert(sizeof(struct ao2_vbap_params) == 40, "AudioOut2VbapParams");
#define AO2_SPEAKER_ARRAY_MAGIC 0x53504b41u
#define AO2_SPEAKER_ARRAY_MAX   32u

size_t sceAudioOut2GetSpeakerArrayMemorySize(uint32_t num_speakers, uint8_t is_3d, uint8_t is_ambisonics)
{
	ARIEL_CALL("%u, %u, %u", num_speakers, is_3d, is_ambisonics);
	if (num_speakers == 0 || num_speakers > AO2_SPEAKER_ARRAY_MAX)
		return 0;
	return sizeof(struct ao2_speaker_array);
}

int sceAudioOut2SpeakerArrayCreate(void **handle, const void *vbap_params, const void *ambi_params)
{
	ARIEL_CALL("%p, %p, %p", (void *)handle, vbap_params, ambi_params);
	(void)ambi_params;
	if (!handle || !vbap_params)
		return AO2_ERROR_INVALID_PARAM;
	struct ao2_vbap_params p;
	memcpy(&p, vbap_params, sizeof p);
	if (!p.positions || p.num_speakers == 0 || p.num_speakers > AO2_SPEAKER_ARRAY_MAX ||
	    !p.memory || p.memory_size < sizeof(struct ao2_speaker_array) ||
	    ((uintptr_t)p.memory & (_Alignof(struct ao2_speaker_array) - 1u)) != 0)
		return AO2_ERROR_INVALID_PARAM;
	struct ao2_speaker_array a;
	memset(&a, 0, sizeof a);
	a.magic = AO2_SPEAKER_ARRAY_MAGIC;
	a.num_speakers = p.num_speakers;
	memcpy(a.directions, p.positions, (size_t)p.num_speakers * sizeof(struct ao2_position));
	memcpy(p.memory, &a, sizeof a);
	*handle = p.memory;
	return 0;
}

int sceAudioOut2SpeakerArrayDestroy(void *handle)
{
	ARIEL_CALL("%p", handle);
	if (!handle)
		return AO2_ERROR_INVALID_PARAM;
	struct ao2_speaker_array *a = handle;
	if (a->magic != AO2_SPEAKER_ARRAY_MAGIC)
		return AO2_ERROR_INVALID_PARAM;
	a->magic = 0;
	return 0;
}

/* sceAudioOut2Set3DLatency(selector, output): two 32-bit arguments; selector 0 takes outputs 0-2,
 * selector 255 outputs 1 and 2, anything else answers 0x80268001; the validation "matches the
 * system library" (AnyPS5 5e58891 src/AudioOut2System.cpp:24-28, its note libSceAudioOut.md:105,
 * its test AudioOut2Latency.cpp:58-69). Nothing is applied: Ariel has no 3D rendering stage, the
 * mix is a stereo fold (spec, "Deviations"). The console's initialization and output-availability
 * checks are not known (AnyPS5 does not have them either). Title D: (255 or 0, 2), before
 * ContextCreate (eboot+0xc1ac0b), the result not read. */
int sceAudioOut2Set3DLatency(int selector, uint32_t output)
{
	ARIEL_CALL("%d, %u", selector, output);
	if (output > 2)
		return AO2_ERROR_INVALID_PARAM;
	if (selector != 0 && (selector != 0xff || output == 0))
		return AO2_ERROR_INVALID_PARAM;
	return 0;
}

/* sceAudioOut2MasteringInit(flags): before sceAudioOut2Initialize 0x80268006; already initialized 0,
 * before the flags are looked at; any flag 0x80268201 (MasteringInitEx, not imported yet, also
 * takes bit 31). From the PS5 13.60 module, and a PS5 on 11.60 confirmed the repeat, the flag check
 * and their order (AnyPS5 5e58891 src/AudioOut2Mastering.cpp:28-34, 93-95, its note
 * libSceAudioOut.md:106, its test AudioOut2Latency.cpp:104-116). Ariel has no mastering stage
 * (compressor, limiter): only the state is kept (spec, "Deviations"). */
int sceAudioOut2MasteringInit(uint32_t flags)
{
	ARIEL_CALL("%#x", flags);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = AO2_ERROR_NOT_INITIALIZED;
	else if (g_mastering)
		r = 0;
	else if (flags)
		r = AO2_ERROR_MASTERING_INVALID_API_PARAM;
	else
		g_mastering = 1;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* sceAudioOut2MasteringTerm(): 0x80268006 before sceAudioOut2Initialize, 0x80268203 when the stage
 * is not initialized (initializations are not counted: one Term ends it), else 0 (AnyPS5 5e58891
 * src/AudioOut2Mastering.cpp:101-105, from the 13.60 module; its test AudioOut2Latency.cpp:118-120). */
int sceAudioOut2MasteringTerm(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = AO2_ERROR_NOT_INITIALIZED;
	else if (!g_mastering)
		r = AO2_ERROR_MASTERING_NOT_INITIALIZED;
	g_mastering = 0;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* sceAudioOut2MasteringSetParam(*param, output, flags), the checks in order: 0x80268006 before
 * sceAudioOut2Initialize, 0x80268203 before MasteringInit and 0x80268201 for a null parameter (both
 * confirmed on a PS5, 11.60), 0x80268205 for flags above 1 (the 13.60 module, not measured); then
 * any parameter set is accepted and nothing is recorded (AnyPS5 5e58891
 * src/AudioOut2Mastering.cpp:139-146, its note libSceAudioOut.md:107, its test
 * AudioOut2Latency.cpp:128-136). The console's checks of 'output' are not known. Ariel has no
 * mastering stage, so the parameters change nothing that is heard (spec, "Deviations"); the first
 * sets are printed. */
int sceAudioOut2MasteringSetParam(const struct ao2_mastering_params_header *param, uint32_t output, uint32_t flags)
{
	static unsigned seen;
	ARIEL_CALL("%p, %u, %#x", (const void *)param, output, flags);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = AO2_ERROR_NOT_INITIALIZED;
	else if (!g_mastering)
		r = AO2_ERROR_MASTERING_NOT_INITIALIZED;
	else if (!param)
		r = AO2_ERROR_MASTERING_INVALID_API_PARAM;
	else if (flags > 1)
		r = AO2_ERROR_MASTERING_INVALID_FLAG;
	else if (seen < 4) {
		seen++;
		printf("[audioout2] mastering parameters id %u for output %u, flags %#x: not applied (no mastering stage)\n",
		       param->params_id, output, flags);
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* sceAudioOut2UserGetSupportedAttributes(user, *context mask, *port mask), NID iE8trxPKnAg. The
 * shape and the checks are the PS5 module's as AnyPS5 1891347 reads it (its note
 * docs/dev/debt/libSceAudioOut.md:105, rank 3): a pointer-sized user handle; 0 and -1 answer
 * 0x80268010 before the outputs are looked at; two null outputs 0x80268001; either output alone is
 * written. Bit n of a mask is attribute id n (the Lo core's writable mask 0x603 = ids 0, 1, 9, 10,
 * the same note :148). The console's masks depend on the SDK and the device and no source gives
 * them; the answer is what this device supports (a known deviation, docs/DECISIONS.md 2026-12-07):
 * the port ids sceAudioOut2PortSetAttributes applies, 0 (PCM) and 1 (gain; applied only for the
 * value sizes it accepts, any other size logged and ignored), and no context id
 * (sceAudioOut2ContextSetAttributes takes every id and applies none). Ids only logged and ignored
 * are not in the masks. Any other handle is taken: an assumption (the note says only that native
 * handles are pointers a host registry cannot validate; whether the console checks one is not
 * known), consistent with UserDestroy and PortCreate's user handle not being checked here. */
#define AO2_ERROR_INVALID_USER     ((int)0x80268010)
#define AO2_CONTEXT_ATTRS_APPLIED  0u
#define AO2_PORT_ATTRS_APPLIED     (1u << AO2_ATTR_DATA | 1u << AO2_ATTR_VOLUME)

int sceAudioOut2UserGetSupportedAttributes(uint64_t user, uint32_t *context_mask, uint32_t *port_mask)
{
	ARIEL_CALL("%#llx, %p, %p", (unsigned long long)user, (void *)context_mask, (void *)port_mask);
	if (user == 0 || user == UINT64_MAX)
		return AO2_ERROR_INVALID_USER;
	if (!context_mask && !port_mask)
		return AO2_ERROR_INVALID_PARAM;
	if (context_mask)
		*context_mask = AO2_CONTEXT_ATTRS_APPLIED;
	if (port_mask)
		*port_mask = AO2_PORT_ATTRS_APPLIED;
	return 0;
}
