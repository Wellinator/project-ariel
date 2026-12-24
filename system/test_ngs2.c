// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/ngs2.c (step 1 of sdk/PROPOSAL-ngs2.md) against
 * research/libSceNgs2-spec.md: system and racks, the voice states and events, the sampler voices
 * consuming their blocks at the right rate (rate, pitch, repeats, streaming, callbacks, the end),
 * the mix, the Geom calls, the custom racks and the voice commands. The rule's control: an invented
 * parameter id, a wrong size, an unknown command and a custom rack with a module Ariel does not model
 * must each stop the run. Run by `make -C system check`, which also builds this test against ngs2.c
 * with each NGS2_MUTATION (libs/ngs2.c, its header) and requires the named check to fail.
 * Exit 0 = every expectation held and every control stopped.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
uint64_t ariel_process_start_us(void) { return 0; }

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

/* the title's structures (Ngs2Types.hpp), as the test writes them */
struct buf_info { void *host_buffer; size_t host_buffer_size; uintptr_t reserved[5]; uintptr_t user_data; };
struct sys_option {
	size_t size; char name[64]; uintptr_t jobs[4];
	uint32_t flags, max_grain_samples, num_grain_samples, sample_rate, max_voice_channels, reserved[5];
};
struct rack_option {
	size_t size; char name[64];
	uint32_t flags, max_grain_samples, max_voices, max_input_delay_blocks, max_matrices, max_ports;
	uint32_t max_voice_channels, max_output_channels, reserved[18];
};
struct sampler_option {
	struct rack_option rack;
	uint32_t max_channel_works, max_codec_caches, max_waveform_blocks, max_envelope_points, max_filters;
	uint32_t max_atrac9_decoders, max_atrac9_channel_works, max_ajm_atrac9_decoders, num_peak_meter_blocks;
};
struct mastering_option { struct rack_option rack; uint32_t max_channels, num_peak_meter_blocks; };
struct param { uint16_t size; int16_t next; uint32_t id; };
struct wformat { uint32_t type, channels, rate, config, frame_offset, frame_margin; };
struct wblock { uint64_t off, size; uint32_t repeats, skip, samples, reserved; uintptr_t user; };
struct p_setup { struct param h; struct wformat f; uint32_t mask, reserved; };
struct p_blocks { struct param h; const void *data; uint32_t flags, n; const struct wblock *blocks; };
struct p_pitch { struct param h; float ratio; uint32_t reserved; };
struct p_event { struct param h; uint32_t ev; };
struct p_patch { struct param h; uint32_t port, input; uintptr_t dest; };
struct p_mixer { struct param h; uint32_t channels, flags; };
struct p_filter { struct param h; uint32_t index, location; uint64_t mask; uint32_t type; float f, q, l; uint32_t r[3]; };
struct cb_info {
	uintptr_t data, voice; uint32_t flag, reserved; uintptr_t user; const void *block;
	uint32_t block_size, repeated, attributes, reserved2;
};
struct p_callback { struct param h; void (*cb)(const struct cb_info *); uintptr_t data; uint32_t flags, reserved; };
struct command { uint32_t id; uint8_t flags, type; uint16_t count; union { uint32_t u; float f; } v; uint32_t pad; };
struct render_buf { void *buffer; size_t size; uint32_t type, channels; };
struct sampler_state {
	uint32_t flags; int32_t err; float env, peak; uint32_t reserved;
	uint64_t decoded, bytes; uintptr_t user; const void *data;
};
struct listener_param { float pos[3], front[3], up[3], vel[3], speed; uint32_t r[2]; };
struct listener_work { float m[4][4]; float vel[3], speed; uint32_t coord, r[3]; };

int sceNgs2SystemQueryBufferSize(const struct sys_option *, struct buf_info *);
int sceNgs2SystemCreate(const struct sys_option *, const struct buf_info *, uintptr_t *);
int sceNgs2SystemRender(uintptr_t, const struct render_buf *, uint32_t);
int sceNgs2RackQueryBufferSize(uint32_t, const struct rack_option *, struct buf_info *);
int sceNgs2RackCreate(uintptr_t, uint32_t, const struct rack_option *, const struct buf_info *, uintptr_t *);
int sceNgs2RackDestroy(uintptr_t, struct buf_info *);
int sceNgs2RackGetVoiceHandle(uintptr_t, uint32_t, uintptr_t *);
int sceNgs2VoiceControl(uintptr_t, const struct param *);
int sceNgs2VoiceRunCommands(uintptr_t, const struct command *, size_t);
int sceNgs2VoiceGetState(uintptr_t, void *, size_t);
int sceNgs2VoiceGetStateFlags(uintptr_t, uint32_t *);
int sceNgs2GeomResetListenerParam(struct listener_param *);
int sceNgs2GeomCalcListener(const struct listener_param *, struct listener_work *, uint32_t);
int sceNgs2GeomApply(const void *, const void *, void *, uint32_t);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx (%lld), want %#llx (%lld)\n", what, (unsigned long long)got, got,
	       (unsigned long long)want, want);
	g_bad++;
	return 0;
}

static uint8_t g_mem[1 << 20] __attribute__((aligned(64)));
static size_t g_used;
static void *take(size_t n) { void *p = g_mem + g_used; g_used += (n + 63) & ~(size_t)63; return p; }

static uintptr_t g_sys, g_sampler, g_master, g_mvoice;
static int16_t g_pcm[48000];
static int16_t g_out[256 * 2];
static struct render_buf g_rb = { g_out, sizeof(g_out), 0x12, 2 };

static unsigned g_cb_count, g_cb_end, g_cb_repeat;
static uintptr_t g_cb_user, g_cb_data;
static void on_block(const struct cb_info *i)
{
	g_cb_count++;
	if (i->flag == 1) g_cb_end++;
	if (i->flag == 2) g_cb_repeat++;
	g_cb_user = i->user;
	g_cb_data = i->data;
}

static int control1(uintptr_t v, const void *p) { return sceNgs2VoiceControl(v, p); }
static int setup(uintptr_t v, uint32_t type, uint32_t ch, uint32_t rate)
{
	struct p_setup s = { { sizeof(s), 0, 0x10000000 }, { type, ch, rate, 0, 0, 0 }, 0, 0 };
	return control1(v, &s);
}
static int blocks(uintptr_t v, uint32_t flags, const struct wblock *b, uint32_t n)
{
	struct p_blocks p = { { sizeof(p), 0, 0x10000001 }, g_pcm, flags, n, b };
	return control1(v, &p);
}
static int event(uintptr_t v, uint32_t ev)
{
	struct p_event e = { { sizeof(e), 0, 6 }, ev };
	return control1(v, &e);
}
static int pitch(uintptr_t v, float r)
{
	struct p_pitch p = { { sizeof(p), 0, 0x10000005 }, r, 0 };
	return control1(v, &p);
}
static uint32_t flags(uintptr_t v) { uint32_t f = 0xdead; sceNgs2VoiceGetStateFlags(v, &f); return f; }
static uint64_t decoded(uintptr_t v)
{
	struct sampler_state s;
	memset(&s, 0xff, sizeof(s));
	return sceNgs2VoiceGetState(v, &s, sizeof(s)) == 0 ? s.decoded : ~0ull;
}
static int render(void) { return sceNgs2SystemRender(g_sys, &g_rb, 1); }
static int renders(int n) { int r = 0; for (int i = 0; i < n && !r; i++) r = render(); return r; }

/* the exit status of f(arg) run in a child (7 = the run stopped) */
static int stops(int (*f)(uintptr_t), uintptr_t arg)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int r = f(arg);
		printf("[child] returned %#x\n", r);
		_exit(r == 0 ? 0 : 1);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int invented_id(uintptr_t v)
{
	struct p_pitch p = { { sizeof(p), 0, 0x10000077 }, 1.0f, 0 };
	return control1(v, &p);
}
static int short_size(uintptr_t v)
{
	struct p_pitch p = { { 8, 0, 0x10000005 }, 1.0f, 0 };
	return control1(v, &p);
}
static int other_rack_id(uintptr_t v)
{
	struct p_mixer p = { { sizeof(p), 0, 0x30000000 }, 2, 0 };   /* a mastering setup to a sampler */
	return control1(v, &p);
}
static int unknown_command(uintptr_t v)
{
	struct command c = { 9, 0, 3, 0, { 0 }, 0 };
	return sceNgs2VoiceRunCommands(v, &c, 1);
}
/* a custom sampler rack option (Ngs2Types.hpp:355-405) */
struct custom_module { const void *option; uint32_t id, source, extra, dest, state_offset, state_size, r0, r1; };
struct custom_sampler_option {
	struct rack_option rack;
	uint32_t state_size, num_buffers, num_modules, reserved;
	struct custom_module module[24];
	struct { uint32_t source, reserved; } port[16];
	uint32_t max_channel_works, max_waveform_blocks, max_atrac9_decoders, max_atrac9_channel_works;
	uint32_t max_ajm_atrac9_decoders, max_codec_caches;
};
static void custom_option(struct custom_sampler_option *o, uint32_t module)
{
	memset(o, 0, sizeof(*o));
	o->rack.size = sizeof(*o);
	o->rack.flags = 0x40000000;     /* as title B gives it */
	o->rack.max_voices = 2;
	o->rack.max_ports = 1;
	o->rack.max_matrices = 1;
	o->rack.max_grain_samples = 512;
	o->state_size = 48;
	o->num_buffers = 1;
	o->num_modules = 1;
	o->module[0].id = module;
	o->max_waveform_blocks = 4;
}
static int custom_rack(uintptr_t unused)
{
	(void)unused;
	struct buf_info b;
	struct custom_sampler_option o;
	custom_option(&o, 0x15);        /* a gain module */
	return sceNgs2RackQueryBufferSize(0x4001, &o.rack, &b);
}
static int atrac9_setup(uintptr_t v) { return setup(v, 0x40, 2, 48000); }
static int unknown_event(uintptr_t v) { return event(v, 64); }

/* ---- step 2: the mix, measured on a float output ---- */
#define HPF 0.70710678f
static float g_fout[256 * 2];
static struct render_buf g_frb = { g_fout, sizeof(g_fout), 0x18, 2 };
static float g_left[2560];
static int16_t g_sine[9600];
static uint8_t g_vag[2 * 16];

