// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/pad.c against research/clean-room/pad.md: the record's
 * byte layout after widening, the error codes and their order, the ports and their handles, and the
 * mouse and keyboard stubs' checks. Runs with no gamepad (the build container has no /dev/input): the SDK pad opens and
 * every read says connected = false. Run by `make -C system check`. Exit 0 = every expectation
 * held and the control failed as it must.
 *
 * The --pad-control part (libs/pad_control.c, sdk/PROPOSAL-scripted-input.md step 1): the channel on
 * its real socket, a fake title loop reading records with scePadRead. Its controls are builds of the
 * library with PAD_CONTROL_MUTATION 1 (the hook disabled), 2 (the idle timeout disabled), 3 ("until
 * read" cut to time only), 4 (one cleanup pass), 5 (note()'s [pad] sticks lines disabled) and 6
 * (the device's dead zone in the controller information); `make check` requires each to fail its
 * own checks. The --pad-script part (the same library, a file's lines, `wait`): controls 7 (every
 * wait met at once) and 8 (a failed line does not stop the script). A title run's channel refuses
 * `home` (the PS button is the system's; only the launcher's host takes it): control 10 (`home` taken
 * in a title run) must fail the "pc home" checks. Controls 11 to 34 (libs/pad.c's list) each break one
 * rule of the ports, the reads, the other calls, the SDK pad's life or the log, and must fail the check
 * that names it. The library's calls into the SDK pad are counted on the way (the linker's --wrap,
 * system/Makefile).
 */
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <ariel/pad.h>

#include "frame_ring.h"
#include "process.h"
#include "pad_control.h"
#include "pad_ps5.h"

struct ariel_process g_ariel;
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }
uint64_t ariel_process_start_us(void) { return 1000000; }      /* a fixed start for the test */
uint64_t sceKernelGetProcessTime(void) { return 777; }          /* mouse.c stamps its open record */

/* the library's SDK pad calls: counted, then passed on; `stamp`, when set, becomes the time of every
 * record the device gives; `waiting`, when set, is a device with that many records not read yet, their
 * left stick x 1, 2, 3 ... `reported` (the newest), in place of the real one's */
static struct {
	unsigned opens, closes, state_reads, queue_reads;
	unsigned waiting, reported;
	const struct ariel_pad *opened, *read;  /* the last one opened, the last one read */
	uint64_t stamp;
} g_sdk;
struct ariel_pad *__real_ariel_pad_open(int);
void __real_ariel_pad_close(struct ariel_pad *);
int __real_ariel_pad_read_state(struct ariel_pad *, struct ariel_pad_data *);
int __real_ariel_pad_read(struct ariel_pad *, struct ariel_pad_data *, int);
struct ariel_pad *__wrap_ariel_pad_open(int);
void __wrap_ariel_pad_close(struct ariel_pad *);
int __wrap_ariel_pad_read_state(struct ariel_pad *, struct ariel_pad_data *);
int __wrap_ariel_pad_read(struct ariel_pad *, struct ariel_pad_data *, int);

struct ariel_pad *__wrap_ariel_pad_open(int index)
{
	struct ariel_pad *p = __real_ariel_pad_open(index);
	g_sdk.opens++;
	g_sdk.opened = p;
	return p;
}

void __wrap_ariel_pad_close(struct ariel_pad *p)
{
	g_sdk.closes++;
	__real_ariel_pad_close(p);
}

int __wrap_ariel_pad_read_state(struct ariel_pad *p, struct ariel_pad_data *d)
{
	int ret = __real_ariel_pad_read_state(p, d);
	g_sdk.state_reads++;
	g_sdk.read = p;
	if (g_sdk.reported)
		d->left_x = (uint8_t)g_sdk.reported;
	if (g_sdk.stamp)
		d->timestamp = g_sdk.stamp;
	return ret;
}

int __wrap_ariel_pad_read(struct ariel_pad *p, struct ariel_pad_data *d, int num)
{
	int n = __real_ariel_pad_read(p, d, num);
	if (g_sdk.reported) {
		const struct ariel_pad_data base = d[0];
		for (n = 0; n < num && (g_sdk.waiting || !n); n++) {
			d[n] = base;
			d[n].left_x = (uint8_t)(g_sdk.reported - (g_sdk.waiting ? g_sdk.waiting-- - 1 : 0));
		}
	}
	g_sdk.queue_reads++;
	g_sdk.read = p;
	for (int i = 0; g_sdk.stamp && i < n; i++)
		d[i].timestamp = g_sdk.stamp;
	return n;
}

int sceMouseInit(void);
int sceMouseOpen(int, int32_t, int32_t, const uint8_t *);
int sceMouseClose(int32_t);
int sceMouseRead(int32_t, void *, int32_t);
int sceKeyboardInit(void);
int sceKeyboardOpen(int, int32_t, int32_t, const void *);
int sceKeyboardClose(int32_t);
int sceKeyboardRead(int32_t, void *, int32_t);

int scePadInit(void);
int scePadOpen(int, int, int, const void *);
int scePadClose(int);
int scePadGetHandle(int, int, int);
int scePadReadState(int, struct ps5_pad_data *);
int scePadRead(int, struct ps5_pad_data *, int);
int scePadGetControllerInformation(int, void *);
int scePadSetMotionSensorState(int, bool);
int scePadSetTiltCorrectionState(int, bool);
int scePadSetAngularVelocityDeadbandState(int, bool);
int scePadResetOrientation(int);
int scePadSetAngularVelocityBiasCorrectionState(int, bool);
int scePadSetLightBar(int, const uint8_t *);
int scePadResetLightBar(int);
int scePadSetVibration(int, const uint8_t *);
int scePadSetVibrationMode(int, int);
int scePadSetTriggerEffect(int, const uint8_t *);
int scePadGetTriggerEffectState(int, int32_t *);
int scePadIsRemoteController(int, bool *);
int scePadDeviceClassGetExtendedInformation(int, struct ps5_pad_device_class_ext_info *);
int scePadDeviceClassParseData(int, const struct ps5_pad_data *, struct ps5_pad_device_class_data *);

#define E_ARG       ((int)0x80920001u)
#define E_HANDLE    ((int)0x80920003u)
#define E_OPENED    ((int)0x80920004u)
#define E_INIT      ((int)0x80920005u)
#define E_NO_HANDLE ((int)0x80920008u)
#define E_USER      ((int)0x809b0001u)
#define E_INDEX     ((int)0x809b0003u)
#define E_UNKNOWN   ((int)0x809b0081u)
#define USER        0x10000000

/* the standard port's handle, as the last group that opened it was given it (the api group first) */
static int g_title_h;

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

/* raw reads at the spec's offsets: the layout is checked through bytes, not the struct */
static uint32_t u32(const void *p, size_t o) { uint32_t v; memcpy(&v, (const uint8_t *)p + o, 4); return v; }
static uint64_t u64(const void *p, size_t o) { uint64_t v; memcpy(&v, (const uint8_t *)p + o, 8); return v; }
static float f32(const void *p, size_t o) { float v; memcpy(&v, (const uint8_t *)p + o, 4); return v; }
static uint8_t u8(const void *p, size_t o) { return ((const uint8_t *)p)[o]; }

static void check_widen(const struct ps5_pad_data *d, const char *tag, uint64_t want_ts)
{
	char w[96];
#define X(name, got, want) (snprintf(w, sizeof(w), "%s: %s", tag, name), expect(w, got, want))
	X("buttons @0", u32(d, 0), ARIEL_PAD_BUTTON_CROSS | ARIEL_PAD_BUTTON_L2);
	X("left x @4", u8(d, 4), 10);
	X("left y @5", u8(d, 5), 20);
	X("right x @6", u8(d, 6), 30);
	X("right y @7", u8(d, 7), 40);
	X("l2 @8", u8(d, 8), 200);
	X("r2 @9", u8(d, 9), 0);
	X("orientation w @24 is 1", f32(d, 24) == 1.0f, 1);
	X("orientation x @12 is 0", f32(d, 12) == 0.0f, 1);
	X("acceleration y @32 is 1 g", f32(d, 32) == 1.0f, 1);
	X("angular velocity z @48 is 0", f32(d, 48) == 0.0f, 1);
	X("touch_num @52", u8(d, 52), 0);
	X("connected @76", u8(d, 76), 1);
	X("timestamp @80 (process time)", (long long)u64(d, 80), (long long)want_ts);
	X("connected_count @104", u8(d, 104), 3);
	X("unique data len @107", u8(d, 107), 0);
#undef X
}

/* ---- --pad-control: a fake title loop and the channel's client ---- */
static uint64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

static void sleep_ms(unsigned ms)
{
	struct timespec t = { ms / 1000u, (long)(ms % 1000u) * 1000000L };
	while (nanosleep(&t, &t) && errno == EINTR)
		;
}

#define RD_MAX 8192
struct rd_rec {
	unsigned index;         /* note()'s count: the title's record number */
	uint64_t at_ms;         /* when the fake title read it */
	uint32_t buttons;
	uint8_t lx, ly, rx, ry, l2, r2, connected, count;
};
static struct {
	pthread_mutex_t m;
	bool run, quit;
	int h;
	unsigned reads;
	struct rd_rec rec[RD_MAX];
	unsigned n;
} g_rd = { .m = PTHREAD_MUTEX_INITIALIZER };

/* a title's loop: scePadRead every 16 ms while run is set */
static void *reader(void *arg)
{
	(void)arg;
	for (;;) {
		pthread_mutex_lock(&g_rd.m);
		bool quit = g_rd.quit, run = g_rd.run;
		pthread_mutex_unlock(&g_rd.m);
		if (quit)
			return NULL;
		if (run) {
			struct ps5_pad_data b[8];
			int r = scePadRead(g_rd.h, b, 8);
			uint64_t t = now_ms();
			pthread_mutex_lock(&g_rd.m);
			for (int i = 0; i < r && g_rd.n < RD_MAX; i++) {
				struct rd_rec *x = &g_rd.rec[g_rd.n++];
				x->index = ++g_rd.reads;
				x->at_ms = t;
				x->buttons = b[i].buttons;
				x->lx = b[i].left_x, x->ly = b[i].left_y, x->rx = b[i].right_x, x->ry = b[i].right_y;
				x->l2 = b[i].l2, x->r2 = b[i].r2;
				x->connected = b[i].connected, x->count = b[i].connected_count;
			}
			pthread_mutex_unlock(&g_rd.m);
		}
		sleep_ms(16);
	}
}

static void reader_run(bool on)
{
	pthread_mutex_lock(&g_rd.m);
	g_rd.run = on;
	pthread_mutex_unlock(&g_rd.m);
	if (!on)
		sleep_ms(40);   /* a read in progress ends */
}

/* the first record read at or after from_ms with all of bits down */
static bool rd_first_down(uint64_t from_ms, uint32_t bits, struct rd_rec *out)
{
	bool found = false;
	pthread_mutex_lock(&g_rd.m);
	for (unsigned i = 0; i < g_rd.n && !found; i++)
		if (g_rd.rec[i].at_ms >= from_ms && (g_rd.rec[i].buttons & bits) == bits) {
			*out = g_rd.rec[i];
			found = true;
		}
	pthread_mutex_unlock(&g_rd.m);
	return found;
}

static bool rd_last(struct rd_rec *out)
{
	pthread_mutex_lock(&g_rd.m);
	bool any = g_rd.n > 0;
	if (any)
		*out = g_rd.rec[g_rd.n - 1];
	pthread_mutex_unlock(&g_rd.m);
	return any;
}

static char g_sock[100];       /* fits sun_path (108) */
static int g_end_called;

static void stub_status(char *out, size_t n, char *last, size_t last_n)
{
	snprintf(out, n, "t=1.0 flips=7 buffers=9 opens=2 lit=-");
	snprintf(last, last_n, "/app0/some file");
}

static void stub_end(void)
{
	__atomic_store_n(&g_end_called, 1, __ATOMIC_RELAXED);
}

/* `frame` (step 2): the stub stands for libs/videoout.c's request. Mode 0: written at once (two
 * files in the channel's directory, so the cleanup must remove them); mode 1: never sampled (the
 * channel's bound). A request while one is pending is refused naming it, as videoout.c does */
static int g_frame_mode;
static unsigned g_frame_n, g_frame_pending;
static char g_frame_dir[128];
static int stub_frame_ask(const char *dir, unsigned *n, char *out, size_t out_n)
{
	if (g_frame_pending) {
		snprintf(out, out_n, "frame-%u still pending (no flip sampled since it was asked)", g_frame_pending);
		return -1;
	}
	*n = ++g_frame_n;
	snprintf(g_frame_dir, sizeof g_frame_dir, "%s", dir);
	if (g_frame_mode == 1) {
		g_frame_pending = *n;
		return 0;
	}
	for (int k = 0; k < 2; k++) {
		char p[256];
		snprintf(p, sizeof p, "%s/frame-%u.%s", dir, *n, k ? "txt" : "bin");
		FILE *f = fopen(p, "w");
		if (f)
			fclose(f);
	}
	return 0;
}

static int stub_frame_poll(unsigned n, char *out, size_t out_n)
{
	if (n == g_frame_pending)
		return 0;
	snprintf(out, out_n, "%s/frame-%u.bin 200 130 tiled 256 0x8000000022000000 262144 7 copy_ms=0.500", g_frame_dir, n);
	return 1;
}

#define PC_FRAME_MS 300u        /* the test's `frame` bound (the run's is 5 s) */
static void stub_counters(struct ariel_pad_control_counters *k);
static const struct ariel_pad_control_ops g_stub_ops = { stub_status, stub_end, stub_frame_ask, stub_frame_poll,
							 PC_FRAME_MS, stub_counters, false, NULL, NULL };

static int req(const char *cmd, char *out, size_t n)
{
	return ariel_pad_control_request(g_sock, cmd, out, n);
}

static int starts(const char *s, const char *prefix)
{
	return !strncmp(s, prefix, strlen(prefix));
}

static void *reader_later(void *arg)
{
	sleep_ms((unsigned)(uintptr_t)arg);
	reader_run(true);
	return NULL;
}

#define PC_IDLE_MS 2500u        /* the test's idle timeout (the run's is 30 s) */

static int g_window_wrote;
static void cleanup_window_write(const char *d)
{
	char p[300];
	snprintf(p, sizeof p, "%s/frame-99.bin", d);
	FILE *f = fopen(p, "w");
	if (f) {
		fputs("late", f);
		fclose(f);
		g_window_wrote = 1;
	}
}

/* stdout into a temporary file until capture_end, which copies it back to stdout and returns it */
static int g_cap_saved = -1;
static FILE *capture_begin(void)
{
	fflush(stdout);
	FILE *f = tmpfile();
	g_cap_saved = dup(STDOUT_FILENO);
	if (!f || g_cap_saved < 0 || dup2(fileno(f), STDOUT_FILENO) < 0) {
		printf("[bad] capture: tmpfile / dup failed (errno %d)\n", errno);
		exit(1);
	}
	return f;
}

static char g_cap[65536];
static const char *capture_end(FILE *f)
{
	fflush(stdout);
	dup2(g_cap_saved, STDOUT_FILENO);
	close(g_cap_saved);
	rewind(f);
	size_t n = fread(g_cap, 1, sizeof(g_cap) - 1, f);
	g_cap[n] = 0;
	fclose(f);
	fputs(g_cap, stdout);
	return g_cap;
}

/* the stick changes the commands above made, in order, each one [pad] sticks line (from note(),
 * the records the title read): the stick L, the stick R, R back at its ms, L back. No line for the
 * reads in between, which kept the values, nor for the L2 hold (buttons only) */
static void check_stick_lines(const char *log)
{
	static const char *const want[] = { "[pad] sticks L 10,20 R 128,128 ", "[pad] sticks L 10,20 R 0,255 ",
					     "[pad] sticks L 10,20 R 128,128 ", "[pad] sticks L 128,128 R 128,128 " };
	unsigned lines = 0, match = 0;
	for (const char *p = log; (p = strstr(p, "[pad] sticks ")) != NULL; p++) {
		char line[160];
		size_t n = strcspn(p, "\n");
		snprintf(line, sizeof(line), "%.*s", (int)(n < sizeof(line) ? n : sizeof(line) - 1), p);
		if (lines < 4 && !strncmp(line, want[lines], strlen(want[lines])) && strstr(line, " (record ") &&
		    strstr(line, " t="))
			match++;
		lines++;
	}
	expect("pc sticks log: one [pad] sticks line per change read", lines, 4);
	expect("pc sticks log: the values read, in order, with record and t", match, 4);
}

/* the --pad-control cases, each a case group of its own (main, g_groups), in the order a full run
 * takes them; pc_start makes the reader and the channel every other pc_ group uses, pc_end ends
 * them (a run that leaves pc_end out ends them in main, with no check) */
static pthread_t g_pc_rt;
static bool g_pc_up;            /* pc_start's reader and channel up, pc_end not yet run */
static char g_pc_dir[128];

static bool pc_up(void)
{
	if (!g_pc_up)
		expect("pc: the reader and the channel up (case group pc_start)", 0, 1);
	return g_pc_up;
}

static void pc_start(void)
{
	char r[1024];
	g_rd.h = g_title_h;
	g_rd.reads = ariel_pad_reads();
	if (pthread_create(&g_pc_rt, NULL, reader, NULL)) {
		expect("pc: the reader thread", 0, 1);
		return;
	}
	g_pc_up = true;

	/* the channel: a 0700 directory with the socket */
	expect("pc start", ariel_pad_control_start(&g_stub_ops, PC_IDLE_MS, g_sock, sizeof g_sock), 0);
	char *dir = g_pc_dir;
	snprintf(g_pc_dir, sizeof g_pc_dir, "/tmp/ariel-ctl-%d", (int)getpid());
	struct stat st;
	expect("pc: the directory exists, mode 0700", stat(dir, &st) == 0 && S_ISDIR(st.st_mode) &&
	       (st.st_mode & 0777) == 0700, 1);
	expect("pc: the socket is in it", stat(g_sock, &st) == 0 && S_ISSOCK(st.st_mode), 1);

	/* status at rest */
	expect("pc status: a reply", req("status", r, sizeof r), 0);
	printf("[pad-control] status: %s\n", r);
	expect("pc status: ok, the run's part, the pad at rest", starts(r, "ok t=1.0 flips=7 buffers=9 opens=2 lit=- reads=") &&
	       strstr(r, " buttons=0 left=128,128 right=128,128 last=/app0/some file") != NULL, 1);

	/* the parser's refusals: each an error line, the run goes on */
	static const char *const bad[] = { "press bogus", "press cross+bogus", "press", "press cross 0",
					   "press cross 10001", "hold", "release bogus", "stick X 1 2", "stick L 300 1",
					   "stick L 1", "stick L 1 2 0", "jump", "" };
	for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		char w[96];
		snprintf(w, sizeof w, "pc parser: '%s' gets error", bad[i]);
		expect(w, req(bad[i], r, sizeof r) == 0 && starts(r, "error "), 1);
	}
	expect("pc wait: over the channel, an error naming --pad-script", req("wait flips 1 1", r, sizeof r) == 0 &&
	       !strcmp(r, "error wait: --pad-script only"), 1);
	expect("pc parser: the bad button named", req("press bogus", r, sizeof r) == 0 &&
	       !strcmp(r, "error unknown button bogus"), 1);
	/* frame (step 2): the reply names the file and its fields; a request not written within the bound
	 * gets an error and stays pending, and the next one is refused naming it */
	expect("pc frame: 'frame x' gets error", req("frame x", r, sizeof r) == 0 && !strcmp(r, "error usage: frame"), 1);
	char want[256];
	snprintf(want, sizeof want, "ok %s/frame-1.bin 200 130 tiled 256 0x8000000022000000 262144 7 copy_ms=0.500", dir);
	expect("pc frame: ok, the file and its fields", req("frame", r, sizeof r) == 0 && !strcmp(r, want), 1);
	printf("[pad-control] frame: %s\n", r);
	char fp[256];
	snprintf(fp, sizeof fp, "%s/frame-1.bin", dir);
	expect("pc frame: the file is in the channel's directory", stat(fp, &st) == 0, 1);
	g_frame_mode = 1;
	uint64_t tf = now_ms();
	expect("pc frame: no flip, an error at the bound", req("frame", r, sizeof r) == 0 &&
	       starts(r, "error frame-2 not written within 300 ms"), 1);
	uint64_t elf = now_ms() - tf;
	expect("pc frame: the bound waited (>= 300 ms, < 2 s)", elf >= 300 && elf < 2000, 1);
	expect("pc frame: the next one refused, naming the pending one", req("frame", r, sizeof r) == 0 &&
	       starts(r, "error frame-2 still pending"), 1);
	g_frame_pending = 0;
	g_frame_mode = 0;
	expect("pc frame: served again", req("frame", r, sizeof r) == 0 && starts(r, "ok ") && strstr(r, "/frame-3.bin "), 1);
}

