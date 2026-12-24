// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/audio_out.c (libSceAudioOut, research/libSceAudioOut-spec.md)
 * over the SDK audio port (a fake ALSA device under ariel_audio_set_sys). Run by `make -C system check`.
 * Exit 0 = every check held and the control failed as it must.
 */
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <ariel/audio.h>

#include "audio_trace.h"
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

struct port_state { uint16_t output; uint8_t channel, reserved; int16_t volume; uint16_t reroute; uint64_t flag, active; };
int sceAudioOutInit(void);
int sceAudioOutOpen(int user, int type, int index, uint32_t len, uint32_t freq, uint32_t param);
int sceAudioOutOutput(int handle, const void *ptr);
int sceAudioOutSetVolume(int handle, uint32_t flag, const int *vol);
int sceAudioOutGetPortState(int handle, struct port_state *st);
int sceAudioOutSetMixLevelPadSpk(int handle, uint32_t level);
int sceAudioOutClose(int handle);
int ariel_audioout_mix_level(int handle);
int sceAudioInOpen(int user, uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param);
int sceAudioInInput(int handle, void *dest);
int sceAudioInGetSilentState(int handle);
int sceAudioInClose(int handle);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %lld (%#llx), want %lld\n", what, got, (unsigned long long)got, want);
	g_bad++;
	return 0;
}

/* the fake device: takes every write, keeps the S16 frames */
#define LEN 256u
static int16_t g_frames[4 * LEN * 2];
static uint32_t g_nframes;
static int g_device_missing;
static int fake_open(void *ctx, const char *path, int flags) { return g_device_missing ? -ENOENT : 9; }
static int fake_ioctl(void *ctx, int fd, unsigned long req, void *arg)
{
	if (req == SNDRV_PCM_IOCTL_WRITEI_FRAMES) {
		struct snd_xferi *x = arg;
		uint32_t n = (uint32_t)x->frames;
		if (g_nframes + n <= 4 * LEN) {
			memcpy(&g_frames[2 * g_nframes], x->buf, (size_t)n * 4);
			g_nframes += n;
		}
		x->result = n;
	}
	return 0;
}
static int fake_blocking(void *ctx, int fd) { return 0; }
static int fake_close(void *ctx, int fd) { return 0; }
static const struct ariel_audio_sys fake_sys = { fake_open, fake_ioctl, fake_blocking, fake_close, NULL };

/* the SDK's float -> S16: clamp, * 32767, nearest (half up) */
static int16_t s16(float v)
{
	if (v > 1) v = 1;
	if (v < -1) v = -1;
	return (int16_t)floorf(v * 32767.0f + 0.5f);
}

static double ms_since(const struct timespec *t0)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (t.tv_sec - t0->tv_sec) * 1e3 + (t.tv_nsec - t0->tv_nsec) / 1e6;
}

/* ---- sceAudioInOpen's refusals (research/clean-room/misc.md 3.4, lot6-tests.md section 6): each row is
 * wrong in one argument alone ---- */