/* renders 10 grains into the float buffer, keeping the left channel */
static void capture(void)
{
	for (int r = 0; r < 10; r++) {
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		for (int i = 0; i < 256; i++)
			g_left[r * 256 + i] = g_fout[2 * i];
	}
}
static int crossings(void)
{
	int n = 0;
	for (int i = 1; i < 2560; i++)
		if ((g_left[i - 1] < 0) != (g_left[i] < 0))
			n++;
	return n;
}
static float peak(void)
{
	float p = 0;
	for (int i = 0; i < 2560; i++)
		p = fabsf(g_left[i]) > p ? fabsf(g_left[i]) : p;
	return p;
}
/* a fresh sine voice on v, patched to the mastering voice */
static void sine_voice(uintptr_t v, float pitch_ratio)
{
	struct wblock b = { 0, sizeof(g_sine), 0, 0, 9600, 0, 0 };
	struct p_blocks p = { { sizeof(p), 0, 0x10000001 }, g_sine, 0, 1, &b };
	struct p_patch pt = { { sizeof(pt), 0, 5 }, 0, 0, g_mvoice };
	setup(v, 0x12, 1, 48000);
	control1(v, &p);
	control1(v, &pt);
	pitch(v, pitch_ratio);
	event(v, 1);
}
/* the level check: the peak of a 0.5 sine through the default map is 0.5 x 0.7071 */
static int level_ok(float got) { return fabsf(got - 0.5f * HPF) < 1e-3f; }
/* the classic PS-ADPCM decode (psx-spx), written again here as the test's reference */
static void vag_ref(const uint8_t *u, int32_t *h1, int32_t *h2, int16_t *out)
{
	static const int f0[5] = { 0, 60, 115, 98, 122 }, f1[5] = { 0, 0, -52, -55, -60 };
	int pred = u[0] >> 4, shift = u[0] & 15;
	for (int i = 0; i < 28; i++) {
		int nib = (u[2 + i / 2] >> ((i & 1) * 4)) & 15;
		int32_t s = (int16_t)(nib << 12) >> shift;
		s += (*h1 * f0[pred] + *h2 * f1[pred] + 32) >> 6;
		s = s < -32768 ? -32768 : s > 32767 ? 32767 : s;
		out[i] = (int16_t)s;
		*h2 = *h1;
		*h1 = s;
	}
}
static int hevag(uintptr_t v)
{
	static uint8_t frame[16] = { 0x50, 0 };   /* predictor 5 */
	struct wblock b = { 0, 16, 0, 0, 28, 0, 0 };
	struct p_blocks p = { { sizeof(p), 0, 0x10000001 }, frame, 0, 1, &b };
	setup(v, 0x1c, 1, 48000);
	control1(v, &p);
	event(v, 1);
	return sceNgs2SystemRender(g_sys, &g_frb, 1);
}

/* ---- 13. the reverberator (sdk/PROPOSAL-ngs2-reverb.md, option A), on a system of its own: a mono
 * I16 impulse (sampler) -> reverb voice -> mastering -> F32 buffer of the reverb's output count ---- */
struct i3dl2_param {
	struct param h;
	float wet, dry; int32_t room, room_hf; uint32_t pattern; float decay, hf_ratio; int32_t reflections;
	float reflections_delay; int32_t rev; float reverb_delay, diffusion, density, hf_reference;
	uint32_t reserved[8];
};
#define RV_N 96000                     /* 2 s at 48 kHz */
static uintptr_t r_sys, r_samp, r_rev, r_mast;
static int16_t r_imp[RV_N];
static float r_buf[256 * 6], r_ch0[RV_N], r_ch3[RV_N];

/* one run: the voices set up afresh (a setup empties the reverb), the impulse played, 375 grains */
static void rv_run(const struct i3dl2_param *ip, uint32_t channels)
{
	struct { struct param h; uint32_t in, out, flags, reserved; } rs = { { 24, 0, 0x20010000 }, 1, channels, 0, 0 };
	struct p_mixer ms = { { sizeof(ms), 0, 0x30000000 }, channels, 0 };
	struct p_patch to_master = { { sizeof(to_master), 0, 5 }, 0, 0, r_mast };
	struct p_patch to_reverb = { { sizeof(to_reverb), 0, 5 }, 0, 0, r_rev };
	struct wblock b = { 0, sizeof(r_imp), 0, 0, RV_N, 0, 0 };
	struct p_blocks pb = { { sizeof(pb), 0, 0x10000001 }, r_imp, 0, 1, &b };
	control1(r_mast, &ms);
	event(r_mast, 1);
	control1(r_rev, &rs);
	if (ip)
		control1(r_rev, ip);
	control1(r_rev, &to_master);
	event(r_rev, 1);
	setup(r_samp, 0x12, 1, 48000);
	control1(r_samp, &pb);
	control1(r_samp, &to_reverb);
	event(r_samp, 1);
	struct render_buf rb = { r_buf, (size_t)256 * channels * sizeof(float), 0x18, channels };
	for (int r = 0; r < RV_N / 256; r++) {
		sceNgs2SystemRender(r_sys, &rb, 1);
		for (int i = 0; i < 256; i++) {
			r_ch0[r * 256 + i] = r_buf[channels * i];
			r_ch3[r * 256 + i] = channels > 3 ? r_buf[channels * i + 3] : 0.0f;
		}
	}
	event(r_samp, 8);
}
static struct i3dl2_param rv_values(void)
{
	struct i3dl2_param p = { { sizeof(p), 0, 0x20010001 }, 1.0f, 0.0f, 0, 0, 0, 1.0f, 1.0f, -10000, 0.0f, 0, 0.011f,
	                         100.0f, 100.0f, 5000.0f, { 0 } };
	return p;
}
static int rv_first(void)
{
	for (int i = 0; i < RV_N; i++)
		if (fabsf(r_ch0[i]) > 1e-6f)
			return i;
	return -1;
}
/* the decay time from the late tail: Schroeder's backward integration (energy decay curve), a
 * least-squares line through its -5 to -35 dB part, T = -60 / slope (ISO 3382-1's T30) */
static double rv_t30(void)
{
	static double edc[RV_N];
	double acc = 0.0;
	for (int i = RV_N - 1; i >= 0; i--) {
		acc += (double)r_ch0[i] * r_ch0[i];
		edc[i] = acc;
	}
	double sx = 0, sy = 0, sxx = 0, sxy = 0;
	int n = 0;
	for (int i = 0; i < RV_N; i++) {
		double db = 10.0 * log10(edc[i] / edc[0] + 1e-30);
		if (db > -5.0 || db < -35.0)
			continue;
		double t = i / 48000.0;
		sx += t; sy += db; sxx += t * t; sxy += t * db; n++;
	}
	if (n < 2)
		return 0.0;
	double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
	return -60.0 / slope;
}
/* the share of the tail's energy above the low end, 0.3 to 0.6 s: the first difference's energy
 * over the signal's */
static double rv_hf_share(void)
{
	double d = 0, e = 0;
	for (int i = 14400; i < 28800; i++) {
		double x = r_ch0[i], dx = x - r_ch0[i - 1];
		d += dx * dx;
		e += x * x;
	}
	return e > 0 ? d / e : 0;
}

/* ---- 15. the voice commands, the custom racks' options and ids, the patch cycles, what counts as
 * sound, the exit loop and the VAG history (research/clean-room/av-audio.md 3.2 to 3.8), on the
 * reverberator's system: its sampler, reverb and mastering voices and a 2-voice submixer rack ---- */
struct submixer_option { struct rack_option rack; uint32_t max_channels, max_envelope_points, max_filters, max_inputs, peaks; };
_Static_assert(sizeof(struct submixer_option) == 200, "Ngs2SubmixerRackOption");
struct custom_mixer_option {
	struct rack_option rack;
	uint32_t state_size, num_buffers, num_modules, reserved;
	struct custom_module module[24];
	struct { uint32_t source, reserved; } port[16];
	uint32_t max_channels, max_inputs;
};
_Static_assert(sizeof(struct custom_mixer_option) == 1288, "Ngs2CustomSubmixerRackOption");
struct p_two { struct param h; uint32_t a, b; };
struct p_gain { struct param h; float fbw, lfe; };

static uintptr_t s_sub[2];
static float s_out[256 * 8];
static uint32_t s_ch = 2;               /* the render buffer's channels */

static uintptr_t new_rack(uintptr_t sys, uint32_t id, const struct rack_option *o)
{
	struct buf_info b;
	uintptr_t k = 0;
	expect("15: rack query", sceNgs2RackQueryBufferSize(id, o, &b), 0);
	b.host_buffer = take(b.host_buffer_size);
	expect("15: rack create", sceNgs2RackCreate(sys, id, o, &b, &k), 0);
	return k;
}
static int patch_to(uintptr_t v, uintptr_t dest)
{
	struct p_patch p = { { sizeof(p), 0, 5 }, 0, 0, dest };
	return control1(v, &p);
}
static int two_words(uintptr_t v, uint32_t id, uint32_t a, uint32_t b)
{
	struct p_two p = { { sizeof(p), 0, id }, a, b };
	return control1(v, &p);
}
static int gains(uintptr_t v, float fbw, float lfe)
{
	struct p_gain p = { { sizeof(p), 0, 0x30000004 }, fbw, lfe };
	return control1(v, &p);
}
static int render15(void)
{
	struct render_buf b = { s_out, (size_t)256 * s_ch * sizeof(float), 0x18, s_ch };
	return sceNgs2SystemRender(r_sys, &b, 1);
}
/* the mastering voice afresh: n channels, playing, into buffer `out` */
static void master15(uint32_t n, uint32_t out)
{
	two_words(r_mast, 0x30000000, n, 0);
	two_words(r_mast, 0x30000005, out, 0);
	event(r_mast, 1);
}
/* the sampler voice playing one frame of n channels for ever, patched to dest */
static void steady(uint32_t n, const float *frame, uintptr_t dest)
{
	static float data[256 * 8];
	for (uint32_t i = 0; i < 256; i++)
		memcpy(data + i * n, frame, n * sizeof(float));
	struct wblock b = { 0, 256ull * n * sizeof(float), 0xffffffffu, 0, 256, 0, 0 };
	struct p_blocks p = { { sizeof(p), 0, 0x10000001 }, data, 0, 1, &b };
	setup(r_samp, 0x18, n, 48000);
	control1(r_samp, &p);
	patch_to(r_samp, dest);
	event(r_samp, 1);
}
static int near6(float got, float want) { return fabsf(got - want) < 1e-6f; }
static const float k_lr[2] = { 0.4f, 0.2f };