static void pc_press(void)
{
	char r[1024];
	if (!pc_up())
		return;

	/* press with the title reading: held until a read saw it; the reply names that record */
	reader_run(true);
	sleep_ms(50);
	uint64_t t0 = now_ms();
	expect("pc press: a reply", req("press cross", r, sizeof r), 0);
	uint64_t el = now_ms() - t0;
	printf("[pad-control] press cross: %s (%llu ms)\n", r, (unsigned long long)el);
	unsigned rec = 0;
	double rts = 0;
	expect("pc press: reply ok read record N", sscanf(r, "ok read record %u t=%lf", &rec, &rts) == 2, 1);
	struct rd_rec x = { 0 };
	bool down = rd_first_down(t0, ARIEL_PAD_BUTTON_CROSS, &x);
	expect("pc press: the title read cross down", down, 1);
	expect("pc press: the reply names the first record read with cross down", rec, down ? x.index : 0);
	expect("pc press: that record connected, count 1, l2 0", x.connected == 1 && x.count == 1 && x.l2 == 0, 1);
	expect("pc press: held at least 100 ms", el >= 100, 1);
	struct rd_rec last = { 0 };
	sleep_ms(100);  /* the fake title logs its read just after scePadRead returns */
	expect("pc press: then read up (the release reached the title)", rd_last(&last) && !(last.buttons &
	       ARIEL_PAD_BUTTON_CROSS) && last.index > rec, 1);
}

static void pc_home(void)
{
	char r[1024];
	struct rd_rec x = { 0 };
	if (!pc_up())
		return;
	reader_run(true);       /* the title reading (already, after pc_press) */

	/* Home in a title run: refused as before (the PS button ends the run, never in the title's state);
	 * the pseudo-bit of the launcher's `home` never in a record the title reads (control 10) */
	uint64_t th = now_ms();
	static const char *const home_cmds[] = { "press home", "press cross+home", "hold home", "release home" };
	for (unsigned i = 0; i < sizeof home_cmds / sizeof home_cmds[0]; i++) {
		char w[96], want_r[64];
		snprintf(w, sizeof w, "pc home: '%s' refused, unknown button home", home_cmds[i]);
		snprintf(want_r, sizeof want_r, "error unknown button home");
		expect(w, req(home_cmds[i], r, sizeof r) == 0 && !strcmp(r, want_r), 1);
	}
	sleep_ms(100);
	expect("pc home: no record read with the pseudo-bit", rd_first_down(th, ARIEL_PAD_CONTROL_HOME, &x), 0);
	expect("pc home: the injected buttons without it", req("status", r, sizeof r) == 0 && strstr(r, " buttons=0 ") != NULL,
	       1);
	req("release", r, sizeof r);
	sleep_ms(50);
}

