// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/audio_out2.c against research/libSceAudioOut2-spec.md:
 * users, contexts, ports, the format checks, the attribute copies, the mix, the one mixer of every
 * context and the frames that reach the SDK audio port (a fake ALSA device under
 * ariel_audio_set_sys, which a test can hold in its write). Run by `make -C system check`.
 * Exit 0 = every expectation held and the control failed as it must. audio_out2.c built with
 * AO2_MUTATION=1 must fail the "A1: GetSpeakerInfo" checks, with 2 and 3 title I's port handles and
 * sides. `test_audio_out2 --cost` times title I's mix instead.
 */
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <semaphore.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <ariel/audio.h>

#include "process.h"
#include "system_audio.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

struct ctx_param { uint32_t max_ports, max_object_ports, guarantee_object_ports, queue_depth, num_grains, flags, reserved[10]; };
struct port_param { uint16_t port_type, pad; uint32_t data_format, sampling_freq, flags; uint64_t user_handle; uint32_t reserved[10]; };
struct attribute { uint32_t attribute_id; int32_t reserved; const void *value; uint64_t value_size; };

int sceAudioOut2Initialize(void);
int sceAudioOut2UserCreate(uint32_t user_id, uint64_t *handle);
int sceAudioOut2UserDestroy(uint64_t handle);
int sceAudioOut2ContextResetParam(struct ctx_param *p);
int sceAudioOut2ContextQueryMemory(const struct ctx_param *p, uint64_t *size);
int sceAudioOut2ContextCreate(const struct ctx_param *p, void *buffer, uint64_t size, uint64_t *handle);
int sceAudioOut2ContextDestroy(uint64_t handle);
int sceAudioOut2ContextAdvance(uint64_t handle);
int sceAudioOut2ContextPush(uint64_t handle, uint32_t blocking);
int sceAudioOut2ContextGetQueueLevel(uint64_t handle, uint32_t *level, uint32_t *available);
int sceAudioOut2PortCreate(uint64_t context, const struct port_param *p, uint64_t *handle);
int sceAudioOut2PortDestroy(uint64_t handle);
int sceAudioOut2PortGetState(uint64_t handle, void *state);
int sceAudioOut2PortSetAttributes(uint64_t handle, const struct attribute *a, uint32_t num);
struct speaker_info { uint8_t type, pad1; int16_t pad2; uint32_t available_bits, flags, pad3; int16_t angle[16][2]; };
int sceAudioOut2ContextSetAttributes(uint64_t handle, const struct attribute *a, uint32_t num);
int sceAudioOut2GetSpeakerInfo(struct speaker_info *info, uint32_t flags);
int sceAudioOut2Set3DLatency(int selector, uint32_t output);
int sceAudioOut2MasteringInit(uint32_t flags);
int sceAudioOut2MasteringTerm(void);
int sceAudioOut2MasteringSetParam(const void *param, uint32_t output, uint32_t flags);
int sceAudioOut2UserGetSupportedAttributes(uint64_t user, uint32_t *context_mask, uint32_t *port_mask);

#define E_PARAM   ((int)0x80268001)
#define E_NOINIT  ((int)0x80268006)
#define E_POINTER ((int)0x8026800C)
#define E_M_API   ((int)0x80268201)
#define E_M_NOINIT ((int)0x80268203)
#define E_M_FLAG  ((int)0x80268205)
#define E_USER    ((int)0x80268010)

/* the port mask Ariel applies: ids 0 and 1; title F reads bit 0x100 (id 8), which must be clear */
static int port_mask_ok(uint32_t m) { return m == 0x3 && !(m & 0x100); }

#define E_ARG    ((int)0x80260502)
#define E_HANDLE ((int)0x80260503)
#define E_AGAIN  ((int)0x80268004)
#define E_FLAG   ((int)0x80268001)
#define E_FORMAT ((int)0x8026800E)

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

/* ---- the fake device: takes every write (the library's mixer thread writes), keeps the S16
 * frames; while g_hold is set a write waits, as a full device would ---- */
#define FAKE_FD 9
#define GRAIN 256u
#define CAP_FRAMES 32768u
static int16_t g_frames[CAP_FRAMES * 2];
static volatile uint32_t g_nframes;
static int g_device_missing;
static volatile uint64_t g_probe;        /* a context whose queue level each device write reads */
static uint32_t g_probe_level, g_probe_avail;
static volatile int g_hold;
static volatile uint32_t g_write_len;    /* the frames of the last write: the mixer's block */
static volatile int g_in_write;          /* a write is in the device (held or not) */
static volatile int g_hold_drain, g_in_drain;  /* the close's DRAIN held, as a device that plays out */
static volatile int g_close_in_write;    /* the device was closed while a write was in it */

static volatile int g_opens, g_closes;   /* device opens and closes: the one SDK port's life */
static int fake_open(void *ctx, const char *path, int flags) { g_opens++; return g_device_missing ? -ENOENT : FAKE_FD; }
static int fake_ioctl(void *ctx, int fd, unsigned long req, void *arg)
{
	if (req == SNDRV_PCM_IOCTL_DRAIN) {
		g_in_drain = 1;
		while (g_hold_drain)
			usleep(200);
		g_in_drain = 0;
	}
	if (req == SNDRV_PCM_IOCTL_WRITEI_FRAMES) {
		struct snd_xferi *x = arg;
		uint32_t n = (uint32_t)x->frames;
		g_in_write = 1;
		while (g_hold)
			usleep(200);
		if (g_probe)
			sceAudioOut2ContextGetQueueLevel(g_probe, &g_probe_level, &g_probe_avail);
		g_write_len = n;
		if (g_nframes + n <= CAP_FRAMES) {
			memcpy(&g_frames[2 * g_nframes], x->buf, (size_t)n * 4);
			g_nframes += n;
		}
		x->result = n;
		g_in_write = 0;
	}
	return 0;   /* HW_PARAMS leaves the request pinned; SW_PARAMS, PREPARE, DRAIN accepted */
}
static int fake_blocking(void *ctx, int fd) { return 0; }
static int fake_close(void *ctx, int fd) { g_close_in_write |= g_in_write; g_closes++; return 0; }

/* the float block the mixer hands the SDK port, before the SDK's own float -> S16 clamp (which
 * hides the mixer's clamp at the device): its peak (-Wl,--wrap=ariel_audio_out_output, Makefile) */
static volatile float g_peak;
int32_t __real_ariel_audio_out_output(int32_t handle, const void *ptr);
int32_t __wrap_ariel_audio_out_output(int32_t handle, const void *ptr)
{
	const float *b = ptr;
	for (uint32_t k = 0; b && k < 256 * 2; k++)     /* the mixer's block, 256 stereo frames */
		if (fabsf(b[k]) > g_peak)
			g_peak = fabsf(b[k]);
	return __real_ariel_audio_out_output(handle, ptr);
}
static const struct ariel_audio_sys fake_sys = { fake_open, fake_ioctl, fake_blocking, fake_close, NULL };

