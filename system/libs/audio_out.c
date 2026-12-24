// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAudioOut, the PS5's port-based audio out (research/libSceAudioOut-spec.md),
 * over the SDK's audio port (sdk/include/ariel/audio.h, which follows this library's model).
 *
 * Source, evidence level 3: AnyPS5 6c1efc7 core/libs/prx/libSceAudioOut/src/AudioOut.cpp (the calls,
 * the port types, the formats, the error codes, the pacing of a port with no device) and its note
 * docs/dev/debt/libSceAudioOut.md (firmware 13.60 measurements of Init's repeat). No code copied.
 *
 * The model: a title opens a port with a type, a block length, a rate and a format, and hands it one
 * block at a time; Output returns when the port can take the next block (the title's audio clock).
 * The console mixes every port.
 *
 * Here (decision 3A of sdk/PROPOSAL-audio.md: one SDK port per process): the first port of a type
 * that plays in the main mix takes the SDK port, opened as float stereo with the port's length; its
 * blocks are converted here (volume per channel, the pad speaker's mix level, the 8-channel fold).
 * Every other port, and every port when the SDK port is taken (by libSceAudioOut2) or refused (no
 * device, a rate other than 48000, a length the SDK does not take), is paced on the clock
 * (up to 40 ms ahead, Ariel's own choice: AO_LATENCY_NS), and is not heard; the run says so once
 * per port. Vibration ports (type 10) never reach a device (no DualSense output yet).
 *
 * The system's speech (libSceTextToSpeech2, sdk/PROPOSAL-text-to-speech.md amendment 1 (a)): the
 * main-mix port that takes the SDK port, or, when the process has no device, the first 48000 Hz
 * main-mix port paced on the clock, is the consumer of the system audio source (system_audio.h),
 * attached at Open unless another consumer (libSceAudioOut2's context, an earlier port) holds it,
 * detached at Close. Output
 * adds the source's next frames into the converted block after convert, outside g_lock, with the
 * port's output mutex held, before the device write; a clock port takes and drops them; a null block
 * carries no speech. The ring's lock is taken last.
 *
 * SPEECH_MUTATION (test builds only, system/Makefile): 0 in every real build; 2 Output does not add
 * the speech, 16 a clock port does not take it, 17 a clock port attaches whatever the SDK answered
 * (system/test_tts2_engine.c).
 *
 * AO_MUTATION (test builds only, system/Makefile): 0 in every real build; 1 the pad speaker's
 * default mix level is not unity (system/test_audio_out.c must see it).
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <ariel/audio.h>

#include "audio_trace.h"
#include "process.h"
#include "system_audio.h"

#ifndef SPEECH_MUTATION
#define SPEECH_MUTATION 0
#endif
#ifndef AO_MUTATION
#define AO_MUTATION 0
#endif

/* AnyPS5 AudioOut.cpp:27-41 and its returns; the codes match the SDK's (Kyty Errno.h) */
#define AO_ERROR_INVALID_PORT       ((int)0x80260003)
#define AO_ERROR_INVALID_POINTER    ((int)0x80260004)
#define AO_ERROR_PORT_FULL          ((int)0x80260005)
#define AO_ERROR_INVALID_SIZE       ((int)0x80260006)
#define AO_ERROR_INVALID_FORMAT     ((int)0x80260007)
#define AO_ERROR_INVALID_FREQ       ((int)0x80260008)
#define AO_ERROR_INVALID_PORT_TYPE  ((int)0x8026000A)
#define AO_ERROR_ALREADY_INIT       ((int)0x8026000E)   /* firmware 13.60 (AnyPS5's note) */
#define AO_ERROR_INVALID_MIX_LEVEL  ((int)0x80260014)

#define AO_TYPE_MAIN       0
#define AO_TYPE_BGM        1
#define AO_TYPE_VOICE      2
#define AO_TYPE_PERSONAL   3
#define AO_TYPE_PADSPK     4
#define AO_TYPE_VIBRATION  10
#define AO_TYPE_AUDIO3D    126
#define AO_TYPE_AUX        127

#define AO_PORTS           32
#define AO_UNITY           32768
/* the pad speaker's mix level before the title sets one: unity (Ariel's own choice,
 * research/clean-room/av-audio.md item 11, decided 2026-12-21: no source gives the console's
 * default, and no pad output exists yet, so nothing hears it) */
#define AO_PADSPK_DEFAULT  (AO_MUTATION == 1 ? AO_UNITY / 2 : AO_UNITY)
/* how far ahead of the clock a port with no device lets its blocks run: 40 ms, Ariel's own choice
 * (research/clean-room/av-audio.md item 11, decided 2026-12-21: no source gives the console's) */
#define AO_LATENCY_NS      40000000ll

struct ao_port {
	int used;
	int type;
	uint32_t len, freq, format;
	unsigned channels;
	int is_float, is_std;
	int volume[8];
	int mix_level;
	int32_t sdk;            /* the SDK port, or -1: paced on the clock */
	float *block;           /* the converted float stereo block (SDK ports) */
	int speech;             /* the consumer of the system's speech (system_audio.h) */
	int64_t queue_end;      /* clock pacing: when the blocks given so far have played (ns) */
	uint64_t blocks;
	uint64_t last_output_us;
	struct audio_trace trace;   /* ARIEL_AUDIO_TRACE (audio_trace.h) */
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_out[AO_PORTS];
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static struct ao_port g_port[AO_PORTS];
static int g_inited;
static unsigned g_trace;   /* the ARIEL_AUDIO_TRACE period in seconds; 0 = off */

static void init_locks(void)
{
	for (int i = 0; i < AO_PORTS; i++)
		pthread_mutex_init(&g_out[i], NULL);
	g_trace = audio_trace_period(getenv("ARIEL_AUDIO_TRACE"));
}

static void trace_print(int handle, const struct ao_port *p, const struct audio_trace *w)
{
	printf("[audiotrace] port %d (type %d, %u ch): %llu-%llu s: %llu blocks, %llu not silent, peak %.4f\n",
	       handle, p->type, p->channels, (unsigned long long)(w->window * g_trace),
	       (unsigned long long)((w->window + 1) * g_trace), (unsigned long long)w->blocks,
	       (unsigned long long)w->loud, (double)w->peak);
}

static int64_t now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000000ll + t.tv_nsec;
}

static void sleep_ns(int64_t ns)
{
	struct timespec t = { (time_t)(ns / 1000000000ll), (long)(ns % 1000000000ll) };
	while (clock_nanosleep(CLOCK_MONOTONIC, 0, &t, &t))
		;
}

/* AnyPS5 portTypeValid (AudioOut.cpp:380-385) */
static int type_valid(int t)
{
	return (t >= AO_TYPE_MAIN && t <= AO_TYPE_PADSPK) || t == AO_TYPE_VIBRATION ||
	       t == AO_TYPE_AUDIO3D || t == AO_TYPE_AUX;
}

int sceAudioOutInit(void)
{
	ARIEL_CALL("");
	pthread_once(&g_once, init_locks);
	if (__atomic_exchange_n(&g_inited, 1, __ATOMIC_SEQ_CST))
		return AO_ERROR_ALREADY_INIT;
	ariel_audio_out_init();
	return 0;
}

/* sceAudioOutOpen(user, type, index, len, freq, param) (AnyPS5 AudioOut.cpp:458-488): an invalid
 * type, a zero length, a zero rate, a format byte above 7 are refused in that order; the user and
 * the index are not checked (AnyPS5's note: the console opens other indexes). */
int sceAudioOutOpen(int user, int type, int index, uint32_t len, uint32_t freq, uint32_t param)
{
	ARIEL_CALL("%#x, %d, %d, %u, %u, %#x", (unsigned)user, type, index, len, freq, param);
	pthread_once(&g_once, init_locks);
	(void)user;
	(void)index;
	if (!type_valid(type))
		return AO_ERROR_INVALID_PORT_TYPE;
	if (!len)
		return AO_ERROR_INVALID_SIZE;
	if (!freq)
		return AO_ERROR_INVALID_FREQ;
	uint32_t f = param & 0xff;
	if (f > 7)
		return AO_ERROR_INVALID_FORMAT;
	unsigned ch = (f == 0 || f == 3) ? 1 : (f == 1 || f == 4) ? 2 : 8;
	if (type == AO_TYPE_VIBRATION && ch > 2)
		ariel_stop("sceAudioOutOpen: a vibration port above stereo (AnyPS5 stops there too)\n");
	pthread_mutex_lock(&g_lock);
	int i = 0;
	while (i < AO_PORTS && g_port[i].used)
		i++;
	if (i == AO_PORTS) {
		pthread_mutex_unlock(&g_lock);
		return AO_ERROR_PORT_FULL;
	}
	struct ao_port *p = &g_port[i];
	memset(p, 0, sizeof(*p));
	p->used = 1;
	p->type = type;
	p->len = len;
	p->freq = freq;
	p->format = f;
	p->channels = ch;
	p->is_float = f >= 3 && f != 6;
	p->is_std = f >= 6;
	for (int c = 0; c < 8; c++)
		p->volume[c] = AO_UNITY;
	p->mix_level = type == AO_TYPE_PADSPK ? AO_PADSPK_DEFAULT : AO_UNITY;
	p->sdk = -1;
	p->queue_end = now_ns();
	int32_t sdk = -1;
	/* the pad speaker and the vibration play on the controller, not in the main mix: they never
	 * take the SDK port (title B opens its pad speaker port before its main one) */
	if (type != AO_TYPE_VIBRATION && type != AO_TYPE_PADSPK) {
		sdk = ariel_audio_out_open(ARIEL_AUDIO_OUT_TYPE_MAIN, 0, len, freq, ARIEL_AUDIO_OUT_FORMAT_FLOAT_STEREO);
		if (sdk >= 0) {
			p->block = calloc((size_t)len * 2, sizeof(float));
			if (!p->block) {
				ariel_audio_out_close(sdk);
				sdk = -1;
			}
		}
	}
	p->sdk = sdk >= 0 ? sdk : -1;
	/* the system's speech goes to the port holding the SDK port, or, when the process has no
	 * device (the SDK answered "not opened" or "busy", which it does only for a 48000 Hz port of a
	 * size it takes), to the first such main-mix port paced on the clock (system_audio.h). A clock
	 * port refused for another reason (its rate, its size, the SDK port held by another port) never
	 * takes it: a device may exist. A port that took the SDK port while a clock port holds the
	 * speech (the device was busy at that port's open and is free now) would never carry it: a
	 * named stop. */
	int main_mix = type != AO_TYPE_VIBRATION && type != AO_TYPE_PADSPK;
	int no_device = sdk == ARIEL_AUDIO_OUT_ERROR_NOT_OPENED || sdk == ARIEL_AUDIO_OUT_ERROR_BUSY;
	if (main_mix && (sdk >= 0 || ((no_device || SPEECH_MUTATION == 17) && freq == ARIEL_AUDIO_RATE)))
		p->speech = ariel_sysaudio_attach();
	int lost = main_mix && sdk >= 0 && !p->speech;
	pthread_mutex_unlock(&g_lock);
	if (lost)
		ariel_stop("sceAudioOutOpen: this port took the SDK audio port while the system's speech is held "
			   "by a port paced on the clock (no device at its open): the speech would never be heard\n");
	if (sdk >= 0)
		printf("[audioout] port %d: type %d, %u frames at %u Hz, format %u -> the SDK audio port\n",
		       i + 1, type, len, freq, f);
	else
		printf("[audioout] port %d: type %d, %u frames at %u Hz, format %u -> paced on the clock, not heard (%s %#x)\n",
		       i + 1, type, len, freq, f,
		       type == AO_TYPE_VIBRATION ? "vibration, no pad output" :
		       type == AO_TYPE_PADSPK ? "pad speaker, no pad output" : "SDK port",
		       (unsigned)sdk);
	return i + 1;
}

static struct ao_port *port_of(int handle)
{
	if (handle < 1 || handle > AO_PORTS || !g_port[handle - 1].used)
		return NULL;
	return &g_port[handle - 1];
}

/* for the tests: a port's mix level (a pad speaker port reaches no device, so nothing else shows
 * its default), -1 for a handle with no port */
int ariel_audioout_mix_level(int handle)
{
	pthread_mutex_lock(&g_lock);
	const struct ao_port *p = port_of(handle);
	int level = p ? p->mix_level : -1;
	pthread_mutex_unlock(&g_lock);
	return level;
}

/* The 8-channel layouts (research/clean-room/av-audio.md 3.10). The console order is
 * L R C LFE Ls Rs Lb Rb (Ls Rs the side pair, Lb Rb the back pair). A "std" port (formats 6 and 7)
 * carries WAVE order, the back pair before the side pair (Microsoft's WAVEFORMATEXTENSIBLE lists
 * SPEAKER_BACK_LEFT/RIGHT before SPEAKER_SIDE_LEFT/RIGHT): console channel c sits at k_std[c] in
 * the title's frame. sceAudioOutSetVolume reads a std port's volumes through the same order. */
static const unsigned char k_std[8] = { 0, 1, 2, 3, 6, 7, 4, 5 };

/* The fold of a console-order 7.1 frame into stereo: ITU-R BS.775-3 Annex 4, Table 2, the 3/2 to
 * 2/0 rows (L' = 1.0 L + 0.7071 C + 0.7071 Ls, R' = 1.0 R + 0.7071 C + 0.7071 Rs), the surround
 * coefficient applied to the back pair too (Ariel's own choice: BS.775 has no 7.1 source); ATSC
 * A/52 (1995) 7.8.2 gives the same LoRo form with clev and slev 0.707 at their code 00 (Tables 5.4,
 * 5.5). The LFE is left out: BS.775-3 Annex 7 Appendix 1 section 5, "Typically, the LFE channel
 * is not included in the down-mix." (A/52 7.8 leaves it optional). */
#define AO_MINUS_3DB 0.70710678f
static const float k_l8[8] = { 1.0f, 0.0f, AO_MINUS_3DB, 0.0f, AO_MINUS_3DB, 0.0f, AO_MINUS_3DB, 0.0f };
static const float k_r8[8] = { 0.0f, 1.0f, AO_MINUS_3DB, 0.0f, 0.0f, AO_MINUS_3DB, 0.0f, AO_MINUS_3DB };

static void convert(const struct ao_port *p, const void *src, float *dst)
{
	float g[8];
	float mix = (float)p->mix_level / AO_UNITY;
	for (unsigned c = 0; c < p->channels; c++)
		g[c] = (float)p->volume[c] / AO_UNITY * mix;
	for (uint32_t fr = 0; fr < p->len; fr++) {
		float s[8];
		for (unsigned c = 0; c < p->channels; c++) {
			unsigned sc = p->is_std ? k_std[c] : c;
			size_t k = (size_t)fr * p->channels + sc;
			s[c] = (p->is_float ? ((const float *)src)[k] : ((const int16_t *)src)[k] / 32768.0f) * g[c];
		}
		float l, r;
		if (p->channels == 1) {
			l = r = s[0];
		} else if (p->channels == 2) {
			l = s[0];
			r = s[1];
		} else {
			l = r = 0.0f;
			for (unsigned c = 0; c < 8; c++) {
				l += s[c] * k_l8[c];
				r += s[c] * k_r8[c];
			}
		}
		dst[2 * fr] = l;
		dst[2 * fr + 1] = r;
	}
}

/* sceAudioOutOutput(handle, ptr): returns the port's length (AnyPS5 AudioOut.cpp:504-524). An SDK
 * port blocks until the device takes the block (a null block returns at once, the SDK's reading);
 * a clock port keeps at most 40 ms ahead, a null block waits until what was given has played. */
int sceAudioOutOutput(int handle, const void *ptr)
{
	ARIEL_CALL_HOT("%d, %p", handle, ptr);
	if (handle < 1 || handle > AO_PORTS)
		return AO_ERROR_INVALID_PORT;
	pthread_once(&g_once, init_locks);
	pthread_mutex_lock(&g_out[handle - 1]);
	pthread_mutex_lock(&g_lock);
	struct ao_port *p = port_of(handle);
	if (!p) {
		pthread_mutex_unlock(&g_lock);
		pthread_mutex_unlock(&g_out[handle - 1]);
		return AO_ERROR_INVALID_PORT;
	}
	uint32_t len = p->len;
	int32_t sdk = p->sdk;
	if (sdk >= 0 && ptr)
		convert(p, ptr, p->block);
	float *block = p->block;
	int speech = p->speech;
	int64_t wait = 0;
	if (sdk < 0) {
		int64_t now = now_ns(), queued = p->queue_end - now;
		if (queued <= 0)
			p->queue_end = now;
		if (!ptr) {
			wait = queued > 0 ? queued : 0;
		} else {
			if (queued > AO_LATENCY_NS)
				wait = queued - AO_LATENCY_NS;
			p->queue_end += (int64_t)len * 1000000000ll / p->freq;
		}
	}
	if (ptr) {
		p->blocks++;
		struct audio_trace closed;
		if (g_trace &&
		    audio_trace_add(&p->trace, ariel_process_start_us(), (uint64_t)(now_ns() / 1000), g_trace,
		                    audio_trace_peak(ptr, (size_t)len * p->channels, p->is_float), &closed))
			trace_print(handle, p, &closed);
	}
	pthread_mutex_unlock(&g_lock);
	/* the system's speech into the converted block (the port's own, under its output mutex),
	 * outside g_lock; a clock port takes and drops it; a null block carries none */
	if (speech && ptr && sdk >= 0 && SPEECH_MUTATION != 2)
		ariel_sysaudio_mix(block, len);
	else if (speech && ptr && sdk < 0 && SPEECH_MUTATION != 16)
		ariel_sysaudio_drop(len);
	if (sdk >= 0) {
		int32_t r = ariel_audio_out_output(sdk, ptr ? block : NULL);
		if (r < 0) {
			pthread_mutex_unlock(&g_out[handle - 1]);
			ariel_stop("sceAudioOutOutput: the SDK audio port failed\n");
		}
	} else if (wait > 0) {
		sleep_ns(wait);
	}
	if (ptr) {
		pthread_mutex_lock(&g_lock);
		p->last_output_us = (uint64_t)(now_ns() / 1000);
		pthread_mutex_unlock(&g_lock);
	}
	pthread_mutex_unlock(&g_out[handle - 1]);
	return (int)len;
}

/* sceAudioOutSetVolume(handle, flag, vol) (AnyPS5 AudioOut.cpp:570-594): a null vol first, then the
 * handle; bit i of flag sets channel i, from vol[i] (the std formats read the swapped pairs). */
int sceAudioOutSetVolume(int handle, uint32_t flag, const int *vol)
{
	ARIEL_CALL_HOT("%d, %#x, %p", handle, flag, (const void *)vol);
	if (!vol)
		return AO_ERROR_INVALID_POINTER;
	pthread_mutex_lock(&g_lock);
	struct ao_port *p = port_of(handle);
	if (!p) {
		pthread_mutex_unlock(&g_lock);
		return AO_ERROR_INVALID_PORT;
	}
	for (unsigned c = 0; c < p->channels; c++, flag >>= 1)
		if (flag & 1)
			p->volume[c] = vol[p->is_std ? k_std[c] : c];
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* AnyPS5 SceTypes.hpp:648-656, 24 bytes */
struct ao_port_state {
	uint16_t output;
	uint8_t channel;
	uint8_t reserved;
	int16_t volume;
	uint16_t reroute_counter;
	uint64_t flag;
	uint64_t active_state;
};
_Static_assert(sizeof(struct ao_port_state) == 24, "AudioOutPortState");

/* The output bits of a port state (research/clean-room/av-audio.md 3.10, two sources agree) */
#define AO_OUTPUT_PRIMARY    0x01u
#define AO_OUTPUT_TERTIARY   0x04u    /* the controller's speaker */
#define AO_OUTPUT_HEADPHONE  0x40u
#define AO_OUTPUT_EXTERNAL   0x80u
#define AO_STATE_VOLUME_NONE (-1)     /* read -1 on a PS5's main ports (firmware 13.60) */
#define AO_STATE_VOLUME_PAD  127

/* sceAudioOutGetPortState(handle, state) (NID GrQ9s4IrNaQ; research/clean-room/av-audio.md 3.10
 * and the decisions of 2026-12-21): an unknown handle INVALID_PORT before a null state
 * INVALID_POINTER. The output and channel count by the port's type: the main mix (main, BGM, 3D)
 * primary with the port's channels up to 2; voice and personal the headphone, 1 channel; the pad
 * speaker and the vibration (it plays on the pad) the controller, 1 channel; aux external, 0
 * channels. Volume -1 except the pad speaker's 127; the reroute counter, the flag and the active
 * state 0. All 24 bytes are written. */
int sceAudioOutGetPortState(int handle, struct ao_port_state *st)
{
	ARIEL_CALL_HOT("%d, %p", handle, (void *)st);
	pthread_mutex_lock(&g_lock);
	struct ao_port *p = port_of(handle);
	int type = p ? p->type : -1;
	unsigned channels = p ? p->channels : 0;
	pthread_mutex_unlock(&g_lock);
	if (!p)
		return AO_ERROR_INVALID_PORT;
	if (!st)
		return AO_ERROR_INVALID_POINTER;

	struct ao_port_state s;
	memset(&s, 0, sizeof s);
	s.volume = AO_STATE_VOLUME_NONE;
	switch (type) {
	case AO_TYPE_VOICE:
	case AO_TYPE_PERSONAL:
		s.output = AO_OUTPUT_HEADPHONE;
		s.channel = 1;
		break;
	case AO_TYPE_PADSPK:
		s.output = AO_OUTPUT_TERTIARY;
		s.channel = 1;
		s.volume = AO_STATE_VOLUME_PAD;
		break;
	case AO_TYPE_VIBRATION:
		s.output = AO_OUTPUT_TERTIARY;
		s.channel = 1;
		break;
	case AO_TYPE_AUX:
		s.output = AO_OUTPUT_EXTERNAL;
		s.channel = 0;
		break;
	default:                /* main, BGM, 3D: the main mix */
		s.output = AO_OUTPUT_PRIMARY;
		s.channel = (uint8_t)(channels < 2 ? channels : 2);
		break;
	}
	memcpy(st, &s, sizeof s);
	return 0;
}

/* sceAudioOutSetMixLevelPadSpk(handle, level) (AnyPS5 AudioOut.cpp:706-720): the handle, then a
 * level above 32768, then a port that is not the pad speaker */
int sceAudioOutSetMixLevelPadSpk(int handle, uint32_t level)
{
	ARIEL_CALL("%d, %u", handle, level);
	pthread_mutex_lock(&g_lock);
	struct ao_port *p = port_of(handle);
	int r = 0;
	if (!p)
		r = AO_ERROR_INVALID_PORT;
	else if (level > AO_UNITY)
		r = AO_ERROR_INVALID_MIX_LEVEL;
	else if (p->type != AO_TYPE_PADSPK)
		r = AO_ERROR_INVALID_PORT_TYPE;
	else
		p->mix_level = (int)level;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* sceAudioOutClose (AnyPS5 AudioOut.cpp:490-502); the SDK port plays out what it holds */
int sceAudioOutClose(int handle)
{
	ARIEL_CALL("%d", handle);
	if (handle < 1 || handle > AO_PORTS)
		return AO_ERROR_INVALID_PORT;
	pthread_once(&g_once, init_locks);
	pthread_mutex_lock(&g_out[handle - 1]);
	pthread_mutex_lock(&g_lock);
	struct ao_port *p = port_of(handle);
	if (!p) {
		pthread_mutex_unlock(&g_lock);
		pthread_mutex_unlock(&g_out[handle - 1]);
		return AO_ERROR_INVALID_PORT;
	}
	int32_t sdk = p->sdk;
	int speech = p->speech;
	if (g_trace && p->trace.blocks)
		trace_print(handle, p, &p->trace);
	printf("[audioout] port %d closed after %llu blocks\n", handle, (unsigned long long)p->blocks);
	free(p->block);
	memset(p, 0, sizeof(*p));
	pthread_mutex_unlock(&g_lock);
	if (speech)     /* a named stop while the system is speaking (system_audio.h) */
		ariel_sysaudio_detach("sceAudioOutClose");
	if (sdk >= 0)
		ariel_audio_out_close(sdk);
	pthread_mutex_unlock(&g_out[handle - 1]);
	return 0;
}