static int cycle_of_one(uintptr_t u)
{
	(void)u;
	patch_to(s_sub[0], s_sub[0]);
	return render15();
}
static int cycle_of_two(uintptr_t u)
{
	(void)u;
	patch_to(s_sub[0], s_sub[1]);
	patch_to(s_sub[1], s_sub[0]);
	return render15();
}
static int render_once(uintptr_t u) { (void)u; return render15(); }
static int source_past_buffers(uintptr_t u)
{
	(void)u;
	steady(2, k_lr, r_mast);
	return render15();
}
static int reverb_past_buffers(uintptr_t u)
{
	struct { struct param h; uint32_t in, out, flags, reserved; } rs = { { 24, 0, 0x20010000 }, 2, 2, 0, 0 };
	(void)u;
	control1(r_rev, &rs);
	patch_to(r_rev, r_mast);
	event(r_rev, 1);
	return render15();
}
static int custom_id_9(uintptr_t v) { return two_words(v, 0x40010009, 1, 0); }
static int custom_id_a(uintptr_t v)
{
	struct p_filter f = { { sizeof(f), 0, 0x4001000a }, 0, 0, 1, 1, 1000.0f, 0.7f, 1.0f, { 0 } };
	return control1(v, &f);
}

/* commands: the value's 8 bytes hold a u32, a float or a pointer */
static struct command cmd(uint32_t id, uint32_t index, uint8_t type, uint16_t count, const void *value, size_t n)
{
	struct command c = { id | index << 24, 0, type, count, { 0 }, 0 };
	memcpy((uint8_t *)&c + 8, value, n);
	return c;
}
static struct command volume(uint32_t port, float level) { return cmd(6, port, 1, 0, &level, sizeof(level)); }
static struct command play(void) { uint32_t ev = 1; return cmd(2, 0, 3, 0, &ev, sizeof(ev)); }
static struct command levels(uint8_t type, uint16_t count, const float *l) { return cmd(5, 0, type, count, &l, sizeof(l)); }
static struct command port_matrix(uint8_t type, int32_t m) { return cmd(7, 0, type, 0, &m, sizeof(m)); }
static int run(const struct command *c, size_t n) { return sceNgs2VoiceRunCommands(r_samp, c, n); }
static int past_then_play(uintptr_t u) { (void)u; struct command c[2] = { volume(5, 1.0f), play() }; return run(c, 2); }
static int play_then_past(uintptr_t u) { (void)u; struct command c[2] = { play(), volume(5, 1.0f) }; return run(c, 2); }
static int refused_then_past(uintptr_t u)
{
	(void)u;
	struct command c[2] = { levels(0x11, 2, NULL), volume(5, 1.0f) };
	return run(c, 2);
}
static int levels_type(uintptr_t u) { (void)u; struct command c = levels(1, 2, k_lr); return run(&c, 1); }
static int port_matrix_type(uintptr_t u) { (void)u; struct command c = port_matrix(1, 0); return run(&c, 1); }
static int port_matrix_id(uintptr_t u) { (void)u; struct command c = port_matrix(3, 1); return run(&c, 1); }
static int null_commands(uintptr_t u) { (void)u; return run(NULL, 1); }

/* 2^60 commands: their bytes wrap to 0. One PLAY ends a page and the next page cannot be read, so a
 * library that walks the batch faults instead of stopping */
