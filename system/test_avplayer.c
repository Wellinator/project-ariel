// SPDX-License-Identifier: MIT
/*
 * Project Ariel - CPU test of libs/avplayer.c (no board; research/libSceAvPlayer-spec.md).
 *
 * The clip: 1 s of a solid red 320x180 picture at 30 fps (H.264) with a 440 Hz mono sine at 48 kHz
 * (AAC), made by FFmpeg at build time (system/Makefile, avplayer_clip.mp4): no title data.
 * Red in BT.601 limited range is Y 81, Cb 90, Cr 240 (ITU-R BT.601: Y = 16 + 65.481 R...; for
 * R = 1: 16 + 65.481 = 81.5, Cb = 128 - 37.797 = 90.2, Cr = 128 + 112 = 240); the encode is lossy,
 * so each sample may be off by TOL (4: a flat picture at the encoder's default rate; the largest
 * difference seen is printed).
 *
 *   1. InitEx in the PS5's layout (this_size 0x230, auto start at 0x74 = 0, 4 buffers at 0x228),
 *      the title's allocators and event callback; AddSourceEx of /app0/avplayer_clip.mp4 gives
 *      Ready; 2 streams: video 320x192 (180 aligned to 16), pitch 512, ~30 fps; audio type 2,
 *      1 channel, 48 kHz.
 *   2. Both enabled, Start gives Play; frames and audio taken until IsActive is false, then Stop
 *      (end of file): at least 28 of the 30 frames, timestamps rising, every frame's centre Y/Cb/Cr
 *      within TOL of red, at least 0.9 s of samples.
 *   3. A second player reading through the title's file callbacks (open / read_offset / size /
 *      close) sees the same streams.
 *   4. Close frees every buffer the player allocated.
 *   5. avplayer_clip2.mp4 (the same picture with two mono sines, 440 and 880 Hz): ChangeStream
 *      switches the audio before Start; a switch while playing stops the run (C5).
 *   6. AddSource (title D's form, a bare file name, AnyPS5 5e58891 Export.cpp:89-92) through the
 *      title's file callbacks: a null player or name INVALID_PARAMS, an empty name OPERATION_FAILED,
 *      the clip Ready with its 2 streams, a second source OPERATION_FAILED; the type found from the
 *      name (Player.cpp:51-63): an .m3u8 in any case, also before a URI's query, stops the run (HLS
 *      is not supported yet), as AddSourceEx with source type 8 does; the name passed whole, and
 *      AddSourceEx's URI limit 65536 (INVALID_PARAMS above it). `test_avplayer DIR addsource`
 *      runs this part alone: the controls (AVPLAYER_SOURCE_MUTATION 1, a case-sensitive extension;
 *      2, the query kept) must fail it.
 *   7. GetStreamInfo, the non-Ex form (title F, AnyPS5 1891347 Export.cpp:156-170): the 32-byte record
 *      (type +0, details +8, duration +24) agrees with the Ex form, nothing written past its 32 bytes
 *      (title F keeps its stack guard there); the null, no-source and out-of-range answers.
 *      DisableStream (Export.cpp:131-134, Source.cpp:258-264): both streams disabled leave Start
 *      nothing to decode (OPERATION_FAILED); the audio disabled plays the video with no audio; after
 *      Start, with no source or out of range, OPERATION_FAILED. `test_avplayer DIR streaminfo` runs this
 *      part alone: the controls (AVPLAYER_STREAM_MUTATION 1, shadPS4's 40-byte PS4 record; 2,
 *      shadPS4's DisableStream stub, OK with nothing disabled) must fail it.
 *   8. Playback control (behaviour.md 6, 8, 9, 10): Pause holds the picture and Resume continues from
 *      the held frame; JumpToTime while playing gives JUMP_COMPLETE and frames from the target on;
 *      looping gives LOOPING_BACK and a whole pass (28..31 frames) after the first, also when the
 *      first pass began at a JumpToTime given before Start; a Start after a Stop begins at 0 (the
 *      earlier jump used once); auto start gives Play without Ready; Close from inside the event
 *      callback frees every buffer and no event follows; while polling, the last two frames handed
 *      out are never rewritten (a mark written into each stays). `test_avplayer DIR play` runs this
 *      part alone: the controls (AVPLAYER_PLAY_MUTATION 1, a looping pass's length counted from
 *      where it began; 2, the start position kept for every Start; 3, only the last frame kept)
 *      must fail it.
 *   9. Init (init-trickspeed.md): a 0x78-byte block; the player returned, NULL for a null block; each
 *      callback group called with its own object; the buffer count at +0x68, auto start at +0x6C and
 *      the language at +0x70, which picks the second audio stream (French) of avplayer_clip2.mp4. The
 *      bytes past the block hold another language, so a player that reads there picks the first
 *      (control AVPLAYER_INIT_MUTATION 1). SetTrickSpeed: 100 OK and the clip plays on; the title's
 *      other speeds stop the run (control AVPLAYER_SPEED_MUTATION 1, every speed answered OK).
 *      `test_avplayer DIR init` runs this part alone.
 *   Control: the chroma read at width * height (an unaligned plane, the defect a wrong pitch makes)
 *   must fail the red check.
 */
#include <inttypes.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
/* a stop exits 7, or returns to g_stop_jmp when a check arms it (the player's lock is free there) */
static jmp_buf g_stop_jmp;
static int g_stop_armed;
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	if (g_stop_armed) {
		g_stop_armed = 0;
		longjmp(g_stop_jmp, 1);
	}
	_exit(7);
}

/* the title's threads: plain pthreads here */
int scePthreadCreate(void **out, void *attr, void *(*entry)(void *), void *arg, const char *name)
{
	(void)attr, (void)name;
	pthread_t *t = malloc(sizeof *t);
	if (!t || pthread_create(t, NULL, entry, arg))
		return -1;
	*out = t;
	return 0;
}
int scePthreadJoin(void *t, void **v) { int r = pthread_join(*(pthread_t *)t, v); free(t); return r; }
int scePthreadDetach(void *t) { int r = pthread_detach(*(pthread_t *)t); free(t); return r; }