typedef int (*in_open_call)(int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
enum { IN_LENGTH = 1, IN_FREQUENCY = 2, IN_TYPE = 4, IN_INDEX = 8, IN_CHANNELS = 16, IN_ENCODING = 32 };
static const struct { const char *what; int kind; uint32_t type, index, len, freq, param; } g_in_refused[] = {
	{ "in: length 0", IN_LENGTH, 0, 0, 0, 48000, 2 },
	{ "in: length 127", IN_LENGTH, 1, 0, 127, 48000, 0 },
	{ "in: length 129", IN_LENGTH, 0, 0, 129, 16000, 2 },
	{ "in: length 255", IN_LENGTH, 0, 0, 255, 48000, 1 },
	{ "in: length 257", IN_LENGTH, 4, 0, 257, 48000, 0x10 },
	{ "in: length 1024", IN_LENGTH, 0, 0, 1024, 16000, 2 },
	{ "in: frequency 0", IN_FREQUENCY, 0, 0, 256, 0, 2 },
	{ "in: frequency 8000", IN_FREQUENCY, 2, 0, 128, 8000, 0 },
	{ "in: frequency 15999", IN_FREQUENCY, 0, 0, 256, 15999, 2 },
	{ "in: frequency 24000", IN_FREQUENCY, 1, 0, 256, 24000, 0x11 },
	{ "in: frequency 48001", IN_FREQUENCY, 0, 0, 128, 48001, 2 },
	{ "in: frequency 96000", IN_FREQUENCY, 0, 0, 128, 96000, 2 },
	{ "in: type 6, the first past the limit", IN_TYPE, 6, 0, 256, 48000, 2 },
	{ "in: type 0x80000000", IN_TYPE, 0x80000000u, 0, 128, 16000, 0 },
	{ "in: index 1", IN_INDEX, 0, 1, 256, 48000, 2 },
	{ "in: index 7", IN_INDEX, 3, 7, 128, 16000, 0x12 },
	{ "in: index 0xffffffff", IN_INDEX, 0, UINT32_MAX, 128, 48000, 0 },
	{ "in: channel code 3, the first bad one", IN_CHANNELS, 0, 0, 256, 48000, 0x03 },
	{ "in: channel code 12, float", IN_CHANNELS, 1, 0, 128, 48000, 0x1c },
	{ "in: encoding 2, the first bad one", IN_ENCODING, 0, 0, 256, 16000, 0x21 },
	{ "in: encoding 11, stereo", IN_ENCODING, 5, 0, 128, 48000, 0xb2 },
};
static int in_open_faults(in_open_call open_in, int report)
{
	static const int want[] = { [IN_LENGTH] = (int)0x80260102, [IN_FREQUENCY] = (int)0x80260103, [IN_TYPE] = (int)0x80260104,
				    [IN_INDEX] = (int)0x80260106, [IN_CHANNELS] = (int)0x80260106, [IN_ENCODING] = (int)0x80260106 };
	static const int user[] = { 0x10000000, 1, 0, -1 };     /* never looked at */
	int faults = 0;
	for (unsigned k = 0; k < sizeof g_in_refused / sizeof *g_in_refused; k++) {
		int r = open_in(user[k % 4], g_in_refused[k].type, g_in_refused[k].index, g_in_refused[k].len,
				g_in_refused[k].freq, g_in_refused[k].param);
		if (r >= 0)
			sceAudioInClose(r);
		if (r != want[g_in_refused[k].kind])
			faults |= g_in_refused[k].kind;
		if (report)
			expect(g_in_refused[k].what, r, want[g_in_refused[k].kind]);
	}
	return faults;
}
/* stand-ins, each without one rule */
static int in_open_any_encoding(int u, uint32_t t, uint32_t i, uint32_t l, uint32_t f, uint32_t p)
{
	return sceAudioInOpen(u, t, i, l, f, p & 0xf);
}
static int in_open_type_6(int u, uint32_t t, uint32_t i, uint32_t l, uint32_t f, uint32_t p)
{
	return sceAudioInOpen(u, t == 6 ? 5 : t, i, l, f, p);
}
static int in_open_short_blocks(int u, uint32_t t, uint32_t i, uint32_t l, uint32_t f, uint32_t p)
{
	return sceAudioInOpen(u, t, i, l < 256 ? 256 : l, f, p);
}

int main(void)
{
	ariel_audio_set_sys(&fake_sys);
	expect("init", sceAudioOutInit(), 0);
	expect("init again 0x8026000E", sceAudioOutInit(), (int)0x8026000E);

	/* refusals in AnyPS5's order */
	expect("type 5 refused", sceAudioOutOpen(0x10000000, 5, 0, LEN, 48000, 1), (int)0x8026000A);
	expect("length 0 refused", sceAudioOutOpen(0x10000000, 0, 0, 0, 48000, 1), (int)0x80260006);
	expect("rate 0 refused", sceAudioOutOpen(0x10000000, 0, 0, LEN, 0, 1), (int)0x80260008);
	expect("format 8 refused", sceAudioOutOpen(0x10000000, 0, 0, LEN, 48000, 8), (int)0x80260007);

	/* the first main port takes the SDK port; a second one is paced on the clock */
	int main_port = sceAudioOutOpen(0x10000000, 0, 0, LEN, 48000, 1);   /* S16 stereo */
	expect("main port handle 1", main_port, 1);
	int bgm = sceAudioOutOpen(0x10000000, 1, 0, LEN, 48000, 3);         /* float mono */
	expect("BGM port handle 2", bgm, 2);

	/* volume: left at half */
	int vols[2] = { 16384, 32768 };
	expect("set volume null", sceAudioOutSetVolume(main_port, 1, NULL), (int)0x80260004);
	expect("set volume bad handle", sceAudioOutSetVolume(9, 1, vols), (int)0x80260003);
	expect("set volume", sceAudioOutSetVolume(main_port, 1, vols), 0);
	static int16_t blk[LEN * 2];
	for (unsigned i = 0; i < LEN; i++) {
		blk[2 * i] = 16384;
		blk[2 * i + 1] = -8192;
	}
	g_nframes = 0;
	expect("output returns the length", sceAudioOutOutput(main_port, blk), (int)LEN);
	expect("the device took one block", g_nframes, LEN);
	expect("left 0.5 at half volume", g_frames[0], s16(0.25f));
	expect("right -0.25 at unity", g_frames[1], s16(-0.25f));
	expect("output null returns the length", sceAudioOutOutput(main_port, NULL), (int)LEN);
	expect("output bad handle", sceAudioOutOutput(0, blk), (int)0x80260003);

	/* the clock port: 30 blocks of 5.33 ms keep at most 40 ms ahead, a null block waits it out */
	static float mono[LEN];
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (int i = 0; i < 30; i++)
		sceAudioOutOutput(bgm, mono);
	double ahead = ms_since(&t0);
	expect("30 clock blocks take >= 29 x 5.33 - 40 = 114.7 ms (less 2)", ahead >= 112.7, 1);
	expect("30 clock blocks take < 400 ms", ahead < 400.0, 1);
	sceAudioOutOutput(bgm, NULL);
	expect("a null block waits until 160 ms played", ms_since(&t0) >= 158.0, 1);
	expect("the clock port wrote nothing", g_nframes, LEN);

	/* port state */
	struct port_state st;
	expect("state null", sceAudioOutGetPortState(main_port, NULL), (int)0x80260004);
	expect("state bad handle", sceAudioOutGetPortState(7, &st), (int)0x80260003);
	/* the handle is checked before the pointer (research/clean-room/av-audio.md 3.10) */
	expect("state bad handle and null: INVALID_PORT", sceAudioOutGetPortState(7, NULL), (int)0x80260003);
	memset(&st, 0x55, sizeof st);
	expect("state main", sceAudioOutGetPortState(main_port, &st), 0);
	/* volume -1 on every port but the pad speaker (item 8, decided 2026-12-21) */
	expect("main: output 1, 2 channels, volume -1, rest 0",
	       st.output == 1 && st.channel == 2 && st.volume == -1 && !st.reroute && !st.flag && !st.active, 1);
	expect("main: the reserved byte written 0", st.reserved, 0);
	int pad = sceAudioOutOpen(0x10000000, 4, 0, LEN, 48000, 0);
	expect("pad speaker port", pad, 3);
	/* unity until the title sets a level (research/clean-room/av-audio.md item 11) */
	expect("pad speaker: the default mix level is 32768", ariel_audioout_mix_level(pad), 32768);
	sceAudioOutGetPortState(pad, &st);
	expect("pad: output 4, 1 channel, volume 127", st.output == 4 && st.channel == 1 && st.volume == 127, 1);

	/* the pad speaker's mix level */
	expect("mix level on a main port refused", sceAudioOutSetMixLevelPadSpk(main_port, 100), (int)0x8026000A);
	expect("mix level above 32768 refused", sceAudioOutSetMixLevelPadSpk(pad, 40000), (int)0x80260014);
	expect("mix level bad handle", sceAudioOutSetMixLevelPadSpk(20, 100), (int)0x80260003);
	expect("mix level", sceAudioOutSetMixLevelPadSpk(pad, 1000), 0);
	expect("mix level: the port's from now", ariel_audioout_mix_level(pad), 1000);
	expect("vibration port opens", sceAudioOutOpen(0x10000000, 10, 0, LEN, 48000, 1), 4);
	/* the vibration plays on the pad: the controller's output, 1 channel, volume -1 (item 8 (a));
	 * aux: external, 0 channels; voice: headphone, 1 channel */
	memset(&st, 0x55, sizeof st);
	sceAudioOutGetPortState(4, &st);
	expect("vibration: output 4, 1 channel, volume -1", st.output == 4 && st.channel == 1 && st.volume == -1, 1);
	int aux = sceAudioOutOpen(0x10000000, 127, 0, LEN, 48000, 1);
	sceAudioOutGetPortState(aux, &st);
	expect("aux: output 0x80, 0 channels, volume -1", st.output == 0x80 && st.channel == 0 && st.volume == -1, 1);
	sceAudioOutClose(aux);
	int voice = sceAudioOutOpen(0x10000000, 2, 0, LEN, 48000, 1);
	sceAudioOutGetPortState(voice, &st);
	expect("voice: output 0x40, 1 channel, volume -1", st.output == 0x40 && st.channel == 1 && st.volume == -1, 1);
	sceAudioOutClose(voice);

	/* close; the SDK port goes to the next port: an 8-channel float port, folded to stereo */
	expect("close", sceAudioOutClose(main_port), 0);
	expect("close again", sceAudioOutClose(main_port), (int)0x80260003);
	int wide = sceAudioOutOpen(0x10000000, 0, 0, LEN, 48000, 5);
	expect("8-channel port takes handle 1", wide, 1);
	static float b8[LEN * 8];
	const float v8[8] = { 0.1f, 0.2f, 0.3f, 0.9f, 0.4f, 0.05f, 0.02f, 0.01f };
	for (unsigned i = 0; i < LEN; i++)
		memcpy(&b8[8 * i], v8, sizeof v8);
	g_nframes = 0;
	sceAudioOutOutput(wide, b8);
	float l = 0.1f + 0.7071f * (0.3f + 0.4f + 0.02f), r = 0.2f + 0.7071f * (0.3f + 0.05f + 0.01f);
	expect("8 channels: left folded (LFE dropped), within 1", abs(g_frames[0] - s16(l)) <= 1, 1);
	expect("8 channels: right folded, within 1", abs(g_frames[1] - s16(r)) <= 1, 1);
	/* control: the same check with the LFE in the mix must fail */
	int before = g_bad;
	printf("[audioout] control (must fail): the LFE heard in the left\n");
	expect("control: left with LFE", abs(g_frames[0] - s16(l + 0.9f * 0.7071f)) <= 1, 1);
	int control_ok = g_bad == before + 1;
	g_bad = before;

	/* a "std" 8-channel port (format 7, WAVE order: the back pair at 4-5 before the side pair at
	 * 6-7): SetVolume's channel 4 is the console's side left, read from vol[6] (research/clean-room/
	 * av-audio.md 3.10). Muting it takes frame position 6 (0.02) out of the left, position 4 (0.4,
	 * the back left) stays */
	expect("close the 8-channel port", sceAudioOutClose(wide), 0);
	int std8 = sceAudioOutOpen(0x10000000, 0, 0, LEN, 48000, 7);
	expect("std 8-channel port takes handle 1", std8, 1);
	const int vstd[8] = { 32768, 32768, 32768, 32768, 32768, 32768, 0, 32768 };
	expect("std: volume of the side left", sceAudioOutSetVolume(std8, 1u << 4, vstd), 0);
	g_nframes = 0;
	sceAudioOutOutput(std8, b8);
	float lstd = 0.1f + 0.7071f * (0.3f + 0.4f);
	expect("std: the side left (position 6) muted, the back left kept, within 1",
	       abs(g_frames[0] - s16(lstd)) <= 1, 1);
	wide = std8;

	/* every port taken: 32, then PORT_FULL */
	int n = 0, last = 0;
	while ((last = sceAudioOutOpen(0x10000000, 0, 0, LEN, 48000, 1)) > 0 && n < 40)
		n++;
	expect("ports up to 32, then PORT_FULL", n == 32 - 4 && last == (int)0x80260005, 1);

	/* title B's order: the pad speaker port first, then the main port; the main port is heard
	 * (the pad speaker plays on the controller, which Ariel does not have) */
	for (int h = 1; h <= 32; h++)
		sceAudioOutClose(h);
	int pad_first = sceAudioOutOpen(0x10000000, 4, 0, LEN, 48000, 0);
	int main_after = sceAudioOutOpen(0x10000000, 0, 0, LEN, 48000, 1);
	expect("B's order: pad speaker 1, main 2", pad_first == 1 && main_after == 2, 1);
	static int16_t padblk[LEN];
	g_nframes = 0;
	expect("B's order: the pad speaker port returns the length", sceAudioOutOutput(pad_first, padblk), (int)LEN);
	expect("B's order: the pad speaker block is not on the device", g_nframes, 0);
	expect("B's order: the main port returns the length", sceAudioOutOutput(main_after, blk), (int)LEN);
	expect("B's order: the main block is on the device", g_nframes, LEN);

	/* no device: the port is paced on the clock */
	for (int h = 1; h <= 32; h++)
		sceAudioOutClose(h);
	g_device_missing = 1;
	int lone = sceAudioOutOpen(0x10000000, 0, 0, LEN, 48000, 1);
	g_nframes = 0;
	expect("no device: the port still opens", lone, 1);
	expect("no device: output returns the length", sceAudioOutOutput(lone, blk), (int)LEN);
	expect("no device: nothing written", g_nframes, 0);

	/* libSceAudioIn (libs/audio_in.c): no microphone, silence on time */
	/* the firmware 4.03 order (research/clean-room/misc.md 3.4): length, frequency, type, index, format */
	int in_faults = in_open_faults(sceAudioInOpen, 1), in_free = 1;
	for (int i = 0; i < 8; i++)
		in_free &= sceAudioInGetSilentState(0x30000000 + i) == (int)0x80260109;
	expect("in: no refused Open took a port", in_free, 1);
	expect("in: no kind of refusal missed", in_faults, 0);
	expect("in control: the encoding not looked at is seen", in_open_faults(in_open_any_encoding, 0), IN_ENCODING);
	expect("in control: type 6 taken is seen", in_open_faults(in_open_type_6, 0), IN_TYPE);
	expect("in control: any length up to 256 is seen", in_open_faults(in_open_short_blocks, 0), IN_LENGTH);
	expect("in: the length before everything", sceAudioInOpen(1, 6, 1, 512, 44100, 3), (int)0x80260102);
	expect("in: the frequency before the type", sceAudioInOpen(1, 6, 1, 256, 44100, 3), (int)0x80260103);
	expect("in: the type before the index", sceAudioInOpen(1, 6, 1, 256, 48000, 3), (int)0x80260104);
	expect("in: the index before the format", sceAudioInOpen(1, 5, 1, 256, 48000, 3), (int)0x80260106);
	int fl = sceAudioInOpen(1, 5, 0, 128, 48000, 0x112);  /* type 5, float stereo, bits above 7 ignored */
	expect("in: type 5, float stereo, high bits ignored", fl, 0x30000000);
	static float flin[128 * 2 + 4];
	memset(flin, 0x55, sizeof flin);
	expect("in: float stereo input", sceAudioInInput(fl, flin), 128);
	expect("in: 8 bytes a frame, nothing past", flin[255] == 0.0f && flin[256] != 0.0f, 1);
	expect("in: close the float port", sceAudioInClose(fl), 0);
	int mic = sceAudioInOpen(1, 0, 0, 256, 16000, 2);
	expect("in: port 0x30000000", mic, 0x30000000);
	expect("in: silent state: no device", sceAudioInGetSilentState(mic), 1);
	expect("in: silent state, bad handle 5", sceAudioInGetSilentState(5), (int)0x80260101);
	expect("in: silent state, index 8", sceAudioInGetSilentState(0x30000008), (int)0x80260101);
	expect("in: silent state, bit 31 not looked at", sceAudioInGetSilentState((int)0xB0000000u), 1);
	expect("in: silent state, a port not open", sceAudioInGetSilentState(0x30000005), (int)0x80260109);
	static int16_t in[256 * 2];
	memset(in, 0x55, sizeof in);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	expect("in: input returns the length", sceAudioInInput(mic, in), 256);
	expect("in: input returns the length again", sceAudioInInput(mic, in), 256);
	expect("in: two blocks of 16 ms took >= 15.5 ms", ms_since(&t0) >= 15.5, 1);
	expect("in: silence (S16 stereo, 1024 bytes zero)", in[0] == 0 && in[511] == 0, 1);
	expect("in: null dest resets, 0", sceAudioInInput(mic, NULL), 0);
	expect("in: close", sceAudioInClose(mic), 0);
	expect("in: close again", sceAudioInClose(mic), (int)0x80260109);
	expect("in: input on a closed port", sceAudioInInput(mic, in), (int)0x80260109);
	expect("in: input, a malformed handle", sceAudioInInput(1, in), (int)0x80260101);

	/* ARIEL_AUDIO_TRACE's meter (libs/audio_trace.h), pure */
	expect("trace: period 10", audio_trace_period("10"), 10);
	expect("trace: unset is off", audio_trace_period(NULL), 0);
	expect("trace: empty is off", audio_trace_period(""), 0);
	expect("trace: not a number is off", audio_trace_period("5s"), 0);
	expect("trace: above an hour is off", audio_trace_period("3601"), 0);
	static const int16_t ps[3] = { 0, -16384, 100 };
	expect("trace: s16 peak 0.5", audio_trace_peak(ps, 3, 0) == 0.5f, 1);
	const float pf[3] = { 0.25f, -0.75f, NAN };
	expect("trace: float peak 0.75, the NaN not counted", audio_trace_peak(pf, 3, 1) == 0.75f, 1);
	struct audio_trace w = { 0 }, closed = { 0 };
	const uint64_t T0 = 1000000, S = 1000000;
	expect("trace: first block opens window 0", audio_trace_add(&w, T0, T0 + 3 * S / 2, 10, 0.0f, &closed), 0);
	expect("trace: one step is not silent", audio_trace_add(&w, T0, T0 + 2 * S, 10, AUDIO_TRACE_FLOOR, &closed), 0);
	expect("trace: half a step is silent", audio_trace_add(&w, T0, T0 + 3 * S, 10, AUDIO_TRACE_FLOOR / 2, &closed), 0);
	expect("trace: 9.5 s still window 0", audio_trace_add(&w, T0, T0 + 19 * S / 2, 10, 0.3f, &closed), 0);
	expect("trace: 11.5 s closes window 0", audio_trace_add(&w, T0, T0 + 23 * S / 2, 10, 0.1f, &closed), 1);
	expect("trace: closed window 0, 4 blocks, 2 not silent",
	       closed.window == 0 && closed.blocks == 4 && closed.loud == 2, 1);
	expect("trace: closed peak 0.3", closed.peak == 0.3f, 1);
	expect("trace: the new window 1 holds the closing block",
	       w.window == 1 && w.blocks == 1 && w.loud == 1 && w.peak == 0.1f, 1);
	expect("trace: a silent window stays at peak 0", audio_trace_add(&w, T0, T0 + 35 * S, 10, 0.0f, &closed) &&
	       (audio_trace_add(&w, T0, T0 + 45 * S, 10, 0.0f, &closed), closed.window == 3 && closed.loud == 0 &&
	        closed.peak == 0.0f), 1);
	/* control: the windows counted on the device clock instead of the run's (t0 ignored) */
	struct audio_trace wc = { 0 };
	int tbefore = g_bad;
	printf("[audioout] control (must fail): the trace windows without the run's start\n");
	audio_trace_add(&wc, 0, T0 + 3 * S / 2, 10, 0.0f, &closed);
	expect("control: 9.5 s still window 0", audio_trace_add(&wc, 0, T0 + 19 * S / 2, 10, 0.3f, &closed), 0);
	int trace_control_ok = g_bad == tbefore + 1;
	g_bad = tbefore;

	printf("[audioout] %d checks, %d bad; controls %s\n", g_checks - 2, g_bad,
	       control_ok && trace_control_ok ? "failed as they must" : "DID NOT FAIL");
	return g_bad || !control_ok || !trace_control_ok;
}