static void pc_delayed(void)
{
	char r[1024];
	struct rd_rec x = { 0 };
	if (!pc_up())
		return;

	/* the title reads only after 700 ms: the press waits for it */
	reader_run(false);
	pthread_t lt;
	pthread_create(&lt, NULL, reader_later, (void *)(uintptr_t)700);
	uint64_t t0 = now_ms();
	expect("pc delayed: a reply", req("press circle", r, sizeof r), 0);
	uint64_t el = now_ms() - t0;
	pthread_join(lt, NULL);
	printf("[pad-control] press circle, the title reading after 700 ms: %s (%llu ms)\n", r, (unsigned long long)el);
	unsigned rec = 0;
	bool down = rd_first_down(t0, ARIEL_PAD_BUTTON_CIRCLE, &x);
	expect("pc delayed: reply ok read record N", sscanf(r, "ok read record %u", &rec) == 1, 1);
	expect("pc delayed: the reply waited for the read (>= 650 ms)", el >= 650, 1);
	expect("pc delayed: the reply names the record read", down && rec == x.index, 1);
}

static void pc_not_read(void)
{
	char r[1024];
	if (!pc_up())
		return;

	/* nobody reads: not-read after 2 s, the button up */
	reader_run(false);
	uint64_t t0 = now_ms();
	expect("pc not-read: a reply", req("press square", r, sizeof r), 0);
	uint64_t el = now_ms() - t0;
	printf("[pad-control] press square, no reads: %s (%llu ms)\n", r, (unsigned long long)el);
	expect("pc not-read: the reply is not-read", !strcmp(r, "not-read"), 1);
	expect("pc not-read: after 2 s", el >= 1950 && el < 3000, 1);
	expect("pc not-read: the button up again", req("status", r, sizeof r) == 0 && strstr(r, " buttons=0 ") != NULL, 1);
}