static char g_dir[512];
int ariel_app0_path(const char *path, char *out, size_t outsz)
{
	if (strncmp(path, "/app0/", 6))
		return -2;
	snprintf(out, outsz, "%s/%s", g_dir, path + 6);
	return access(out, R_OK) ? -2 : 0;
}

/* the exports under test */
struct player;
int sceAvPlayerSetLogCallback(void *cb, void *user);
struct player *sceAvPlayerInit(const void *init);
int sceAvPlayerInitEx(const void *init, struct player **h);
int sceAvPlayerAddSource(struct player *p, const char *filename);
int sceAvPlayerAddSourceEx(struct player *p, uint32_t uri_type, const void *sd);
int sceAvPlayerStreamCount(struct player *p);
int sceAvPlayerGetStreamInfoEx(struct player *p, uint32_t i, void *info);
int sceAvPlayerGetStreamInfo(struct player *p, uint32_t i, void *info);
int sceAvPlayerEnableStream(struct player *p, uint32_t i);
int sceAvPlayerDisableStream(struct player *p, uint32_t i);
int sceAvPlayerStart(struct player *p);
int sceAvPlayerChangeStream(struct player *p, uint32_t from, uint32_t to);
int sceAvPlayerIsActive(struct player *p);
int sceAvPlayerGetVideoDataEx(struct player *p, void *info);
int sceAvPlayerGetAudioData(struct player *p, void *info);
int sceAvPlayerSetAvailableBandwidth(struct player *p, uint32_t a, uint32_t b, uint32_t c);
int sceAvPlayerClose(struct player *p);
int sceAvPlayerStop(struct player *p);
int sceAvPlayerPause(struct player *p);
int sceAvPlayerResume(struct player *p);
int sceAvPlayerJumpToTime(struct player *p, uint64_t ms);
int sceAvPlayerSetLooping(struct player *p, bool loop);
int sceAvPlayerSetTrickSpeed(struct player *p, int32_t speed);

struct video_ex { uint32_t width, height; float aspect; uint8_t lang[4]; uint32_t framerate, cl, cr, ct, cb, pitch;
		  uint8_t lbd, cbd, full, r1[5]; double frame_rate; uint8_t r2[24]; };
struct frame_ex { uint8_t *data; uint8_t r[4]; uint64_t ts; union { struct video_ex v; uint8_t raw[80]; } d; };
struct stream_ex { uint64_t this_size; uint32_t type; uint8_t r[4];
		   union { struct video_ex v; struct { uint16_t ch; uint8_t r[2]; uint32_t rate, size; } a; uint8_t raw[80]; } d;
		   uint64_t duration; };
struct frame_info { uint8_t *data; uint8_t r[4]; uint64_t ts; struct { uint16_t ch; uint8_t r[2]; uint32_t rate, size; char l[4]; } a; };
_Static_assert(sizeof(struct frame_ex) == 104 && sizeof(struct stream_ex) == 104 && sizeof(struct frame_info) == 40,
	       "AnyPS5 SceTypes.hpp");
/* the non-Ex record (AnyPS5 SceTypes.hpp:742-748) */
struct stream_info { uint32_t type; uint8_t r[4];
		     union { struct { uint32_t width, height; float aspect; char l[4]; } v;
			     struct { uint16_t ch; uint8_t r[2]; uint32_t rate, size; char l[4]; } a; uint8_t raw[16]; } d;
		     uint64_t duration; };
_Static_assert(sizeof(struct stream_info) == 32 && __builtin_offsetof(struct stream_info, duration) == 24,
	       "AnyPS5 SceTypes.hpp:742-748");
struct source_details { struct { const char *name; uint32_t length; } uri; uint8_t r1[64]; uint32_t type; uint8_t r2[44]; };

#define TOL 4

static uint64_t ms_since(struct timespec t0)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000);
}

static int g_checks, g_bad;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %lld, want %lld\n", what, got, want);
		g_bad++;
	}
}
static void expect_true(const char *what, int ok, long long got)
{
	g_checks++;
	if (!ok) {
		printf("[bad] %s (got %lld)\n", what, got);
		g_bad++;
	}
}

/* the title's allocators */
static int g_live, g_textures;
static void *alloc_cb(void *obj, uint32_t align, uint32_t size)
{
	(void)obj;
	void *p = aligned_alloc(align < 16 ? 16 : align, (size + align - 1) / align * align);
	if (p)
		__atomic_add_fetch(&g_live, 1, __ATOMIC_SEQ_CST);
	return p;
}
static void free_cb(void *obj, void *p) { (void)obj; free(p); __atomic_sub_fetch(&g_live, 1, __ATOMIC_SEQ_CST); }
static void *tex_cb(void *obj, uint32_t align, uint32_t size)
{
	__atomic_add_fetch(&g_textures, 1, __ATOMIC_SEQ_CST);
	return alloc_cb(obj, align, size);
}

/* the event callback */
static int g_events[64], g_nev, g_warns[64], g_nwarn;
static pthread_mutex_t g_evlock = PTHREAD_MUTEX_INITIALIZER;
/* a player the callback closes at its Play event (part 8), and what followed */
static struct player *g_close_me;
static int g_closed_in_cb, g_close_rc = -1, g_events_after_close;
static void event_cb(void *obj, int32_t id, int32_t src, void *data)
{
	(void)obj, (void)src;
	pthread_mutex_lock(&g_evlock);
	if (g_nev < 64)
		g_events[g_nev++] = id;
	if (data && g_nwarn < 64)
		g_warns[g_nwarn++] = *(int32_t *)data;
	if (g_closed_in_cb)
		g_events_after_close++;
	struct player *q = id == 3 ? g_close_me : NULL;
	if (q)
		g_close_me = NULL;
	pthread_mutex_unlock(&g_evlock);
	if (q) {
		g_close_rc = sceAvPlayerClose(q);
		__atomic_store_n(&g_closed_in_cb, 1, __ATOMIC_SEQ_CST);
	}
}
static void reset_events(void)
{
	pthread_mutex_lock(&g_evlock);
	g_nev = g_nwarn = 0;
	pthread_mutex_unlock(&g_evlock);
}
/* waits until event id has come n times, or a warning code when id is 0x20 */
static int wait_count(int id, int32_t warn, int n, int ms)
{
	for (int t = 0; t <= ms; t++) {
		int c = 0;
		pthread_mutex_lock(&g_evlock);
		for (int i = 0; i < (id == 0x20 ? g_nwarn : g_nev); i++)
			c += id == 0x20 ? g_warns[i] == warn : g_events[i] == id;
		pthread_mutex_unlock(&g_evlock);
		if (c >= n)
			return c;
		if (t < ms)
			usleep(1000);
	}
	return 0;
}
static int wait_event(int id, int ms)
{
	for (int t = 0; t < ms; t++) {
		pthread_mutex_lock(&g_evlock);
		for (int i = 0; i < g_nev; i++)
			if (g_events[i] == id) {
				pthread_mutex_unlock(&g_evlock);
				return 1;
			}
		pthread_mutex_unlock(&g_evlock);
		usleep(1000);
	}
	return 0;
}