/* the exit status of f() run in a child (7 = the run stopped) */
static int stops(int (*f)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		alarm(10);              /* a child that hangs (a Push that never returns) is killed: a bad line */
		int r = f();
		fflush(stdout);
		_exit(r == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* ---- the rules A1 to A5 of research/clean-room/lot6-tests.md, section 5. Each checker takes the call,
 * so that it can also be run on a stand-in with one defect, and answers the rules that failed ---- */
typedef int (*report_call)(struct speaker_info *info, uint32_t flags);
typedef int (*attributes_call)(uint64_t handle, const struct attribute *a, uint32_t num);

/* the report between two guards, all of it one byte value */
struct guarded { uint8_t before[24]; struct speaker_info info; uint8_t after[24]; };
_Static_assert(sizeof(struct speaker_info) == 80, "the speaker report is 80 bytes");
static int all_are(const void *mem, size_t n, uint8_t v)
{
	const uint8_t *b = mem;
	while (n && *b == v)
		b++, n--;
	return n == 0;
}

/* A4: the refusals and their order, nothing written (rank 6: one emulator's) */
enum { REFUSED_NULL = 1, REFUSED_FLAGS = 2, REFUSED_ORDER = 4, REFUSED_WROTE = 8 };
static int report_refusals(report_call f)
{
	struct guarded g;
	int faults = 0;
	memset(&g, 0x7b, sizeof g);
	faults |= f(NULL, 0) != E_POINTER || f(NULL, 1) != E_POINTER ? REFUSED_NULL : 0;
	/* 2 is the first value past the limit; then one high bit alone, and with a valid low bit */
	static const uint32_t bad[] = { 2, 0x80000000u, 0x00010001u };
	for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++) {
		faults |= f(&g.info, bad[k]) != E_PARAM ? REFUSED_FLAGS : 0;
		faults |= f(NULL, bad[k]) != E_POINTER ? REFUSED_ORDER : 0;
	}
	return faults | (all_are(&g, sizeof g, 0x7b) ? 0 : REFUSED_WROTE);
}

/* A5: the report of a two-channel television for one flag value, over `fill`: the 80 bytes built from
 * the rule, and not one more. No field's byte is 0x6d or 0xb4, the two fills used */
enum { REPORT_ANSWER = 1, REPORT_BYTES = 2, REPORT_GUARD = 4 };
static int report_faults(report_call f, uint32_t flags, uint8_t fill)
{
	struct guarded g;
	struct speaker_info want;
	memset(&want, 0, sizeof want);
	want.available_bits = 1u << 0 | 1u << 1;
	want.angle[0][0] = 30;                  /* [slot][azimuth, elevation]: left, then right */
	want.angle[1][0] = -30;
	for (int slot = 2; slot < 16; slot++)
		want.angle[slot][0] = want.angle[slot][1] = -360;
	memset(&g, fill, sizeof g);
	int faults = f(&g.info, flags) ? REPORT_ANSWER : 0;
	faults |= memcmp(&g.info, &want, sizeof want) ? REPORT_BYTES : 0;
	return faults | (all_are(g.before, sizeof g.before, fill) && all_are(g.after, sizeof g.after, fill) ? 0 : REPORT_GUARD);
}

/* A2: `dead` is no live context's handle; every list with it is a bad one too, so the order shows
 * (rank 6: one emulator's) */
enum { LIST_HANDLE = 1, LIST_NULL = 2, LIST_EMPTY = 4 };
static int list_faults(attributes_call f, uint64_t live, uint64_t dead)
{
	int faults = f(dead, NULL, 3) != E_HANDLE || f(0, NULL, 1) != E_HANDLE || f(dead, NULL, 0) != E_HANDLE ? LIST_HANDLE : 0;
	faults |= live && (f(live, NULL, 1) != E_ARG || f(live, NULL, UINT32_MAX) != E_ARG) ? LIST_NULL : 0;
	return faults | (live && f(live, NULL, 0) ? LIST_EMPTY : 0);
}
/* the same for a context that lived and was destroyed (run in a child: the kept handles stay as they are) */
static int destroyed_context(void)
{
	struct ctx_param p;
	uint64_t h = 0;
	sceAudioOut2ContextResetParam(&p);
	if (sceAudioOut2ContextCreate(&p, NULL, 0, &h) || sceAudioOut2ContextSetAttributes(h, NULL, 0) ||
	    sceAudioOut2ContextDestroy(h))
		return 1;
	return list_faults(sceAudioOut2ContextSetAttributes, 0, h);
}

/* the stand-ins: the library's answer with one defect each */
static int report_swapped(struct speaker_info *i, uint32_t flags)
{
	int r = sceAudioOut2GetSpeakerInfo(i, flags);
	if (!r)
		i->angle[0][0] = -30, i->angle[1][0] = 30;
	return r;
}
static int report_empty_zero(struct speaker_info *i, uint32_t flags)
{
	int r = sceAudioOut2GetSpeakerInfo(i, flags);
	if (!r)
		memset(i->angle[2], 0, 14 * sizeof i->angle[0]);
	return r;
}
static int report_81(struct speaker_info *i, uint32_t flags)
{
	int r = sceAudioOut2GetSpeakerInfo(i, flags);
	if (!r)
		memset((uint8_t *)i + offsetof(struct guarded, after) - offsetof(struct guarded, info), 0, 1);
	return r;
}
static int report_flags_first(struct speaker_info *i, uint32_t flags)
{
	return flags > 1 ? E_PARAM : sceAudioOut2GetSpeakerInfo(i, flags);
}
static int list_first(uint64_t h, const struct attribute *a, uint32_t num)
{
	return !a && num ? E_ARG : sceAudioOut2ContextSetAttributes(h, a, num);
}

static uint64_t g_context;
static int port_of_type(uint16_t type, uint32_t format, uint32_t freq)
{
	struct port_param pp = { .port_type = type, .data_format = format, .sampling_freq = freq };
	uint64_t h;
	return sceAudioOut2PortCreate(g_context, &pp, &h);
}
static int port_type1(void) { return port_of_type(1, 0x200, 48000); }
static int port_type3(void) { return port_of_type(3, 0x200, 48000); }
static int port_type2(void) { return port_of_type(2, 0x200, 48000); }
static int port_44k(void) { return port_of_type(0, 0x200, 44100); }
static int port_bit7(void) { return port_of_type(0, 0x880, 48000); }
/* control of the queue level: a title that advances without reading it (17 grains, no push) */
static int advance_17(void)
{
	for (int k = 0; k < 17; k++)
		sceAudioOut2ContextAdvance(g_context);
	return 0;
}

/* title D's output thread (eboot+0xc1ad20): wait on the semaphore, push one grain, blocking */
static sem_t g_grains;
static int g_to_push;
static void *pusher(void *arg)
{
	for (int k = 0; k < g_to_push; k++) {
		sem_wait(&g_grains);
		sceAudioOut2ContextPush(g_context, 1);
	}
	return arg;
}

static int set_data(uint64_t port, const void *buf)
{
	struct attribute a = { 0, 0, &buf, 8 };
	return sceAudioOut2PortSetAttributes(port, &a, 1);
}
/* title F's form (eboot.bin+0x68054e0): the address in an 8-byte slot, the size the buffer's */
static int set_data_sized(uint64_t port, const void *buf, uint64_t size)
{
	struct attribute a = { 0, 0, &buf, size };
	return sceAudioOut2PortSetAttributes(port, &a, 1);
}
static uint64_t g_size_port;
static uint64_t g_odd_size;
static int data_odd_size(void)
{
	static int16_t z[GRAIN * 2];
	return set_data_sized(g_size_port, z, g_odd_size);
}

/* the SDK's float -> S16: clamp, * 32767, nearest (half up) */
static int16_t s16(float v)
{
	if (v > 1) v = 1;
	if (v < -1) v = -1;
	return (int16_t)floorf(v * 32767.0f + 0.5f);
}

/* ---- several contexts, one mixer (the author's decision of 2026-12-07; spec, "Several contexts:
 * one mixer"). Each case runs in a child (stops()), from the state right after the first context's
 * ContextCreate (the SDK port open, no port yet). ---- */

static uint64_t make_ctx(uint32_t ports, uint32_t objects, uint32_t depth, uint32_t grain)
{
	struct ctx_param p;
	sceAudioOut2ContextResetParam(&p);
	p.max_ports = ports;
	p.max_object_ports = objects;
	p.queue_depth = depth;
	p.num_grains = grain;
	p.flags = 1;
	uint64_t h = 0;
	return sceAudioOut2ContextCreate(&p, NULL, 0x10000, &h) ? 0 : h;
}
static uint64_t make_port(uint64_t ctx, uint16_t type, uint32_t format)
{
	struct port_param pp = { .port_type = type, .data_format = format, .sampling_freq = 48000 };
	uint64_t h = 0;
	return sceAudioOut2PortCreate(ctx, &pp, &h) ? 0 : h;
}
static uint32_t level_of(uint64_t ctx)
{
	uint32_t level = 99;
	sceAudioOut2ContextGetQueueLevel(ctx, &level, NULL);
	return level;
}
/* the context's ring has gone to the device (the level counts the ring until the device took it),
 * down to 'want' grains (the advanced ones) */
static int settle(uint64_t ctx, uint32_t want)
{
	for (int k = 0; k < 4000; k++) {
		if (level_of(ctx) == want)
			return 1;
		usleep(500);
	}
	return 0;
}
static int drained(uint64_t ctx) { return settle(ctx, 0); }

/* a context's audio thread: n grains, the port's data set before each blocking Push */
struct pusher { uint64_t ctx, port; const void *buf; uint64_t size; int n; volatile int done; pthread_t th; };
static void *push_thread(void *v)
{
	struct pusher *a = v;
	for (int k = 0; k < a->n; k++) {
		set_data_sized(a->port, a->buf, a->size);
		sceAudioOut2ContextPush(a->ctx, 1);
	}
	a->done = 1;
	return NULL;
}
static void start(struct pusher *a) { pthread_create(&a->th, NULL, push_thread, a); }
static int done_within(struct pusher *a, int ms)
{
	for (int k = 0; k < ms * 2 && !a->done; k++)
		usleep(500);
	return a->done;
}

/* title F's pair: the engine's context (11 ports, depth 1, grain 1024) plays a stereo float port at
 * L 0.25 R 0.5; Wwise's (16 ports, 128 object ports, depth 4, grain 512) an 8-channel 0x880 port
 * with channel 0 (L) at 0.125, the rest 0. On the device a frame is one of: silence, A alone, B
 * alone, or both summed (0.375, 0.5) */
static float g_a_buf[1024 * 2], g_b_buf[512 * 8];
static void fill_ab(void)
{
	for (int f = 0; f < 1024; f++) {
		g_a_buf[2 * f] = 0.25f;
		g_a_buf[2 * f + 1] = 0.5f;
	}
	memset(g_b_buf, 0, sizeof g_b_buf);
	for (int f = 0; f < 512; f++)
		g_b_buf[8 * f] = 0.125f;
}
/* the frames of A, of B, of both, and the frames that are none of these */
static uint32_t classify(const int16_t *fr, uint32_t n, uint32_t *a, uint32_t *b, uint32_t *both)
{
	uint32_t other = 0;
	*a = *b = *both = 0;
	for (uint32_t f = 0; f < n; f++) {
		int16_t l = fr[2 * f], r = fr[2 * f + 1];
		if (l == s16(0.25f) && r == s16(0.5f))
			(*a)++;
		else if (l == s16(0.125f) && r == 0)
			(*b)++;
		else if (l == s16(0.375f) && r == s16(0.5f))
			(*both)++;
		else if (l || r)
			other++;
	}
	return other;
}
/* every frame of A and of B heard once, some of them summed in the same frames */
static int heard_both(const int16_t *fr, uint32_t n, uint32_t na, uint32_t nb)
{
	uint32_t a, b, both, other = classify(fr, n, &a, &b, &both);
	printf("[mix] %u frames: A alone %u, B alone %u, both %u, other %u (A pushed %u, B %u)\n", n, a, b, both,
	       other, na, nb);
	return other == 0 && a + both == na && b + both == nb && both > 0;
}

static int two_contexts(void)
{
	int opens = g_opens;
	uint64_t A = make_ctx(11, 0, 1, 1024), B = make_ctx(16, 128, 4, 512);
	if (!A || !B || g_opens != opens)
		return 1;                       /* two contexts, still the one SDK port */
	struct pusher pa = { .ctx = A, .port = make_port(A, 0, 0x200), .buf = g_a_buf, .size = sizeof g_a_buf, .n = 8 };
	struct pusher pb = { .ctx = B, .port = make_port(B, 0, 0x880), .buf = g_b_buf, .size = sizeof g_b_buf, .n = 16 };
	if (!pa.port || !pb.port)
		return 2;
	fill_ab();
	g_nframes = 0;
	g_hold = 1;                             /* the device full: both rings fill */
	start(&pa);
	start(&pb);
	int k;
	for (k = 0; k < 4000 && (level_of(A) < 1 || level_of(B) < 4); k++)
		usleep(500);
	g_hold = 0;
	if (k == 4000)
		return 3;
	pthread_join(pa.th, NULL);
	pthread_join(pb.th, NULL);
	if (!drained(A) || !drained(B))
		return 4;
	if (g_write_len != 256)
		return 5;                       /* the mixer's block */
	return heard_both(g_frames, g_nframes, 8 * 1024, 16 * 512) ? 0 : 6;
}
/* control: the check on a device that heard A alone (B missing) must fail */
static int heard_control(void)
{
	static int16_t fr[1024 * 2];
	for (int f = 0; f < 1024; f++) {
		fr[2 * f] = s16(0.25f);
		fr[2 * f + 1] = s16(0.5f);
	}
	return heard_both(fr, 1024, 1024, 512) ? 1 : 0;
}

/* B pushes one grain and stops; A goes on: its pushes must not wait for B (an empty ring is
 * silence for that context) */
static int not_starved(void)
{
	uint64_t A = make_ctx(11, 0, 1, 1024), B = make_ctx(16, 128, 4, 512);
	struct pusher pa = { .ctx = A, .port = make_port(A, 0, 0x200), .buf = g_a_buf, .size = sizeof g_a_buf, .n = 8 };
	uint64_t portb = make_port(B, 0, 0x880);
	if (!A || !B || !pa.port || !portb)
		return 1;
	fill_ab();
	g_nframes = 0;
	set_data_sized(portb, g_b_buf, sizeof g_b_buf);
	sceAudioOut2ContextPush(B, 1);
	start(&pa);
	if (!done_within(&pa, 2000))
		return 2;                       /* A starved */
	pthread_join(pa.th, NULL);
	if (!drained(A) || !drained(B))
		return 3;
	uint32_t a, b, both, other = classify(g_frames, g_nframes, &a, &b, &both);
	printf("[starve] A alone %u, B alone %u, both %u, other %u\n", a, b, both, other);
	return other == 0 && a + both == 8 * 1024 && b + both == 512 ? 0 : 4;
}
/* backpressure, and the control of the starve check: a pusher the device holds is not done (Push
 * waits while its ring holds the depth) */
static int starve_control(void)
{
	uint64_t A = make_ctx(11, 0, 1, 1024);
	struct pusher pa = { .ctx = A, .port = make_port(A, 0, 0x200), .buf = g_a_buf, .size = sizeof g_a_buf, .n = 2 };
	fill_ab();
	g_hold = 1;
	start(&pa);
	int done = done_within(&pa, 200);
	g_hold = 0;
	pthread_join(pa.th, NULL);
	return done ? 1 : 0;
}

/* the system's speech, 2560 frames at 0.0625 (past the 50 ms start threshold), is mixed into the
 * blocks of A's three grains: the first 2560 frames A + speech, the rest A */
static int speech_mixed(void)
{
	struct ariel_sysaudio_stats s;
	ariel_sysaudio_stats(&s);
	if (!s.attached)
		return 1;
	uint64_t A = make_ctx(11, 0, 1, 1024), port = make_port(A, 0, 0x200);
	if (!A || !port)
		return 2;
	fill_ab();
	static float sp[2560 * 2];
	for (int k = 0; k < 2560 * 2; k++)
		sp[k] = 0.0625f;
	uint32_t u;
	if (!ariel_sysaudio_begin(&u) || ariel_sysaudio_write(u, sp, 2560) != 2560)
		return 3;
	ariel_sysaudio_end(u);
	g_nframes = 0;
	for (int k = 0; k < 3; k++) {
		set_data_sized(port, g_a_buf, sizeof g_a_buf);
		sceAudioOut2ContextPush(A, 1);
	}
	if (!drained(A) || g_nframes != 3072)
		return 4;
	int with = 1, without = 1;
	for (uint32_t f = 0; f < 3072; f++) {
		float sl = f < 2560 ? 0.0625f : 0;
		with &= g_frames[2 * f] == s16(0.25f + sl) && g_frames[2 * f + 1] == s16(0.5f + sl);
		without &= g_frames[2 * f] == s16(0.25f) && g_frames[2 * f + 1] == s16(0.5f);
	}
	ariel_sysaudio_stats(&s);
	printf("[speech] with the speech %d, A alone %d (the control: 0), speech left %u\n", with, without, s.frames);
	if (without)
		return 5;                       /* control: A alone is not what came out */
	return with && s.frames == 0 && !s.active ? 0 : 6;
}

/* 0x880 (8-channel float, bit 7) read as the plain 8 channels and folded: L R C LFE Ls Rs Lb Rb =
 * 0.1 0.2 0.1 0.5 0.1 0.1 0.1 0.1 -> L 0.1 + 0.7071 x 0.3, R 0.2 + 0.7071 x 0.3, LFE dropped */
static float g_fold_l, g_fold_r;
static int folded(int with_lfe)
{
	float l = g_fold_l + (with_lfe ? 0.5f * 0.7071f : 0), r = g_fold_r + (with_lfe ? 0.5f * 0.7071f : 0);
	int ok = g_nframes == 512;
	for (uint32_t f = 0; f < 512; f++)
		ok &= abs(g_frames[2 * f] - s16(l)) <= 1 && abs(g_frames[2 * f + 1] - s16(r)) <= 1;
	return ok;
}
static int bit7_port(void)
{
	uint64_t C = make_ctx(16, 128, 4, 512), port = make_port(C, 0, 0x880);
	if (!C || !port)
		return 1;
	uint8_t st[64];
	if (sceAudioOut2PortGetState(port, st) || st[2] != 8)
		return 2;
	static float buf[512 * 8];
	static const float ch[8] = { 0.1f, 0.2f, 0.1f, 0.5f, 0.1f, 0.1f, 0.1f, 0.1f };
	for (int f = 0; f < 512; f++)
		memcpy(&buf[8 * f], ch, sizeof ch);
	g_fold_l = 0.1f + 0.7071f * 0.3f;
	g_fold_r = 0.2f + 0.7071f * 0.3f;
	g_nframes = 0;
	set_data_sized(port, buf, sizeof buf);
	sceAudioOut2ContextPush(C, 1);
	if (!drained(C))
		return 3;
	if (folded(1))
		return 4;                       /* control: the LFE folded in is not what came out */
	printf("[fold] 0x880: L %d (want %d), R %d (want %d)\n", g_frames[0], s16(g_fold_l), g_frames[1], s16(g_fold_r));
	return folded(0) ? 0 : 5;
}

/* 0xc00 (12-channel float, L R C LFE Ls Rs Lb Rb Ltf Rtf Ltb Rtb): the first eight folded as 8
 * channels, each height channel at -3 dB into its own side (research/clean-room/av-audio.md item 9,
 * decided 2026-12-21): 0.1 0.2 0.1 0.5 0.1 0.1 0.1 0.1 0.05 0.02 0.04 0.01 -> L 0.1 + 0.7071 x 0.39,
 * R 0.2 + 0.7071 x 0.33 */
static int twelve_port(void)
{
	uint64_t C = make_ctx(16, 0, 4, 512), port = make_port(C, 0, 0xc00);
	if (!C || !port)
		return 1;
	static float buf[512 * 12];
	static const float ch[12] = { 0.1f, 0.2f, 0.1f, 0.5f, 0.1f, 0.1f, 0.1f, 0.1f, 0.05f, 0.02f, 0.04f, 0.01f };
	for (int f = 0; f < 512; f++)
		memcpy(&buf[12 * f], ch, sizeof ch);
	g_fold_l = 0.1f + 0.7071f * 0.39f;
	g_fold_r = 0.2f + 0.7071f * 0.33f;
	g_nframes = 0;
	set_data_sized(port, buf, sizeof buf);
	sceAudioOut2ContextPush(C, 1);
	if (!drained(C))
		return 3;
	printf("[fold] 0xc00: L %d (want %d), R %d (want %d)\n", g_frames[0], s16(g_fold_l), g_frames[1], s16(g_fold_r));
	return folded(0) ? 0 : 5;
}

/* title F's Wwise context: 16 ports and 128 object ports, 144 port slots; the 145th port stops */
static int g_extra_port;
static int object_ports(void)
{
	uint64_t C = make_ctx(16, 128, 4, 512), last = 0;
	if (!C)
		return 1;
	for (int k = 0; k < 144; k++) {
		uint64_t h = make_port(C, 0, 0x100);
		if (!h || h == last)
			return 2;
		last = h;
	}
	uint8_t st[64];
	if (sceAudioOut2PortGetState(last, st) || st[2] != 1 || sceAudioOut2PortDestroy(last))
		return 3;
	if (!make_port(C, 0, 0x100))            /* the freed slot is taken again */
		return 4;
	if (g_extra_port) {
		printf("[test] 144 ports taken, the 145th next\n");
		make_port(C, 0, 0x100);
		return 5;
	}
	return 0;
}
/* ---- title I (spec, "Title I"): 18 ports and 256 object ports, depth 1, grain 256. The first four
 * are the ones its audio thread makes and asks for again until they succeed: main, type 1, and two
 * mono object ports that carry a stereo pair by attribute 5; the rest are objects here ---- */
#define TI_PORTS 274
static uint64_t g_ti[TI_PORTS], g_ti_ctx;
static int title_i_make(void)
{
	g_ti_ctx = make_ctx(18, 256, 1, GRAIN);
	if (!g_ti_ctx)
		return 0;
	for (int k = 0; k < TI_PORTS; k++)
		if (!(g_ti[k] = make_port(g_ti_ctx, k == 0 ? 0 : k == 1 ? 1 : 0x100, k == 0 ? 0x800 : k == 1 ? 0x200 : 0x100)))
			return 0;
	return 1;
}
/* one grain of a constant on an object port, as title I sets it: ids 0, 1, 4, 5, 3 in one list */
static int set_object(uint64_t port, float v, float gain, uint32_t side)
{
	float buf[GRAIN], four = 0, pos[3] = { 1, 0, 0 };
	const void *bufp = buf;
	for (uint32_t f = 0; f < GRAIN; f++)
		buf[f] = v;
	const struct attribute a[5] = { { 0, 0, &bufp, 8 }, { 1, 0, &gain, 4 }, { 4, 0, &four, 4 }, { 5, 0, &side, 4 },
	                                { 3, 0, pos, 12 } };
	return sceAudioOut2PortSetAttributes(port, a, 5);
}
/* the next grain of title I's context at the device: every frame L l, R r */
static int title_i_hears(float l, float r)
{
	g_nframes = 0;
	if (sceAudioOut2ContextAdvance(g_ti_ctx) || sceAudioOut2ContextPush(g_ti_ctx, 1) || !drained(g_ti_ctx) || g_nframes != GRAIN)
		return 0;
	for (uint32_t f = 0; f < GRAIN; f++)
		if (g_frames[2 * f] != s16(l) || g_frames[2 * f + 1] != s16(r)) {
			printf("[title I] frame %u: %d %d, want %d %d\n", f, g_frames[2 * f], g_frames[2 * f + 1], s16(l), s16(r));
			return 0;
		}
	return 1;
}
/* every port has its own handle, another context's ports too, and each handle reaches its own port:
 * the sound of the slots around 255 and the last one */
static int title_i_ports(void)
{
	if (!title_i_make())
		return 1;
	uint64_t other = make_ctx(18, 256, 1, GRAIN), far[3];
	for (int k = 0; k < 3; k++)
		far[k] = make_port(other, 0x100, 0x100);
	for (int i = 0; i < TI_PORTS; i++) {
		for (int j = 0; j < i; j++)
			if (g_ti[i] == g_ti[j])
				return 2;
		for (int k = 0; k < 3; k++)
			if (g_ti[i] == far[k])
				return 3;
	}
	static const int slots[] = { 2, 254, 255, 256, 257, 273 };
	for (unsigned k = 0; k < sizeof slots / sizeof *slots; k++)
		if (set_object(g_ti[slots[k]], 0.25f, 0.5f, 0) || !title_i_hears(0.125f, 0.125f))
			return 4;
	/* all 272 objects at once */
	for (int k = 2; k < TI_PORTS; k++)
		if (set_object(g_ti[k], 1.0f / 1024, 1, 0))
			return 5;
	if (!title_i_hears(272.0f / 1024, 272.0f / 1024))
		return 6;
	return title_i_hears(0, 0) ? 0 : 7;     /* control: nothing set, nothing heard */
}
/* a destroyed port's handle, the ones past the context's slots, another context's and a destroyed
 * context's are refused; the ports that live are still heard */
static int title_i_refused(void)
{
	if (!title_i_make())
		return 1;
	if (sceAudioOut2PortDestroy(g_ti[270]) || sceAudioOut2PortDestroy(g_ti[270]) != E_HANDLE ||
	    set_object(g_ti[270], 0.5f, 1, 0) != E_HANDLE)
		return 2;
	if (set_object(g_ti[273] + 1, 0.5f, 1, 0) != E_HANDLE || set_object(~0ull, 0.5f, 1, 0) != E_HANDLE ||
	    set_object(0, 0.5f, 1, 0) != E_HANDLE || set_object(g_ti[273] + (1ull << 32), 0.5f, 1, 0) != E_HANDLE)
		return 3;
	uint64_t other = make_ctx(1, 0, 1, GRAIN), far = make_port(other, 0x100, 0x100);
	if (!far || set_object(far + 1, 0.5f, 1, 0) != E_HANDLE)
		return 4;                       /* the other context has one slot */
	if (set_object(far, 0.5f, 1, 0) || set_object(g_ti[269], 0.25f, 1, 0) || !title_i_hears(0.25f, 0.25f))
		return 5;                       /* the other context's sound stays its own */
	if (make_port(g_ti_ctx, 0x100, 0x100) != g_ti[270])
		return 6;                       /* the one free slot */
	if (sceAudioOut2ContextDestroy(g_ti_ctx) || set_object(g_ti[273], 0.5f, 1, 0) != E_HANDLE ||
	    sceAudioOut2PortDestroy(g_ti[0]) != E_HANDLE)
		return 7;
	return 0;
}
/* a stereo pair over two object ports, by attribute 5: 1 left, 2 right; it stays until set again */
static int title_i_sides(void)
{
	if (!title_i_make() || set_object(g_ti[2], 0.25f, 1, 1) || set_object(g_ti[3], 0.5f, 1, 2) || !title_i_hears(0.25f, 0.5f))
		return 1;
	float left[GRAIN];
	for (uint32_t f = 0; f < GRAIN; f++)
		left[f] = 0.25f;
	if (set_data(g_ti[2], left) || !title_i_hears(0.25f, 0))
		return 2;
	return set_object(g_ti[2], 0.25f, 1, 0) || !title_i_hears(0.25f, 0.25f) ? 3 : 0;
}
static int title_i_side_3(void) { return !title_i_make() || set_object(g_ti[2], 0.25f, 1, 3) ? 1 : 0; }
static int title_i_275th(void)
{
	if (!title_i_make())
		return 1;
	printf("[test] 274 ports taken, the 275th next\n");
	make_port(g_ti_ctx, 0x100, 0x100);
	return 2;
}
static uint16_t g_state_type;
static int state_of_type(void)
{
	uint8_t st[64];
	uint64_t h = make_port(make_ctx(18, 256, 1, GRAIN), g_state_type, g_state_type == 2 ? 0x200 : 0x100);
	return h && sceAudioOut2PortGetState(h, st) ? 1 : 0;
}
static int port_type5(void) { return port_of_type(5, 0x200, 48000); }
static int port_type2_mono(void) { return port_of_type(2, 0x100, 48000); }
static int port_object_stereo(void) { return port_of_type(0x100, 0x200, 48000); }

/* `test_audio_out2 --cost`: a grain of title I's context, 274 ports open (not part of the checks:
 * times). The mix runs in Advance, under the library's lock; a grain is 5333 us */
static void cost(int playing)
{
	enum { N = 2000 };
	static double set[N], mix[N];
	float buf[GRAIN], one = 1, pos[3] = { 0 };
	const void *bufp = buf;
	uint32_t side = 0;
	const struct attribute a[5] = { { 0, 0, &bufp, 8 }, { 1, 0, &one, 4 }, { 4, 0, &one, 4 }, { 5, 0, &side, 4 },
	                                { 3, 0, pos, 12 } };
	for (uint32_t f = 0; f < GRAIN; f++)
		buf[f] = (float)f / 65536;
	double sum_set = 0, sum_mix = 0, max_mix = 0;
	for (int n = 0; n < N; n++) {
		struct timespec t[3];
		clock_gettime(CLOCK_MONOTONIC, &t[0]);
		for (int k = TI_PORTS - playing; k < TI_PORTS; k++)
			sceAudioOut2PortSetAttributes(g_ti[k], a, k < 2 ? 1 : 5);
		clock_gettime(CLOCK_MONOTONIC, &t[1]);
		sceAudioOut2ContextAdvance(g_ti_ctx);
		clock_gettime(CLOCK_MONOTONIC, &t[2]);
		set[n] = (t[1].tv_sec - t[0].tv_sec) * 1e6 + (t[1].tv_nsec - t[0].tv_nsec) / 1e3;
		mix[n] = (t[2].tv_sec - t[1].tv_sec) * 1e6 + (t[2].tv_nsec - t[1].tv_nsec) / 1e3;
		sum_set += set[n];
		sum_mix += mix[n];
		max_mix = mix[n] > max_mix ? mix[n] : max_mix;
		sceAudioOut2ContextPush(g_ti_ctx, 1);
	}
	printf("[cost] 274 ports open, %3d playing: SetAttributes of all %.1f us, Advance (the mix) %.1f us mean, %.1f us max, "
	       "of a 5333 us grain (%.2f%%)\n", playing, sum_set / N, sum_mix / N, max_mix, (sum_set + sum_mix) / N / 53.33);
}

static uint32_t g_bad_ports, g_bad_objects, g_bad_depth, g_bad_grain;
static int context_bounds(void)
{
	return make_ctx(g_bad_ports, g_bad_objects, g_bad_depth, g_bad_grain) ? 0 : 1;
}

/* title F's haptics context (eboot+0x6c0ccae, read statically): a second context, max_ports 5,
 * grain 1024, depth 1, flags 1, after the engine's own one; per pad a type 6 port, format 0x200;
 * GetQueueLevel with a null level, attribute 0 per port, Advance, a blocking Push. Its grain goes
 * through the mixer (silence: the vibration is dropped), no second device is opened */
static int haptics_context(void)
{
	int opens = g_opens;
	uint64_t second = make_ctx(5, 0, 1, 1024);
	if (second != 2 || g_opens != opens)
		return 1;
	struct port_param pp = { .port_type = 6, .data_format = 0x200, .sampling_freq = 48000, .flags = 0x100 };
	uint64_t port;
	if (sceAudioOut2PortCreate(second, &pp, &port))
		return 2;
	static float buf[1024 * 2];
	for (int k = 0; k < 1024 * 2; k++)
		buf[k] = 0.5f;
	const void *bufp = buf;
	struct attribute a = { 0, 0, &bufp, 8 };
	uint32_t avail = 9;
	if (sceAudioOut2ContextGetQueueLevel(second, NULL, &avail) || avail != 1)
		return 3;
	if (sceAudioOut2PortSetAttributes(port, &a, 1) || sceAudioOut2ContextAdvance(second))
		return 4;
	g_nframes = 0;
	if (sceAudioOut2ContextPush(second, 1) || !drained(second))
		return 5;
	int silent = g_nframes == 1024;
	for (uint32_t f = 0; f < 2 * 1024; f++)
		silent &= g_frames[f] == 0;
	if (!silent)
		return 6;
	if (sceAudioOut2ContextDestroy(second) || sceAudioOut2ContextDestroy(second) != E_HANDLE)
		return 7;
	return 0;
}
/* every port type plays on any context: a type 0, 1 and 3 port on a second one is heard */
static int g_play_type;
static int second_play_port(void)
{
	uint64_t second = make_ctx(5, 0, 1, 1024), port = make_port(second, (uint16_t)g_play_type,
	                                                             g_play_type == 3 ? 0x101 : 0x200);
	if (!second || !port)
		return 1;
	static int16_t s[1024 * 2];
	for (int k = 0; k < 1024 * 2; k++)
		s[k] = 8192;
	g_nframes = 0;
	set_data(port, s);
	sceAudioOut2ContextPush(second, 1);
	if (!drained(second))
		return 2;
	/* type 0 / 1 float: the S16 words 8192 read as floats are tiny, but not 0; type 3 mono S16: 0.25 */
	int heard = g_nframes == 1024 && (g_play_type == 3 ? g_frames[0] == s16(0.25f) : 1);
	return heard ? 0 : 3;
}
/* the output's life: open while any context lives, closed with the last, opened again by the next */
static int output_lifetime(void)
{
	int opens = g_opens, closes = g_closes;
	uint64_t B = make_ctx(5, 0, 1, 1024);
	if (!B || g_opens != opens)
		return 1;
	if (sceAudioOut2ContextDestroy(g_context) || g_closes != closes)
		return 2;                       /* B still plays: the port stays */
	uint64_t port = make_port(B, 0, 0x200);
	fill_ab();
	g_nframes = 0;
	set_data_sized(port, g_a_buf, sizeof g_a_buf);
	sceAudioOut2ContextPush(B, 1);
	if (!drained(B) || g_nframes != 1024 || g_frames[0] != s16(0.25f))
		return 3;
	if (sceAudioOut2ContextDestroy(B) || g_closes != closes + 1)
		return 4;
	struct ariel_sysaudio_stats s;
	ariel_sysaudio_stats(&s);
	if (s.attached)
		return 5;                       /* the speech's consumer went with the port */
	uint64_t C = make_ctx(5, 0, 1, 1024);
	ariel_sysaudio_stats(&s);
	return C == 1 && g_opens == opens + 1 && s.attached ? 0 : 6;
}
/* a thread that destroys a context, and one that creates one (5 ports, depth 1, grain 1024) */
static volatile int g_destroyed, g_created;
static void *destroy_thread(void *v)
{
	sceAudioOut2ContextDestroy(*(uint64_t *)v);
	g_destroyed = 1;
	return NULL;
}
static void *create_thread(void *v)
{
	*(uint64_t *)v = make_ctx(5, 0, 1, 1024);
	g_created = 1;
	return NULL;
}
static int wait_for(volatile int *flag)
{
	for (int k = 0; k < 4000 && !*flag; k++)
		usleep(500);
	return *flag;
}

/* a Push waiting for room on a context that another thread destroys returns at once: the device
 * holds the mixer's write, so no written block wakes it, only the Destroy */
static int destroy_wakes_push(void)
{
	uint64_t A = make_ctx(11, 0, 1, 1024);
	struct pusher pa = { .ctx = A, .port = make_port(A, 0, 0x200), .buf = g_a_buf, .size = sizeof g_a_buf, .n = 3 };
	if (!A || !pa.port)
		return 1;
	fill_ab();
	g_hold = 1;
	start(&pa);
	if (!wait_for(&g_in_write) || level_of(A) != 1 || done_within(&pa, 50))
		return 2;                       /* not waiting on a held device */
	sceAudioOut2ContextDestroy(A);
	int done = done_within(&pa, 1000);
	printf("[destroy] a Push waiting on the destroyed context returned: %d (the device still held)\n", done);
	if (!done)
		return 3;
	g_hold = 0;
	pthread_join(pa.th, NULL);
	return 0;
}

/* the last context destroyed while the mixer's write is in the device: the SDK port is closed after
 * that write ends, not under it */
static int close_after_write(void)
{
	uint64_t port = make_port(g_context, 0, 0x200);
	if (!port)
		return 1;
	fill_ab();
	set_data_sized(port, g_a_buf, 256 * 2 * sizeof(float));
	g_hold = 1;
	sceAudioOut2ContextPush(g_context, 1);
	if (!wait_for(&g_in_write))
		return 2;
	int closes = g_closes;
	uint64_t h = g_context;
	pthread_t d;
	pthread_create(&d, NULL, destroy_thread, &h);
	usleep(50000);
	int early = g_closes != closes || g_destroyed;
	printf("[close] the last Destroy during a held write: closed %d, returned %d (both 0 while held)\n",
	       g_closes - closes, g_destroyed);
	if (early)
		return 3;                       /* closed under the write */
	g_hold = 0;
	pthread_join(d, NULL);
	return g_closes == closes + 1 && !g_close_in_write ? 0 : 4;
}

/* two contexts whose sum passes 1: A L 0.75 R -0.75, B L 0.5 R -0.5. The block the mixer hands the
 * SDK port peaks at 1 (the clamp); the device frames show the sum happened (32767, -32767) */
static int sum_clamped(void)
{
	static float a[1024 * 2], b[1024 * 2];
	for (int f = 0; f < 1024; f++) {
		a[2 * f] = 0.75f;
		a[2 * f + 1] = -0.75f;
		b[2 * f] = 0.5f;
		b[2 * f + 1] = -0.5f;
	}
	uint64_t A = make_ctx(11, 0, 1, 1024), B = make_ctx(11, 0, 1, 1024);
	struct pusher pa = { .ctx = A, .port = make_port(A, 0, 0x200), .buf = a, .size = sizeof a, .n = 1 };
	struct pusher pb = { .ctx = B, .port = make_port(B, 0, 0x200), .buf = b, .size = sizeof b, .n = 1 };
	if (!A || !B || !pa.port || !pb.port)
		return 1;
	g_nframes = 0;
	g_peak = 0;
	g_hold = 1;                             /* both rings fill before the device takes a block */
	start(&pa);
	start(&pb);
	int k;
	for (k = 0; k < 4000 && (level_of(A) < 1 || level_of(B) < 1); k++)
		usleep(500);
	g_hold = 0;
	if (k == 4000)
		return 2;
	pthread_join(pa.th, NULL);
	pthread_join(pb.th, NULL);
	if (!drained(A) || !drained(B))
		return 3;
	uint32_t summed = 0;
	for (uint32_t f = 0; f < g_nframes; f++)
		summed += g_frames[2 * f] == 32767 && g_frames[2 * f + 1] == -32767;
	printf("[clamp] %u frames, %u of them the sum (+-1.25 at the device: 32767, -32767); the blocks' peak %.4f\n",
	       g_nframes, summed, g_peak);
	if (!summed)
		return 4;                       /* control: the sum is seen */
	return g_peak == 1.0f ? 0 : 5;
}

/* a ContextCreate while the last Destroy closes the SDK port (the close's DRAIN held) waits for the
 * close and gets the device, not the clock path */
static int create_during_close(void)
{
	int opens = g_opens, closes = g_closes;
	uint64_t h = g_context, n = 0;
	pthread_t d, c;
	g_hold_drain = 1;
	pthread_create(&d, NULL, destroy_thread, &h);
	if (!wait_for(&g_in_drain))
		return 1;
	pthread_create(&c, NULL, create_thread, &n);
	usleep(50000);
	int waited = !g_created;
	printf("[closing] a ContextCreate during the last Destroy's close: waited %d\n", waited);
	g_hold_drain = 0;
	pthread_join(d, NULL);
	pthread_join(c, NULL);
	if (!waited)
		return 2;
	if (n != 1 || g_closes != closes + 1 || g_opens != opens + 1)
		return 3;                       /* the device opened again for the new context */
	uint64_t port = make_port(n, 0, 0x200);
	fill_ab();
	g_nframes = 0;
	set_data_sized(port, g_a_buf, sizeof g_a_buf);
	sceAudioOut2ContextPush(n, 1);
	return drained(n) && g_nframes == 1024 && g_frames[0] == s16(0.25f) ? 0 : 4;
}

/* a ContextCreate while the last Destroy waits for a held device write (before its close): the
 * Create waits for the close too, then reopens the device; its Push returns and is heard */
static int create_during_write_wait(void)
{
	uint64_t port = make_port(g_context, 0, 0x200);
	if (!port)
		return 1;
	fill_ab();
	set_data_sized(port, g_a_buf, 256 * 2 * sizeof(float));
	g_hold = 1;
	sceAudioOut2ContextPush(g_context, 1);
	if (!wait_for(&g_in_write))
		return 2;
	int opens = g_opens, closes = g_closes;
	uint64_t h = g_context, n = 0;
	pthread_t d, c;
	pthread_create(&d, NULL, destroy_thread, &h);
	usleep(50000);                          /* Destroy waits for the write */
	pthread_create(&c, NULL, create_thread, &n);
	usleep(50000);
	int waited = !g_created;
	printf("[closing] a ContextCreate while the last Destroy waits for a held write: waited %d\n", waited);
	g_hold = 0;
	pthread_join(d, NULL);
	pthread_join(c, NULL);
	if (!waited)
		return 3;
	if (n != 1 || g_closes != closes + 1 || g_opens != opens + 1)
		return 4;                       /* the device closed, then opened again for the new context */
	struct pusher pn = { .ctx = n, .port = make_port(n, 0, 0x200), .buf = g_a_buf, .size = sizeof g_a_buf, .n = 2 };
	if (!pn.port)
		return 5;
	g_nframes = 0;
	start(&pn);
	if (!done_within(&pn, 2000))
		return 6;                       /* its Push hangs: no mixer writes for it */
	pthread_join(pn.th, NULL);
	return drained(n) && g_nframes == 2048 && g_frames[0] == s16(0.25f) ? 0 : 7;
}

/* 32 contexts in all (the module's table), the 33rd stops */
static int contexts_32(void)
{
	struct ctx_param p;
	sceAudioOut2ContextResetParam(&p);
	uint64_t h, seen = 0;
	for (int k = 2; k <= 32; k++) {
		if (sceAudioOut2ContextCreate(&p, NULL, 0, &h) || h != (uint64_t)k)
			return 1;
		seen++;
	}
	printf("[test] %llu more contexts taken, the 33rd next\n", (unsigned long long)seen);
	sceAudioOut2ContextCreate(&p, NULL, 0, &h);
	return 2;
}

/* the clock's bound for n pushes of a grain: the first starts the clock at once, so >= n - 1 grains;
 * the upper bound only catches a clock far slow */
static int clock_kept(double ms, int n, uint32_t grain)
{
	double want = (n - 1) * grain * 1000.0 / 48000;
	return ms >= want - 0.1 && ms < want + 250;
}
static double ms_since(const struct timespec *t0)
{
	struct timespec t1;
	clock_gettime(CLOCK_MONOTONIC, &t1);
	return (t1.tv_sec - t0->tv_sec) * 1e3 + (t1.tv_nsec - t0->tv_nsec) / 1e6;
}

int main(int argc, char **argv)
{
	ariel_audio_set_sys(&fake_sys);
	setenv("ARIEL_AUDIO_DEVICE", "0,3", 1);
	if (argc > 1 && !strcmp(argv[1], "--cost")) {
		if (sceAudioOut2Initialize() || !title_i_make())
			return 1;
		cost(272);
		cost(8);
		cost(0);
		return 0;
	}

	/* A1: before Initialize every call answers "not initialised", whatever its arguments: one call
	 * valid in all else, one with every other argument wrong. No other call of the library comes first */
	uint32_t mparam[8] = { 1 };             /* a parameter set's id, then its words */
	{
		struct guarded g;
		memset(&g, 0x7b, sizeof g);
		expect("A1: GetSpeakerInfo before Initialize", sceAudioOut2GetSpeakerInfo(&g.info, 0), E_NOINIT);
		expect("A1: GetSpeakerInfo before Initialize, flags 6", sceAudioOut2GetSpeakerInfo(&g.info, 6), E_NOINIT);
		expect("A1: the report untouched", all_are(&g, sizeof g, 0x7b), 1);
		expect("A1: GetSpeakerInfo before Initialize, null and flags 6", sceAudioOut2GetSpeakerInfo(NULL, 6), E_NOINIT);
		expect("A1: MasteringInit before Initialize", sceAudioOut2MasteringInit(0), E_NOINIT);
		expect("A1: MasteringInit before Initialize, flags 0x44", sceAudioOut2MasteringInit(0x44), E_NOINIT);
		expect("A1: MasteringSetParam before Initialize", sceAudioOut2MasteringSetParam(mparam, 0, 0), E_NOINIT);
		expect("A1: MasteringSetParam before Initialize, all wrong", sceAudioOut2MasteringSetParam(NULL, 77, 6), E_NOINIT);
		expect("A1: MasteringTerm before Initialize", sceAudioOut2MasteringTerm(), E_NOINIT);
	}

	/* Initialize: once, then 0x80268004 */
	expect("Initialize", sceAudioOut2Initialize(), 0);
	expect("Initialize again", sceAudioOut2Initialize(), E_AGAIN);

	/* users */
	uint64_t u1 = 0, u2 = 0;
	expect("UserCreate null", sceAudioOut2UserCreate(0x10000000, NULL), E_ARG);
	expect("UserCreate", sceAudioOut2UserCreate(0x10000000, &u1), 0);
	expect("UserCreate 2", sceAudioOut2UserCreate(0x10000000, &u2), 0);
	expect("user handles from 1", (long long)(u1 * 10 + u2), 12);
	expect("UserDestroy unknown", sceAudioOut2UserDestroy(99), 0);

	/* parameters */
	struct ctx_param p;
	memset(&p, 0x5a, sizeof(p));
	expect("ResetParam null", sceAudioOut2ContextResetParam(NULL), E_ARG);
	expect("ResetParam", sceAudioOut2ContextResetParam(&p), 0);
	expect("defaults", (long long)p.max_ports << 32 | p.queue_depth << 16 | p.num_grains, 16ll << 32 | 1 << 16 | 256);
	expect("defaults zero the rest", p.flags | p.reserved[9] | p.max_object_ports, 0);
	uint64_t mem = 0;
	expect("QueryMemory", sceAudioOut2ContextQueryMemory(&p, &mem), 0);
	expect("QueryMemory size", (long long)mem, 0x10000);
	expect("QueryMemory null", sceAudioOut2ContextQueryMemory(&p, NULL), E_ARG);

	/* context */
	p.queue_depth = 3;
	expect("ContextCreate null", sceAudioOut2ContextCreate(NULL, NULL, 0, &g_context), E_ARG);
	expect("ContextCreate", sceAudioOut2ContextCreate(&p, NULL, mem, &g_context), 0);
	/* several contexts, one mixer (each case in a child, from this state) */
	expect("title F's haptics context: a second one, through the mixer, no second device", stops(haptics_context), 0);
	g_play_type = 0;
	expect("a main port on the second context is heard", stops(second_play_port), 0);
	g_play_type = 1;
	expect("a type 1 port on the second context is heard", stops(second_play_port), 0);
	g_play_type = 3;
	expect("a pad speaker port on the second context is heard", stops(second_play_port), 0);
	g_play_type = 2;
	expect("a type 2 port on the second context is heard", stops(second_play_port), 0);
	g_play_type = 5;
	expect("control: a type 5 port on the second context still stops", stops(second_play_port), 7);
	expect("two contexts (grain 1024 and 512, 0x880) both heard, summed, in blocks of 256", stops(two_contexts), 0);
	expect("control: a device that heard A alone fails the check", stops(heard_control), 0);
	expect("a context that stops pushing does not starve the other", stops(not_starved), 0);
	expect("backpressure: a Push waits while the held device keeps its ring full (also the starve check's control)",
	       stops(starve_control), 0);
	expect("the system's speech is mixed into the blocks (control: A alone is not what came out)", stops(speech_mixed), 0);
	expect("0x880: 8-channel float, bit 7, accepted and folded (control: the LFE folded in is seen)", stops(bit7_port), 0);
	expect("0xc00: 12 channels folded, the heights at -3 dB into their side", stops(twelve_port), 0);
	expect("16 ports + 128 object ports: 144 port slots", stops(object_ports), 0);
	g_extra_port = 1;
	expect("control: the 145th port stops", stops(object_ports), 7);
	expect("title I: 274 ports, distinct handles, each heard (slots 254 to 257 and 273, then all)", stops(title_i_ports), 0);
	expect("title I: stale and foreign port handles refused", stops(title_i_refused), 0);
	expect("title I: attribute 5 puts an object port on one side", stops(title_i_sides), 0);
	expect("title I: attribute 5 = 3 stops", stops(title_i_side_3), 7);
	expect("title I: the 275th port stops", stops(title_i_275th), 7);
	expect("a type 5 port stops", stops(port_type5), 7);
	expect("a mono type 2 port stops", stops(port_type2_mono), 7);
	expect("a stereo object port stops", stops(port_object_stereo), 7);
	g_state_type = 2;
	expect("the state of a type 2 port stops", stops(state_of_type), 7);
	g_state_type = 0x100;
	expect("the state of an object port stops", stops(state_of_type), 7);
	struct { uint32_t ports, objects, depth, grain; int want; const char *what; } bounds[] = {
		{ 0x20, 0x100, 0x10, 0x800, 0, "the bounds themselves: 0x20 ports, 0x100 object ports, depth 0x10, grain 2048" },
		{ 0x21, 0, 1, 256, 7, "0x21 ports stop" },
		{ 18, 0x101, 1, 256, 7, "0x101 object ports stop" },
		{ 16, 0, 0x11, 256, 7, "queue depth 0x11 stops" },
		{ 16, 0, 1, 384, 7, "grain 384 (not a multiple of 256) stops" },
		{ 16, 0, 1, 0x900, 7, "grain 2304 stops" },
	};
	for (unsigned k = 0; k < sizeof bounds / sizeof *bounds; k++) {
		g_bad_ports = bounds[k].ports;
		g_bad_objects = bounds[k].objects;
		g_bad_depth = bounds[k].depth;
		g_bad_grain = bounds[k].grain;
		expect(bounds[k].what, stops(context_bounds), bounds[k].want);
	}
	expect("the output stays while a context lives, closes with the last, opens with the next", stops(output_lifetime), 0);
	expect("32 contexts, the 33rd stops", stops(contexts_32), 7);
	expect("a Push waiting on a context another thread destroys returns (the device held)", stops(destroy_wakes_push), 0);
	expect("the last context destroyed during a device write: the port closes after the write", stops(close_after_write), 0);
	expect("two contexts summed past 1: the block clamped to 1 (control: the sum is seen at the device)",
	       stops(sum_clamped), 0);
	expect("a ContextCreate during the last Destroy's close waits and gets the device", stops(create_during_close), 0);
	expect("a ContextCreate while the last Destroy waits for a held write waits, reopens the device, its Push heard",
	       stops(create_during_write_wait), 0);
	uint32_t level = 9, avail = 9;
	expect("GetQueueLevel", sceAudioOut2ContextGetQueueLevel(g_context, &level, &avail), 0);
	expect("level 0, available = depth", level * 10 + avail, 3);
	expect("GetQueueLevel null pointers", sceAudioOut2ContextGetQueueLevel(g_context, NULL, NULL), 0);
	expect("GetQueueLevel bad handle", sceAudioOut2ContextGetQueueLevel(77, &level, &avail), E_HANDLE);

	/* A2, A3: the context attributes */
	expect("A2: the handle, then the list", list_faults(sceAudioOut2ContextSetAttributes, g_context, 0x5150), 0);
	expect("A2: a destroyed context's handle", stops(destroyed_context), 0);
	expect("control: the list before the handle is seen", list_faults(list_first, g_context, 0x5150), LIST_HANDLE);
	{
		/* title D's call, a fact: id 2, a 4-byte 1 */
		const uint32_t one = 1;
		const struct attribute title_d = { .attribute_id = 2, .value = &one, .value_size = sizeof one };
		expect("A3: title D's attribute", sceAudioOut2ContextSetAttributes(g_context, &title_d, 1), 0);
		const float pair[2] = { 0.5f, -0.25f };
		const struct attribute list[3] = {
			{ .attribute_id = 7, .value = pair, .value_size = sizeof pair },
			{ .attribute_id = 4, .value = NULL, .value_size = 0 },
			{ .attribute_id = 2, .value = &one, .value_size = sizeof one },
		};
		expect("A3: three attributes, one without a value", sceAudioOut2ContextSetAttributes(g_context, list, 3), 0);
	}

	/* the supported attributes (AnyPS5 1891347 docs/dev/debt/libSceAudioOut.md:105, the PS5 module's
	 * checks): handles 0 and -1 answer 0x80268010 before the outputs, two null outputs 0x80268001;
	 * the masks are Ariel's applied ids, port 0 and 1 (0x3, bit 0x100 that title F reads clear),
	 * context none */
	uint64_t sa_user = 0;
	expect("UserCreate for the supported attributes", sceAudioOut2UserCreate(0x1001, &sa_user), 0);
	uint32_t cmask = 0xdead, pmask = 0xbeef;
	expect("GetSupportedAttributes handle 0", sceAudioOut2UserGetSupportedAttributes(0, &cmask, &pmask), E_USER);
	expect("GetSupportedAttributes handle -1", sceAudioOut2UserGetSupportedAttributes(~0ull, &cmask, &pmask), E_USER);
	expect("GetSupportedAttributes handle 0, null outputs (the handle first)",
	       sceAudioOut2UserGetSupportedAttributes(0, NULL, NULL), E_USER);
	expect("GetSupportedAttributes handle -1, null outputs (the handle first)",
	       sceAudioOut2UserGetSupportedAttributes(~0ull, NULL, NULL), E_USER);
	expect("GetSupportedAttributes two null outputs", sceAudioOut2UserGetSupportedAttributes(sa_user, NULL, NULL), E_PARAM);
	expect("nothing written on an error", (uint64_t)cmask << 32 | pmask, 0xdead0000beefull);
	expect("GetSupportedAttributes both", sceAudioOut2UserGetSupportedAttributes(sa_user, &cmask, &pmask), 0);
	expect("context mask: no context id applied", cmask, 0);
	expect("port mask: ids 0 (PCM) and 1 (gain), bit 0x100 (id 8) clear", port_mask_ok(pmask), 1);
	pmask = 0xbeef;
	expect("GetSupportedAttributes context mask alone", sceAudioOut2UserGetSupportedAttributes(sa_user, &cmask, NULL), 0);
	expect("context mask alone: 0, the port output untouched", (uint64_t)cmask << 32 | pmask, 0xbeefull);
	cmask = 0xdead;
	expect("GetSupportedAttributes port mask alone (title F's bit)", sceAudioOut2UserGetSupportedAttributes(sa_user, NULL, &pmask), 0);
	expect("port mask alone: 0x3, the context output untouched", (uint64_t)cmask << 32 | pmask, 0xdead00000003ull);
	expect("GetSupportedAttributes a handle never created (not looked up)",
	       sceAudioOut2UserGetSupportedAttributes(0x1234, &cmask, &pmask), 0);
	g_checks++;
	if (port_mask_ok(0x103) || port_mask_ok(0x1)) {  /* control: the check sees a wrong mask */
		printf("[bad] control: a port mask 0x103 or 0x1 passes the mask check\n");
		g_bad++;
	} else {
		printf("[control] port masks 0x103 and 0x1 fail the mask check: seen\n");
	}
	expect("UserDestroy after the supported attributes", sceAudioOut2UserDestroy(sa_user), 0);

	/* A4, A5: the speaker report */
	expect("A4: GetSpeakerInfo's refusals", report_refusals(sceAudioOut2GetSpeakerInfo), 0);
	expect("A5: the report, flags 0", report_faults(sceAudioOut2GetSpeakerInfo, 0, 0x6d), 0);
	expect("A5: the report, flags 1", report_faults(sceAudioOut2GetSpeakerInfo, 1, 0xb4), 0);
	expect("control: the flags before the pointer is seen", report_refusals(report_flags_first), REFUSED_ORDER);
	expect("control: left and right exchanged is seen", report_faults(report_swapped, 0, 0x6d), REPORT_BYTES);
	expect("control: empty slots at 0 are seen", report_faults(report_empty_zero, 0, 0x6d), REPORT_BYTES);
	expect("control: an 81st byte is seen", report_faults(report_81, 1, 0xb4), REPORT_GUARD);

	/* sceAudioOut2Set3DLatency(selector, output) (research/clean-room/av-audio.md section 6, the facts
	 * of research/libSceAudioOut2-spec.md "The lot of 2026-11-22"): selector 0 takes outputs 0..2,
	 * selector 0xFF outputs 1..2; any other selector or output 0x80268001; a taken call answers 0 every
	 * time it is made */
	{
		static const struct { int sel; uint32_t out; int want; const char *what; } lat[] = {
			{ 0, 0, 0, "3D latency: selector 0, output 0" },
			{ 0, 2, 0, "3D latency: selector 0, output 2" },
			{ 0xFF, 1, 0, "3D latency: selector 0xFF, output 1" },
			{ 0xFF, 2, 0, "3D latency: selector 0xFF, output 2" },
			{ 0, 3, E_PARAM, "3D latency: output 3 refused" },
			{ 0xFF, 3, E_PARAM, "3D latency: selector 0xFF, output 3 refused" },
			{ 0xFF, 0, E_PARAM, "3D latency: selector 0xFF with output 0 refused" },
			{ 1, 0, E_PARAM, "3D latency: selector 1 refused" },
			{ 0xFE, 1, E_PARAM, "3D latency: selector 0xFE refused" },
			{ 0x1FF, 1, E_PARAM, "3D latency: selector 0x1FF refused" },
			{ 0, 1, 0, "3D latency: selector 0, output 1" },
			{ 0, 1, 0, "3D latency: the same call again" },
		};
		for (unsigned i = 0; i < sizeof lat / sizeof lat[0]; i++)
			expect(lat[i].what, sceAudioOut2Set3DLatency(lat[i].sel, lat[i].out), lat[i].want);
	}

	/* the mastering stage, after Initialize: SetParam answers "not initialised" for any pointer until
	 * MasteringInit; MasteringInit with a flag is refused and initialises nothing; once initialised it
	 * answers 0 whatever the flags; SetParam then checks the pointer before the flags (flags above 1
	 * refused); one Term ends any number of Inits */
	expect("mastering: SetParam before MasteringInit", sceAudioOut2MasteringSetParam(mparam, 0, 0), E_M_NOINIT);
	expect("mastering: SetParam null before MasteringInit", sceAudioOut2MasteringSetParam(NULL, 0, 0), E_M_NOINIT);
	expect("mastering: Term before MasteringInit", sceAudioOut2MasteringTerm(), E_M_NOINIT);
	expect("mastering: Init with flag 1 refused", sceAudioOut2MasteringInit(1), E_M_API);
	expect("mastering: Init with flag 0x80 refused", sceAudioOut2MasteringInit(0x80), E_M_API);
	expect("mastering: the refused Init initialised nothing", sceAudioOut2MasteringSetParam(mparam, 0, 0),
	       E_M_NOINIT);
	expect("mastering: Init", sceAudioOut2MasteringInit(0), 0);
	expect("mastering: Init again", sceAudioOut2MasteringInit(0), 0);
	expect("mastering: Init with a flag once initialised", sceAudioOut2MasteringInit(1), 0);
	expect("mastering: SetParam null, flags 2: the pointer first", sceAudioOut2MasteringSetParam(NULL, 0, 2), E_M_API);
	expect("mastering: SetParam null", sceAudioOut2MasteringSetParam(NULL, 0, 0), E_M_API);
	expect("mastering: SetParam flags 2 refused", sceAudioOut2MasteringSetParam(mparam, 0, 2), E_M_FLAG);
	expect("mastering: SetParam flags 1", sceAudioOut2MasteringSetParam(mparam, 0, 1), 0);
	expect("mastering: SetParam flags 0", sceAudioOut2MasteringSetParam(mparam, 0, 0), 0);
	expect("mastering: Term after three Inits", sceAudioOut2MasteringTerm(), 0);
	expect("mastering: a second Term", sceAudioOut2MasteringTerm(), E_M_NOINIT);
	expect("mastering: SetParam after Term", sceAudioOut2MasteringSetParam(mparam, 0, 0), E_M_NOINIT);

	/* ports: the format checks */
	struct port_param pp = { .port_type = 0, .data_format = 0x200, .sampling_freq = 48000, .user_handle = u1 };
	uint64_t pa = 0, pb = 0, bad = 0;
	expect("PortCreate bad context", sceAudioOut2PortCreate(55, &pp, &pa), E_HANDLE);
	expect("PortCreate null", sceAudioOut2PortCreate(g_context, NULL, &pa), E_ARG);
	pp.data_format = 0x280;
	expect("bit 7 without 8 channels", sceAudioOut2PortCreate(g_context, &pp, &bad), E_FLAG);
	expect("refusal writes -1", (long long)bad, -1);
	bad = 0;
	pp.data_format = 0x600;
	expect("6 channels refused", sceAudioOut2PortCreate(g_context, &pp, &bad), E_FORMAT);
	expect("refusal writes -1 (format)", (long long)bad, -1);
	pp.data_format = 0x202;
	expect("sample type 2 refused", sceAudioOut2PortCreate(g_context, &pp, &bad), E_FORMAT);
	expect("port type 1 opens (main mix)", stops(port_type1), 0);
	expect("port type 3 (the pad's speaker) opens", stops(port_type3), 0);
	expect("port type 2 (stereo float) taken", stops(port_type2), 0);
	expect("44100 Hz stops", stops(port_44k), 7);
	expect("bit 7 with 8 channels opens (read as the plain 8 channels)", stops(port_bit7), 0);
	pp.data_format = 0x200;             /* stereo float */
	expect("PortCreate stereo float", sceAudioOut2PortCreate(g_context, &pp, &pa), 0);
	pp.data_format = 0x101;             /* mono S16 */
	expect("PortCreate mono s16", sceAudioOut2PortCreate(g_context, &pp, &pb), 0);
	expect("port handles from 1", (long long)(pa * 10 + pb), 12);

	/* the port state: output 1, the format's channels, volume -1 (libSceAudioOut's rule, decided
	 * 2026-12-21: research/clean-room/av-audio.md item 8), the rest 0; 64 bytes only */
	uint8_t st[72];
	memset(st, 0xcc, sizeof st);
	expect("PortGetState bad handle", sceAudioOut2PortGetState(99, st), E_HANDLE);
	expect("PortGetState bad handle: nothing written", st[0], 0xcc);
	expect("PortGetState null", sceAudioOut2PortGetState(pa, NULL), E_ARG);
	expect("PortGetState stereo", sceAudioOut2PortGetState(pa, st), 0);
	int16_t vol16;
	memcpy(&vol16, st + 4, 2);
	int rest0 = 1;
	for (int i = 6; i < 64; i++)
		rest0 &= st[i] == 0;
	expect("state: output 1 (main), 2 channels, volume -1",
	       st[0] == 1 && st[1] == 0 && st[2] == 2 && st[3] == 0 && vol16 == -1, 1);
	expect("state: reroute counter, flags, reserved 0", rest0, 1);
	expect("state: nothing past 64 bytes", st[64] == 0xcc && st[71] == 0xcc, 1);
	expect("PortGetState mono", sceAudioOut2PortGetState(pb, st) == 0 && st[2] == 1, 1);
	/* control: the mono port read as stereo must be seen as wrong */
	expect("control: the mono port is not 2 channels", st[2] != 2, 1);

	/* attributes and the mix: A stereo float L 0.5 R 0.25; B mono S16 8192 at gain 0.5 -> 0.125 both */
	static float a_buf[GRAIN * 2];
	static int16_t b_buf[GRAIN];
	for (unsigned f = 0; f < GRAIN; f++) {
		a_buf[2 * f] = 0.5f;
		a_buf[2 * f + 1] = 0.25f;
		b_buf[f] = 8192;
	}
	float half = 0.5f;
	struct attribute vol = { 1, 0, &half, sizeof(float) };
	struct attribute unknown = { 5, 0, &half, 4 };
	expect("SetAttributes bad handle", sceAudioOut2PortSetAttributes(42, &vol, 1), E_HANDLE);
	expect("SetAttributes null list", sceAudioOut2PortSetAttributes(pb, NULL, 1), E_ARG);
	/* 8 gains on a mono port (title A gives 8 to a stereo one): the first one is taken */
	float eight[8] = { 0.5f, 9, 9, 9, 9, 9, 9, 9 };
	struct attribute vol8 = { 1, 0, eight, sizeof(eight) };
	expect("volume B (8 gains; the mix below sees whether 0.5 was taken)", sceAudioOut2PortSetAttributes(pb, &vol8, 1), 0);
	expect("unknown attribute ignored", sceAudioOut2PortSetAttributes(pb, &unknown, 1), 0);
	expect("data A in title F's form (stereo float: the size GRAIN x 2 x 4)", set_data_sized(pa, a_buf, GRAIN * 2 * 4), 0);
	expect("data B in title F's form (the size the grain's bytes)", set_data_sized(pb, b_buf, GRAIN * 2), 0);
	g_size_port = pb;
	g_odd_size = GRAIN * 2 - 2;
	int ctl_size = stops(data_odd_size);
	expect("control: data with the grain's bytes - 2 stops", ctl_size, 7);
	g_odd_size = GRAIN * 4;
	expect("data with twice the grain's bytes stops", stops(data_odd_size), 7);
	g_odd_size = 4;
	expect("data with 4 bytes stops", stops(data_odd_size), 7);
	g_odd_size = 0;
	expect("data with 0 bytes stops", stops(data_odd_size), 7);
	/* the copy is taken at the set: changing the buffers now must not be heard */
	for (unsigned f = 0; f < GRAIN; f++) {
		a_buf[2 * f] = -1.0f;
		b_buf[f] = -32768;
	}
	g_nframes = 0;
	expect("Push (mixes itself)", sceAudioOut2ContextPush(g_context, 1), 0);
	expect("... through the mixer", drained(g_context), 1);
	expect("one grain reached the device", g_nframes, GRAIN);
	int16_t L = s16(0.625f), R = s16(0.375f);
	int mix_ok = 1;
	for (unsigned f = 0; f < GRAIN; f++)
		mix_ok &= g_frames[2 * f] == L && g_frames[2 * f + 1] == R;
	expect("mix = copy at the set, gains and fold", mix_ok, 1);
	expect("left", g_frames[0], 20479);
	expect("right", g_frames[1], 12288);

	/* Advance takes the grain; Push sends the oldest advanced one, in order */
	for (unsigned f = 0; f < GRAIN; f++)
		a_buf[2 * f] = a_buf[2 * f + 1] = 0.1f;
	set_data(pa, a_buf);
	expect("Advance", sceAudioOut2ContextAdvance(g_context), 0);
	for (unsigned f = 0; f < GRAIN; f++)
		a_buf[2 * f] = a_buf[2 * f + 1] = 0.2f;
	set_data(pa, a_buf);
	expect("Advance 2", sceAudioOut2ContextAdvance(g_context), 0);
	/* the queue level counts the grains advanced and not pushed, and the ones in the ring (the block
	 * the mixer is writing included) (AnyPS5 5e58891 AudioOut2Context.cpp:438); the depth is 3 */
	sceAudioOut2ContextGetQueueLevel(g_context, &level, &avail);
	expect("2 advanced: level 2, available 1", level * 10 + avail, 21);
	g_nframes = 0;
	g_probe = g_context;
	expect("Push 1", sceAudioOut2ContextPush(g_context, 1), 0);
	settle(g_context, 1);
	g_probe = 0;
	expect("during the mixer's write of Push 1's grain: level 2 (1 advanced, 1 at the device), available 1",
	       g_probe_level * 10 + g_probe_avail, 21);
	sceAudioOut2ContextGetQueueLevel(g_context, &level, &avail);
	expect("after Push 1: level 1, available 2", level * 10 + avail, 12);
	expect("Push 2 (non-blocking)", sceAudioOut2ContextPush(g_context, 0), 0);
	drained(g_context);
	sceAudioOut2ContextGetQueueLevel(g_context, &level, &avail);
	expect("after Push 2: level 0, available 3", level * 10 + avail, 3);
	expect("advanced grains in order", (long long)g_frames[0] << 16 | (uint16_t)g_frames[2 * GRAIN], (long long)s16(0.1f) << 16 | (uint16_t)s16(0.2f));

	/* a port without a new buffer is silent (A moves through a ring) */
	g_nframes = 0;
	expect("Push without data", sceAudioOut2ContextPush(g_context, 1), 0);
	drained(g_context);
	int silent = g_nframes == GRAIN;
	for (unsigned f = 0; f < GRAIN * 2; f++)
		silent &= g_frames[f] == 0;
	expect("silence without data", silent, 1);

	/* control: the same check must see a grain that is not silent (the previous one) as wrong */
	g_nframes = 0;
	set_data(pa, a_buf);
	sceAudioOut2ContextPush(g_context, 1);
	drained(g_context);
	int control = 1;
	for (unsigned f = 0; f < GRAIN * 2; f++)
		control &= g_frames[f] == 0;
	g_checks++;
	if (control) {
		printf("[bad] control: a grain with data read as silence\n");
		g_bad++;
	} else {
		printf("[control] a grain with data is not silence: seen\n");
	}

	/* more grains advanced than the depth: the level stops at the depth, nothing is available */
	for (int k = 0; k < 5; k++)
		sceAudioOut2ContextAdvance(g_context);
	sceAudioOut2ContextGetQueueLevel(g_context, &level, &avail);
	expect("5 advanced, depth 3: level 3, available 0", level * 10 + avail, 30);
	for (int k = 0; k < 5; k++) {
		g_nframes = 0;
		sceAudioOut2ContextPush(g_context, 1);
	}
	drained(g_context);
	sceAudioOut2ContextGetQueueLevel(g_context, &level, &avail);
	expect("5 pushed: level 0, available 3", level * 10 + avail, 3);
	/* control: only a title that reads the level is held back; 17 advances without a push stop */
	expect("control: 17 grains advanced and not pushed stop the run", stops(advance_17), 7);

	/* the controller's ports (AnyPS5 AudioOut2PadMix.cpp:50-54): type 6, the vibration, is taken and
	 * not heard; type 3, the speaker, plays in the main mix (no pad device). A 0.2 both, vibration
	 * 0.5 both, the speaker mono 8192 (0.25 both): the mix is 0.45, not 0.95 */
	uint64_t pv = 0, ps = 0;
	struct port_param pvp = { .port_type = 6, .data_format = 0x200, .sampling_freq = 48000 };
	struct port_param psp = { .port_type = 3, .data_format = 0x101, .sampling_freq = 48000 };
	expect("PortCreate vibration (type 6)", sceAudioOut2PortCreate(g_context, &pvp, &pv), 0);
	expect("PortCreate pad speaker (type 3)", sceAudioOut2PortCreate(g_context, &psp, &ps), 0);
	{
		/* their state: the controller's output 0x04, 1 channel; volume 127 for the speaker, -1 for
		 * the vibration (libSceAudioOut's rule, research/clean-room/av-audio.md item 8) */
		uint8_t pst[64];
		int16_t pv16;
		sceAudioOut2PortGetState(ps, pst);
		memcpy(&pv16, pst + 4, 2);
		expect("pad speaker state: output 4, 1 channel, volume 127", pst[0] == 4 && pst[2] == 1 && pv16 == 127, 1);
		sceAudioOut2PortGetState(pv, pst);
		memcpy(&pv16, pst + 4, 2);
		expect("vibration state: output 4, 1 channel, volume -1", pst[0] == 4 && pst[2] == 1 && pv16 == -1, 1);
	}
	static float v_buf[GRAIN * 2];
	static int16_t s_buf[GRAIN];
	for (unsigned f = 0; f < GRAIN; f++) {
		v_buf[2 * f] = v_buf[2 * f + 1] = 0.5f;
		s_buf[f] = 8192;
	}
	set_data(pa, a_buf);
	expect("data vibration", set_data(pv, v_buf), 0);
	expect("data speaker", set_data(ps, s_buf), 0);
	g_nframes = 0;
	sceAudioOut2ContextPush(g_context, 1);
	drained(g_context);
	int pad_ok = g_nframes == GRAIN, with_vib = 1;
	for (unsigned f = 0; f < GRAIN; f++) {
		pad_ok &= g_frames[2 * f] == s16(0.45f) && g_frames[2 * f + 1] == s16(0.45f);
		with_vib &= g_frames[2 * f] == s16(0.95f);
	}
	expect("vibration not heard, the speaker in the main mix", pad_ok, 1);
	g_checks++;
	if (with_vib) {
		printf("[bad] control: the mix equals the one with the vibration in it\n");
		g_bad++;
	} else {
		printf("[control] the mix with the vibration heard (0.95) is not what came out: seen\n");
	}
	expect("PortDestroy vibration", sceAudioOut2PortDestroy(pv), 0);
	expect("PortDestroy speaker", sceAudioOut2PortDestroy(ps), 0);

	/* destroy */
	expect("PortDestroy", sceAudioOut2PortDestroy(pb), 0);
	expect("PortDestroy again", sceAudioOut2PortDestroy(pb), E_HANDLE);
	int closes = g_closes;
	expect("ContextDestroy", sceAudioOut2ContextDestroy(g_context), 0);
	expect("the last context gone: the SDK port closed", g_closes, closes + 1);
	expect("port gone with its context", sceAudioOut2PortSetAttributes(pa, &vol, 1), E_HANDLE);
	expect("ContextDestroy again", sceAudioOut2ContextDestroy(g_context), E_HANDLE);

	/* without a device: Push keeps a grain's time (256 / 48000 = 5.33 ms) */
	g_device_missing = 1;
	expect("ContextCreate without a device", sceAudioOut2ContextCreate(&p, NULL, mem, &g_context), 0);
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (int k = 0; k < 30; k++)
		sceAudioOut2ContextPush(g_context, 1);
	double ms = ms_since(&t0);
	/* 30 grains = 160 ms; the first push starts the clock at once, so >= 29 grains (154.7 ms) */
	printf("[clock] 30 pushes without a device: %.1f ms (29 grains = 154.7 ms)\n", ms);
	expect("the clock keeps time", clock_kept(ms, 30, GRAIN), 1);
	expect("control: 30 pushes in no time are seen as a clock not kept", clock_kept(0.0, 30, GRAIN), 0);
	/* a second context without a device: its own clock (grain 1024 = 21.3 ms), a port that plays
	 * taken, nothing written, no device opened for it */
	int opens = g_opens;
	uint32_t frames0 = g_nframes;
	uint64_t clk2 = make_ctx(11, 0, 1, 1024), clk2_port = make_port(clk2, 0, 0x200);
	expect("a second context without a device, a main port on it", clk2 == 2 && clk2_port != 0, 1);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (int k = 0; k < 5; k++)
		sceAudioOut2ContextPush(clk2, 1);
	ms = ms_since(&t0);
	printf("[clock] 5 pushes of 1024 on the second context: %.1f ms (4 grains = 85.3 ms)\n", ms);
	expect("... its own clock", clock_kept(ms, 5, 1024), 1);
	expect("... nothing written, no device opened", g_nframes == frames0 && g_opens == opens, 1);
	expect("ContextDestroy the second context without a device", sceAudioOut2ContextDestroy(clk2), 0);

	/* title D's pattern (a Wwise sink; AnyPS5's note libSceAudioOut.md:233): the renderer advances as
	 * many grains as 'available' says and signals a semaphore for each, another thread pushes one per
	 * signal. 40 grains, depth 3: the renderer is never more than the depth ahead, so the run does not
	 * stop at 16 completed grains (it did while the level read 0) */
	pthread_t th;
	sem_init(&g_grains, 0, 0);
	g_to_push = 40;
	pthread_create(&th, NULL, pusher, NULL);
	uint32_t advanced = 0, top = 0, wrong_sum = 0;
	while (advanced < 40) {
		sceAudioOut2ContextGetQueueLevel(g_context, &level, &avail);
		if (level > top)
			top = level;
		wrong_sum |= level + avail != 3;
		if (!avail)
			usleep(500);
		for (; avail && advanced < 40; avail--, advanced++) {
			sceAudioOut2ContextAdvance(g_context);
			sem_post(&g_grains);
		}
	}
	pthread_join(th, NULL);
	printf("[queue] 40 grains advanced by the level and pushed by another thread: top level %u of 3\n", top);
	expect("the level reached the depth, level + available = the depth", top * 10 + wrong_sum, 30);
	sceAudioOut2ContextGetQueueLevel(g_context, &level, &avail);
	expect("all pushed: level 0, available 3", level * 10 + avail, 3);
	expect("ContextDestroy without a device", sceAudioOut2ContextDestroy(g_context), 0);

	printf("[test_audio_out2] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