static int too_many_commands(uintptr_t u)
{
	(void)u;
	size_t page = (size_t)sysconf(_SC_PAGESIZE);
	uint8_t *m = mmap(NULL, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (m == MAP_FAILED || mprotect(m + page, page, PROT_NONE))
		return 1;
	struct command c = play();
	memcpy(m + page - sizeof(c), &c, sizeof(c));
	return run((const struct command *)(void *)(m + page - sizeof(c)), (size_t)1 << 60);
}

static int query_csampler(uintptr_t o) { struct buf_info b; return sceNgs2RackQueryBufferSize(0x4001, (const void *)o, &b); }
static int query_csubmixer(uintptr_t o) { struct buf_info b; return sceNgs2RackQueryBufferSize(0x4002, (const void *)o, &b); }
static int query_cmaster(uintptr_t o) { struct buf_info b; return sceNgs2RackQueryBufferSize(0x4003, (const void *)o, &b); }

static void part15_mix(void)
{
	event(r_rev, 8);
	event(r_samp, 8);
	/* 7.1 into 5.1: the back pair joins the surround pair at 1.0; the gains: the LFE's on channel 3 */
	const float f71[8] = { 0.1f, 0.2f, 0.3f, 0.4f, 0.05f, 0.06f, 0.07f, 0.08f };
	s_ch = 6;
	master15(6, 0);
	steady(8, f71, r_mast);
	render15();
	const float *o = s_out + 6 * 10;
	expect("7.1 into 5.1: L R C LFE as they are", near6(o[0], 0.1f) && near6(o[1], 0.2f) && near6(o[2], 0.3f) &&
	       near6(o[3], 0.4f), 1);
	expect("7.1 into 5.1: Ls + Lb, Rs + Rb", near6(o[4], 0.12f) && near6(o[5], 0.14f), 1);
	master15(6, 0);
	gains(r_mast, 0.5f, 0.25f);
	render15();
	expect("mastering gains: 0.5 on L and Ls", near6(o[0], 0.05f) && near6(o[4], 0.06f), 1);
	expect("mastering gains: the LFE channel at the LFE gain 0.25", near6(o[3], 0.1f), 1);

	/* what counts as sound: a mastering voice with no source, or fed only by a submixer with none, has
	 * none, so its buffer number past the render's is not used; a source or a reverb's tail stops */
	event(r_samp, 8);
	s_ch = 2;
	master15(2, 3);
	memset(s_out, 0x55, sizeof(s_out));
	expect("no source: output 3 of 1 does not stop", stops(render_once, 0), 0);
	two_words(s_sub[0], 0x20000000, 2, 0);
	two_words(s_sub[1], 0x20000000, 2, 0);
	event(s_sub[0], 1);
	event(s_sub[1], 1);
	patch_to(s_sub[0], r_mast);
	expect("no source: a silent submixer into it neither", stops(render_once, 0), 0);
	expect("a source into output 3 of 1 stops", stops(source_past_buffers, 0), 7);
	expect("a reverb with no source into output 3 of 1 stops (its tail)", stops(reverb_past_buffers, 0), 7);

	/* a gain change with no sound: its ramp is over when the sound comes */
	master15(2, 0);
	gains(r_mast, 0.5f, 1.0f);
	render15();
	expect("no source: the buffer is silent", s_out[0] == 0.0f && s_out[511] == 0.0f, 1);
	gains(r_mast, 1.0f, 1.0f);
	render15();
	steady(2, k_lr, r_mast);
	render15();
	expect("a gain change over a silent grain is reached", near6(s_out[2 * 10], 0.4f), 1);

	/* the patches: a chain of two submixers passes the sound; a cycle of one or two voices stops */
	patch_to(s_sub[0], s_sub[1]);
	patch_to(s_sub[1], r_mast);
	patch_to(r_samp, s_sub[0]);
	expect("a chain of two submixers renders", render15(), 0);
	expect("a chain of two submixers passes the sound", near6(s_out[2 * 100], 0.4f) && near6(s_out[2 * 100 + 1], 0.2f), 1);
	expect("a voice patched to itself stops", stops(cycle_of_one, 0), 7);
	expect("two voices patched to each other stop", stops(cycle_of_two, 0), 7);
	event(s_sub[0], 8);
	event(s_sub[1], 8);
	event(r_samp, 8);
}

static void part15_sampler(uintptr_t v2)
{
	/* exit loop: a block repeated for ever ends after its current pass */
	struct wblock b = { 0, 512, 0xffffffffu, 0, 256, 0, 0 };
	struct p_callback cb = { { sizeof(cb), 0, 7 }, on_block, 0, 3, 0 };
	struct param leave = { sizeof(leave), 0, 0x10000004 };
	setup(r_samp, 0x12, 1, 48000);
	control1(r_samp, &cb);
	blocks(r_samp, 0, &b, 1);
	event(r_samp, 1);
	g_cb_end = g_cb_repeat = 0;
	render15();
	render15();
	expect("exit loop: before it, playing on", flags(r_samp) == 3 && g_cb_repeat == 2 && g_cb_end == 0, 1);
	expect("exit loop: accepted", control1(r_samp, &leave), 0);
	render15();
	expect("exit loop: ended after the current pass", flags(r_samp) == 0 && g_cb_repeat == 2 && g_cb_end == 1, 1);

	/* VAG over two blocks: the history goes on when the second starts where the first ended, and
	 * starts from zero anywhere else */
	static uint8_t va[64];
	memcpy(va, g_vag, 32);
	memcpy(va + 48, g_vag + 16, 16);
	int16_t joined[56], apart[28];
	int32_t h1 = 0, h2 = 0;
	vag_ref(va, &h1, &h2, joined);
	vag_ref(va + 16, &h1, &h2, joined + 28);
	h1 = h2 = 0;
	vag_ref(va + 16, &h1, &h2, apart);
	for (int gap = 0; gap < 2; gap++) {
		struct wblock two[2] = { { 0, 16, 0, 0, 28, 0, 0 }, { gap ? 48 : 16, 16, 0, 0, 28, 0, 0 } };
		struct p_blocks p = { { sizeof(p), 0, 0x10000001 }, va, 0, 2, two };
		setup(v2, 0x1c, 1, 48000);
		control1(v2, &p);
		patch_to(v2, g_mvoice);
		event(v2, 1);
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		int same = 1;
		for (int i = 0; i < 56; i++) {
			int16_t want = i >= 28 && gap ? apart[i - 28] : joined[i];
			same &= near6(g_fout[2 * (i + 1)], HPF * want / 32768.0f);
		}
		expect(gap ? "VAG: a block elsewhere starts from a zero history"
			   : "VAG: a block that follows on keeps the history", same, 1);
	}
}

static void part15_commands(void)
{
	master15(2, 0);
	steady(2, k_lr, r_mast);
	render15();
	expect("commands: the source at 0.4", near6(s_out[2 * 10], 0.4f), 1);

	struct command refused[2] = { volume(0, 0.25f), volume(5, 1.0f) };
	expect("volumes, one past the ports: 0x804A8357", run(refused, 2), (int)0x804A8357);
	render15();
	expect("a refused volume batch applies none", near6(s_out[2 * 10], 0.4f), 1);
	struct command twice[2] = { volume(0, 1.0f), volume(0, 0.25f) };
	expect("two volumes of a port", run(twice, 2), 0);
	render15();
	expect("two volumes of a port: the last holds", near6(s_out[2 * 10], 0.1f), 1);
	struct command cut[3] = { volume(0, 0.5f), levels(0x11, 2, NULL), volume(0, 1.0f) };
	expect("the first non-zero answer is returned", run(cut, 3), (int)0x804A8030);
	render15();
	expect("the commands before it apply, the rest is skipped", near6(s_out[2 * 10], 0.2f), 1);

	static const float swap[4] = { 0.0f, 1.0f, 1.0f, 0.0f };
	struct command m[3] = { levels(0x11, 4, swap), port_matrix(3, 0), volume(0, 1.0f) };
	expect("matrix levels, port matrix, volume", run(m, 3), 0);
	render15();
	expect("the matrix swaps left and right", near6(s_out[2 * 10], 0.2f) && near6(s_out[2 * 10 + 1], 0.4f), 1);
	struct command back = port_matrix(3, -1);
	expect("port matrix -1", run(&back, 1), 0);
	render15();
	expect("port matrix -1: the default map", near6(s_out[2 * 10], 0.4f), 1);

	expect("no commands: 0", run(NULL, 0), 0);
	expect("an unknown voice before null commands: 0x804A8203", sceNgs2VoiceRunCommands(4321, NULL, 1), (int)0x804A8203);
	expect("null commands stop", stops(null_commands, 0), 7);
	expect("2^60 commands stop", stops(too_many_commands, 0), 7);
	expect("a volume past the ports, then PLAY: stops", stops(past_then_play, 0), 7);
	expect("PLAY, then a volume past the ports: stops", stops(play_then_past, 0), 7);
	expect("a volume past the ports in the skipped rest stops", stops(refused_then_past, 0), 7);
	expect("matrix levels of type 1 stop", stops(levels_type, 0), 7);
	expect("port matrix of type 1 stops", stops(port_matrix_type, 0), 7);
	expect("port matrix 1 of 1 stops", stops(port_matrix_id, 0), 7);
	event(r_samp, 8);
}

static void part15_custom(uintptr_t cv)
{
	/* the ids of a custom sampler: 0, 1, 4 and 5 only */
	struct param leave = { sizeof(leave), 0, 0x40010004 };
	expect("custom exit loop 0x40010004", control1(cv, &leave), 0);
	expect("0x40010009 to a custom sampler stops", stops(custom_id_9, cv), 7);
	expect("0x4001000a to a custom sampler stops", stops(custom_id_a, cv), 7);

	/* the module's codes */
	struct custom_sampler_option o;
	uintptr_t po = (uintptr_t)&o;
	custom_option(&o, 0x13);
	o.num_buffers = 5;
	expect("custom rack of 5 buffers: 0x804A830B", query_csampler(po), (int)0x804A830B);
	o.max_waveform_blocks = 0;
	expect("0 blocks before the buffer count: 0x804A8053", query_csampler(po), (int)0x804A8053);
	custom_option(&o, 0x13);
	o.module[0].source = 1;
	expect("module from buffer 1 of 1: 0x804A8306", query_csampler(po), (int)0x804A8306);
	custom_option(&o, 0x13);
	o.module[0].extra = 1;
	expect("module's extra buffer 1 of 1: 0x804A8306", query_csampler(po), (int)0x804A8306);
	/* what Ariel does not model */
	custom_option(&o, 0x13);
	o.num_modules = 25;
	expect("25 modules stop", stops(query_csampler, po), 7);
	custom_option(&o, 0x13);
	o.rack.max_ports = 17;
	expect("17 ports of a custom rack stop", stops(query_csampler, po), 7);
	custom_option(&o, 0x13);
	o.module[0].option = &o;
	expect("a filter with an option stops", stops(query_csampler, po), 7);
	custom_option(&o, 0x13);
	o.module[0].state_size = 16;
	expect("a filter with a state stops", stops(query_csampler, po), 7);
	custom_option(&o, 0x13);
	o.num_buffers = 2;
	expect("a custom rack of 2 buffers stops", stops(query_csampler, po), 7);
	custom_option(&o, 0x13);
	o.port[0].source = 1;
	expect("a port from buffer 1 of 1 stops", stops(query_csampler, po), 7);

	/* the custom mixers */
	struct custom_mixer_option m;
	uintptr_t pm = (uintptr_t)&m;
	memset(&m, 0, sizeof(m));
	m.rack.size = sizeof(m);
	m.rack.max_voices = 1;
	m.rack.max_grain_samples = 512;
	m.num_buffers = 1;
	m.max_channels = 2;
	m.max_inputs = 2;
	expect("custom submixer: 1 buffer for 2 inputs: 0x804A830B", query_csubmixer(pm), (int)0x804A830B);
	m.max_inputs = 1;
	expect("custom submixer: 1 buffer, 1 input", query_csubmixer(pm), 0);
	m.max_channels = 38;
	expect("custom submixer: 38 channels: 0x804A8052", query_csubmixer(pm), (int)0x804A8052);
	m.max_channels = 2;
	m.num_modules = 1;
	m.module[0].id = 0x13;
	expect("custom mastering with a module stops", stops(query_cmaster, pm), 7);
	m.num_modules = 0;
	uintptr_t cm = 0;
	sceNgs2RackGetVoiceHandle(new_rack(r_sys, 0x4003, &m.rack), 0, &cm);
	expect("custom mastering setup 0x40030000", two_words(cm, 0x40030000, 2, 0), 0);
	expect("custom mastering output 0x40030005", two_words(cm, 0x40030005, 0, 0), 0);
	struct p_gain g = { { sizeof(g), 0, 0x40030004 }, 0.5f, 1.0f };
	expect("custom mastering gain 0x40030004", control1(cm, &g), 0);
	event(cm, 1);
	steady(2, k_lr, cm);
	render15();
	expect("custom mastering: the source at the gain", near6(s_out[2 * 10], 0.2f), 1);
	event(cm, 8);
	event(r_samp, 8);
}

static void part15(uintptr_t v2, uintptr_t cv)
{
	struct submixer_option so;
	memset(&so, 0, sizeof(so));
	so.rack.size = sizeof(so);
	so.rack.max_voices = 2;
	so.rack.max_ports = 1;
	so.max_channels = 2;
	so.max_inputs = 1;
	so.peaks = 8;
	uintptr_t k = new_rack(r_sys, 0x2000, &so.rack);
	sceNgs2RackGetVoiceHandle(k, 0, &s_sub[0]);
	sceNgs2RackGetVoiceHandle(k, 1, &s_sub[1]);
	part15_mix();
	part15_sampler(v2);
	part15_commands();
	part15_custom(cv);
	expect("the test's memory holds every rack", g_used <= sizeof(g_mem), 1);
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	for (int i = 0; i < 48000; i++)
		g_pcm[i] = (int16_t)(i & 0x7fff);

	/* system */
	struct buf_info bi;
	expect("system query, default option", sceNgs2SystemQueryBufferSize(NULL, &bi), 0);
	expect("system size given", bi.host_buffer_size > 0, 1);
	struct sys_option so;
	memset(&so, 0, sizeof(so));
	so.size = 100;
	expect("system option of a wrong size: 0x804A8013", sceNgs2SystemQueryBufferSize(&so, &bi), (int)0x804A8013);
	so.size = sizeof(so);
	so.max_grain_samples = 512;
	so.num_grain_samples = 256;
	so.sample_rate = 48000;
	so.max_voice_channels = 8;
	strcpy(so.name, "test");
	so.num_grain_samples = 100;
	expect("grain of 100: 0x804A8310", sceNgs2SystemQueryBufferSize(&so, &bi), (int)0x804A8310);
	so.num_grain_samples = 256;
	so.sample_rate = 44000;
	expect("rate 44000: 0x804A8051", sceNgs2SystemQueryBufferSize(&so, &bi), (int)0x804A8051);
	so.sample_rate = 48000;
	expect("system query", sceNgs2SystemQueryBufferSize(&so, &bi), 0);
	bi.host_buffer = take(bi.host_buffer_size);
	expect("system create", sceNgs2SystemCreate(&so, &bi, &g_sys), 0);

	/* racks */
	struct sampler_option sr;
	memset(&sr, 0, sizeof(sr));
	sr.rack.size = sizeof(sr);
	sr.rack.max_voices = 4;
	sr.rack.max_ports = 1;
	sr.rack.max_matrices = 1;
	sr.rack.max_grain_samples = 512;
	sr.max_waveform_blocks = 0;
	sr.num_peak_meter_blocks = 8;
	sr.max_filters = 2;
	expect("0 waveform blocks: 0x804A8053", sceNgs2RackQueryBufferSize(0x1000, &sr.rack, &bi), (int)0x804A8053);
	sr.max_waveform_blocks = 4;
	expect("sampler rack query", sceNgs2RackQueryBufferSize(0x1000, &sr.rack, &bi), 0);
	bi.host_buffer = take(bi.host_buffer_size);
	expect("sampler rack create", sceNgs2RackCreate(g_sys, 0x1000, &sr.rack, &bi, &g_sampler), 0);
	expect("rack on an unknown system: 0x804A8201", sceNgs2RackCreate(12345, 0x1000, &sr.rack, &bi, &g_master),
	       (int)0x804A8201);
	struct mastering_option mo;
	memset(&mo, 0, sizeof(mo));
	mo.rack.size = sizeof(mo);
	mo.rack.max_voices = 1;
	mo.max_channels = 2;
	mo.num_peak_meter_blocks = 8;
	expect("mastering rack query", sceNgs2RackQueryBufferSize(0x3000, &mo.rack, &bi), 0);
	bi.host_buffer = take(bi.host_buffer_size);
	expect("mastering rack create", sceNgs2RackCreate(g_sys, 0x3000, &mo.rack, &bi, &g_master), 0);

	uintptr_t v0, v1, v2, v3, vx;
	expect("voice 0", sceNgs2RackGetVoiceHandle(g_sampler, 0, &v0), 0);
	sceNgs2RackGetVoiceHandle(g_sampler, 1, &v1);
	sceNgs2RackGetVoiceHandle(g_sampler, 2, &v2);
	sceNgs2RackGetVoiceHandle(g_sampler, 3, &v3);
	expect("voice 4 of 4: 0x804A8305", sceNgs2RackGetVoiceHandle(g_sampler, 4, &vx), (int)0x804A8305);
	expect("voice of an unknown rack: 0x804A8202", sceNgs2RackGetVoiceHandle(777, 0, &vx), (int)0x804A8202);
	sceNgs2RackGetVoiceHandle(g_master, 0, &g_mvoice);
	struct p_mixer ms = { { sizeof(ms), 0, 0x30000000 }, 2, 0 };
	expect("mastering setup", control1(g_mvoice, &ms), 0);
	expect("mastering play", event(g_mvoice, 1), 0);

	/* an empty voice */
	expect("PLAY without a setup: 0x804A8351", event(v0, 1), (int)0x804A8351);
	expect("an unknown voice: 0x804A8203", event(12345, 1), (int)0x804A8203);
	expect("a null list: 0x804A8360", sceNgs2VoiceControl(v0, NULL), (int)0x804A8360);

	/* 1. a block of 1000 frames at 48 kHz, grain 256: plays 3 renders, ends in the 4th */
	struct wblock b1 = { 0, 2000, 0, 0, 1000, 0, 0xabc };
	expect("setup I16L mono 48000", setup(v0, 0x12, 1, 48000), 0);
	struct p_callback cb = { { sizeof(cb), 0, 7 }, on_block, 0x1234, 3, 0 };
	struct p_patch pt = { { sizeof(pt), 0, 5 }, 0, 0, g_mvoice };
	cb.h.next = (int16_t)((uint8_t *)&pt - (uint8_t *)&cb);
	expect("callback + patch in one list", control1(v0, &cb), 0);
	expect("one block", blocks(v0, 0, &b1, 1), 0);
	expect("play", event(v0, 1), 0);
	expect("after PLAY, before a render: INUSE", flags(v0), 1);
	memset(g_out, 0x55, sizeof(g_out));
	expect("render 1", render(), 0);
	/* the ramp i through the default mono -> stereo map (0.7071) one sample late, x 32767, truncated */
	expect("the output carries the voice: sample 10", g_out[2 * 10], (int16_t)(0.70710678f * 9 / 32768.0f * 32767.0f));
	expect("the output's first sample: 0 (the interpolation starts from 0)", g_out[0], 0);
	expect("render 1: playing", flags(v0), 3);
	expect("render 1: 256 frames decoded", decoded(v0), 256);
	renders(2);
	expect("render 3: 768 frames, still playing", decoded(v0) == 768 && flags(v0) == 3, 1);
	render();
	expect("render 4: the block ended, the voice is empty", flags(v0), 0);
	expect("one END callback", g_cb_end == 1 && g_cb_repeat == 0, 1);
	expect("the callback carries the block's user data", g_cb_user, 0xabc);
	expect("the callback carries the voice's callback data", g_cb_data, 0x1234);

	/* 2. PLAY again replays the block from its start */
	expect("play again", event(v0, 1), 0);
	render();
	expect("replay: 256 frames from the start", decoded(v0), 256);
	expect("kill", event(v0, 8), 0);
	render();
	expect("killed: empty", flags(v0), 0);

	/* 3. pitch 2: 512 frames per render, 1000 frames end in the 2nd */
	g_cb_end = 0;
	expect("setup v1", setup(v1, 0x12, 1, 48000), 0);
	expect("pitch 2", pitch(v1, 2.0f), 0);
	blocks(v1, 0, &b1, 1);
	event(v1, 1);
	render();
	expect("pitch 2, render 1: 512 frames", decoded(v1), 512);
	render();
	expect("pitch 2, render 2: ended", flags(v1), 0);

	/* 4. a 24 kHz voice: 128 frames per render */
	expect("setup v2 at 24000", setup(v2, 0x12, 1, 24000), 0);
	blocks(v2, 0, &b1, 1);
	event(v2, 1);
	renders(3);
	expect("24 kHz, 3 renders: 384 frames", decoded(v2), 384);
	/* pitch 0.5 on top: 64 per render */
	pitch(v2, 0.5f);
	render();
	expect("24 kHz x 0.5: 64 more", decoded(v2), 448);
	event(v2, 4);
	render();

	/* 5. repeats: num_repeats 3 plays the block 3 times, callbacks REPEAT, REPEAT, END */
	struct wblock b2 = { 0, 512, 3, 0, 256, 0, 7 };
	g_cb_end = g_cb_repeat = 0;
	setup(v1, 0x12, 1, 48000);
	struct p_callback cb2 = { { sizeof(cb2), 0, 7 }, on_block, 0, 3, 0 };
	control1(v1, &cb2);
	blocks(v1, 0, &b2, 1);
	event(v1, 1);
	renders(2);
	expect("repeats: playing after 2 grains", flags(v1), 3);
	expect("repeats: 2 REPEAT callbacks", g_cb_repeat, 2);
	render();
	expect("repeats: ended after 3", flags(v1) == 0 && g_cb_end == 1, 1);
	expect("an ended voice: its state holds the flags only", decoded(v1), 0);

	/* 6. streaming: CONTINUE keeps the voice alive when its data runs out (EMPTY flag), more data
	 * plays on; a list without CONTINUE ends it in the grain that takes its last frame */
	struct wblock s1 = { 0, 512, 0, 0, 256, 0, 1 };
	struct wblock s2 = { 512, 1024, 0, 0, 512, 0, 2 };
	setup(v3, 0x12, 1, 48000);
	expect("stream block 1 with CONTINUE", blocks(v3, 1, &s1, 1), 0);
	event(v3, 1);
	render();
	expect("stream: block 1 taken whole in one grain: INUSE|PLAYING|EMPTY", flags(v3), 0x23);
	render();
	expect("stream: starved, no frames taken", flags(v3) == 0x23 && decoded(v3) == 256, 1);
	expect("stream block 2, no CONTINUE", blocks(v3, 0, &s2, 1), 0);
	expect("no CONTINUE: a third list is refused, 0x804A8054", blocks(v3, 0, &s1, 1), (int)0x804A8054);
	render();
	expect("stream: block 2 half played", flags(v3) == 3 && decoded(v3) == 512, 1);
	render();
	expect("stream: ended", flags(v3), 0);
	/* the queue holds 4 blocks: a fifth is refused */
	struct wblock five[5] = { s1, s1, s1, s1, s1 };
	setup(v3, 0x12, 1, 48000);
	expect("5 blocks in a queue of 4: 0x804A8054", blocks(v3, 1, five, 5), (int)0x804A8054);
	expect("4 blocks fit", blocks(v3, 1, five, 4), 0);

	/* 7. pause, resume, stop */
	setup(v0, 0x12, 1, 48000);
	struct wblock big = { 0, 96000, 0, 0, 48000, 0, 0 };
	blocks(v0, 0, &big, 1);
	event(v0, 1);
	render();
	event(v0, 16);
	render();
	expect("paused, render 1: INUSE|PAUSED", flags(v0), 5);
	render();
	expect("paused, render 2: INUSE|PAUSED|PLAYING (AnyPS5's record)", flags(v0), 7);
	expect("paused: no frames consumed", decoded(v0), 256);
	event(v0, 32);
	render();
	expect("resumed: playing, 512", flags(v0) == 3 && decoded(v0) == 512, 1);
	event(v0, 2);
	expect("STOP before a render: still playing", flags(v0), 3);
	render();
	expect("stopped: empty after its last grain", flags(v0), 0);

	/* 8. commands: port volumes alone to a missing port; an event */
	struct command c1 = { 6u | 5u << 24, 0, 1, 0, { .f = 1.0f }, 0 };
	expect("volume to port 5 of 1: 0x804A8357", sceNgs2VoiceRunCommands(v0, &c1, 1), (int)0x804A8357);
	struct command c2[2] = { { 6, 0, 1, 0, { .f = 0.5f }, 0 }, { 2, 0, 3, 0, { .u = 1 }, 0 } };
	expect("volume + PLAY", sceNgs2VoiceRunCommands(v0, c2, 2), 0);
	expect("PLAY by command: INUSE", flags(v0) & 1, 1);

	/* 9. declared, not stopped: a sampler filter */
	struct p_filter fl = { { sizeof(fl), 0, 0x1000000a }, 0, 0, 1, 1, 1000.0f, 0.7f, 1.0f, { 0 } };
	expect("filter: declared (accepted)", control1(v0, &fl), 0);

	/* 10. the other errors */
	struct sampler_state st;
	expect("sampler state of 8 bytes: 0x804A8011", sceNgs2VoiceGetState(v0, &st, 8 + 1), (int)0x804A8011);
	struct render_buf rb = { g_out, sizeof(g_out), 0x11, 2 };
	expect("render as U8: 0x804A8050", sceNgs2SystemRender(g_sys, &rb, 1), (int)0x804A8050);
	expect("render of an unknown system: 0x804A8201", sceNgs2SystemRender(5, &g_rb, 1), (int)0x804A8201);

	/* 12. a custom sampler with one filter module: the sampler's ids under 0x4001, the module's
	 * parameter declared, the sampler's own filter id refused, a 48-byte state */
	struct custom_sampler_option co;
	uintptr_t crack, cv;
	custom_option(&co, 0x13);
	expect("custom sampler rack query", sceNgs2RackQueryBufferSize(0x4001, &co.rack, &bi), 0);
	bi.host_buffer = take(bi.host_buffer_size);
	expect("custom sampler rack create", sceNgs2RackCreate(g_sys, 0x4001, &co.rack, &bi, &crack), 0);
	co.num_buffers = 0;
	expect("custom rack of 0 buffers: 0x804A830B", sceNgs2RackQueryBufferSize(0x4001, &co.rack, &bi), (int)0x804A830B);
	co.num_buffers = 1;
	co.module[0].dest = 1;
	expect("module to buffer 1 of 1: 0x804A8306", sceNgs2RackQueryBufferSize(0x4001, &co.rack, &bi), (int)0x804A8306);
	sceNgs2RackGetVoiceHandle(crack, 0, &cv);
	struct p_setup cs = { { sizeof(cs), 0, 0x40010000 }, { 0x12, 1, 48000, 0, 0, 0 }, 0, 0 };
	expect("custom setup 0x40010000", control1(cv, &cs), 0);
	struct p_blocks cbk = { { sizeof(cbk), 0, 0x40010001 }, g_pcm, 0, 1, &b1 };
	expect("custom blocks 0x40010001", control1(cv, &cbk), 0);
	struct p_pitch cp = { { sizeof(cp), 0, 0x40010005 }, 2.0f, 0 };
	expect("custom pitch 0x40010005", control1(cv, &cp), 0);
	uint8_t cf[48] = { 0 };
	struct param cfh = { 48, 0, 0x40001300 };
	memcpy(cf, &cfh, sizeof(cfh));
	expect("filter module param 0x40001300: declared", control1(cv, cf), 0);
	cfh.id = 0x40001301;
	memcpy(cf, &cfh, sizeof(cfh));
	expect("filter module slot 1 of 1: 0x804A835A", control1(cv, cf), (int)0x804A835A);
	expect("the sampler's filter id on a custom sampler: 0x804A835A", control1(cv, &fl), (int)0x804A835A);
	event(cv, 1);
	render();
	uint8_t cst[48];
	uint64_t cdec = 0;
	expect("custom state of 56 bytes: 0x804A8011", sceNgs2VoiceGetState(cv, cst, 56), (int)0x804A8011);
	expect("custom state of 48 bytes", sceNgs2VoiceGetState(cv, cst, 48), 0);
	memcpy(&cdec, cst + 16, 8);
	expect("custom voice: playing, 512 frames at pitch 2", (*(uint32_t *)cst == 3) && cdec == 512, 1);

	/* 13. step 2, the mix. Every other voice off; a 1000 Hz sine of amplitude 0.5 in I16 (period
	 * 48 samples) through the sampler, the default mono -> stereo map and the mastering voice into
	 * F32 stereo. Tolerances: zero crossings over 2560 samples 2560 / 24 = 106.7, so 106 or 107;
	 * the peak 0.5 x 0.7071 within 1e-3 (I16 rounding is 1.5e-5); each sample = 0.7071 x the input
	 * one sample earlier within 1e-6 (float rounding) */
	for (int i = 0; i < 9600; i++)
		g_sine[i] = (int16_t)lrintf(0.5f * 32767.0f * sinf(2.0f * 3.14159265f * 1000.0f * i / 48000.0f));
	event(v0, 8); event(v1, 8); event(v2, 8); event(v3, 8); event(cv, 8);
	sceNgs2SystemRender(g_sys, &g_frb, 1);
	sine_voice(v1, 1.0f);
	capture();
	int zc = crossings();
	expect("sine: 106 or 107 zero crossings", zc == 106 || zc == 107, 1);
	expect("sine: peak 0.5 x 0.7071 within 1e-3", level_ok(peak()), 1);
	int exact = 1;
	for (int i = 1; i < 2560; i++)
		if (fabsf(g_left[i] - HPF * g_sine[i - 1] / 32768.0f) > 1e-6f)
			exact = 0;
	expect("sine: each sample is 0.7071 x the input one sample earlier", exact, 1);
	expect("sine: the right channel equals the left", g_fout[2 * 100] == g_fout[2 * 100 + 1], 1);
	/* pitch 2: twice the crossings (2000 Hz: 213.3, so 212-214) at the same level */
	sine_voice(v1, 2.0f);
	capture();
	zc = crossings();
	expect("pitch 2: 212-214 crossings", zc >= 212 && zc <= 214, 1);
	expect("pitch 2: the same peak", level_ok(peak()), 1);
	/* port volume 0.5: half the peak */
	sine_voice(v1, 1.0f);
	struct p_port_volume { struct param h; uint32_t port; float level; } pv = { { 16, 0, 2 }, 0, 0.5f };
	control1(v1, &pv);
	capture();
	expect("port volume 0.5: peak 0.177 within 1e-3", fabsf(peak() - 0.25f * HPF) < 1e-3f, 1);
	/* the control: a wrong matrix level (0.5 where the default map gives 0.7071) must fail the level
	 * check */
	sine_voice(v1, 1.0f);
	static const float half[2] = { 0.5f, 0.5f };
	struct p_matrix { struct param h; uint32_t id, n; const float *levels; } mx = { { 24, 0, 1 }, 0, 2, half };
	struct p_port_matrix { struct param h; uint32_t port; int32_t id; } pm = { { 16, 0, 3 }, 0, 0 };
	control1(v1, &mx);
	control1(v1, &pm);
	capture();
	int control_failed = !level_ok(peak());
	expect("control: a wrong matrix level fails the level check", control_failed, 1);
	if (control_failed)
		printf("[ngs2] control: the 0.5 matrix gives a peak of %.4f, the level check refuses it\n", peak());
	event(v1, 8);
	/* VAG: two frames, predictor 0 shift 4 then predictor 1 shift 2, against the reference decode */
	g_vag[0] = 0x04;
	g_vag[16] = 0x12;
	for (int i = 0; i < 14; i++) {
		g_vag[2 + i] = (uint8_t)(i * 0x13 + 0x21);
		g_vag[18 + i] = (uint8_t)(0xf7 - i * 0x11);
	}
	int16_t ref[56];
	int32_t h1 = 0, h2 = 0;
	vag_ref(g_vag, &h1, &h2, ref);
	vag_ref(g_vag + 16, &h1, &h2, ref + 28);
	struct wblock vb = { 0, sizeof(g_vag), 0, 0, 56, 0, 0 };
	struct p_blocks vp = { { sizeof(vp), 0, 0x10000001 }, g_vag, 0, 1, &vb };
	struct p_patch vpt = { { sizeof(vpt), 0, 5 }, 0, 0, g_mvoice };
	expect("VAG setup", setup(v2, 0x1c, 1, 48000), 0);
	expect("VAG block of 2 frames", control1(v2, &vp), 0);
	control1(v2, &vpt);
	event(v2, 1);
	sceNgs2SystemRender(g_sys, &g_frb, 1);
	int vag_exact = 1;
	for (int i = 1; i <= 56; i++)
		if (fabsf(g_fout[2 * i] - HPF * ref[i - 1] / 32768.0f) > 1e-6f)
			vag_exact = 0;
	expect("VAG: 56 samples as the reference decode", vag_exact, 1);
	expect("VAG: ended after its 56 samples", flags(v2), 0);
	expect("control: a HEVAG predictor (5) stops", stops(hevag, v3), 7);

	/* 11. Geom: the reset listener is the identity view */
	struct listener_param lp;
	struct listener_work lw;
	expect("reset listener", sceNgs2GeomResetListenerParam(&lp), 0);
	expect("listener speed 343", lp.speed == 343.0f && lp.front[2] == 1.0f && lp.up[1] == 1.0f, 1);
	expect("calc listener", sceNgs2GeomCalcListener(&lp, &lw, 0), 0);
	expect("identity view", lw.m[0][0] == 1.0f && lw.m[1][1] == 1.0f && lw.m[2][2] == 1.0f && lw.m[3][3] == 1.0f &&
	       lw.m[0][3] == 0.0f, 1);
	expect("calc listener flags 2: 0x804A8463", sceNgs2GeomCalcListener(&lp, &lw, 2), (int)0x804A8463);

	/* 12. the reverb trace (sdk/PROPOSAL-ngs2-reverb.md, step 1): a patch into a reverb voice, its
	 * port volume and the I3DL2 values are logged; a patch into the mastering voice is not (the
	 * control). The mix does not change */
	struct reverb_option { struct rack_option rack; uint32_t max_channels, reverb_size; } ro;
	_Static_assert(sizeof(struct reverb_option) == 184, "Ngs2ReverbRackOption");
	memset(&ro, 0, sizeof(ro));
	ro.rack.size = sizeof(ro);
	ro.rack.max_voices = 1;
	ro.max_channels = 2;
	ro.reverb_size = 1;
	uintptr_t reverb = 0, rvoice = 0;
	expect("reverb rack query", sceNgs2RackQueryBufferSize(0x2001, &ro.rack, &bi), 0);
	bi.host_buffer = take(bi.host_buffer_size);
	expect("reverb rack create", sceNgs2RackCreate(g_sys, 0x2001, &ro.rack, &bi, &reverb), 0);
	sceNgs2RackGetVoiceHandle(reverb, 0, &rvoice);
	struct { struct param h; uint32_t in, out, flags, reserved; } rs = { { 24, 0, 0x20010000 }, 2, 2, 0, 0 };
	struct {
		struct param h;
		float wet, dry; int32_t room, room_hf; uint32_t pattern; float decay, hf_ratio; int32_t reflections;
		float reflections_delay; int32_t rev; float reverb_delay, diffusion, density, hf_reference;
		uint32_t reserved[8];
	} ri = { { 96, 0, 0x20010001 }, 1.0f, 0.0f, -1000, -100, 0, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f,
	         100.0f, 100.0f, 5000.0f, { 0 } };
	_Static_assert(sizeof(ri) == 96, "Ngs2ReverbVoiceI3DL2Param");
	struct p_patch to_reverb = { { sizeof(to_reverb), 0, 5 }, 0, 0, rvoice };
	struct p_patch to_master = { { sizeof(to_master), 0, 5 }, 0, 0, g_mvoice };
	struct { struct param h; uint32_t port; float level; } vol_half = { { 16, 0, 2 }, 0, 0.5f };
	fflush(stdout);
	FILE *trace = tmpfile();
	int saved = dup(1);
	dup2(fileno(trace), 1);
	expect("reverb setup 2 in / 2 out", control1(rvoice, &rs), 0);
	expect("reverb I3DL2", control1(rvoice, &ri), 0);
	expect("a sampler port patched to the reverb", control1(v3, &to_reverb), 0);
	expect("its port volume 0.5", control1(v3, &vol_half), 0);
	expect("control: a port patched to the mastering voice", control1(v2, &to_master), 0);
	expect("control: its port volume 0.5", control1(v2, &vol_half), 0);
	fflush(stdout);
	dup2(saved, 1);
	close(saved);
	char line[512];
	int traced = 0, patch_line = 0, volume_line = 0, i3dl2_line = 0;
	rewind(trace);
	while (fgets(line, sizeof(line), trace)) {
		if (!strstr(line, "[ngs2] reverb trace:"))
			continue;
		traced++;
		patch_line += strstr(line, "patch: sampler rack voice 3 port 0 -> reverb voice 0, volume 1.0000") != NULL;
		volume_line += strstr(line, "port volume: sampler rack voice 3 port 0 -> reverb voice 0, volume 0.5000") != NULL;
		i3dl2_line += strstr(line, "room -1000 room_hf -100") && strstr(line, "decay 1.4900 s") &&
		              strstr(line, "hf_ref 5000.0 Hz");
	}
	fclose(trace);
	expect("reverb trace: the patch line", patch_line, 1);
	expect("reverb trace: the port volume line", volume_line, 1);
	expect("reverb trace: the I3DL2 values", i3dl2_line, 1);
	expect("reverb trace: 3 lines in all (the mastering patch not traced)", traced, 3);

	/* 13. the reverberator: its own system (48 kHz, grain 256), a sampler, a reverb and a mastering */
	expect("reverb test system", sceNgs2SystemQueryBufferSize(NULL, &bi), 0);
	bi.host_buffer = take(bi.host_buffer_size);
	expect("reverb test system create", sceNgs2SystemCreate(NULL, &bi, &r_sys), 0);
	sr.rack.max_voices = 1;
	sceNgs2RackQueryBufferSize(0x1000, &sr.rack, &bi);
	bi.host_buffer = take(bi.host_buffer_size);
	uintptr_t rk;
	expect("its sampler rack", sceNgs2RackCreate(r_sys, 0x1000, &sr.rack, &bi, &rk), 0);
	sceNgs2RackGetVoiceHandle(rk, 0, &r_samp);
	ro.rack.max_ports = 1;
	ro.max_channels = 8;
	sceNgs2RackQueryBufferSize(0x2001, &ro.rack, &bi);
	bi.host_buffer = take(bi.host_buffer_size);
	expect("its reverb rack", sceNgs2RackCreate(r_sys, 0x2001, &ro.rack, &bi, &rk), 0);
	sceNgs2RackGetVoiceHandle(rk, 0, &r_rev);
	mo.max_channels = 8;
	sceNgs2RackQueryBufferSize(0x3000, &mo.rack, &bi);
	bi.host_buffer = take(bi.host_buffer_size);
	expect("its mastering rack", sceNgs2RackCreate(r_sys, 0x3000, &mo.rack, &bi, &rk), 0);
	sceNgs2RackGetVoiceHandle(rk, 0, &r_mast);
	r_imp[0] = 32767;
	const float x0 = 32767.0f / 32768.0f;

	/* (a) wet 0, dry 1: the dry path only, the input exactly (one sample late, the sampler's
	 * linear interpolation; mono into stereo at 0.7071) */
	struct i3dl2_param ip = rv_values();
	ip.wet = 0.0f;
	ip.dry = 1.0f;
	rv_run(&ip, 2);
	int dry_exact = fabsf(r_ch0[1] - HPF * x0) < 1e-6f;
	for (int i = 0; i < RV_N; i++)
		if (i != 1 && r_ch0[i] != 0.0f)
			dry_exact = 0;
	expect("reverb: wet 0 dry 1 is the input exactly", dry_exact, 1);

	/* (b) early reflections only, delay 20 ms: the first output at 1 + 960 samples, +-1 */
	ip = rv_values();
	ip.reflections = 0;
	ip.rev = -10000;
	ip.reflections_delay = 0.02f;
	rv_run(&ip, 2);
	int first = rv_first();
	printf("[reverb] first reflection at sample %d (expected 961)\n", first);
	expect("reverb: the first reflection at 961 +-1", first >= 960 && first <= 962, 1);
	expect("control: the same check at 971 fails", first >= 970 && first <= 972, 0);

	/* (c) the late part only, decay 1.0 s, HF ratio 1: T30 within 10 % (each comb's loop gain
	 * falls 60 dB in the decay time; the all-passes do not change the slope; 10 % covers the
	 * fit over a finite, modal tail) */
	ip = rv_values();
	rv_run(&ip, 2);
	double t30 = rv_t30();
	printf("[reverb] decay time 1.0 s: T30 %.3f s\n", t30);
	expect("reverb: T30 of a 1.0 s decay within 10 %", fabs(t30 - 1.0) <= 0.1, 1);
	expect("control: the same check against 2.0 s fails", fabs(t30 - 2.0) <= 0.2, 0);
	ip.decay = 2.5f;
	rv_run(&ip, 2);
	double t30b = rv_t30();
	printf("[reverb] decay time 2.5 s: T30 %.3f s\n", t30b);
	expect("reverb: T30 of a 2.5 s decay within 10 %", fabs(t30b - 2.5) <= 0.25, 1);

	/* (d) HF ratio 0.5 at 5 kHz: the tail at 0.3-0.6 s holds less high-frequency energy than with 1.0 */
	ip = rv_values();
	rv_run(&ip, 2);
	double hf1 = rv_hf_share();
	ip.hf_ratio = 0.5f;
	rv_run(&ip, 2);
	double hf05 = rv_hf_share();
	printf("[reverb] high-frequency share of the tail: ratio 1.0 %.4f, ratio 0.5 %.4f\n", hf1, hf05);
	expect("reverb: HF ratio 0.5 halves the tail's HF share at least", hf05 < 0.5 * hf1, 1);

	/* (e) 6 channels out: the LFE (channel 3) takes the dry path only (mono's default map gives it
	 * nothing), channel 0 carries the tail */
	ip = rv_values();
	ip.dry = 1.0f;
	rv_run(&ip, 6);
	float lfe_peak = 0, front_tail = 0;
	for (int i = 0; i < RV_N; i++) {
		lfe_peak = fabsf(r_ch3[i]) > lfe_peak ? fabsf(r_ch3[i]) : lfe_peak;
		if (i > 2000 && fabsf(r_ch0[i]) > front_tail)
			front_tail = fabsf(r_ch0[i]);
	}
	expect("reverb: the LFE channel gets no reverb", lfe_peak == 0.0f, 1);
	expect("reverb: channel 0 of 6 gets the tail (the LFE check's control)", front_tail > 1e-4f, 1);

	/* (f) a setup and no I3DL2 values: silent (room -10000 mB, dry 0) */
	rv_run(NULL, 2);
	float any = 0;
	for (int i = 0; i < RV_N; i++)
		any = fabsf(r_ch0[i]) > any ? fabsf(r_ch0[i]) : any;
	expect("reverb: a setup alone is silent", any == 0.0f, 1);

	/* 14. the clean-room checks (research/clean-room/av-audio.md section 6), on the first system:
	 * every other voice of it silent, a sampler voice v1 of float frames, steady, into the 2-channel
	 * mastering voice and an F32 or I16 stereo buffer */
	expect("14: the reverb voice's patch cut", control1(v3, &(struct p_patch){ { sizeof(struct p_patch), 0, 5 }, 0, 0, 0 }), 0);
	{
		/* (a) the default map into stereo (ITU-R BS.775-3 Annex 4 Table 2, the 3/2 to 2/0 rows): a 5.1
		 * frame C 0.5, LFE 0.9, Ls 0.25 gives L = 0.7071 x (0.5 + 0.25), R = 0.7071 x 0.5, the LFE
		 * left out; a 7.1 frame adds its back pair Lb 0.125 to L and Rb 0.0625 to R at 0.7071 */
		static float f6[256 * 6], f8[256 * 8];
		for (int i = 0; i < 256; i++) {
			f6[6 * i + 2] = 0.5f, f6[6 * i + 3] = 0.9f, f6[6 * i + 4] = 0.25f;
			f8[8 * i + 2] = 0.5f, f8[8 * i + 3] = 0.9f, f8[8 * i + 4] = 0.25f;
			f8[8 * i + 6] = 0.125f, f8[8 * i + 7] = 0.0625f;
		}
		struct p_patch to_m = { { sizeof(to_m), 0, 5 }, 0, 0, g_mvoice };
		struct wblock w6 = { 0, sizeof(f6), 0, 0, 256, 0, 0 }, w8 = { 0, sizeof(f8), 0, 0, 256, 0, 0 };
		struct p_blocks b6 = { { sizeof(b6), 0, 0x10000001 }, f6, 0, 1, &w6 };
		struct p_blocks b8 = { { sizeof(b8), 0, 0x10000001 }, f8, 0, 1, &w8 };
		expect("5.1 float setup", setup(v1, 0x18, 6, 48000), 0);
		control1(v1, &b6);
		control1(v1, &to_m);
		event(v1, 1);
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		float l6 = g_fout[2 * 10], r6 = g_fout[2 * 10 + 1];
		printf("[ngs2] 5.1 into stereo: L %.6f R %.6f\n", (double)l6, (double)r6);
		expect("5.1 into stereo: L = 0.7071 x (C + Ls), the LFE left out", fabsf(l6 - HPF * 0.75f) < 1e-6f, 1);
		expect("5.1 into stereo: R = 0.7071 x C (Ls only on the left)", fabsf(r6 - HPF * 0.5f) < 1e-6f, 1);
		event(v1, 8);
		expect("7.1 float setup", setup(v1, 0x18, 8, 48000), 0);
		control1(v1, &b8);
		control1(v1, &to_m);
		event(v1, 1);
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		float l8 = g_fout[2 * 10], r8 = g_fout[2 * 10 + 1];
		printf("[ngs2] 7.1 into stereo: L %.6f R %.6f\n", (double)l8, (double)r8);
		expect("7.1 into stereo: L = 0.7071 x (C + Ls + Lb)", fabsf(l8 - HPF * 0.875f) < 1e-6f, 1);
		expect("7.1 into stereo: R = 0.7071 x (C + Rb)", fabsf(r8 - HPF * 0.5625f) < 1e-6f, 1);
		event(v1, 8);

		/* (a2) into mono (BS.775-3 Table 2, the 3/2 to 1/0 row: C 1.0, Ls Rs 0.5; the 7.1 back pair at
		 * 0.5 too, decided 2026-12-21), through a mono mastering voice whose mono goes into the stereo
		 * buffer as a centre (0.7071 each side): 5.1 gives 0.5 + 0.5 x 0.25, 7.1 adds 0.5 x (0.125 +
		 * 0.0625) */
		struct p_mixer mono_master = { { sizeof(mono_master), 0, 0x30000000 }, 1, 0 };
		expect("mastering voice as mono", control1(g_mvoice, &mono_master), 0);
		event(g_mvoice, 1);
		setup(v1, 0x18, 6, 48000);
		control1(v1, &b6);
		control1(v1, &to_m);
		event(v1, 1);
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		expect("5.1 into mono: C + 0.5 Ls, the LFE left out", fabsf(g_fout[2 * 10] - HPF * 0.625f) < 1e-6f, 1);
		event(v1, 8);
		setup(v1, 0x18, 8, 48000);
		control1(v1, &b8);
		control1(v1, &to_m);
		event(v1, 1);
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		expect("7.1 into mono: the back pair at 0.5", fabsf(g_fout[2 * 10] - HPF * 0.71875f) < 1e-6f, 1);
		event(v1, 8);
		expect("mastering voice back to stereo", control1(g_mvoice, &ms), 0);
		event(g_mvoice, 1);

		/* (b) I16 output: 1.5 x 0.7071 = 1.06 is held to 32767, a NaN is written as 0 */
		static float fm[256];
		for (int i = 0; i < 256; i++)
			fm[i] = i < 64 ? 1.5f : NAN;
		struct wblock wm = { 0, sizeof(fm), 0, 0, 256, 0, 0 };
		struct p_blocks bm = { { sizeof(bm), 0, 0x10000001 }, fm, 0, 1, &wm };
		setup(v1, 0x18, 1, 48000);
		control1(v1, &bm);
		control1(v1, &to_m);
		event(v1, 1);
		memset(g_out, 0x55, sizeof(g_out));
		render();
		expect("I16: 1.06 held to 32767", g_out[2 * 10], 32767);
		expect("I16: a NaN written as 0", g_out[2 * 100], 0);
		event(v1, 8);

		/* (c) the mastering gains: the first applies at once, a change ramps over the next grain from
		 * the value last applied (decided 2026-12-21, research/clean-room/av-audio.md item 3) */
		static float fc[256 * 4];
		for (int i = 0; i < 256 * 4; i++)
			fc[i] = 0.5f;
		struct wblock wc = { 0, sizeof(fc), 0, 0, 1024, 0, 0 };
		struct p_blocks bc = { { sizeof(bc), 0, 0x10000001 }, fc, 0, 1, &wc };
		struct { struct param h; float fbw, lfe; } gain = { { 16, 0, 0x30000004 }, 0.5f, 1.0f };
		setup(v1, 0x18, 1, 48000);
		control1(v1, &bc);
		control1(v1, &to_m);
		event(v1, 1);
		expect("mastering gain 0.5", control1(g_mvoice, &gain), 0);
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		expect("the first gain at once: sample 10 = 0.5 x 0.7071 x 0.5", fabsf(g_fout[20] - 0.25f * HPF) < 1e-6f, 1);
		gain.fbw = 1.0f;
		control1(g_mvoice, &gain);
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		float want0 = 0.5f * HPF * (0.5f + 0.5f / 256.0f), want255 = 0.5f * HPF;
		printf("[ngs2] gain ramp 0.5 -> 1: sample 0 %.6f, 127 %.6f, 255 %.6f\n", (double)g_fout[0],
		       (double)g_fout[2 * 127], (double)g_fout[2 * 255]);
		expect("a gain change ramps: sample 0 near the old gain", fabsf(g_fout[0] - want0) < 1e-6f, 1);
		expect("a gain change ramps: sample 255 at the new gain", fabsf(g_fout[2 * 255] - want255) < 1e-6f, 1);
		sceNgs2SystemRender(g_sys, &g_frb, 1);
		expect("after the ramp: the new gain throughout", fabsf(g_fout[0] - 0.5f * HPF) < 1e-6f, 1);
		event(v1, 8);
		gain.fbw = 1.0f;
		control1(g_mvoice, &gain);

		/* (d) matrix levels at a null pointer: 0x804A8030, the matrix kept (item 7) */
		struct command nul = { 5, 0, 0x11, 2, { 0 }, 0 };
		expect("matrix levels at a null pointer: 0x804A8030", sceNgs2VoiceRunCommands(v1, &nul, 1), (int)0x804A8030);

		/* (e) GetState's order: the size before the pointer, the voice before both */
		expect("GetState size 4, null state: 0x804A8011", sceNgs2VoiceGetState(v1, NULL, 4), (int)0x804A8011);
		expect("GetState size 56, null state: 0x804A8010", sceNgs2VoiceGetState(v1, NULL, 56), (int)0x804A8010);
		expect("GetState of an unknown voice, size 4: 0x804A8203", sceNgs2VoiceGetState(4321, NULL, 4),
		       (int)0x804A8203);

		/* (f) a listener whose up is its front (title B passes front = up = (0, 0, 1)):
		 * taken, the rows an orthonormal frame with front as row 2 */
		struct listener_param fu;
		sceNgs2GeomResetListenerParam(&fu);
		fu.up[0] = 0.0f, fu.up[1] = 0.0f, fu.up[2] = 1.0f;
		struct listener_work fw;
		expect("listener front = up: taken", sceNgs2GeomCalcListener(&fu, &fw, 0), 0);
		float dots[3][3];
		for (int a = 0; a < 3; a++)
			for (int b = 0; b < 3; b++)
				dots[a][b] = fw.m[a][0] * fw.m[b][0] + fw.m[a][1] * fw.m[b][1] + fw.m[a][2] * fw.m[b][2];
		int ortho = 1;
		for (int a = 0; a < 3; a++)
			for (int b = 0; b < 3; b++)
				ortho &= fabsf(dots[a][b] - (a == b ? 1.0f : 0.0f)) < 1e-6f;
		expect("listener front = up: an orthonormal frame", ortho, 1);
		expect("listener front = up: row 2 is the front", fw.m[2][2] == 1.0f, 1);
		/* flags 1 negates the right row */
		struct listener_param id;
		sceNgs2GeomResetListenerParam(&id);
		id.pos[0] = 3.0f;
		expect("listener flags 1", sceNgs2GeomCalcListener(&id, &fw, 1), 0);
		expect("flags 1: the right row negated, its translation too", fw.m[0][0] == -1.0f && fw.m[0][3] == 3.0f, 1);
		expect("flags 1: coordinate 1", fw.coord, 1);

		/* (g) GeomApply: Ariel's pass-through (item 2) */
		struct geom_source {
			float pos[3], vel[3], dir[3], ci_level, ci_angle, co_level, co_angle;
			uint32_t rolloff; float max_dist, factor, ref_dist, doppler, fbw, lfe, max_level, min_level, radius;
			uint32_t speakers, format, r[2];
		} src;
		_Static_assert(sizeof(src) == 108, "Ngs2GeomSourceParam");
		memset(&src, 0, sizeof(src));
		src.pos[0] = 1.0f, src.pos[1] = 2.0f, src.pos[2] = 3.0f;
		src.fbw = 2.0f, src.max_level = 1.5f, src.min_level = 0.0f, src.speakers = 2;
		struct { float pitch, level[64], pos[3], volume; uint32_t r[8]; } at;
		_Static_assert(sizeof(at) == 308, "Ngs2GeomAttribute");
		memset(&at, 0xcc, sizeof(at));
		expect("GeomApply null attribute: 0x804A8010", sceNgs2GeomApply(&fw, &src, NULL, 0xc), (int)0x804A8010);
		expect("GeomApply", sceNgs2GeomApply(&fw, &src, &at, 0xc), 0);
		expect("GeomApply: pitch 1, the source's position, the volume held to max 1.5",
		       at.pitch == 1.0f && at.pos[0] == 1.0f && at.pos[2] == 3.0f && at.volume == 1.5f, 1);
		expect("GeomApply: identity over 2 speakers in 8-wide rows",
		       at.level[0] == 1.5f && at.level[9] == 1.5f && at.level[1] == 0.0f && at.level[18] == 0.0f, 1);
	}

	part15(v2, cv);

	/* the rule's controls: each must stop the run (exit 7) */
	expect("control: an invented param id stops", stops(invented_id, v0), 7);
	expect("control: a short param stops", stops(short_size, v0), 7);
	expect("control: a mastering param to a sampler stops", stops(other_rack_id, v0), 7);
	expect("control: an unknown command stops", stops(unknown_command, v0), 7);
	expect("control: a custom rack with a gain module stops", stops(custom_rack, 0), 7);
	expect("control: ATRAC9 stops (the Ajm proposal)", stops(atrac9_setup, v1), 7);
	expect("control: an unknown event stops", stops(unknown_event, v0), 7);


	struct buf_info out;
	expect("rack destroy gives the buffer back", sceNgs2RackDestroy(g_sampler, &out) == 0 && out.host_buffer != NULL, 1);
	expect("a destroyed rack's voice: 0x804A8203", event(v0, 1), (int)0x804A8203);

	printf("test_ngs2: %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