/* the title's file callbacks */
static FILE *g_f;
static size_t g_open_len; /* the length of the last name the player asked the title to open */
static int32_t f_open(void *o, const char *path)
{
	(void)o;
	g_open_len = strlen(path);
	char host[1024];
	if (ariel_app0_path(path, host, sizeof host))
		return -1;
	g_f = fopen(host, "rb");
	return g_f ? 0 : -1;
}
static int32_t f_close(void *o) { (void)o; fclose(g_f); g_f = NULL; return 0; }
static int32_t f_read(void *o, uint8_t *buf, uint64_t pos, uint32_t len)
{
	(void)o;
	if (fseek(g_f, (long)pos, SEEK_SET))
		return -1;
	return (int32_t)fread(buf, 1, len, g_f);
}
static uint64_t f_size(void *o)
{
	(void)o;
	long here = ftell(g_f);
	fseek(g_f, 0, SEEK_END);
	long n = ftell(g_f);
	fseek(g_f, here, SEEK_SET);
	return (uint64_t)n;
}

static void make_init(uint8_t init[0x230], bool files)
{
	memset(init, 0, 0x230);
	uint64_t size = 0x230;
	memcpy(init, &size, 8);
	void *mem[5] = { NULL, (void *)alloc_cb, (void *)free_cb, (void *)tex_cb, (void *)free_cb };
	memcpy(init + 8, mem, sizeof mem);
	if (files) {
		void *f[5] = { NULL, (void *)f_open, (void *)f_close, (void *)f_read, (void *)f_size };
		memcpy(init + 0x30, f, sizeof f);
	}
	void *ev[2] = { NULL, (void *)event_cb };
	memcpy(init + 0x58, ev, sizeof ev);
	init[0x74] = 0;                         /* auto start off (AnyPS5 Export.cpp:32) */
	int32_t bufs = 4;
	memcpy(init + 0x228, &bufs, 4);         /* Export.cpp:33 */
}

static int add_named(struct player *p, const char *name)
{
	struct source_details sd;
	memset(&sd, 0, sizeof sd);
	sd.uri.name = name, sd.uri.length = (uint32_t)strlen(name), sd.type = 1;
	return sceAvPlayerAddSourceEx(p, 0, &sd);
}
static int add_clip(struct player *p) { return add_named(p, "/app0/avplayer_clip.mp4"); }

/* |sample - want| for the centre of the luma plane and the chroma pair at chroma_off */
static int red_error(const uint8_t *buf, uint32_t pitch, size_t chroma_off, uint32_t w, uint32_t h)
{
	int y = buf[(size_t)(h / 2) * pitch + w / 2];
	const uint8_t *c = buf + chroma_off + (size_t)(h / 4) * pitch + (w / 2 & ~1u);
	int e1 = abs(y - 81), e2 = abs(c[0] - 90), e3 = abs(c[1] - 240);
	int e = e1 > e2 ? e1 : e2;
	return e > e3 ? e : e3;
}

/* 1 when AddSource / AddSourceEx of this name stops the run */
static int stops(struct player *p, const char *name, int ex_type)
{
	int stopped = 0;
	g_stop_armed = 1;
	if (!setjmp(g_stop_jmp)) {
		if (ex_type < 0) {
			sceAvPlayerAddSource(p, name);
		} else {
			struct source_details sd;
			memset(&sd, 0, sizeof sd);
			sd.uri.name = name, sd.uri.length = (uint32_t)strlen(name), sd.type = (uint32_t)ex_type;
			sceAvPlayerAddSourceEx(p, 0, &sd);
		}
	} else {
		stopped = 1;
	}
	g_stop_armed = 0;
	return stopped;
}

/* 6: AddSource, title D's form */
static void check_add_source(void)
{
	uint8_t init[0x230];
	g_nev = 0;
	make_init(init, true);
	struct player *p = NULL;
	expect("InitEx (AddSource)", sceAvPlayerInitEx(init, &p), 0);
	expect("AddSource, no player: INVALID_PARAMS", sceAvPlayerAddSource(NULL, "/app0/avplayer_clip.mp4"),
	       (int)0x806A0001);
	expect("AddSource, no name: INVALID_PARAMS", sceAvPlayerAddSource(p, NULL), (int)0x806A0001);
	expect("AddSource, empty name: OPERATION_FAILED", sceAvPlayerAddSource(p, ""), (int)0x806A0002);
	expect("AddSource, an .m3u8 stops the run", stops(p, "/app0/intro.m3u8", -1), 1);
	expect("AddSource, an .M3U8 stops the run", stops(p, "/app0/INTRO.M3U8", -1), 1);
	expect("AddSource, a URI's .m3u8 before its query stops the run",
	       stops(p, "http://host/live.m3u8?token=1.mp4", -1), 1);
	expect("AddSourceEx, source type 8 stops the run", stops(p, "/app0/avplayer_clip.mp4", 8), 1);
	expect("nothing opened by the stops", g_f == NULL, 1);
	/* the name whole (Export.cpp:89-92 has no limit; before 2026-11-25's fix cut at 4095), and
	 * AddSourceEx's MaxSourceUriLength 65536 (Export.cpp:94-103) */
	static char long_name[70000];
	memset(long_name, 'a', 5000);
	memcpy(long_name, "/app0/", 6);
	memcpy(long_name + 4996, ".mp4", 5);
	g_open_len = 0;
	expect("AddSource, a 5000-character name: not found, OPERATION_FAILED", sceAvPlayerAddSource(p, long_name),
	       (int)0x806A0002);
	expect("the title asked to open all 5000 characters", (long long)g_open_len, 5000);
	struct source_details sd;
	memset(&sd, 0, sizeof sd);
	memset(long_name, 'a', 65537);
	memcpy(long_name, "/app0/", 6);
	sd.uri.name = long_name, sd.uri.length = 65537, sd.type = 1;
	g_open_len = 0;
	expect("AddSourceEx, a 65537-byte URI: INVALID_PARAMS", sceAvPlayerAddSourceEx(p, 0, &sd), (int)0x806A0001);
	expect("nothing opened for it", (long long)g_open_len, 0);
	sd.uri.length = 65536;
	expect("AddSourceEx, a 65536-byte URI: not found, OPERATION_FAILED", sceAvPlayerAddSourceEx(p, 0, &sd),
	       (int)0x806A0002);
	expect("the title asked to open all 65536 bytes", (long long)g_open_len, 65536);
	expect("AddSource of the clip", sceAvPlayerAddSource(p, "/app0/avplayer_clip.mp4"), 0);
	expect("Ready (AddSource)", wait_event(2, 2000), 1);
	expect("opened through the title's callbacks", g_f != NULL, 1);
	expect("2 streams (AddSource)", sceAvPlayerStreamCount(p), 2);
	expect("a second source: OPERATION_FAILED", sceAvPlayerAddSource(p, "/app0/avplayer_clip.mp4"),
	       (int)0x806A0002);
	expect("Close (AddSource)", sceAvPlayerClose(p), 0);
	expect("the file closed (AddSource)", g_f == NULL, 1);
}