static void pc_sticks(void)
{
	char r[1024];
	struct rd_rec last = { 0 };
	if (!pc_up())
		return;
	reader_run(true);
	sleep_ms(100);

	/* hold, the triggers and the sticks; the [pad] sticks lines of note() captured meanwhile
	 * (control: PAD_CONTROL_MUTATION 5, the lines disabled) */
	FILE *cap = capture_begin();
	expect("pc hold l2", req("hold l2", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
	expect("pc stick L", req("stick L 10 20", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
	expect("pc stick R with ms", req("stick R 0 255 1000", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
	sleep_ms(300);
	rd_last(&last);
	expect("pc hold: L2 bit and l2 255", (last.buttons & ARIEL_PAD_BUTTON_L2) && last.l2 == 255 && last.r2 == 0, 1);
	expect("pc stick: left 10,20, right 0,255", last.lx == 10 && last.ly == 20 && last.rx == 0 && last.ry == 255, 1);
	sleep_ms(1100);
	rd_last(&last);
	expect("pc stick ms: right back to 128 after 1000 ms, left kept", last.rx == 128 && last.ry == 128 &&
	       last.lx == 10 && last.ly == 20, 1);
	expect("pc release (all)", req("release", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
	expect("pc stick L back", req("stick L 128 128", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
	sleep_ms(300);
	rd_last(&last);
	expect("pc release: buttons 0, l2 0", last.buttons == 0 && last.l2 == 0, 1);
	check_stick_lines(capture_end(cap));
}

static void pc_read_state(void)
{
	char r[1024];
	struct ps5_pad_data d;
	const int h = g_title_h;
	if (!pc_up())
		return;

	/* scePadReadState reads the channel too; the system UI overlaid still wins */
	expect("pc hold cross", req("hold cross", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
	expect("pc ReadState", scePadReadState(h, &d), 0);
	expect("pc ReadState: cross, connected", d.buttons == ARIEL_PAD_BUTTON_CROSS && d.connected && d.connected_count == 1, 1);
	static struct ariel_frame_ring page;
	g_ariel.system_page = &page;
	ariel_system_set(&page, ARIEL_SYS_UI_OVERLAID);
	expect("pc overlaid ReadState", scePadReadState(h, &d), 0);
	expect("pc overlaid: intercept() wins", d.buttons, 0x80000000u);
	ariel_system_set(&page, 0);
	g_ariel.system_page = NULL;
	uint8_t info[28];
	expect("pc controller information", scePadGetControllerInformation(h, info), 0);
	expect("pc controller information: connected @12", info[12], 1);
	expect("pc controller information: dead zones @8 @9 the PS5's 13", info[8] == 13 && info[9] == 13, 1);
	expect("pc release cross", req("release cross", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
}

static void pc_idle(void)
{
	char r[1024];
	struct rd_rec last = { 0 };
	if (!pc_up())
		return;
	reader_run(true);       /* the title reading (already, after pc_sticks) */

	/* the idle timeout: held, then no command: back at rest */
	expect("pc idle: hold cross+r1", req("hold cross+r1", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
	expect("pc idle: stick L 0 0", req("stick L 0 0", r, sizeof r) == 0 && !strcmp(r, "ok"), 1);
	sleep_ms(PC_IDLE_MS / 2);
	rd_last(&last);
	expect("pc idle: still held before the timeout", last.buttons == (ARIEL_PAD_BUTTON_CROSS | ARIEL_PAD_BUTTON_R1) &&
	       last.lx == 0, 1);
	sleep_ms(PC_IDLE_MS / 2 + 600);
	rd_last(&last);
	expect("pc idle: the title reads the pad at rest", last.buttons == 0 && last.lx == 128 && last.ly == 128 &&
	       last.connected == 1, 1);
	expect("pc idle: status at rest", req("status", r, sizeof r) == 0 && strstr(r, " buttons=0 left=128,128 ") != NULL, 1);
}

static void pc_busy(void)
{
	char r[1024];
	if (!pc_up())
		return;

	/* one client at a time: a second one gets busy */
	int a = socket(AF_UNIX, SOCK_STREAM, 0);
	struct sockaddr_un sa = { .sun_family = AF_UNIX };
	snprintf(sa.sun_path, sizeof sa.sun_path, "%s", g_sock);
	expect("pc busy: the first client connects", a >= 0 && connect(a, (struct sockaddr *)&sa, sizeof sa) == 0, 1);
	sleep_ms(150);
	expect("pc busy: the second gets busy", req("status", r, sizeof r) == 0 && !strcmp(r, "busy"), 1);
	/* the ordering that lost `busy` (review 2026-12-02): the server answers and closes before the
	 * client's send, which fails (EPIPE); the client must still read `busy` */
	int b = socket(AF_UNIX, SOCK_STREAM, 0);
	expect("pc busy, server first: the third client connects", b >= 0 && connect(b, (struct sockaddr *)&sa, sizeof sa) == 0, 1);
	struct pollfd bp = { b, POLLIN, 0 };
	expect("pc busy, server first: busy waiting before the send", poll(&bp, 1, 2000) == 1, 1);
	sleep_ms(300);  /* past the server's drain: its side is closed */
	memset(r, 0, sizeof r);
	expect("pc busy, server first: the send-after reply is busy", ariel_pad_control_exchange(b, "status", r, sizeof r) == 0 &&
	       !strcmp(r, "busy"), 1);
	if (b >= 0)
		close(b);
	if (a >= 0)
		close(a);
	sleep_ms(150);
	expect("pc busy: the first gone, served again", req("status", r, sizeof r) == 0 && starts(r, "ok "), 1);
	expect("pc client: no socket", ariel_pad_control_request("/tmp/ariel-ctl-none/sock", "status", r, sizeof r), -1);
}

/* the reader stopped and joined */
static void pc_reader_quit(void)
{
	pthread_mutex_lock(&g_rd.m);
	g_rd.quit = true;
	pthread_mutex_unlock(&g_rd.m);
	pthread_join(g_pc_rt, NULL);
	g_pc_up = false;
}

static void pc_end(void)
{
	char r[1024];
	struct stat st;
	const char *dir = g_pc_dir;
	if (!pc_up())
		return;

	/* end: replied, then the run's end */
	expect("pc end: ok end", req("end", r, sizeof r) == 0 && !strcmp(r, "ok end"), 1);
	uint64_t te = now_ms();
	while (!__atomic_load_n(&g_end_called, __ATOMIC_RELAXED) && now_ms() - te < 2000)
		sleep_ms(10);
	printf("[pad-control] end: the run's end seen after %llu ms\n", (unsigned long long)(now_ms() - te));
	expect("pc end: the run's end called", __atomic_load_n(&g_end_called, __ATOMIC_RELAXED), 1);
	/* a frame the writer finishes inside the cleanup, after its readdir (review F1, 2026-12-03):
	 * the window hook writes one; the directory must still go (control: PAD_CONTROL_MUTATION 4) */
	ariel_pad_control_cleanup_window = cleanup_window_write;
	ariel_pad_control_cleanup();
	ariel_pad_control_cleanup_window = NULL;
	expect("pc cleanup: a frame written in the window was there", g_window_wrote, 1);
	expect("pc cleanup: the directory removed", stat(dir, &st) == -1 && errno == ENOENT, 1);

	pc_reader_quit();
}

/* ---- ariel-run --pad-script (libs/pad_control.c): the channel's parser and state machine on a
 * file's lines, `wait`, the stop on a failed line, the kept frame directory ---- */

/* the run's counters for `wait`: flips grow by one a call (every 10 ms during a wait), the
 * signature changes every 5 calls, lit as the test sets it */
static int g_cnt_calls, g_cnt_lit = 42;
static void stub_counters(struct ariel_pad_control_counters *k)
{
	int c = __atomic_add_fetch(&g_cnt_calls, 1, __ATOMIC_RELAXED);
	k->flips = c;
	k->opens = 2;
	k->lit = __atomic_load_n(&g_cnt_lit, __ATOMIC_RELAXED);
	k->sig = (uint64_t)(c / 5);
}

static const struct ariel_pad_control_ops g_script_ops = { stub_status, stub_end, stub_frame_ask, stub_frame_poll,
							   PC_FRAME_MS, stub_counters, false, NULL, NULL };

static char g_script_path[128];
static const char *script_file(const char *text)
{
	snprintf(g_script_path, sizeof g_script_path, "/tmp/ariel-pad-script-test-%d.txt", (int)getpid());
	FILE *f = fopen(g_script_path, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
	return g_script_path;
}

/* the captured log so far holds needle (the capture's file read where it is) */
static bool cap_has(FILE *f, const char *needle)
{
	static char buf[65536];
	fflush(stdout);
	ssize_t n = pread(fileno(f), buf, sizeof buf - 1, 0);
	buf[n > 0 ? n : 0] = 0;
	return strstr(buf, needle) != NULL;
}

static bool cap_wait(FILE *f, const char *a, const char *b, unsigned ms)
{
	for (uint64_t t = now_ms(); now_ms() - t < ms; sleep_ms(20))
		if (cap_has(f, a) || (b && cap_has(f, b)))
			return true;
	return false;
}

static bool pad_at_rest(void)
{
	uint32_t b;
	uint8_t st[4];
	ariel_pad_inject_get(&b, st);
	return !b && st[0] == 128 && st[1] == 128 && st[2] == 128 && st[3] == 128;
}

static void pad_script_tests(void)
{
	char err[512], dir[128], want[256];
	struct stat st;
	snprintf(dir, sizeof dir, "/tmp/ariel-script-%d", (int)getpid());

	/* the channel refuses `wait` (it is the script's own command) */
	/* (checked in pad_control_tests, "pc wait") */

	/* validation before the load: a bad line named by its number; nothing started */
	static const struct { const char *text; const char *want; } bad[] = {
		{ "press cross\n# a comment\n\nfly\n", ":4: unknown command fly" },
		{ "press cross+bogus\n", ":1: unknown button bogus" },
		{ "status\nstick L 300 1\n", ":2: x and y must be 0..255" },
		{ "hold\n", ":1: usage: hold <buttons>" },
		{ "press cross 0\n", ":1: ms must be 1..10000" },
		{ "wait flips 10\n", ":1: usage: wait " },
		{ "wait heat 1 1\n", ":1: usage: wait " },
		{ "wait flips 0 5\n", ":1: wait flips: value must be 1.." },
		{ "\n\nwait flips 10 0\n", ":3: wait: bound_s must be 1..600" },
		{ "wait reads 10 601\n", ":1: wait: bound_s must be 1..600" },
		{ "frame now\n", ":1: usage: frame" },
		{ "press home\n", ":1: unknown button home" },     /* the PS button: a title run's never */
	};
	for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		const char *path = script_file(bad[i].text);
		char w[160];
		snprintf(want, sizeof want, "[error] --pad-script %s%s", path, bad[i].want);
		int r = ariel_pad_script_load(path, err, sizeof err);
		snprintf(w, sizeof w, "ps validate: line %u of a bad script refused, its number and why", i);
		expect(w, r == -1 && !strncmp(err, want, strlen(want)), 1);
		if (r != -1 || strncmp(err, want, strlen(want)))
			printf("[pad-script] validate %u: got '%s', want '%s...'\n", i, err, want);
	}
	char longl[400];
	memset(longl, 'x', sizeof longl);
	memcpy(longl, "status ", 7);
	longl[300] = '\n';
	longl[301] = 0;
	snprintf(want, sizeof want, "[error] --pad-script %s:1: line too long", script_file(longl));
	expect("ps validate: a line too long", ariel_pad_script_load(g_script_path, err, sizeof err) == -1 &&
	       !strncmp(err, want, strlen(want)), 1);
	expect("ps validate: no file", ariel_pad_script_load("/nonexistent/script", err, sizeof err) == -1 &&
	       starts(err, "[error] --pad-script /nonexistent/script: "), 1);
	expect("ps validate: CRLF lines and comments taken", ariel_pad_script_load(script_file("# x\r\npress cross\r\n\r\nstatus\r\n"),
	       err, sizeof err), 0);
	expect("ps validate: no directory made by a load", stat(dir, &st) == -1 && errno == ENOENT, 1);

	/* script A: press, stick with ms, wait flips (met after it grew), frame, status, done */
	pthread_mutex_lock(&g_rd.m);
	g_rd.quit = false;
	g_rd.run = true;
	pthread_mutex_unlock(&g_rd.m);
	pthread_t rt;
	if (pthread_create(&rt, NULL, reader, NULL)) {
		expect("ps: the reader thread", 0, 1);
		return;
	}
	const char *a = script_file("# script A\n"
				    "press cross\n"
				    "\n"
				    "stick L 0 255 300\n"
				    "wait flips 10 5\n"
				    "   # an indented comment\n"
				    "frame\n"
				    "wait signature-change 2 5\n"
				    "wait reads 3 5\n"
				    "status\n"
				    "wait lit 40 2\n");
	expect("ps A: load", ariel_pad_script_load(a, err, sizeof err), 0);
	FILE *cap = capture_begin();
	uint64_t t0 = now_ms();
	int started = ariel_pad_script_start(&g_script_ops, err, sizeof err);
	bool done = cap_wait(cap, "[pad-script] done: ", NULL, 15000);
	sleep_ms(100);
	bool rest = pad_at_rest();
	const char *log = capture_end(cap);
	expect("ps A: start", started, 0);
	snprintf(want, sizeof want, "[pad-script] %s: 8 lines; frames kept in %s/\n", a, dir);
	expect("ps A: the first line names the file, its lines, the kept directory", strstr(log, want) != NULL, 1);
	expect("ps A: the directory, mode 0700", stat(dir, &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 0777) == 0700, 1);
	expect("ps A: press logged with its record", strstr(log, "[pad-script] line 2: press cross -> ok read record ") != NULL, 1);
	expect("ps A: stick logged", strstr(log, "[pad-script] line 4: stick L 0 255 300 -> ok\n") != NULL, 1);
	const char *wf = strstr(log, "[pad-script] line 5: wait flips 10 5 -> ok wait flips met t=");
	double wt = -1;
	unsigned wnow = 0;
	expect("ps wait: flips met", wf && sscanf(wf + strlen("[pad-script] line 5: wait flips 10 5 -> ok wait flips met t="),
	       "%lf now=%u", &wt, &wnow) == 2, 1);
	expect("ps wait: flips met only after they grew by 10 (t >= 0.05 s, now >= 10)", wt >= 0.05 && wnow >= 10, 1);
	snprintf(want, sizeof want, "[pad-script] line 7: frame -> ok %s/frame-", dir);
	expect("ps A: frame into the script's directory", strstr(log, want) != NULL, 1);
	expect("ps wait: signature-change met", strstr(log, "[pad-script] line 8: wait signature-change 2 5 -> ok wait "
	       "signature-change met t=") != NULL, 1);
	expect("ps wait: reads met", strstr(log, "[pad-script] line 9: wait reads 3 5 -> ok wait reads met t=") != NULL, 1);
	expect("ps A: status logged", strstr(log, "[pad-script] line 10: status -> ok t=1.0 flips=7 ") != NULL, 1);
	expect("ps wait: lit met at once, now the count", strstr(log, "[pad-script] line 11: wait lit 40 2 -> ok wait lit met "
	       "t=0.00 now=42\n") != NULL, 1);
	expect("ps A: done, 8 lines", done && strstr(log, "[pad-script] done: 8 lines; the pad is back at rest\n") != NULL, 1);
	expect("ps A: in order, within 10 s", now_ms() - t0 < 10000, 1);
	expect("ps A: the pad at rest after the last line", rest, 1);
	struct rd_rec x = { 0 };
	expect("ps A: the title read cross down", rd_first_down(t0, ARIEL_PAD_BUTTON_CROSS, &x), 1);
	bool stick = false;
	pthread_mutex_lock(&g_rd.m);
	for (unsigned i = 0; i < g_rd.n; i++)
		stick |= g_rd.rec[i].at_ms >= t0 && g_rd.rec[i].lx == 0 && g_rd.rec[i].ly == 255;
	pthread_mutex_unlock(&g_rd.m);
	expect("ps A: the title read the stick L 0,255", stick, 1);
	/* the cleanup keeps the directory and its frames (the author's, fetched by ariel.py frames) */
	ariel_pad_control_cleanup();
	unsigned frames = 0;
	DIR *d = opendir(dir);
	for (struct dirent *e; d && (e = readdir(d));)
		frames += !strncmp(e->d_name, "frame-", 6);
	if (d)
		closedir(d);
	expect("ps A: the cleanup kept the directory and the frame's two files", frames, 2);
	ariel_pad_control_stop();
	d = opendir(dir);
	for (struct dirent *e; d && (e = readdir(d));)
		if (e->d_name[0] != '.')
			unlinkat(dirfd(d), e->d_name, 0);
	if (d)
		closedir(d);
	rmdir(dir);

	/* script B: a wait whose bound passes fails; the script stops, the later lines not run, the pad
	 * at rest (controls: PAD_CONTROL_MUTATION 7, every wait met; 8, no stop; 9, no rest on stop) */
	const char *b = script_file("hold cross+r1\nstick R 0 0\nwait lit 50 1\npress circle\n");
	expect("ps B: load", ariel_pad_script_load(b, err, sizeof err), 0);
	cap = capture_begin();
	t0 = now_ms();
	started = ariel_pad_script_start(&g_script_ops, err, sizeof err);
	cap_wait(cap, "[pad-script] line 3 failed", "[pad-script] done: ", 5000);
	sleep_ms(500);  /* a line after the failure, if one ran, has ended */
	rest = pad_at_rest();
	log = capture_end(cap);
	uint64_t el = now_ms() - t0;
	expect("ps B: start", started, 0);
	expect("ps wait: the bound passed, an error", strstr(log, "[pad-script] line 3: wait lit 50 1 -> error wait lit not "
	       "met within 1 s (now=42)\n") != NULL, 1);
	expect("ps wait: the bound waited (1 s to 3 s)", el >= 1000 && el < 3500, 1);
	expect("ps stop: the failed line named, the script stops", strstr(log, "[pad-script] line 3 failed: the script stops; "
	       "the pad is back at rest\n") != NULL, 1);
	expect("ps stop: the later line not run", strstr(log, "[pad-script] line 4:") == NULL, 1);
	expect("ps stop: no done line", strstr(log, "[pad-script] done:") == NULL, 1);
	expect("ps stop: the pad at rest (cross+r1 up, R back at 128)", rest, 1);
	ariel_pad_control_cleanup();
	ariel_pad_control_stop();
	rmdir(dir);
	unlink(g_script_path);

	pthread_mutex_lock(&g_rd.m);
	g_rd.quit = true;
	pthread_mutex_unlock(&g_rd.m);
	pthread_join(rt, NULL);
}

/* the api group's control: -1 not run, 0 it did not fail, 1 it failed as it must */
static int g_control_ok = -1;

/* the library's own calls: the widening and its control, scePadInit, Open, the reads, the menu
 * over the title, the controller information, close and reopen (the handle the pc_ groups use) */
static void api_tests(void)
{
	/* ---- the widening, with a known SDK state ---- */
	struct ariel_pad_data s = { 0 };
	s.buttons = ARIEL_PAD_BUTTON_CROSS | ARIEL_PAD_BUTTON_L2;
	s.left_x = 10; s.left_y = 20; s.right_x = 30; s.right_y = 40;
	s.l2 = 200;
	s.connected = true;
	s.timestamp = 1000000 + 4242;   /* CLOCK_MONOTONIC us; the process started at 1000000 */
	s.connected_count = 3;
	struct ps5_pad_data d;
	memset(&d, 0xAA, sizeof(d));
	ariel_pad_widen(&s, ariel_process_start_us(), &d);
	check_widen(&d, "widen", 4242);

	/* control: a record whose timestamp was not converted must be seen as wrong */
	struct ps5_pad_data c = d;
	c.timestamp = s.timestamp;
	int before = g_bad;
	check_widen(&c, "control (must fail)", 4242);
	int control_ok = g_bad == before + 1;
	g_control_ok = control_ok;
	g_bad = before;
	if (!control_ok)
		printf("[bad] the control did not fail exactly once\n");

	/* a state stamped before the process start (no event yet) gives 0, not a wrap */
	s.timestamp = 5;
	ariel_pad_widen(&s, ariel_process_start_us(), &d);
	expect("timestamp before start -> 0", (long long)d.timestamp, 0);

	/* ---- before scePadInit ---- */
	expect("SetVibrationMode before init", scePadSetVibrationMode(1, 1), E_INIT);
	int32_t ts[2] = { 7, 7 };
	expect("GetTriggerEffectState before init", scePadGetTriggerEffectState(1, ts), E_INIT);
	expect("Init", scePadInit(), 0);
	expect("Init again", scePadInit(), 0);

	/* ---- the standard port, the one every title opens (the refusals: ports_tests) ---- */
	expect("GetHandle before open", scePadGetHandle(USER, 0, 0), E_NO_HANDLE);
	int h = scePadOpen(USER, 0, 0, NULL);
	expect("open the initial user: a handle above 0", h > 0, 1);
	expect("open again", scePadOpen(USER, 0, 0, NULL), E_OPENED);
	expect("GetHandle: the same handle", scePadGetHandle(USER, 0, 0), h);

	/* ---- reads with no controller ---- */
	memset(&d, 0xAA, sizeof(d));
	expect("ReadState", scePadReadState(h, &d), 0);
	expect("ReadState: connected false", u8(&d, 76), 0);
	expect("ReadState: left x at rest", u8(&d, 4), 128);
	expect("ReadState: orientation w 1", f32(&d, 24) == 1.0f, 1);
	expect("ReadState: reserved zeroed", u8(&d, 10), 0);
	struct ps5_pad_data buf[4];
	expect("Read with nothing queued -> 1", scePadRead(h, buf, 4), 1);
	expect("Read: connected false", buf[0].connected, 0);

	/* ---- the system's menu over the title (M2, sdk/PROPOSAL-home-menu-over-title.md 3A): with
	 * ARIEL_SYS_UI_OVERLAID on the status page, both reads answer shadPS4's intercepted record
	 * (9ac8b23 pad.cpp ProcessStates, pad.h:149: buttons 0x80000000, sticks 128, orientation
	 * identity, connected / timestamp / connected count kept, the rest zero: acceleration 0, not
	 * the rest value). Control: the flag cleared gives the ordinary record again. ---- */
	static struct ariel_frame_ring page;
	g_ariel.system_page = &page;
	ariel_system_set(&page, ARIEL_SYS_UI_OVERLAID);
	memset(&d, 0xAA, sizeof(d));
	expect("overlaid ReadState", scePadReadState(h, &d), 0);
	expect("overlaid ReadState: buttons intercepted", u32(&d, 0), 0x80000000u);
	expect("overlaid ReadState: sticks 128", u8(&d, 4) == 128 && u8(&d, 5) == 128 && u8(&d, 6) == 128 &&
	       u8(&d, 7) == 128, 1);
	expect("overlaid ReadState: triggers 0", u8(&d, 8) + u8(&d, 9), 0);
	expect("overlaid ReadState: orientation w 1", f32(&d, 24) == 1.0f, 1);
	expect("overlaid ReadState: acceleration y 0", f32(&d, 32) == 0.0f, 1);
	expect("overlaid ReadState: connected kept (false)", u8(&d, 76), 0);
	expect("overlaid ReadState: timestamp kept (process time)", d.timestamp < 0xAAAAAAAAAAAAAAAAull, 1);
	int other = 0;                  /* bytes not judged above and not kept: 77 to 79 are padding, 0 too */
	for (int i = 10; i < 120; i++)
		other += u8(&d, i) != 0 && !(i >= 24 && i < 28) && i != 76 && !(i >= 80 && i < 88) && i != 104;
	expect("overlaid ReadState: every other byte 0", other, 0);
	expect("overlaid Read -> 1", scePadRead(h, buf, 4), 1);
	expect("overlaid Read: buttons intercepted", buf[0].buttons, 0x80000000u);
	ariel_system_set(&page, 0);
	expect("control: the menu gone, ReadState", scePadReadState(h, &d), 0);
	expect("control: buttons 0 again", u32(&d, 0), 0);
	expect("control: acceleration y 1 again (the rest value)", f32(&d, 32) == 1.0f, 1);
	g_ariel.system_page = NULL;

	/* ---- controller information: 28 bytes written (the reserved 8 zeroed), no more ---- */
	uint8_t info[32];
	memset(info, 0xAA, sizeof(info));
	expect("info null", scePadGetControllerInformation(h, NULL), E_ARG);
	expect("info bad handle", scePadGetControllerInformation(9, info), E_HANDLE);
	expect("info", scePadGetControllerInformation(h, info), 0);
	expect("info: connected @12 false", info[12], 0);
	expect("info: deviceClass @16 standard", (int)u32(info, 16), 0);
	expect("info: touch resolution x @4 is 0", info[4] | info[5], 0);
	/* the PS5's dead zones, 13 / 13, not the device's 0 (control: PAD_CONTROL_MUTATION 6) */
	expect("info: dead zone left @8 the PS5's 13", info[8], 13);
	expect("info: dead zone right @9 the PS5's 13", info[9], 13);
	int reserved0 = 1;
	for (int i = 20; i < 28; i++)
		reserved0 &= info[i] == 0;
	expect("info: reserved bytes 20..27 zeroed", reserved0, 1);
	expect("info: bytes 28..31 untouched", info[28] == 0xAA && info[31] == 0xAA, 1);

	/* ---- close, and the port again: another handle, the one the later groups read with ---- */
	expect("close", scePadClose(h), 0);
	expect("GetHandle after close", scePadGetHandle(USER, 0, 0), E_NO_HANDLE);
	expect("a stale handle: a setting", scePadResetOrientation(h), E_HANDLE);
	g_title_h = scePadOpen(USER, 0, 0, NULL);
	expect("reopen: a handle above 0, not the first", g_title_h > 0 && g_title_h != h, 1);
}

/* ---- the rules of research/clean-room/pad.md 3 and 4, each group from a library as before scePadInit
 * (ariel_pad_lib_reset) and ending with the standard port open for the groups after it ---- */

static void title_starts(void)
{
	ariel_pad_lib_reset();
	expect("Init", scePadInit(), 0);
	g_title_h = scePadOpen(USER, 0, 0, NULL);
	expect("the standard port open", g_title_h > 0, 1);
}

/* the ports a title can name */
static const struct { const char *name; int user, type; } k_ports[] = {
	{ "special", USER, 2 }, { "remote", 0xff, 16 }, { "standard", USER, 0 },
};
#define N_PORTS ((int)(sizeof k_ports / sizeof k_ports[0]))

static int open_port(int i) { return scePadOpen(k_ports[i].user, k_ports[i].type, 0, NULL); }
static int port_handle(int i) { return scePadGetHandle(k_ports[i].user, k_ports[i].type, 0); }

/* every handle given in this group, in order: none may come twice */
static int g_given[512], g_ngiven;
static void expect_new_handle(const char *what, int h)
{
	char t[128];
	snprintf(t, sizeof t, "%s: a handle above 0", what);
	expect(t, h > 0, 1);
	int seen = 0;
	for (int i = 0; i < g_ngiven; i++)
		seen += g_given[i] == h;
	snprintf(t, sizeof t, "%s: a handle never given before", what);
	expect(t, seen, 0);
	if (g_ngiven < (int)(sizeof g_given / sizeof g_given[0]))
		g_given[g_ngiven++] = h;
}

/* scePadOpen's refusals in their order, then the life of the three ports */
static void ports_tests(void)
{
	char t[160];
	ariel_pad_lib_reset();

	/* the type before the user and the index: 16 is refused to everyone but the system's user */
	static const int bad_type[] = { 1, 3, 4, 5, 6, 7, 15, 16, 17, 255, -1 };
	static const int asker[] = { USER, -1, USER + 1, 0 };
	for (size_t k = 0; k < sizeof bad_type / sizeof *bad_type; k++)
		for (size_t u = 0; u < sizeof asker / sizeof *asker; u++)
			for (int index = 0; index < 2; index++) {
				snprintf(t, sizeof t, "open: type %d refused first (user %#x, index %d)", bad_type[k],
					 (unsigned)asker[u], index);
				expect(t, scePadOpen(asker[u], bad_type[k], index, NULL), E_ARG);
				expect("... and no such handle", scePadGetHandle(asker[u], bad_type[k], index), E_NO_HANDLE);
			}
	/* then no user, the index, another user */
	static const struct { int user, index, want; } k_refused[] = {
		{ -1, 0, E_USER }, { -1, 1, E_USER }, { -1, -1, E_USER }, { USER, 1, E_INDEX }, { USER, -1, E_INDEX },
		{ USER + 1, 1, E_INDEX }, { USER + 1, 0, E_UNKNOWN }, { 0, 0, E_UNKNOWN }, { 0xff, 0, E_UNKNOWN },
	};
	for (int type = 0; type <= 2; type += 2)
		for (size_t k = 0; k < sizeof k_refused / sizeof *k_refused; k++) {
			snprintf(t, sizeof t, "open: type %d, user %#x, index %d", type, (unsigned)k_refused[k].user,
				 k_refused[k].index);
			expect(t, scePadOpen(k_refused[k].user, type, k_refused[k].index, NULL), k_refused[k].want);
		}
	expect("open: the remote port, index 1", scePadOpen(0xff, 16, 1, NULL), E_INDEX);

	/* open (scePadInit not called: not asked for), named, refused again, closed, opened again */
	int first[N_PORTS], again[N_PORTS];
	g_ngiven = 0;
	for (int i = 0; i < N_PORTS; i++) {
		snprintf(t, sizeof t, "%s port", k_ports[i].name);
		expect(t, port_handle(i), E_NO_HANDLE);
		expect_new_handle(t, first[i] = open_port(i));
	}
	for (int i = 0; i < N_PORTS; i++) {
		snprintf(t, sizeof t, "%s port: GetHandle gives the open handle", k_ports[i].name);
		expect(t, port_handle(i), first[i]);
		snprintf(t, sizeof t, "%s port: opened twice", k_ports[i].name);
		expect(t, open_port(i), E_OPENED);
		snprintf(t, sizeof t, "%s port: its handle after the refused open", k_ports[i].name);
		expect(t, port_handle(i), first[i]);
		expect("GetHandle, index 1", scePadGetHandle(k_ports[i].user, k_ports[i].type, 1), E_NO_HANDLE);
		expect("GetHandle, user -1", scePadGetHandle(-1, k_ports[i].type, 0), E_NO_HANDLE);
		expect("GetHandle, another user", scePadGetHandle(USER + 1, k_ports[i].type, 0), E_NO_HANDLE);
	}
	for (int i = 0; i < N_PORTS; i++) {
		snprintf(t, sizeof t, "%s port: closed", k_ports[i].name);
		expect(t, scePadClose(first[i]), 0);
		snprintf(t, sizeof t, "%s port: a stale handle closed again", k_ports[i].name);
		expect(t, scePadClose(first[i]), E_HANDLE);
		snprintf(t, sizeof t, "%s port: no handle once closed", k_ports[i].name);
		expect(t, port_handle(i), E_NO_HANDLE);
		for (int k = i + 1; k < N_PORTS; k++)
			expect("... the ports after it still open", port_handle(k), first[k]);
	}
	for (int i = 0; i < N_PORTS; i++) {
		snprintf(t, sizeof t, "%s port reopened", k_ports[i].name);
		expect_new_handle(t, again[i] = open_port(i));
		snprintf(t, sizeof t, "%s port reopened: the stale handle", k_ports[i].name);
		expect(t, scePadClose(first[i]), E_HANDLE);
		expect("... did not close it", port_handle(i), again[i]);
	}
	static const int never[] = { 0, -1, INT32_MIN, INT32_MAX };
	for (size_t k = 0; k < sizeof never / sizeof *never; k++)
		expect("close: a value that is no handle", scePadClose(never[k]), E_HANDLE);
	/* the handles go on through many opens and a reset of the library */
	for (int round = 0; round < 40; round++)
		for (int i = 0; i < N_PORTS; i++) {
			if (round == 20 && !i)
				ariel_pad_lib_reset();
			else if (!(round == 20))
				expect("close, round after round", scePadClose(port_handle(i)), 0);
			snprintf(t, sizeof t, "%s port, open %d", k_ports[i].name, round + 3);
			expect_new_handle(t, open_port(i));
		}
	title_starts();
}

/* the 120 bytes of the default record, at the layout's offsets */
static int is_default(const void *rec)
{
	uint8_t want[120] = { 0 };
	const float one = 1.0f;
	memset(want + 4, 0x80, 4);              /* the sticks */
	memcpy(want + 24, &one, 4);             /* orientation w */
	memcpy(want + 32, &one, 4);             /* acceleration y */
	return !memcmp(rec, want, sizeof want);
}

static int all_bytes(const void *p, size_t n, uint8_t v)
{
	size_t i = 0;
	while (i < n && ((const uint8_t *)p)[i] == v)
		i++;
	return i == n;
}

/* the two reads: what is checked, in which order, and what an error leaves in the title's memory */
#define DIRT 0x6e
static void reads_tests(void)
{
	static struct ps5_pad_data rec[66];
	const uint8_t *after = (const uint8_t *)&rec[1];
	char t[160];

	/* before scePadInit, the port open and not */
	ariel_pad_lib_reset();
	int early = scePadOpen(USER, 0, 0, NULL);
	const int before_init[] = { early, 12345, -1 };
	for (size_t k = 0; k < 3; k++) {
		snprintf(t, sizeof t, "reads before Init, handle %d", before_init[k]);
		memset(rec, DIRT, sizeof rec);
		expect(t, scePadReadState(before_init[k], rec), E_INIT);
		expect("... ReadState left the default record", is_default(rec), 1);
		expect("... ReadState wrote no more than 120 bytes", all_bytes(after, 120, DIRT), 1);
		expect("reads before Init: ReadState of null: the pointer first", scePadReadState(before_init[k], NULL), E_ARG);
		memset(rec, DIRT, sizeof rec);
		expect(t, scePadRead(before_init[k], rec, 1), E_INIT);
		expect("reads before Init: Read, bad arguments too", scePadRead(before_init[k], NULL, 0), E_INIT);
		expect("... Read wrote nothing", all_bytes(rec, sizeof rec, DIRT), 1);
	}

	title_starts();
	int special = scePadOpen(USER, 2, 0, NULL), remote = scePadOpen(0xff, 16, 0, NULL);

	/* handles that are not open (early: closed by the library's reset) */
	const int bad[] = { early, 0, -1, 12345 };
	for (size_t k = 0; k < sizeof bad / sizeof *bad; k++) {
		memset(rec, DIRT, sizeof rec);
		snprintf(t, sizeof t, "ReadState, handle %d not open", bad[k]);
		expect(t, scePadReadState(bad[k], rec), E_HANDLE);
		snprintf(t, sizeof t, "ReadState, handle %d not open: the default record left", bad[k]);
		expect(t, is_default(rec), 1);
		expect("... and no more than 120 bytes", all_bytes(after, 120, DIRT), 1);
		expect("ReadState, null and a handle not open: the pointer first", scePadReadState(bad[k], NULL), E_ARG);
		memset(rec, DIRT, sizeof rec);
		snprintf(t, sizeof t, "Read, handle %d not open", bad[k]);
		expect(t, scePadRead(bad[k], rec, 64), E_HANDLE);
		expect("Read, arguments before the handle: null", scePadRead(bad[k], NULL, 1), E_ARG);
		expect("Read, arguments before the handle: num 0", scePadRead(bad[k], rec, 0), E_ARG);
		expect("Read, arguments before the handle: num -1", scePadRead(bad[k], rec, -1), E_ARG);
		expect("Read, arguments before the handle: num 65", scePadRead(bad[k], rec, 65), E_ARG);
		expect("... nothing written by any", all_bytes(rec, sizeof rec, DIRT), 1);
	}

	/* the bounds of num on the three ports; one record each, with no controller and nothing queued */
	const struct { const char *name; int h; } open_h[] = {
		{ "standard", g_title_h }, { "special", special }, { "remote", remote },
	};
	for (size_t k = 0; k < sizeof open_h / sizeof *open_h; k++) {
		static const struct { int num, want; } k_num[] = {
			{ INT32_MIN, E_ARG }, { -1, E_ARG }, { 0, E_ARG }, { 1, 1 }, { 2, 1 }, { 63, 1 }, { 64, 1 },
			{ 65, E_ARG }, { INT32_MAX, E_ARG },
		};
		for (size_t i = 0; i < sizeof k_num / sizeof *k_num; i++) {
			memset(rec, DIRT, sizeof rec);
			snprintf(t, sizeof t, "Read bounds: %s port, num %d", open_h[k].name, k_num[i].num);
			expect(t, scePadRead(open_h[k].h, rec, k_num[i].num), k_num[i].want);
			int n = k_num[i].want == 1;
			expect("... the record written, or nothing", all_bytes(rec, 120, DIRT), !n);
			expect("... nothing past the count", all_bytes(&rec[n], sizeof rec - 120, DIRT), 1);
		}
		memset(rec, DIRT, sizeof rec);
		snprintf(t, sizeof t, "ReadState: %s port", open_h[k].name);
		expect(t, scePadReadState(open_h[k].h, rec), 0);
		expect("... 120 bytes, no more", all_bytes(after, 120, DIRT), 1);
		expect("... of null", scePadReadState(open_h[k].h, NULL), E_ARG);
	}

	/* what the two ports with nothing behind them read */
	memset(rec, DIRT, sizeof rec);
	scePadReadState(special, &rec[0]);
	scePadRead(special, &rec[1], 1);
	expect("special port: the default record, by ReadState", is_default(&rec[0]), 1);
	expect("special port: the default record, by Read", is_default(&rec[1]), 1);
	scePadReadState(remote, &rec[0]);
	scePadRead(remote, &rec[1], 1);
	expect("remote port: every byte 0, by both", all_bytes(rec, 240, 0), 1);
	/* only the standard port's records count as read from the controller */
	unsigned reads = ariel_pad_reads();
	scePadReadState(special, rec);
	scePadRead(remote, rec, 5);
	expect("the special and remote ports' reads not counted", ariel_pad_reads() - reads, 0);
	scePadReadState(g_title_h, rec);
	scePadRead(g_title_h, rec, 5);
	expect("the standard port's counted", ariel_pad_reads() - reads, 2);

	expect("the special port closed", scePadClose(special), 0);
	memset(rec, DIRT, sizeof rec);
	expect("ReadState, the special port's stale handle", scePadReadState(special, rec), E_HANDLE);
	expect("Read, the special port's stale handle", scePadRead(special, rec, 1), E_HANDLE);
	title_starts();
}

/* every call but Open, GetHandle, Close and the reads, made on a handle with its pointers in place
 * or with one of them null (without: 0 none, 1 or 2 which one) */
enum { D_MOTION, D_TILT, D_DEADBAND, D_BIAS, D_ORIENT, D_LIGHT, D_LIGHT_RESET, D_VIBRATE, D_VIB_MODE, D_TRIGGER,
       D_TRIG_STATE, D_IS_REMOTE, D_INFO, D_EXT, D_PARSE, D_CALLS };
static const struct { const char *name; int pointers; bool needs_init; } k_dev[D_CALLS] = {
	[D_MOTION] = { "SetMotionSensorState", 0, false },
	[D_TILT] = { "SetTiltCorrectionState", 0, false },
	[D_DEADBAND] = { "SetAngularVelocityDeadbandState", 0, false },
	[D_BIAS] = { "SetAngularVelocityBiasCorrectionState", 0, false },
	[D_ORIENT] = { "ResetOrientation", 0, false },
	[D_LIGHT] = { "SetLightBar", 1, false },
	[D_LIGHT_RESET] = { "ResetLightBar", 0, false },
	[D_VIBRATE] = { "SetVibration", 1, false },
	[D_VIB_MODE] = { "SetVibrationMode", 0, true },
	[D_TRIGGER] = { "SetTriggerEffect", 1, false },
	[D_TRIG_STATE] = { "GetTriggerEffectState", 1, true },
	[D_IS_REMOTE] = { "IsRemoteController", 1, false },
	[D_INFO] = { "GetControllerInformation", 1, false },
	[D_EXT] = { "DeviceClassGetExtendedInformation", 1, false },
	[D_PARSE] = { "DeviceClassParseData", 2, false },
};

/* the call's outputs, all in one block: untouched unless it answers 0 */
static union {
	uint8_t bytes[64];
	int32_t state[2];
	bool remote;
	struct ps5_pad_controller_info info;
	struct ps5_pad_device_class_ext_info ext;
	struct ps5_pad_device_class_data parsed;
} g_out;

static int dev_call(int which, int h, int without)
{
	static const uint8_t command[120];      /* no trigger selected */
	static const uint8_t colour[3] = { 0, 0, 12 };  /* a dark one: the PS4 refuses it, no PS5 source does */
	static const uint8_t motors[2] = { 90, 200 };
	static const struct ps5_pad_data in = { .connected = true };
	memset(&g_out, DIRT, sizeof g_out);
	void *out = without ? NULL : g_out.bytes;
	switch (which) {
	case D_MOTION: return scePadSetMotionSensorState(h, true);
	case D_TILT: return scePadSetTiltCorrectionState(h, false);
	case D_DEADBAND: return scePadSetAngularVelocityDeadbandState(h, true);
	case D_BIAS: return scePadSetAngularVelocityBiasCorrectionState(h, true);
	case D_ORIENT: return scePadResetOrientation(h);
	case D_LIGHT: return scePadSetLightBar(h, without ? NULL : colour);
	case D_LIGHT_RESET: return scePadResetLightBar(h);
	case D_VIBRATE: return scePadSetVibration(h, without ? NULL : motors);
	case D_VIB_MODE: return scePadSetVibrationMode(h, 3);
	case D_TRIGGER: return scePadSetTriggerEffect(h, without ? NULL : command);
	case D_TRIG_STATE: return scePadGetTriggerEffectState(h, out);
	case D_IS_REMOTE: return scePadIsRemoteController(h, out);
	case D_INFO: return scePadGetControllerInformation(h, out);
	case D_EXT: return scePadDeviceClassGetExtendedInformation(h, out);
	case D_PARSE: return scePadDeviceClassParseData(h, without == 1 ? NULL : &in, without == 2 ? NULL : (void *)g_out.bytes);
	}
	return 1;
}

/* the lines of s that begin with prefix */
static int count_lines(const char *s, const char *prefix)
{
	int n = 0;
	for (const char *p = s; p; p = strchr(p, '\n'), p = p ? p + 1 : NULL)
		n += starts(p, prefix);
	return n;
}

/* a setting says once that it has no effect, for the standard port alone: the special one has no
 * controller to say it of (pad.md 4.9). Before the calls group: a line comes once in a process. */
static void setting_log_tests(void)
{
	char t[160], line[96];
	title_starts();
	int special = scePadOpen(USER, 2, 0, NULL);
	for (int round = 0; round < 3; round++) {       /* the special port, then the standard one twice */
		static const char *const k_round[] = { "the special port", "the standard port", "the standard port again" };
		FILE *cap = capture_begin();
		int answered = 0;
		for (int c = D_MOTION; c <= D_TRIGGER; c++)
			answered += dev_call(c, round ? g_title_h : special, 0) == 0;
		const char *log = capture_end(cap);
		snprintf(t, sizeof t, "setting log: %s, every setting answers 0", k_round[round]);
		expect(t, answered, D_TRIGGER - D_MOTION + 1);
		for (int c = D_MOTION; c <= D_TRIGGER; c++) {
			snprintf(line, sizeof line, "[pad] scePad%s: no effect on this controller", k_dev[c].name);
			snprintf(t, sizeof t, "setting log: %s, lines of %s", k_round[round], k_dev[c].name);
			expect(t, count_lines(log, line), round == 1);
		}
	}
	title_starts();
}

static void calls_tests(void)
{
	char t[160];

	/* before scePadInit the two that ask for it say so whatever else is wrong; the rest do not ask */
	ariel_pad_lib_reset();
	int h = scePadOpen(USER, 0, 0, NULL);
	for (int c = 0; c < D_CALLS; c++) {
		snprintf(t, sizeof t, "%s before Init", k_dev[c].name);
		expect(t, dev_call(c, h, 0), k_dev[c].needs_init ? E_INIT : 0);
		if (k_dev[c].needs_init)
			expect(t, dev_call(c, 777, k_dev[c].pointers), E_INIT);
	}
	expect("SetVibrationMode before Init, mode 0", scePadSetVibrationMode(h, 0), E_INIT);
	int stale = h;

	title_starts();
	int special = scePadOpen(USER, 2, 0, NULL), remote = scePadOpen(0xff, 16, 0, NULL);
	const struct { const char *name; int h; bool taken; } k_on[] = {
		{ "the standard handle", g_title_h, true }, { "the special handle", special, true },
		{ "the remote handle", remote, false }, { "a stale handle", stale, false },
		{ "handle 0", 0, false }, { "handle -1", -1, false }, { "a handle never given", 777777, false },
	};
	for (size_t k = 0; k < sizeof k_on / sizeof *k_on; k++)
		for (int c = 0; c < D_CALLS; c++)
			for (int without = 0; without <= k_dev[c].pointers; without++) {
				int want = !k_on[k].taken ? E_HANDLE : without ? E_ARG : 0;
				snprintf(t, sizeof t, "%s on %s%s", k_dev[c].name, k_on[k].name,
					 !without ? "" : k_on[k].taken ? ", a null pointer" :
								  ", a null pointer: the handle first");
				expect(t, dev_call(c, k_on[k].h, without), want);
				if (want)
					expect("... nothing written", all_bytes(&g_out, sizeof g_out, DIRT), 1);
			}

	/* the vibration mode: the lower bound, the handle, the upper bound */
	static const struct { int mode, on_good, on_bad; } k_mode[] = {
		{ INT32_MIN, E_ARG, E_ARG }, { -1, E_ARG, E_ARG }, { 0, E_ARG, E_ARG }, { 1, 0, E_HANDLE }, { 2, 0, E_HANDLE },
		{ 3, 0, E_HANDLE }, { 4, 0, E_HANDLE }, { 5, 0, E_HANDLE }, { 6, E_ARG, E_HANDLE }, { INT32_MAX, E_ARG, E_HANDLE },
	};
	for (size_t i = 0; i < sizeof k_mode / sizeof *k_mode; i++) {
		snprintf(t, sizeof t, "vibration mode %d", k_mode[i].mode);
		expect(t, scePadSetVibrationMode(g_title_h, k_mode[i].mode), k_mode[i].on_good);
		expect(t, scePadSetVibrationMode(special, k_mode[i].mode), k_mode[i].on_good);
		snprintf(t, sizeof t, "vibration mode %d on a handle that is not open", k_mode[i].mode);
		expect(t, scePadSetVibrationMode(-1, k_mode[i].mode), k_mode[i].on_bad);
		expect(t, scePadSetVibrationMode(remote, k_mode[i].mode), k_mode[i].on_bad);
	}

	/* the trigger command: the mask at 0, the left mode at 8, the right one at 64 */
	static const struct { uint8_t mask; uint32_t left, right; int want; } k_trig[] = {
		{ 0, 7, 0xffffffffu, 0 },               /* none selected: neither looked at */
		{ 1, 6, 0xdeadbeefu, 0 }, { 1, 7, 0, E_ARG }, { 1, 0x01000000u, 0, E_ARG },
		{ 2, 0xdeadbeefu, 6, 0 }, { 2, 0, 7, E_ARG },
		{ 3, 0, 0, 0 }, { 3, 6, 6, 0 }, { 3, 6, 7, E_ARG }, { 3, 7, 6, E_ARG },
		{ 4, 0, 0, E_ARG }, { 7, 0, 0, E_ARG }, { 0x80, 0, 0, E_ARG },
	};
	for (size_t i = 0; i < sizeof k_trig / sizeof *k_trig; i++) {
		uint8_t p[120];
		memset(p, 0xff, sizeof p);              /* past the two modes nothing is judged */
		p[0] = k_trig[i].mask;
		memcpy(p + 8, &k_trig[i].left, 4);
		memcpy(p + 64, &k_trig[i].right, 4);
		snprintf(t, sizeof t, "trigger mask %#x, modes %#x and %#x", p[0], k_trig[i].left, k_trig[i].right);
		expect(t, scePadSetTriggerEffect(g_title_h, p), k_trig[i].want);
		expect("... on the special handle: not looked at", scePadSetTriggerEffect(special, p), 0);
	}

	/* the records, with the block past each untouched */
	for (int k = 0; k < 2; k++) {
		const int on = k ? special : g_title_h;
		const char *name = k ? "special" : "standard";
		dev_call(D_INFO, on, 0);
		snprintf(t, sizeof t, "%s info: 28 bytes, no more", name);
		expect(t, all_bytes(g_out.bytes + 28, 36, DIRT), 1);
		snprintf(t, sizeof t, "%s info: all zero but the standard's dead zone bytes", name);
		uint8_t want[28] = { 0 };
		if (!k)
			want[8] = want[9] = 13;
		expect(t, memcmp(g_out.bytes, want, 28), 0);

		dev_call(D_EXT, on, 0);
		snprintf(t, sizeof t, "%s extended information: the class", name);
		expect(t, g_out.ext.device_class, k ? -1 : 0);
		expect("... 16 zero bytes after it", all_bytes(g_out.bytes + 4, 16, 0), 1);
		expect("... 20 bytes, no more", all_bytes(g_out.bytes + 20, 44, DIRT), 1);

		dev_call(D_TRIG_STATE, on, 0);
		expect("trigger state: 8 zero bytes", all_bytes(g_out.bytes, 8, 0), 1);
		expect("... no more", all_bytes(g_out.bytes + 8, 56, DIRT), 1);
		dev_call(D_IS_REMOTE, on, 0);
		expect("is remote: one byte, false", g_out.bytes[0] == 0 && g_out.bytes[1] == DIRT, 1);

		for (int connected = 0; connected < 2; connected++) {
			struct ps5_pad_data in;
			memset(&in, 0x33, sizeof in);
			in.connected = connected;
			memset(&g_out, DIRT, sizeof g_out);
			snprintf(t, sizeof t, "%s parsed, connected %d", name, connected);
			expect(t, scePadDeviceClassParseData(on, &in, &g_out.parsed), 0);
			snprintf(t, sizeof t, "%s parsed, connected %d: data_valid", name, connected);
			expect(t, g_out.bytes[4], !k && connected);
			g_out.bytes[4] = 0;
			expect("... the other 23 bytes 0", all_bytes(g_out.bytes, 24, 0), 1);
			expect("... 24 bytes, no more", all_bytes(g_out.bytes + 24, 40, DIRT), 1);
		}
	}
	title_starts();
}

/* title B's habit: the open port opened again and again. Its log stays short; a refusal for another
 * reason still shows after it, bounded by its own code, and an open that succeeds is always in it. (400 lines fit capture_end's buffer whole.) */
static void open_log_tests(void)
{
	title_starts();
	FILE *cap = capture_begin();
	int refused = 0;
	for (int i = 0; i < 400; i++)
		refused += scePadOpen(USER, 0, 0, NULL) == E_OPENED && scePadGetHandle(USER, 0, 0) == g_title_h;
	static const struct { int user, type, index, code; } k_other[] = {
		{ USER, 1, 0, E_ARG }, { -1, 0, 0, E_USER }, { USER, 0, 1, E_INDEX }, { USER + 1, 0, 0, E_UNKNOWN },
	};
	const int others = (int)(sizeof k_other / sizeof *k_other);
	for (int i = 0; i < 20 * others; i++) {         /* the four in turn, not one after the other */
		const int k = i % others;
		refused += scePadOpen(k_other[k].user, k_other[k].type, k_other[k].index, NULL) == k_other[k].code;
	}
	int special = scePadOpen(USER, 2, 0, NULL);
	const char *log = capture_end(cap);
	char line[128], t[128];
	expect("open log: every open refused, the handle still known", refused, 400 + 20 * others);
	expect("open log: 400 refusals, 8 lines", count_lines(log, "[pad] open user 0x10000000 type 0 -> 0x80920004"), 8);
	expect("open log: the last of them says so", count_lines(log, "[pad] open user 0x10000000 type 0 -> 0x80920004; the later "
	       "refusals with this code are not logged"), 1);
	for (int k = 0; k < others; k++) {
		snprintf(line, sizeof line, "[pad] open user %#x type %d -> %#x", (unsigned)k_other[k].user, k_other[k].type,
			 (unsigned)k_other[k].code);
		snprintf(t, sizeof t, "open log: code %#x after them, 20 refusals, 8 lines", (unsigned)k_other[k].code);
		expect(t, count_lines(log, line), 8);
		strncat(line, "; the later refusals with this code are not logged", sizeof line - strlen(line) - 1);
		snprintf(t, sizeof t, "open log: code %#x, the last of them says so", (unsigned)k_other[k].code);
		expect(t, count_lines(log, line), 1);
	}
	snprintf(line, sizeof line, "[pad] open user 0x10000000 type 2 -> %#x\n", (unsigned)special);
	expect("open log: a later success has its line", count_lines(log, line), 1);
	title_starts();
}

/* the SDK's pad behind the standard port: one for the process, whatever the title opens and closes, and
 * its records' time turned into process time by both reads. Before the channel's groups: while input is
 * injected the device's records are not the ones the title gets. */
static void sdk_pad_tests(void)
{
	static struct ps5_pad_data d[2];
	title_starts();
	const struct ariel_pad *pad = g_sdk.opened;
	for (int round = 0; round < 3; round++) {
		expect("SDK pad: the standard port closed", scePadClose(g_title_h), 0);
		expect("SDK pad: not closed with it", g_sdk.closes, 0);
		g_title_h = scePadOpen(USER, 0, 0, NULL);
		expect("SDK pad: the standard port open again", g_title_h > 0, 1);
		expect("SDK pad: opened once in the process", g_sdk.opens, 1);
		g_sdk.read = NULL;
		expect("SDK pad: a read", scePadReadState(g_title_h, d), 0);
		expect("SDK pad: the read is of the first one", g_sdk.read == pad && pad, 1);
	}
	/* another time than the widening's own check: 7654321 us after the start */
	g_sdk.stamp = ariel_process_start_us() + 7654321;
	expect("record time: ReadState", scePadReadState(g_title_h, d), 0);
	expect("record time: ReadState, since the process start", (long long)d[0].timestamp, 7654321);
	expect("record time: Read", scePadRead(g_title_h, d, 2), 1);
	expect("record time: Read, since the process start", (long long)d[0].timestamp, 7654321);
	g_sdk.stamp = 0;
	title_starts();

	/* a controller faster than a title that asks one record at a time (title D): the newest each time,
	 * and none of the older ones later (pad.md 4.6) */
	g_sdk.waiting = g_sdk.reported = 5;
	expect("one record: 5 waiting on the device", scePadRead(g_title_h, d, 1), 1);
	expect("one record: the device's newest", d[0].left_x, 5);
	expect("one record: the device's older ones used up", scePadRead(g_title_h, d, 2), 1);
	expect("one record: the device's latest again", d[0].left_x, 5);
	g_sdk.waiting = 3, g_sdk.reported = 8;
	expect("one record: 2 of 3 on the device when 2 are asked", scePadRead(g_title_h, d, 2), 2);
	expect("one record: they are the oldest", d[0].left_x == 6 && d[1].left_x == 7, 1);
	for (int i = 0; i < 200; i++) {         /* 3 reports for each read: never behind */
		g_sdk.waiting += 3;
		g_sdk.reported = 1 + (g_sdk.reported + 3) % 250;
		if (g_sdk.reported < g_sdk.waiting)
			g_sdk.reported = g_sdk.waiting;
		scePadRead(g_title_h, d, 1);
		if (d[0].left_x != g_sdk.reported) {
			expect("one record: the newest at every read of a slow title", d[0].left_x, g_sdk.reported);
			break;
		}
	}
	g_sdk.waiting = g_sdk.reported = 0;
	title_starts();
}

/* while input is injected, and under the menu too, each read of the title still reads the device once:
 * what it holds is used up and its PS button stays fresh (pad.md 4.7) */
static void expect_drained(const char *where)
{
	struct ps5_pad_data d[2];
	char t[128];
	unsigned before = g_sdk.state_reads;
	scePadReadState(g_title_h, d);
	snprintf(t, sizeof t, "device drained, %s: ReadState", where);
	expect(t, g_sdk.state_reads - before, 1);
	before = g_sdk.queue_reads;
	scePadRead(g_title_h, d, 2);
	snprintf(t, sizeof t, "device drained, %s: Read", where);
	expect(t, g_sdk.queue_reads - before, 1);
}

/* the standard port with several records waiting (the channel's queue): the oldest first, num at most,
 * the rest kept; a record counts as read, for --pad-control's "until read", when the title was given
 * it. Last of all: the channel's state stays on. */
static void queue_tests(void)
{
	static const uint8_t rest[4] = { 128, 128, 128, 128 }, pushed[4] = { 128, 7, 250, 128 };
	struct ps5_pad_data d[5];
	unsigned record = 0;
	double when = 0;
	title_starts();
	ariel_pad_inject_begin();
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_UP, rest, false);
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_R2, rest, false);
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_L1, pushed, true);
	unsigned reads = ariel_pad_reads();
	memset(d, DIRT, sizeof d);
	expect("queue: 2 of 3 records", scePadRead(g_title_h, d, 2), 2);
	expect("queue: the oldest first", d[0].buttons == ARIEL_PAD_BUTTON_UP && d[1].buttons == ARIEL_PAD_BUTTON_R2 &&
	       d[1].r2 == 255, 1);
	expect("queue: nothing past the count", all_bytes(&d[2], sizeof d[0] * 3, DIRT), 1);
	expect("queue: the watched record not read yet", ariel_pad_inject_seen(&record, &when), 0);
	expect("queue: the last one", scePadRead(g_title_h, d, 5), 1);
	expect("queue: its buttons and sticks", d[0].buttons == ARIEL_PAD_BUTTON_L1 && d[0].left_y == 7 && d[0].right_x == 250, 1);
	expect("queue: the watched record read", ariel_pad_inject_seen(&record, &when), 1);
	expect("queue: as the third record", record, reads + 3);
	expect("queue: empty, the latest state again", scePadRead(g_title_h, d, 5) == 1 && d[0].buttons == ARIEL_PAD_BUTTON_L1, 1);
	expect("queue: 4 records counted", ariel_pad_reads() - reads, 4);

	/* one record asked: the newest, and the older ones never */
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_UP, rest, false);
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_R2, rest, false);
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_L1, rest, true);
	expect("one record: 3 waiting on the channel", scePadRead(g_title_h, d, 1), 1);
	expect("one record: the channel's newest", d[0].buttons, ARIEL_PAD_BUTTON_L1);
	expect("one record: the watched record read", ariel_pad_inject_seen(&record, &when) && record == reads + 5, 1);
	expect("one record: the channel's older ones used up", scePadRead(g_title_h, d, 5) == 1 && d[0].buttons == ARIEL_PAD_BUTTON_L1, 1);
	reads += 2;

	/* the menu over the title: the records are used up, but not by the title */
	static struct ariel_frame_ring page;
	g_ariel.system_page = &page;
	ariel_system_set(&page, ARIEL_SYS_UI_OVERLAID);
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_UP, rest, false);
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_L1, rest, true);
	expect("one record under the menu: intercepted", scePadRead(g_title_h, d, 1) == 1 && d[0].buttons == 0x80000000u, 1);
	expect("one record under the menu: neither counted nor read", ariel_pad_reads() - reads == 4 &&
	       !ariel_pad_inject_seen(&record, &when), 1);
	ariel_pad_inject_set(ARIEL_PAD_BUTTON_CIRCLE, rest, false);
	ariel_pad_inject_set(0, rest, true);
	expect("queue under the menu: both records", scePadRead(g_title_h, d, 5), 2);
	expect("queue under the menu: intercepted", d[0].buttons == 0x80000000u && d[1].buttons == 0x80000000u, 1);
	expect("queue under the menu: not counted", ariel_pad_reads() - reads, 4);
	expect("queue under the menu: not read", ariel_pad_inject_seen(&record, &when), 0);
	ariel_system_set(&page, 0);
	g_ariel.system_page = NULL;
	expect("queue: after the menu, ReadState", scePadReadState(g_title_h, d), 0);
	expect("queue: after the menu, at rest and read", d[0].buttons == 0 && ariel_pad_inject_seen(&record, &when) &&
	       record == reads + 5, 1);
	/* the special port has nothing of the channel's */
	int special = scePadOpen(USER, 2, 0, NULL);
	expect("queue: the special port still at its default", scePadRead(special, d, 5) == 1 && is_default(d), 1);

	expect_drained("input injected");
	g_ariel.system_page = &page;
	ariel_system_set(&page, ARIEL_SYS_UI_OVERLAID);
	expect_drained("input injected, the menu over the title");
	ariel_system_set(&page, 0);
	g_ariel.system_page = NULL;
}

/* the mouse and keyboard stubs */
static void stub_tests(void)
{
	/* ---- the mouse stub (research/libSceMouse-stub.md): AnyPS5's checks, no mouse ---- */
	uint8_t md[2][40];
	expect("mouse open before init", sceMouseOpen(USER, 0, 0, NULL), (int)0x80df0005u);
	expect("mouse init", sceMouseInit(), 0);
	uint8_t bad_param[8] = { 2 };
	expect("mouse open type 1", sceMouseOpen(USER, 1, 0, NULL), (int)0x80df0001u);
	expect("mouse open bad behaviour flag", sceMouseOpen(USER, 0, 0, bad_param), (int)0x80df0001u);
	expect("mouse open", sceMouseOpen(USER, 0, 0, NULL), 1);
	expect("mouse open again", sceMouseOpen(USER, 0, 0, NULL), (int)0x80df0004u);
	expect("mouse read num 65", sceMouseRead(1, md, 65), (int)0x80df0001u);
	expect("mouse read bad handle", sceMouseRead(2, md, 2), (int)0x80df0003u);
	memset(md, 0xAA, sizeof(md));
	expect("mouse read: the open record", sceMouseRead(1, md, 2), 1);
	expect("mouse record: timestamp @0", (long long)u64(md[0], 0), 777);
	expect("mouse record: connected @8 is 0", u8(md[0], 8), 0);
	expect("mouse record: buttons @12 is 0", u32(md[0], 12), 0);
	expect("mouse record: second untouched", u8(md[1], 0), 0xAA);
	expect("mouse read again: nothing", sceMouseRead(1, md, 2), 0);
	expect("mouse close", sceMouseClose(1), 0);
	expect("mouse close again", sceMouseClose(1), (int)0x80df0003u);

	/* ---- the keyboard stub (libs/keyboard.c): AnyPS5's checks, no keyboard ---- */
	uint8_t kd[2][96];
	expect("keyboard open before init", sceKeyboardOpen(USER, 0, 0, NULL), (int)0x80da0005u);
	expect("keyboard read before init", sceKeyboardRead(1, kd, 1), (int)0x80da0005u);
	expect("keyboard init", sceKeyboardInit(), 0);
	expect("keyboard open type 1", sceKeyboardOpen(USER, 1, 0, NULL), (int)0x80da0001u);
	expect("keyboard open index 1", sceKeyboardOpen(USER, 0, 1, NULL), (int)0x80da0001u);
	/* the user first, as a PS5 (12.40) answered (research/clean-room/misc.md 7, K2) */
	expect("keyboard open user -1", sceKeyboardOpen(-1, 0, 0, NULL), (int)0x809b0001u);
	expect("keyboard open user 0", sceKeyboardOpen(0, 0, 0, NULL), (int)0x809b0081u);
	expect("keyboard open user -1 before a bad type", sceKeyboardOpen(-1, 1, 1, NULL), (int)0x809b0001u);
	expect("keyboard open user 0 before a bad type", sceKeyboardOpen(0, 1, 0, NULL), (int)0x809b0081u);
	expect("keyboard open", sceKeyboardOpen(USER, 0, 0, NULL), 1);
	expect("keyboard open again", sceKeyboardOpen(USER, 0, 0, NULL), (int)0x80da0004u);
	expect("keyboard read num 17", sceKeyboardRead(1, kd, 17), (int)0x80da0001u);
	expect("keyboard read num 0", sceKeyboardRead(1, kd, 0), (int)0x80da0001u);
	expect("keyboard read null", sceKeyboardRead(1, NULL, 1), (int)0x80da0001u);
	expect("keyboard read bad handle", sceKeyboardRead(2, kd, 2), (int)0x80da0003u);
	memset(kd, 0xAA, sizeof(kd));
	expect("keyboard read: the open record", sceKeyboardRead(1, kd, 2), 1);
	expect("keyboard record: timestamp @0", (long long)u64(kd[0], 0), 777);
	expect("keyboard record: connected @16 is 0", u8(kd[0], 16), 0);
	expect("keyboard record: length @20 is 0", u32(kd[0], 20), 0);
	expect("keyboard record: key_code @32 is 0", u32(kd[0], 32), 0);
	expect("keyboard record: last byte cleared", u8(kd[0], 95), 0);
	expect("keyboard record: second untouched", u8(kd[1], 0), 0xAA);
	expect("keyboard read again: nothing", sceKeyboardRead(1, kd, 2), 0);
	expect("keyboard close", sceKeyboardClose(1), 0);
	expect("keyboard close again", sceKeyboardClose(1), (int)0x80da0003u);
	expect("keyboard read after close", sceKeyboardRead(1, kd, 1), (int)0x80da0003u);
}

/* the case groups, in the order a full run takes them. A run with arguments (names, each its own
 * argument or a comma list) takes only those, still in this order, so a control runs the groups its
 * checks read and those whose state they need, not the whole test (system/Makefile, check-pad,
 * CASE_ONLY); each group run prints "[case] <name> ran", which the Makefile counts; an unknown name
 * answers 2 before any case runs */
static const struct {
	const char *name;
	void (*run)(void);
} g_groups[] = {
	{ "api", api_tests },
	{ "ports", ports_tests },
	{ "reads", reads_tests },
	{ "setting_log", setting_log_tests },
	{ "calls", calls_tests },
	{ "open_log", open_log_tests },
	{ "sdk_pad", sdk_pad_tests },
	/* ---- ariel-run --pad-control (libs/pad_control.c) ---- */
	{ "pc_start", pc_start },
	{ "pc_press", pc_press },
	{ "pc_home", pc_home },
	{ "pc_delayed", pc_delayed },
	{ "pc_not_read", pc_not_read },
	{ "pc_sticks", pc_sticks },
	{ "pc_read_state", pc_read_state },
	{ "pc_idle", pc_idle },
	{ "pc_busy", pc_busy },
	{ "pc_end", pc_end },
	{ "script", pad_script_tests },
	{ "stubs", stub_tests },
	{ "queue", queue_tests },
};
#define N_GROUPS (sizeof g_groups / sizeof g_groups[0])

static bool g_take[N_GROUPS];

static int select_groups(int argc, char **argv)
{
	for (unsigned g = 0; g < N_GROUPS; g++)
		g_take[g] = argc < 2;
	for (int a = 1; a < argc; a++) {
		char list[256];
		snprintf(list, sizeof list, "%s", argv[a]);
		for (char *save = NULL, *name = strtok_r(list, ",", &save); name; name = strtok_r(NULL, ",", &save)) {
			unsigned g = 0;
			while (g < N_GROUPS && strcmp(g_groups[g].name, name))
				g++;
			if (g == N_GROUPS) {
				printf("[bad] case group \"%s\": no such group\n", name);
				return -1;
			}
			g_take[g] = true;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (select_groups(argc, argv))
		return 2;
	for (unsigned g = 0; g < N_GROUPS; g++) {
		if (!g_take[g])
			continue;
		g_groups[g].run();
		printf("[case] %s ran\n", g_groups[g].name);
	}
	if (g_pc_up) {          /* pc_start ran, pc_end did not: the channel and the reader ended unchecked */
		ariel_pad_control_cleanup();
		pc_reader_quit();
	}

	bool control_ok = g_control_ok != 0;
	printf("[pad] %d checks, %d bad; control %s\n", g_checks, g_bad, g_control_ok < 0 ? "not run (no api group)" :
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok ? 1 : 0;
}