/* 7: GetStreamInfo (the non-Ex form) and DisableStream, title F's calls */
static void check_stream_info(void)
{
	uint8_t init[0x230];
	g_nev = 0;
	make_init(init, false);
	struct player *p = NULL;
	expect("InitEx (stream info)", sceAvPlayerInitEx(init, &p), 0);
	uint8_t buf[40];
	expect("GetStreamInfo, no player: INVALID_PARAMS", sceAvPlayerGetStreamInfo(NULL, 0, buf), (int)0x806A0001);
	expect("GetStreamInfo, no record: INVALID_PARAMS", sceAvPlayerGetStreamInfo(p, 0, NULL), (int)0x806A0001);
	expect("GetStreamInfo, no source: OPERATION_FAILED", sceAvPlayerGetStreamInfo(p, 0, buf), (int)0x806A0002);
	expect("DisableStream, no player: INVALID_PARAMS", sceAvPlayerDisableStream(NULL, 0), (int)0x806A0001);
	expect("DisableStream, no source: OPERATION_FAILED", sceAvPlayerDisableStream(p, 0), (int)0x806A0002);
	expect("AddSource (stream info)", sceAvPlayerAddSource(p, "/app0/avplayer_clip.mp4"), 0);
	expect("Ready (stream info)", wait_event(2, 2000), 1);
	int vi = -1, ai = -1;
	for (uint32_t i = 0; i < 2; i++) {
		memset(buf, 0xa5, sizeof buf);
		expect("GetStreamInfo", sceAvPlayerGetStreamInfo(p, i, buf), 0);
		int past = 0, reserved = 0;
		for (int k = 32; k < 40; k++)
			past += buf[k] != 0xa5;
		for (int k = 4; k < 8; k++)
			reserved += buf[k] != 0;
		expect("nothing written past the 32 bytes", past, 0);
		expect("the record written whole (reserved +4 zero)", reserved, 0);
		struct stream_info s;
		memcpy(&s, buf, sizeof s);
		struct stream_ex x;
		memset(&x, 0, sizeof x);
		x.this_size = sizeof x;
		sceAvPlayerGetStreamInfoEx(p, i, &x);
		expect("type as the Ex form's", s.type, x.type);
		expect("duration as the Ex form's", (long long)s.duration, (long long)x.duration);
		expect_true("duration about 1000 ms", s.duration >= 950 && s.duration <= 1100, (long long)s.duration);
		if (s.type == 1) {
			vi = (int)i;
			expect("video width +8", s.d.v.width, 320);
			expect("video height +12 (180 aligned to 16)", s.d.v.height, 192);
			expect("video width as the Ex form's", s.d.v.width, x.d.v.width);
		} else {
			ai = (int)i;
			expect("audio type 2", s.type, 2);
			expect("audio channels +8", s.d.a.ch, 1);
			expect("audio rate +12", s.d.a.rate, 48000);
			expect("audio size +16", s.d.a.size, 0);
		}
	}
	expect_true("a video and an audio stream (GetStreamInfo)", vi >= 0 && ai >= 0, vi * 10 + ai);
	expect("GetStreamInfo, index 2: OPERATION_FAILED", sceAvPlayerGetStreamInfo(p, 2, buf), (int)0x806A0002);
	expect("DisableStream, index 2: OPERATION_FAILED", sceAvPlayerDisableStream(p, 2), (int)0x806A0002);
	/* both disabled: Start has nothing to decode (Source.cpp:293) */
	expect("enable video", sceAvPlayerEnableStream(p, (uint32_t)vi), 0);
	expect("enable audio", sceAvPlayerEnableStream(p, (uint32_t)ai), 0);
	expect("disable video", sceAvPlayerDisableStream(p, (uint32_t)vi), 0);
	expect("disable audio", sceAvPlayerDisableStream(p, (uint32_t)ai), 0);
	expect("Start with both disabled: OPERATION_FAILED", sceAvPlayerStart(p), (int)0x806A0002);
	expect("Close (stream info)", sceAvPlayerClose(p), 0);

	/* the audio disabled: the video plays, no audio */
	g_nev = 0;
	struct player *q = NULL;
	expect("InitEx (audio disabled)", sceAvPlayerInitEx(init, &q), 0);
	expect("AddSource (audio disabled)", sceAvPlayerAddSource(q, "/app0/avplayer_clip.mp4"), 0);
	expect("Ready (audio disabled)", wait_event(2, 2000), 1);
	expect("disable a stream not enabled: OK", sceAvPlayerDisableStream(q, (uint32_t)ai), 0);
	expect("enable video", sceAvPlayerEnableStream(q, (uint32_t)vi), 0);
	expect("enable audio", sceAvPlayerEnableStream(q, (uint32_t)ai), 0);
	expect("disable audio", sceAvPlayerDisableStream(q, (uint32_t)ai), 0);
	expect("Start (audio disabled)", sceAvPlayerStart(q), 0);
	expect("DisableStream after Start: OPERATION_FAILED", sceAvPlayerDisableStream(q, (uint32_t)vi), (int)0x806A0002);
	int frames = 0, chunks = 0;
	for (int t = 0; t < 3000 && sceAvPlayerIsActive(q); t++) {
		struct frame_ex f;
		struct frame_info a;
		frames += sceAvPlayerGetVideoDataEx(q, &f) != 0;
		chunks += sceAvPlayerGetAudioData(q, &a) != 0;
		usleep(1000);
	}
	printf("[avplayer] audio disabled: %d frames, %d audio chunks\n", frames, chunks);
	expect_true("video frames with the audio disabled", frames >= 28, frames);
	expect("no audio with the audio disabled", chunks, 0);
	expect("Close (audio disabled)", sceAvPlayerClose(q), 0);
}

/* polls for ms milliseconds as a title does (a video frame every ~1 ms, the audio as it comes),
 * keeping the frames' timestamps; a mark written into each frame handed out must stay in the last
 * two until the next call (behaviour.md 10) */
static int g_marks_lost;
static int collect(struct player *p, int ms, uint64_t *ts, int max, int until_inactive)
{
	int n = 0;
	uint8_t *kept[2] = { NULL, NULL };
	for (int t = 0; t < ms; t++) {
		if (until_inactive && !sceAvPlayerIsActive(p))
			break;
		for (int k = 0; k < 2; k++)
			if (kept[k] && kept[k][0] != 0xEE)
				g_marks_lost++, kept[k] = NULL;
		struct frame_ex f;
		if (sceAvPlayerGetVideoDataEx(p, &f)) {
			if (n < max)
				ts[n] = f.ts;
			n++;
			f.data[0] = 0xEE;
			kept[1] = kept[0], kept[0] = f.data;
		}
		struct frame_info a;
		while (sceAvPlayerGetAudioData(p, &a))
			;
		usleep(1000);
	}
	return n;
}

/* the frames of each pass (a pass ends where the timestamps fall); returns the number of passes */
static int passes(const uint64_t *ts, int n, int *count, uint64_t *first, int max)
{
	int np = 0;
	for (int i = 0; i < n; i++) {
		if (!i || ts[i] < ts[i - 1]) {
			if (np == max)
				break;
			first[np] = ts[i], count[np++] = 0;
		}
		count[np - 1]++;
	}
	return np;
}

static struct player *ready_player(uint8_t init[0x230])
{
	struct player *p = NULL;
	reset_events();
	if (sceAvPlayerInitEx(init, &p) || add_clip(p) || !wait_event(2, 2000))
		return NULL;
	sceAvPlayerEnableStream(p, 0);
	sceAvPlayerEnableStream(p, 1);
	return p;
}

/* 8: playback control */
static void check_play(void)
{
	static uint64_t ts[512];
	uint8_t init[0x230];
	make_init(init, false);

	/* Pause holds the picture, Resume continues from the held frame */
	struct player *p = ready_player(init);
	expect_true("a player (pause)", p != NULL, 0);
	expect("Start (pause)", sceAvPlayerStart(p), 0);
	expect("Play (pause)", wait_event(3, 2000), 1);
	int n1 = collect(p, 300, ts, 512, 1);
	uint64_t held = n1 ? ts[n1 - 1] : 0;
	expect("Pause", sceAvPlayerPause(p), 0);
	expect("the Pause event", wait_event(4, 2000), 1);
	expect("no frame while paused", collect(p, 300, ts, 512, 0), 0);
	expect("Resume", sceAvPlayerResume(p), 0);
	expect_true("Play again after Resume", wait_count(3, 0, 2, 2000) >= 2, 0);
	int n2 = collect(p, 2000, ts, 512, 1);
	printf("[avplayer] pause: %d frames, held at %" PRIu64 " ms, then %d from %" PRIu64 " ms\n", n1, held, n2,
	       n2 ? ts[0] : 0);
	expect_true("Resume continues from the held frame (the pause's length not skipped)",
		    n1 && n2 && ts[0] > held && ts[0] <= held + 70, n2 ? (long long)ts[0] : -1);
	expect_true("Pause and Resume lose no frame (28..31 in all)", n1 + n2 >= 28 && n1 + n2 <= 31, n1 + n2);
	expect("Close (pause)", sceAvPlayerClose(p), 0);

	/* JumpToTime while playing */
	p = ready_player(init);
	expect("Start (jump)", sceAvPlayerStart(p), 0);
	collect(p, 200, ts, 512, 1);
	expect("JumpToTime 600 while playing", sceAvPlayerJumpToTime(p, 600), 0);
	expect_true("JUMP_COMPLETE", wait_count(0x20, (int32_t)0x806A00A3, 1, 2000) >= 1, 0);
	int n = collect(p, 1500, ts, 512, 1);
	printf("[avplayer] jump: %d frames from %" PRIu64 " ms\n", n, n ? ts[0] : 0);
	expect_true("the first frame after the jump at 600..699 ms", n && ts[0] >= 600 && ts[0] < 700,
		    n ? (long long)ts[0] : -1);
	expect_true("the frames from 600 ms to the end (11..13)", n >= 11 && n <= 13, n);
	expect("Close (jump)", sceAvPlayerClose(p), 0);

	/* looping from the start */
	int count[8];
	uint64_t first[8];
	p = ready_player(init);
	expect("SetLooping", sceAvPlayerSetLooping(p, 1), 0);
	expect("Start (looping)", sceAvPlayerStart(p), 0);
	n = collect(p, 2600, ts, 512, 1);
	int np = passes(ts, n < 512 ? n : 512, count, first, 8);
	printf("[avplayer] looping: %d frames, %d passes, the second %d frames from %" PRIu64 " ms\n", n, np,
	       np > 1 ? count[1] : 0, np > 1 ? first[1] : 0);
	expect_true("LOOPING_BACK", wait_count(0x20, (int32_t)0x806A00A1, 1, 100) >= 1, 0);
	expect_true("a whole second pass (28..31 frames from 0 ms)",
		    np > 2 && count[1] >= 28 && count[1] <= 31 && first[1] < 34, np > 1 ? count[1] : -1);
	expect("still active while looping", sceAvPlayerIsActive(p), 1);
	expect("Close (looping)", sceAvPlayerClose(p), 0);

	/* looping after a JumpToTime given before Start, then a Start after Stop begins at 0 */
	p = ready_player(init);
	expect("JumpToTime 500 before Start", sceAvPlayerJumpToTime(p, 500), 0);
	sceAvPlayerSetLooping(p, 1);
	expect("Start (looping after a jump)", sceAvPlayerStart(p), 0);
	n = collect(p, 2200, ts, 512, 1);
	np = passes(ts, n < 512 ? n : 512, count, first, 8);
	printf("[avplayer] looping after a jump: first pass %d frames from %" PRIu64 " ms, the second %d from %" PRIu64
	       " ms\n", np ? count[0] : 0, np ? first[0] : 0, np > 1 ? count[1] : 0, np > 1 ? first[1] : 0);
	expect_true("the first pass from the jump (500..533 ms)", np && first[0] >= 500 && first[0] < 534,
		    np ? (long long)first[0] : -1);
	expect_true("a whole second pass after it (28..31 frames from 0 ms)",
		    np > 2 && count[1] >= 28 && count[1] <= 31 && first[1] < 34, np > 1 ? count[1] : -1);
	expect("Stop (looping after a jump)", sceAvPlayerStop(p), 0);
	sceAvPlayerSetLooping(p, 0);
	expect("Start after Stop", sceAvPlayerStart(p), 0);
	n = collect(p, 300, ts, 512, 1);
	expect_true("a Start after Stop begins at 0 (the jump used by one Start only)", n && ts[0] < 34,
		    n ? (long long)ts[0] : -1);
	expect("Close (start after stop)", sceAvPlayerClose(p), 0);

	/* auto start */
	uint8_t auto_init[0x230];
	make_init(auto_init, false);
	auto_init[0x74] = 1;
	reset_events();
	expect("InitEx (auto start)", sceAvPlayerInitEx(auto_init, &p), 0);
	expect("AddSourceEx (auto start)", add_clip(p), 0);
	expect("Play without a Start", wait_event(3, 2000), 1);
	n = collect(p, 2000, ts, 512, 1);
	expect("no Ready with auto start", wait_count(2, 0, 1, 0), 0);
	expect_true("auto start plays the clip (28..31 frames)", n >= 28 && n <= 31, n);
	expect("Close (auto start)", sceAvPlayerClose(p), 0);

	/* Close from inside the event callback */
	int live = __atomic_load_n(&g_live, __ATOMIC_SEQ_CST);
	p = ready_player(init);
	g_close_me = p;
	expect("Start (close in the callback)", sceAvPlayerStart(p), 0);
	int closed = 0;
	for (int t = 0; t < 2000 && !(closed = __atomic_load_n(&g_closed_in_cb, __ATOMIC_SEQ_CST)); t++)
		usleep(1000);
	usleep(200000);
	expect("Close from inside the callback", closed, 1);
	expect("its answer OK", g_close_rc, 0);
	expect("every buffer freed by it", __atomic_load_n(&g_live, __ATOMIC_SEQ_CST), live);
	expect("no event after it", g_events_after_close, 0);
	g_closed_in_cb = 0;

	printf("[avplayer] marks lost from the last two frames handed out: %d\n", g_marks_lost);
	expect("the last two frames handed out never rewritten", g_marks_lost, 0);
}

/* 9: Init and SetTrickSpeed. Each group's object is its own, so a group read at a wrong offset shows */
static int g_mem_obj, g_file_obj, g_ev_obj, g_wrong_obj;
static void *i_alloc(void *o, uint32_t al, uint32_t n) { g_wrong_obj += o != &g_mem_obj; return alloc_cb(o, al, n); }
static void i_free(void *o, void *p) { g_wrong_obj += o != &g_mem_obj; free_cb(o, p); }
static void *i_tex(void *o, uint32_t al, uint32_t n) { g_wrong_obj += o != &g_mem_obj; return tex_cb(o, al, n); }
static int32_t i_open(void *o, const char *path) { g_wrong_obj += o != &g_file_obj; return f_open(o, path); }
static int32_t i_close(void *o) { g_wrong_obj += o != &g_file_obj; return f_close(o); }
static int32_t i_read(void *o, uint8_t *b, uint64_t pos, uint32_t n) { g_wrong_obj += o != &g_file_obj; return f_read(o, b, pos, n); }
static uint64_t i_size(void *o) { g_wrong_obj += o != &g_file_obj; return f_size(o); }
static void i_event(void *o, int32_t id, int32_t src, void *data) { g_wrong_obj += o != &g_ev_obj; event_cb(o, id, src, data); }

/* the 0x78-byte block, and past its end a pointer to another language */
static void make_init_old(uint8_t b[0x80], const char *lang, int auto_start)
{
	static const char past[] = "eng";
	const char *beyond = past;
	void *mem[5] = { &g_mem_obj, (void *)i_alloc, (void *)i_free, (void *)i_tex, (void *)i_free };
	void *files[5] = { &g_file_obj, (void *)i_open, (void *)i_close, (void *)i_read, (void *)i_size };
	void *ev[2] = { &g_ev_obj, (void *)i_event };
	uint32_t prio = 705;    /* the title's base priority and buffer count */
	int32_t bufs = 6;
	memset(b, 0, 0x80);
	memcpy(b, mem, sizeof mem);
	memcpy(b + 0x28, files, sizeof files);
	memcpy(b + 0x50, ev, sizeof ev);
	memcpy(b + 0x64, &prio, 4);
	memcpy(b + 0x68, &bufs, 4);
	b[0x6C] = (uint8_t)auto_start;
	memcpy(b + 0x70, &lang, sizeof lang);
	memcpy(b + 0x78, &beyond, sizeof beyond);
}

static int speed_stops(struct player *p, int32_t speed)
{
	int stopped = 0;
	g_stop_armed = 1;
	if (!setjmp(g_stop_jmp))
		sceAvPlayerSetTrickSpeed(p, speed);
	else
		stopped = 1;
	g_stop_armed = 0;
	return stopped;
}

static void check_init(void)
{
	static uint64_t ts[512];
	uint8_t b[0x80];
	int live = __atomic_load_n(&g_live, __ATOMIC_SEQ_CST);

	expect("Init, no block: NULL", sceAvPlayerInit(NULL) == NULL, 1);
	make_init_old(b, NULL, 0);
	memset(b + 0x18, 0, 8);
	int stopped = 0;
	g_stop_armed = 1;
	if (!setjmp(g_stop_jmp))
		sceAvPlayerInit(b);
	else
		stopped = 1;
	g_stop_armed = 0;
	expect("Init without allocate_texture stops the run", stopped, 1);

	/* auto start with a language */
	reset_events();
	make_init_old(b, "fra", 1);
	int tex = g_textures;
	struct player *p = sceAvPlayerInit(b);
	expect("Init gives a player", p != NULL, 1);
	if (!p)
		return;
	expect("AddSource (Init)", sceAvPlayerAddSource(p, "/app0/avplayer_clip2.mp4"), 0);
	expect("auto start at +0x6C: Play", wait_event(3, 2000), 1);
	expect("no Ready with auto start", wait_event(2, 1), 0);
	expect("the 6 buffers of +0x68", g_textures - tex, 6);
	struct frame_info a;
	int got = 0;
	for (int t = 0; t < 2000 && !(got = sceAvPlayerGetAudioData(p, &a)); t++)
		usleep(1000);
	expect("an audio chunk (Init)", got, 1);
	expect("the language of +0x70 picks the French audio", got && !memcmp(a.a.l, "fra", 4), 1);
	expect("Close (Init)", sceAvPlayerClose(p), 0);

	/* the title's own block: no language, no auto start; then the normal speed */
	reset_events();
	make_init_old(b, NULL, 0);
	p = sceAvPlayerInit(b);
	expect("Init (no auto start)", p != NULL, 1);
	if (!p)
		return;
	expect("SetTrickSpeed, no player: INVALID_PARAMS", sceAvPlayerSetTrickSpeed(NULL, 100), (int)0x806A0001);
	expect("AddSource (no auto start)", sceAvPlayerAddSource(p, "/app0/avplayer_clip.mp4"), 0);
	expect("Ready (no auto start)", wait_event(2, 2000), 1);
	expect("no Play before Start", wait_event(3, 1), 0);
	sceAvPlayerEnableStream(p, 0);
	sceAvPlayerEnableStream(p, 1);
	expect("Start (Init)", sceAvPlayerStart(p), 0);
	int n = collect(p, 200, ts, 512, 1);
	expect("SetTrickSpeed 100: OK", sceAvPlayerSetTrickSpeed(p, 100), 0);
	static const int32_t speeds[] = { 400, 800, 1600, 3200, -800, -1600, -3200 };   /* the title's table */
	for (size_t i = 0; i < sizeof speeds / sizeof speeds[0]; i++)
		expect("SetTrickSpeed, a speed other than 100 stops the run", speed_stops(p, speeds[i]), 1);
	n += collect(p, 2000, ts, 512, 1);
	expect_true("the clip plays on at the normal speed (28..31 frames)", n >= 28 && n <= 31, n);
	expect("Close (no auto start)", sceAvPlayerClose(p), 0);
	expect("each callback given its own object", g_wrong_obj, 0);
	expect("every buffer freed (Init)", __atomic_load_n(&g_live, __ATOMIC_SEQ_CST), live);
}

int main(int argc, char **argv)
{
	snprintf(g_dir, sizeof g_dir, "%s", argc > 1 ? argv[1] : ".");
	if (argc > 2 && !strcmp(argv[2], "addsource")) {
		check_add_source();
		printf("[avplayer] addsource: %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	if (argc > 2 && !strcmp(argv[2], "play")) {
		check_play();
		printf("[avplayer] play: %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	if (argc > 2 && !strcmp(argv[2], "streaminfo")) {
		check_stream_info();
		printf("[avplayer] streaminfo: %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	if (argc > 2 && !strcmp(argv[2], "init")) {
		check_init();
		printf("[avplayer] init: %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	expect("SetLogCallback", sceAvPlayerSetLogCallback(NULL, NULL), 0);
	uint8_t init[0x230];
	make_init(init, false);
	struct player *p = NULL;
	expect("InitEx", sceAvPlayerInitEx(init, &p), 0);
	expect("bandwidth before a source", sceAvPlayerSetAvailableBandwidth(p, 1, 1, 1), 0);
	expect("AddSourceEx", add_clip(p), 0);
	expect("Ready", wait_event(2, 2000), 1);
	expect("bandwidth after a source", sceAvPlayerSetAvailableBandwidth(p, 1, 1, 1), (int)0x806A0002);
	expect("2 streams", sceAvPlayerStreamCount(p), 2);
	int vi = -1, ai = -1;
	for (uint32_t i = 0; i < 2; i++) {
		struct stream_ex s;
		memset(&s, 0, sizeof s);
		s.this_size = sizeof s;
		expect("GetStreamInfoEx", sceAvPlayerGetStreamInfoEx(p, i, &s), 0);
		expect("this_size kept", (long long)s.this_size, sizeof s);
		if (s.type == 1) {
			vi = (int)i;
			expect("video width", s.d.v.width, 320);
			expect("video height (180 aligned to 16)", s.d.v.height, 192);
			expect("video pitch (aligned to 256)", s.d.v.pitch, 512);
			expect("video crop bottom", s.d.v.cb, 12);
			expect_true("video ~30 fps", s.d.v.frame_rate > 29.9 && s.d.v.frame_rate < 30.1, (long long)s.d.v.frame_rate);
		} else {
			ai = (int)i;
			expect("audio type 2", s.type, 2);
			expect("audio channels", s.d.a.ch, 1);
			expect("audio rate", s.d.a.rate, 48000);
		}
	}
	expect_true("a video and an audio stream", vi >= 0 && ai >= 0, vi * 10 + ai);
	expect("enable video", sceAvPlayerEnableStream(p, (uint32_t)vi), 0);
	expect("enable audio", sceAvPlayerEnableStream(p, (uint32_t)ai), 0);
	expect("Start", sceAvPlayerStart(p), 0);
	expect("Play", wait_event(3, 2000), 1);
	int frames = 0, worst = 0, rising = 1, ctl_err = 0;
	uint64_t last_ts = 0, samples = 0;
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (int t = 0; t < 4000 && sceAvPlayerIsActive(p); t++) {
		struct frame_ex f;
		if (sceAvPlayerGetVideoDataEx(p, &f)) {
			uint32_t w = 320, h = 180, pitch = f.d.v.pitch;
			int e = red_error(f.data, pitch, (size_t)pitch * f.d.v.height, w, h);
			if (e > worst)
				worst = e;
			if (!frames)
				ctl_err = red_error(f.data, pitch, (size_t)w * h, w, h);   /* control */
			if (frames && f.ts <= last_ts)
				rising = 0;
			last_ts = f.ts;
			frames++;
		}
		/* audio at the pace a sound device takes it: a chunk only when the samples before it have
		 * been played on the wall clock (a title pulls as AudioOut drains; taking it all at once
		 * would run the audio-driven clock ahead and drop the video, as AnyPS5's sync does) */
		struct frame_info a;
		while (samples * 1000 / 48000 <= ms_since(t0) && sceAvPlayerGetAudioData(p, &a))
			samples += a.a.size / 2 / (a.a.ch ? a.a.ch : 1);
		usleep(1000);
	}
	printf("[avplayer] %d frames, last at %" PRIu64 " ms, %" PRIu64 " samples; largest difference from red %d\n",
	       frames, last_ts, samples, worst);
	expect_true("at least 28 of 30 frames", frames >= 28 && frames <= 31, frames);
	expect("timestamps rising", rising, 1);
	expect_true("every frame red within TOL", worst <= TOL, worst);
	expect_true("at least 0.9 s of audio", samples >= 43200, (long long)samples);
	expect("Stop at the end of the file", wait_event(1, 2000), 1);
	expect("not active at the end", sceAvPlayerIsActive(p), 0);
	/* how many buffers the player takes is its own choice (behaviour.md 10, 14): at least the title's
	 * count, and every one freed at Close (the check below) */
	expect_true("texture buffers asked for: at least the title's 4, at most 4 (the player takes the title's "
		    "count, 3 at least)", g_textures >= 4 && g_textures <= 4, g_textures);
	expect("Close", sceAvPlayerClose(p), 0);
	expect("every buffer freed", g_live, 0);
	g_checks++;
	if (ctl_err <= TOL) {
		printf("[bad] control: the chroma at an unaligned offset passed the red check (%d)\n", ctl_err);
		g_bad++;
	} else {
		printf("[avplayer] control (must fail): the chroma at width * height is off by %d: seen\n", ctl_err);
	}

	/* 3: the title's file callbacks */
	g_nev = 0;
	make_init(init, true);
	struct player *q = NULL;
	expect("InitEx with file callbacks", sceAvPlayerInitEx(init, &q), 0);
	expect("AddSourceEx through the callbacks", add_clip(q), 0);
	expect("Ready (callbacks)", wait_event(2, 2000), 1);
	expect("2 streams (callbacks)", sceAvPlayerStreamCount(q), 2);
	expect("Close (callbacks)", sceAvPlayerClose(q), 0);
	expect("the file closed", g_f == NULL, 1);

	/* 5 (C5): ChangeStream on a clip with two audio streams: before Start it switches; while
	 * playing it stops the run (before C5: refused with OPERATION_FAILED, an unsourced code) */
	g_nev = 0;
	make_init(init, false);
	struct player *r = NULL;
	expect("InitEx (two audio streams)", sceAvPlayerInitEx(init, &r), 0);
	expect("AddSourceEx avplayer_clip2.mp4", add_named(r, "/app0/avplayer_clip2.mp4"), 0);
	expect("Ready (two audio streams)", wait_event(2, 2000), 1);
	expect("3 streams", sceAvPlayerStreamCount(r), 3);
	int v2 = -1, a1 = -1, a2 = -1;
	for (uint32_t i = 0; i < 3; i++) {
		struct stream_ex s;
		memset(&s, 0, sizeof s);
		s.this_size = sizeof s;
		sceAvPlayerGetStreamInfoEx(r, i, &s);
		if (s.type == 1)
			v2 = (int)i;
		else if (a1 < 0)
			a1 = (int)i;
		else
			a2 = (int)i;
	}
	expect_true("a video and two audio streams", v2 >= 0 && a1 >= 0 && a2 >= 0, a2);
	expect("enable video", sceAvPlayerEnableStream(r, (uint32_t)v2), 0);
	expect("enable the first audio", sceAvPlayerEnableStream(r, (uint32_t)a1), 0);
	expect("change audio 1 -> 2 before Start", sceAvPlayerChangeStream(r, (uint32_t)a1, (uint32_t)a2), 0);
	expect("from a stream not playing: OPERATION_FAILED",
	       sceAvPlayerChangeStream(r, (uint32_t)a1, (uint32_t)a2), (int)0x806A0002);
	expect("audio to video: OPERATION_FAILED", sceAvPlayerChangeStream(r, (uint32_t)a2, (uint32_t)v2),
	       (int)0x806A0002);
	expect("Start (two audio streams)", sceAvPlayerStart(r), 0);
	expect("change to the same stream while playing: 0",
	       sceAvPlayerChangeStream(r, (uint32_t)a2, (uint32_t)a2), 0);
	int stopped = 0;
	g_stop_armed = 1;
	if (!setjmp(g_stop_jmp))
		sceAvPlayerChangeStream(r, (uint32_t)a2, (uint32_t)a1);
	else
		stopped = 1;
	g_stop_armed = 0;
	expect("change audio 2 -> 1 while playing stops the run", stopped, 1);
	expect("Close (two audio streams)", sceAvPlayerClose(r), 0);

	check_add_source();
	check_stream_info();
	check_play();
	check_init();

	printf("[avplayer] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
