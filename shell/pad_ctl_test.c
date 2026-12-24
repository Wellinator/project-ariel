// SPDX-License-Identifier: MIT
/*
 * Project Ariel - pad_ctl_test: the launcher's remote control channel (launcher/pad_ctl.h over the unchanged
 * system/libs/pad_control.c), CPU only, no KMS and no device. A thread stands in for the launcher's loop: each turn
 * it calls pad_ctl_turn with a made-up screen, reads the pad through the wrapper (stand-in SDK reads give a scripted
 * "real" pad) and offers a made-up scanout buffer to pad_ctl_frame_copy; the test is the agent on the socket.
 *
 *   pad_ctl_test FILE...   the launcher's sources: none may read the pad around the wrapper
 *
 * Checks: the sources (every read through the wrapper); the wrapper closed = the SDK's reads; the opt-in file
 * appearing opens the channel at the next once-a-second look; a press is seen by a read and its reply names the
 * record; real OR injected (buttons, sticks); not-read after 2 s without reads; the idle timeout back to rest;
 * `status` names the screen, the focus and the title; `frame` writes the buffer in ariel-run's format and is refused
 * while a title is on the screen; `end` reaches the launcher's end. The bell (notifications step 5): on the bar
 * focus=4 item="Notifications"; its panel's places layer=notif-list|notif-open|notif-options|notif-delete-all with
 * the focused row and its name; over a title the Home menu's bell menu=menu:bell and its panel menu=notif-<place>:<row>. Home: `press home` reaches the system-buttons
 * read and is held until that read saw it (not-read while only records are read), never in a record; `hold home`
 * stays down at every system read for 1.2 s (the close gesture's 1.0 s hold) until `release`; real Home OR injected.
 * The overlay plane in `frame`: a made-up 16 x 8 overlay (opaque, transparent, half-alpha premultiplied pixels) at
 * (10, 5) over a one-colour primary gives the bytes of the kernel's "Pre-multiplied" equation, computed apart; at
 * (56, 28) clipped at the primary's edge with the pitch's padding untouched; the plane off, the primary alone; drawn
 * into during its read, retaken, and refused after the bound; every overlay back buffer the sources take is named
 * to pad_ctl_overlay_drawing.
 * Controls (shell/Makefile check): PAD_CTL_MUTATION 1 (no injection: "[bad] press"), 2 (the merge drops the real
 * pad: "[bad] merge"), 3 (the file not looked for: "[bad] optin"), 4 (the injected Home dropped: "[bad] home"), 6
 * (the overlay ignored: "[bad] overlay"), 7 (its colour taken as not premultiplied: "[bad] overlay"), 8 (its offset
 * ignored: "[bad] overlay"), 9 (the bell and its panel not named, as before step 5: "[bad] bell"), and a source with one read around the wrapper ("[bad] source").
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <sys/stat.h>

/* the writer's moment after it read the overlay: the test's launcher draws into that buffer then (retake check) */
static void test_after_ov_read(const uint32_t *px);
#define PAD_CTL_TEST_AFTER_OV_READ test_after_ov_read

#include "launcher/pad_ctl.h"

static unsigned g_checks, g_bad;

static void check(bool ok, const char *what, const char *detail)
{
	g_checks++;
	if (!ok)
		g_bad++;
	printf("[%s] %s%s%s\n", ok ? "ok" : "bad", what, detail && detail[0] ? ": " : "", detail ? detail : "");
	fflush(stdout);
}

/* ---- the sources: no pad read around the wrapper ---- */

static unsigned count_calls(const char *text, const char *name)
{
	unsigned n = 0;
	const size_t l = strlen(name);
	for (const char *p = strstr(text, name); p; p = strstr(p + l, name)) {
		const char before = p > text ? p[-1] : ' ';
		if ((before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z') || (before >= '0' && before <= '9') ||
		    before == '_')
			continue;
		const char *q = p + l;
		while (*q == ' ' || *q == '\t')
			q++;
		n += *q == '(';
	}
	return n;
}

static void check_sources(int argc, char **argv)
{
	unsigned direct = 0, wrapped = 0, files = 0, sys_direct = 0, sys_wrapped = 0, ov_back = 0, ov_hook = 0;
	char detail[512] = "";
	for (int i = 1; i < argc; i++) {
		const char *base = strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i];
		if (!strcmp(base, "pad_ctl.h"))
			continue;       /* the wrapper itself */
		FILE *f = fopen(argv[i], "rb");
		if (!f) {
			snprintf(detail, sizeof detail, "%s not readable", argv[i]);
			check(false, "source", detail);
			continue;
		}
		fseek(f, 0, SEEK_END);
		const long n = ftell(f);
		fseek(f, 0, SEEK_SET);
		char *t = calloc(1, (size_t)n + 1);
		if (!t || fread(t, 1, (size_t)n, f) != (size_t)n) {
			fclose(f);
			free(t);
			check(false, "source", argv[i]);
			continue;
		}
		fclose(f);
		files++;
		const unsigned d = count_calls(t, "ariel_pad_read") + count_calls(t, "ariel_pad_read_state");
		if (d && strlen(detail) < 400)
			snprintf(detail + strlen(detail), sizeof detail - strlen(detail), "%s%s: %u", detail[0] ? ", " : "",
			         argv[i], d);
		direct += d;
		wrapped += count_calls(t, "pad_ctl_read") + count_calls(t, "pad_ctl_read_state");
		sys_direct += count_calls(t, "ariel_pad_system_buttons");
		sys_wrapped += count_calls(t, "pad_ctl_system_buttons");
		ov_back += count_calls(t, "ariel_display_overlay_back");
		ov_hook += count_calls(t, "pad_ctl_overlay_drawing");
		free(t);
	}
	char msg[640];
	snprintf(msg, sizeof msg, "%u files, %u reads through the wrapper, %u around it%s%s", files, wrapped, direct,
	         detail[0] ? " (" : "", detail[0] ? detail : "");
	if (detail[0])
		strcat(msg, ")");
	check(files > 0 && direct == 0 && wrapped > 0, "source: every launcher pad read through pad_ctl_read*", msg);
	snprintf(msg, sizeof msg, "%u system-buttons reads through the wrapper, %u around it", sys_wrapped, sys_direct);
	check(files > 0 && sys_direct == 0 && sys_wrapped > 0,
	      "source: every launcher system-buttons read through pad_ctl_system_buttons", msg);
	snprintf(msg, sizeof msg, "%u overlay back-buffer takes, %u pad_ctl_overlay_drawing calls", ov_back, ov_hook);
	check(files > 0 && ov_back > 0 && ov_hook == ov_back,
	      "source: every overlay back buffer drawn into is named to pad_ctl_overlay_drawing", msg);
}

/* ---- the stand-in SDK pad ---- */

static pthread_mutex_t g_real_mu = PTHREAD_MUTEX_INITIALIZER;
static struct ariel_pad_data g_real;

static uint64_t now_us(void)
{
	return pc_mono_ns() / 1000u;
}

static int fake_read(struct ariel_pad *pad, struct ariel_pad_data *d, int num)
{
	(void)pad;
	if (num < 1)
		return -EINVAL;
	pthread_mutex_lock(&g_real_mu);
	d[0] = g_real;          /* the latest state, as the SDK gives when none is queued */
	pthread_mutex_unlock(&g_real_mu);
	return 1;
}

static int fake_state(struct ariel_pad *pad, struct ariel_pad_data *d)
{
	(void)pad;
	pthread_mutex_lock(&g_real_mu);
	*d = g_real;
	pthread_mutex_unlock(&g_real_mu);
	return 0;
}

static atomic_uint g_real_sys;
static uint32_t fake_system(struct ariel_pad *pad)
{
	(void)pad;
	return atomic_load(&g_real_sys);
}

static void real_set(uint32_t buttons, uint8_t lx, uint8_t ly)
{
	pthread_mutex_lock(&g_real_mu);
	g_real.buttons = buttons;
	g_real.left_x = lx;
	g_real.left_y = ly;
	g_real.timestamp = now_us();
	pthread_mutex_unlock(&g_real_mu);
}

/* ---- the launcher's loop, stood in for ---- */

static struct state g_st;
static struct title g_titles[3];
static pthread_mutex_t g_view_mu = PTHREAD_MUTEX_INITIALIZER;
static struct pad_ctl_view g_view;
static atomic_int g_reading = 1, g_quit;
static atomic_uint g_last_buttons, g_or_buttons;
static atomic_int g_last_lx;
static atomic_int g_sys_reading = 1;
static atomic_uint g_last_sys, g_or_sys, g_sys_reads, g_sys_home;  /* the loop's system-buttons reads */
static uint32_t g_fb[80 * 32];          /* a 64 x 32 "scanout" at a pitch of 80 pixels */
/* the overlay plane the loop hands with each copy: a 16 x 8 ARGB8888 buffer at a pitch of 20 pixels */
static uint32_t g_ovpx[20 * 8];
static struct pad_ctl_plane g_ov;       /* under g_view_mu */
static atomic_int g_ov_draw_reads;      /* the next N overlay reads see the launcher draw into the buffer */

static void test_after_ov_read(const uint32_t *px)
{
	if (atomic_load(&g_ov_draw_reads) > 0) {
		atomic_fetch_sub(&g_ov_draw_reads, 1);
		pad_ctl_overlay_drawing(px);
	}
}

static void *loop(void *arg)
{
	(void)arg;
	while (!atomic_load(&g_quit)) {
		pthread_mutex_lock(&g_view_mu);
		pad_ctl_turn(&g_view, pc_mono_ns());
		pthread_mutex_unlock(&g_view_mu);
		if (atomic_load(&g_reading)) {
			struct ariel_pad_data d[ARIEL_PAD_QUEUE_MAX];
			const int n = pad_ctl_read(NULL, d, ARIEL_PAD_QUEUE_MAX);
			for (int i = 0; i < n; i++)
				atomic_fetch_or(&g_or_buttons, d[i].buttons);
			if (n > 0) {
				atomic_store(&g_last_buttons, d[n - 1].buttons);
				atomic_store(&g_last_lx, d[n - 1].left_x);
			}
			struct ariel_pad_data s;
			pad_ctl_read_state(NULL, &s);
			atomic_fetch_or(&g_or_buttons, s.buttons);
			if (atomic_load(&g_sys_reading)) {
				const uint32_t sys = pad_ctl_system_buttons(NULL);
				atomic_store(&g_last_sys, sys);
				atomic_fetch_or(&g_or_sys, sys);
				atomic_fetch_add(&g_sys_reads, 1);
				if (sys & ARIEL_PAD_SYSTEM_HOME)
					atomic_fetch_add(&g_sys_home, 1);
			}
		}
		pthread_mutex_lock(&g_view_mu);
		const struct pad_ctl_plane ov = g_ov;
		pad_ctl_frame_copy(g_fb, 64, 32, 80, &ov);
		pthread_mutex_unlock(&g_view_mu);
		nanosleep(&(struct timespec){ 0, 10000000 }, NULL);
	}
	return NULL;
}

static atomic_int g_ended;
static void test_end(void)
{
	atomic_store(&g_ended, 1);
}

static int send_cmd(const char *cmd, char *reply, size_t n)
{
	const int r = ariel_pad_control_request(g_pc.sock, cmd, reply, n);
	printf("  > %s\n  < %s\n", cmd, reply);
	return r;
}

static void sleep_ms(unsigned ms)
{
	nanosleep(&(struct timespec){ ms / 1000u, (long)(ms % 1000u) * 1000000L }, NULL);
}

/* `frame` asked, its .bin read back whole into out (the size of g_fb). false: an error reply or no file */
static bool frame_fetch(uint32_t *out, char *reply, size_t n)
{
	send_cmd("frame", reply, n);
	char path[256] = "";
	if (sscanf(reply, "ok %255s ", path) != 1)
		return false;
	FILE *f = fopen(path, "rb");
	if (!f)
		return false;
	static uint32_t back[sizeof g_fb / sizeof g_fb[0] + 1];
	const bool ok = fread(back, 1, sizeof back, f) == sizeof g_fb;
	fclose(f);
	memcpy(out, back, sizeof g_fb);
	return ok;
}

/* the expected screen, written apart from pad_ctl.h: the kernel's "Pre-multiplied" equation with plane alpha 1,
 * out = fg + (1 - fg.alpha) * bg per colour channel (linux drm_blend.c:162-168), in real numbers rounded to the
 * nearest; the primary's X byte kept; only the primary's 64 x 32 pixels, the pitch's padding as it was */
static void expect_composed(uint32_t *img, const uint32_t *ov, unsigned ow, unsigned oh, unsigned opitch, int x, int y)
{
	for (int py = 0; py < 32; py++)
		for (int px = 0; px < 64; px++) {
			const int ox = px - x, oy = py - y;
			if (ox < 0 || oy < 0 || ox >= (int)ow || oy >= (int)oh)
				continue;
			const uint32_t fg = ov[oy * (int)opitch + ox], bg = img[py * 80 + px];
			const double a = (double)(fg >> 24) / 255.0;
			uint32_t o = bg & 0xff000000u;
			for (int s = 0; s < 24; s += 8) {
				double c = (double)(fg >> s & 0xff) + (1.0 - a) * (double)(bg >> s & 0xff);
				long v = lround(c);
				o |= (uint32_t)(v > 255 ? 255 : v) << s;
			}
			img[py * 80 + px] = o;
		}
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	check_sources(argc, argv);

	char dir[96], file[128], reply[1024], detail[1200];
	snprintf(dir, sizeof dir, "/tmp/pad_ctl_test-%d", (int)getpid());
	snprintf(file, sizeof file, "%s/launcher-control", dir);
	mkdir(dir, 0700);
	unlink(file);
	g_pc.file = file;
	g_pc.idle_ms = 2000;    /* above the 1.2 s Home hold below */
	g_pc.real_read = fake_read;
	g_pc.real_state = fake_state;
	g_pc.real_system = fake_system;
	g_pc.end = test_end;
	real_set(0, ARIEL_PAD_STICK_REST, ARIEL_PAD_STICK_REST);
	g_real.connected = true;
	g_real.connected_count = 1;

	/* closed: the wrapper is the SDK's read */
	real_set(ARIEL_PAD_BUTTON_SQUARE, 40, ARIEL_PAD_STICK_REST);
	struct ariel_pad_data d[4];
	const int n0 = pad_ctl_read(NULL, d, 4);
	snprintf(detail, sizeof detail, "%d record(s), buttons %#x, left x %u", n0, n0 > 0 ? d[0].buttons : 0,
	         n0 > 0 ? d[0].left_x : 0);
	check(n0 == 1 && d[0].buttons == ARIEL_PAD_BUTTON_SQUARE && d[0].left_x == 40, "closed: the SDK's read as it is",
	      detail);
	real_set(0, ARIEL_PAD_STICK_REST, ARIEL_PAD_STICK_REST);

	/* the screen `status` describes: the Library, its second title focused */
	snprintf(g_titles[0].name, sizeof g_titles[0].name, "Alpha");
	snprintf(g_titles[1].name, sizeof g_titles[1].name, "Beta \"Two\"");
	snprintf(g_titles[2].name, sizeof g_titles[2].name, "Gamma");
	g_st.sec = SEC_LIBRARY;
	g_st.zone = ZONE_CONTENT;
	g_st.lsel = 1;
	g_view = (struct pad_ctl_view){ .st = &g_st, .titles = g_titles, .nt = 3, .flips = 7 };

	/* the opt-in: no file, nothing; the file, open at the next look (about once a second) */
	char sock[128];
	snprintf(sock, sizeof sock, "/tmp/ariel-ctl-%d/sock", (int)getpid());
	struct stat sb;
	const uint64_t t0 = pc_mono_ns();
	pad_ctl_turn(&g_view, t0);
	check(!pad_ctl_open() && stat(sock, &sb), "optin: no file, no --pad-control: closed", NULL);
	const int fd = open(file, O_WRONLY | O_CREAT, 0600);
	if (fd >= 0)
		close(fd);
	pad_ctl_turn(&g_view, t0 + 500000000ull);
	check(!pad_ctl_open(), "optin: the file, 0.5 s after the last look: not looked for yet", NULL);
	pad_ctl_turn(&g_view, t0 + PAD_CTL_CHECK_NS);
	snprintf(detail, sizeof detail, "socket %s %s", sock, stat(sock, &sb) ? "missing" : "there");
	check(pad_ctl_open() && !stat(sock, &sb) && S_ISSOCK(sb.st_mode) && !strcmp(g_pc.sock, sock),
	      "optin: the file seen at the next look opens the channel", detail);
	if (!pad_ctl_open()) {
		printf("pad_ctl_test: %u checks, %u bad (the channel never opened: the rest not run)\n", g_checks, g_bad);
		return 1;
	}

	pthread_t th;
	pthread_create(&th, NULL, loop, NULL);
	sleep_ms(50);

	/* a press: held until a read saw it, the reply naming the record */
	atomic_store(&g_or_buttons, 0);
	send_cmd("press cross", reply, sizeof reply);
	unsigned rec = 0;
	double rt = 0;
	const bool read = sscanf(reply, "ok read record %u t=%lf", &rec, &rt) == 2 && rec > 0;
	snprintf(detail, sizeof detail, "reply \"%s\"; buttons seen by the loop %#x", reply, atomic_load(&g_or_buttons));
	check(read && (atomic_load(&g_or_buttons) & ARIEL_PAD_BUTTON_CROSS), "press: cross read, the record named", detail);
	check(rec <= ariel_pad_reads(), "press: the record within the reads counted", NULL);

	/* Home: the system-buttons read, never a record */
	atomic_store(&g_or_buttons, 0);
	atomic_store(&g_or_sys, 0);
	send_cmd("press home", reply, sizeof reply);
	rec = 0;
	const bool hread = sscanf(reply, "ok read record %u t=%lf", &rec, &rt) == 2;
	snprintf(detail, sizeof detail, "reply \"%s\"; system buttons seen %#x, record buttons seen %#x", reply,
	         atomic_load(&g_or_sys), atomic_load(&g_or_buttons));
	check(hread && (atomic_load(&g_or_sys) & ARIEL_PAD_SYSTEM_HOME), "home: press home seen by the system-buttons read",
	      detail);
	check(!(atomic_load(&g_or_buttons) & (ARIEL_PAD_CONTROL_HOME | ARIEL_PAD_SYSTEM_HOME)),
	      "home: never in a record's buttons", detail);
	sleep_ms(60);
	snprintf(detail, sizeof detail, "system buttons %#x", atomic_load(&g_last_sys));
	check(!(atomic_load(&g_last_sys) & ARIEL_PAD_SYSTEM_HOME), "home: up again after the press", detail);
	/* held until the system read saw it: records read, the system buttons not */
	atomic_store(&g_sys_reading, 0);
	const uint64_t thome = pc_mono_ns();
	send_cmd("press home", reply, sizeof reply);
	const double hel = (double)(pc_mono_ns() - thome) / 1e9;
	snprintf(detail, sizeof detail, "reply \"%s\" after %.2f s", reply, hel);
	check(!strcmp(reply, "not-read") && hel >= 1.9, "home: not-read while only records are read", detail);
	atomic_store(&g_sys_reading, 1);
	/* the close gesture: Home held 1.2 s (launcher.c: a 1.0 s hold closes the title), down at every system read */
	send_cmd("hold home", reply, sizeof reply);
	const bool hold_ok = !strcmp(reply, "ok");
	sleep_ms(60);
	atomic_store(&g_sys_reads, 0);
	atomic_store(&g_sys_home, 0);
	sleep_ms(1200);
	const unsigned sr = atomic_load(&g_sys_reads), sh = atomic_load(&g_sys_home);
	send_cmd("release", reply, sizeof reply);
	snprintf(detail, sizeof detail, "hold %s; %u of %u system reads in 1.2 s with Home down", hold_ok ? "ok" : "refused",
	         sh, sr);
	check(hold_ok && sr >= 50 && sh == sr, "home: hold home seen down at every read for 1.2 s", detail);
	sleep_ms(60);
	snprintf(detail, sizeof detail, "system buttons %#x", atomic_load(&g_last_sys));
	check(!(atomic_load(&g_last_sys) & ARIEL_PAD_SYSTEM_HOME), "home: release, up again", detail);
	/* the real Home stays live: OR'd */
	atomic_store(&g_real_sys, ARIEL_PAD_SYSTEM_HOME);
	sleep_ms(60);
	snprintf(detail, sizeof detail, "system buttons %#x", atomic_load(&g_last_sys));
	check(atomic_load(&g_last_sys) & ARIEL_PAD_SYSTEM_HOME, "merge: the real Home with nothing injected", detail);
	atomic_store(&g_real_sys, 0);
	sleep_ms(60);

	/* the merge: buttons OR'd, a stick off rest wins, the real one's otherwise */
	real_set(ARIEL_PAD_BUTTON_SQUARE, 30, ARIEL_PAD_STICK_REST);
	send_cmd("hold triangle", reply, sizeof reply);
	sleep_ms(60);
	unsigned b = atomic_load(&g_last_buttons);
	snprintf(detail, sizeof detail, "real square + injected triangle: %#x", b);
	check(b == (ARIEL_PAD_BUTTON_SQUARE | ARIEL_PAD_BUTTON_TRIANGLE), "merge: buttons real OR injected", detail);
	int lx = atomic_load(&g_last_lx);
	snprintf(detail, sizeof detail, "real left x 30, injected at rest: %d", lx);
	check(lx == 30, "merge: an injected stick at rest leaves the real one", detail);
	send_cmd("stick L 200 128", reply, sizeof reply);
	sleep_ms(60);
	lx = atomic_load(&g_last_lx);
	snprintf(detail, sizeof detail, "real left x 30, injected 200: %d", lx);
	check(lx == 200, "merge: an injected stick off rest wins", detail);
	send_cmd("release", reply, sizeof reply);
	send_cmd("stick L 128 128", reply, sizeof reply);
	sleep_ms(60);
	b = atomic_load(&g_last_buttons);
	lx = atomic_load(&g_last_lx);
	snprintf(detail, sizeof detail, "buttons %#x, left x %d", b, lx);
	check(b == ARIEL_PAD_BUTTON_SQUARE && lx == 30, "merge: released, the real pad alone", detail);
	real_set(0, ARIEL_PAD_STICK_REST, ARIEL_PAD_STICK_REST);

	/* not-read: no read for 2 s */
	atomic_store(&g_reading, 0);
	const uint64_t tn = pc_mono_ns();
	send_cmd("press circle", reply, sizeof reply);
	const double el = (double)(pc_mono_ns() - tn) / 1e9;
	snprintf(detail, sizeof detail, "reply \"%s\" after %.2f s", reply, el);
	check(!strcmp(reply, "not-read") && el >= 1.9, "not-read: no read within 2 s", detail);
	atomic_store(&g_reading, 1);

	/* the idle timeout: no command for idle_ms, the pad back at rest */
	send_cmd("hold r1", reply, sizeof reply);
	sleep_ms(60);
	const bool held = atomic_load(&g_last_buttons) & ARIEL_PAD_BUTTON_R1;
	sleep_ms(g_pc.idle_ms + 400);
	b = atomic_load(&g_last_buttons);
	snprintf(detail, sizeof detail, "held: %s; after %u ms idle the loop reads %#x", held ? "yes" : "no",
	         g_pc.idle_ms + 400, b);
	check(held && b == 0, "idle: back at rest", detail);

	/* status: the screen, the focus, no title */
	send_cmd("status", reply, sizeof reply);
	check(!strncmp(reply, "ok t=", 5) && strstr(reply, " flips=7 ") && strstr(reply, " screen=library ") &&
	      strstr(reply, " zone=content ") && strstr(reply, " layer=- ") && strstr(reply, " focus=1 ") &&
	      strstr(reply, " item=\"Beta 'Two'\" ") && strstr(reply, " menu=- ") && strstr(reply, " title=- ") &&
	      strstr(reply, " pad=connected ") && strstr(reply, " reads="), "status: the Library, its title 1 focused",
	      reply);
	/* Home's row in its own order: position 0 is title 2 */
	static const unsigned hord[3] = { 2, 0, 1 };
	pthread_mutex_lock(&g_view_mu);
	g_st.sec = SEC_HOME;
	g_st.sel = 0;
	g_st.hord = hord;
	pthread_mutex_unlock(&g_view_mu);
	sleep_ms(40);
	send_cmd("status", reply, sizeof reply);
	check(strstr(reply, " screen=home ") && strstr(reply, " focus=0 ") && strstr(reply, " item=\"Gamma\" "),
	      "status: Home, its row's first place (title 2)", reply);

	/* the bell (notifications step 5): on the bar after Power (focus 4), its panel's places, over a title the Home
	 * menu's bell and panel */
	static struct notif_store ns;
	notif_init(&ns, NOTIF_DISPLAY_MS);
	const uint32_t nid = notif_post(&ns, NOTIF_T_COPIES, NOTIF_RESULT, 0, NULL, "Copy", "Copy \"done\"", 1000);
	struct { unsigned at, sel, asel; const char *want; } places[] = {
		{ NL_LIST, 1, 0, " layer=notif-list focus=1 item=\"Copy 'done'\" " },
		{ NL_OPEN, 1, 0, " layer=notif-open focus=1 item=\"Copy 'done'\" " },
		{ NL_MENU, 1, 0, " layer=notif-options focus=0 item=\"Delete All Notifications\" " },
		{ NL_ASK, 1, 1, " layer=notif-delete-all focus=1 item=\"Delete All\" " },
	};
	pthread_mutex_lock(&g_view_mu);
	g_st.nstore = &ns;
	g_st.zone = ZONE_BAR;
	g_st.bell_on = true;
	pthread_mutex_unlock(&g_view_mu);
	sleep_ms(40);
	send_cmd("status", reply, sizeof reply);
	check(nid && strstr(reply, " zone=bar layer=- focus=4 item=\"Notifications\" "), "bell: on the bar, after Power",
	      reply);
	for (unsigned i = 0; i < sizeof places / sizeof places[0]; i++) {
		pthread_mutex_lock(&g_view_mu);
		g_st.nlp = true;
		g_st.nl = (struct nl_ui){ .at = places[i].at, .sel = places[i].sel, .sel_id = nid, .open_id = nid,
		                          .asel = places[i].asel };
		pthread_mutex_unlock(&g_view_mu);
		sleep_ms(40);
		send_cmd("status", reply, sizeof reply);
		check(strstr(reply, places[i].want), "bell: its panel's place, focused row and name", reply);
	}
	static struct home_menu bm;
	hm_init(&bm, "Gamma", 2);
	bm.view = HM_MENU;
	bm.bell = true;
	pthread_mutex_lock(&g_view_mu);
	g_st.nlp = g_st.bell_on = false;
	g_st.zone = ZONE_CONTENT;
	g_st.nl = (struct nl_ui){ 0 };
	g_view = (struct pad_ctl_view){ .screen = "title", .menu = &bm, .title_pid = 4242, .title_name = "Gamma", .flips = 8 };
	pthread_mutex_unlock(&g_view_mu);
	sleep_ms(40);
	send_cmd("status", reply, sizeof reply);
	check(strstr(reply, " menu=menu:bell "), "bell: over a title, the Home menu's bell focused", reply);
	pthread_mutex_lock(&g_view_mu);
	bm.view = HM_LIST;
	bm.nlv.at = NL_OPEN;
	bm.nlv.sel = 1;
	pthread_mutex_unlock(&g_view_mu);
	sleep_ms(40);
	send_cmd("status", reply, sizeof reply);
	check(strstr(reply, " menu=notif-open:1 "), "bell: over a title, its panel with a notification opened", reply);
	pthread_mutex_lock(&g_view_mu);
	g_st.nstore = NULL;
	g_view = (struct pad_ctl_view){ .st = &g_st, .titles = g_titles, .nt = 3, .flips = 7 };
	pthread_mutex_unlock(&g_view_mu);
	sleep_ms(40);

	/* frame: the launcher's buffer, ariel-run's format */
	for (unsigned i = 0; i < sizeof g_fb / sizeof g_fb[0]; i++)
		g_fb[i] = 0xff000000u | (i * 2654435761u >> 8);
	send_cmd("frame", reply, sizeof reply);
	char path[256] = "", layout[16] = "", pf[32] = "";
	unsigned fw = 0, fh = 0, fp = 0;
	unsigned long long bytes = 0, ms = 0;
	const int got = sscanf(reply, "ok %255s %u %u %15s %u %31s %llu %llu copy_ms=", path, &fw, &fh, layout, &fp, pf,
	                       &bytes, &ms);
	bool same = false;
	FILE *f = got == 8 ? fopen(path, "rb") : NULL;
	if (f) {
		static uint32_t back[sizeof g_fb / sizeof g_fb[0] + 1];
		same = fread(back, 1, sizeof back, f) == sizeof g_fb && !memcmp(back, g_fb, sizeof g_fb);
		fclose(f);
	}
	char want_path[128];
	snprintf(want_path, sizeof want_path, "/tmp/ariel-ctl-%d/frame-1.bin", (int)getpid());
	check(got == 8 && !strcmp(path, want_path) && fw == 64 && fh == 32 && !strcmp(layout, "linear") && fp == 80 &&
	      !strcmp(pf, "0x8000000000000000") && bytes == sizeof g_fb && same, "frame: the buffer written, its reply", reply);
	char txt[300] = "", want_txt[200];
	snprintf(path + strlen(path) - 4, 5, ".txt");
	f = fopen(path, "rb");
	if (f) {
		if (!fgets(txt, sizeof txt, f))
			txt[0] = 0;
		fclose(f);
	}
	snprintf(want_txt, sizeof want_txt, "frame-1.bin 64 32 linear 80 0x8000000000000000 %zu %llu\n", sizeof g_fb, ms);
	check(!strcmp(txt, want_txt), "frame: its .txt, one frames.txt line", txt);

	/* the overlay plane over the launcher's screen: composed as the display shows it. The primary one colour
	 * (R 200, G 100, B 50), its pitch's padding another; the overlay 16 x 8 at (10, 5): an opaque pixel, a
	 * transparent one, a half-alpha premultiplied one (alpha 128: R 64, G 32, B 16), the rest transparent */
	static uint32_t img[sizeof g_fb / sizeof g_fb[0]], want[sizeof g_fb / sizeof g_fb[0]];
	pthread_mutex_lock(&g_view_mu);
	for (unsigned i = 0; i < sizeof g_fb / sizeof g_fb[0]; i++)
		g_fb[i] = i % 80 < 64 ? 0xffc86432u : 0x5a5a5a5au;
	memset(g_ovpx, 0, sizeof g_ovpx);
	g_ovpx[0] = 0xff112233u;
	g_ovpx[1] = 0x00000000u;
	g_ovpx[2] = 0x80402010u;
	g_ovpx[7 * 20 + 15] = 0xff0000ffu;      /* its last pixel: (25, 12) */
	g_ov = (struct pad_ctl_plane){ .px = g_ovpx, .w = 16, .h = 8, .pitch_px = 20, .x = 10, .y = 5, .visible = true };
	memcpy(want, g_fb, sizeof g_fb);
	pthread_mutex_unlock(&g_view_mu);
	expect_composed(want, g_ovpx, 16, 8, 20, 10, 5);
	bool fok = frame_fetch(img, reply, sizeof reply);
	snprintf(detail, sizeof detail, "(10, 5) %#x want 0xff112233, (11, 5) %#x want 0xffc86432, (12, 5) %#x want "
	         "0xffa45229, (25, 12) %#x, (0, 0) %#x; reply %s", img[5 * 80 + 10], img[5 * 80 + 11], img[5 * 80 + 12],
	         img[12 * 80 + 25], img[0], reply);
	check(fok && img[5 * 80 + 10] == 0xff112233u, "overlay: an opaque pixel replaces the primary's", detail);
	check(fok && img[5 * 80 + 11] == 0xffc86432u, "overlay: a transparent pixel leaves the primary's", detail);
	/* 64 + 200 * 127/255 = 163.6 -> 164 (0xa4); 32 + 100 * 127/255 = 81.8 -> 82 (0x52); 16 + 50 * 127/255 = 40.9 ->
	 * 41 (0x29). Not premultiplied ("Coverage") would give R 32 + 100 = 132 */
	check(fok && img[5 * 80 + 12] == 0xffa45229u, "overlay: half alpha blended premultiplied", detail);
	check(fok && img[0] == 0xffc86432u && img[12 * 80 + 25] == 0xff0000ffu,
	      "overlay: at its offset (10, 5), the primary's (0, 0) untouched", detail);
	check(fok && !memcmp(img, want, sizeof img), "overlay: the whole frame as composed by the kernel's equation",
	      detail);

	/* clipped: at (56, 28) only its 8 x 4 top-left part is on the primary; the padding (x 64..79) untouched */
	pthread_mutex_lock(&g_view_mu);
	g_ovpx[3 * 20 + 7] = 0xff00ff00u;       /* (63, 31) */
	g_ovpx[0 * 20 + 8] = 0xffffffffu;       /* (64, 28): off the primary, in its padding were it drawn */
	g_ov.x = 56, g_ov.y = 28;
	memcpy(want, g_fb, sizeof g_fb);
	pthread_mutex_unlock(&g_view_mu);
	expect_composed(want, g_ovpx, 16, 8, 20, 56, 28);
	fok = frame_fetch(img, reply, sizeof reply);
	snprintf(detail, sizeof detail, "(63, 31) %#x, (64, 28) padding %#x, (56, 28) %#x; reply %s", img[31 * 80 + 63],
	         img[28 * 80 + 64], img[28 * 80 + 56], reply);
	check(fok && img[31 * 80 + 63] == 0xff00ff00u && img[28 * 80 + 64] == 0x5a5a5a5au && img[28 * 80 + 56] == 0xff112233u &&
	      !memcmp(img, want, sizeof img), "overlay: clipped at the primary's edge, the padding untouched", detail);

	/* the plane off: the primary alone */
	pthread_mutex_lock(&g_view_mu);
	g_ov.visible = false;
	pthread_mutex_unlock(&g_view_mu);
	fok = frame_fetch(img, reply, sizeof reply);
	check(fok && !memcmp(img, g_fb, sizeof img), "overlay: the plane off, the primary alone", reply);

	/* the launcher draws into the overlay's buffer while the writer reads it: the read retaken from the next flip;
	 * every try drawn into, the frame refused (no frame with a torn overlay) */
	pthread_mutex_lock(&g_view_mu);
	g_ov.visible = true, g_ov.x = 10, g_ov.y = 5;
	memcpy(want, g_fb, sizeof g_fb);
	pthread_mutex_unlock(&g_view_mu);
	expect_composed(want, g_ovpx, 16, 8, 20, 10, 5);
	atomic_store(&g_ov_draw_reads, 1);
	fok = frame_fetch(img, reply, sizeof reply);
	snprintf(detail, sizeof detail, "drawn into during 1 read; reply %s", reply);
	check(fok && atomic_load(&g_ov_draw_reads) == 0 && !memcmp(img, want, sizeof img),
	      "overlay: drawn into during its read, retaken at the next flip", detail);
	atomic_store(&g_ov_draw_reads, 100);
	fok = frame_fetch(img, reply, sizeof reply);
	const int left = atomic_load(&g_ov_draw_reads);
	atomic_store(&g_ov_draw_reads, 0);
	snprintf(detail, sizeof detail, "%d reads drawn into; reply %s", 100 - left, reply);
	check(!fok && 100 - left == (int)PC_FR_OV_TRIES + 1 && strstr(reply, "the overlay was drawn into while it was read"),
	      "overlay: drawn into at every read, refused after the bound", detail);

	/* a title on the screen: status names it, frame refused */
	pthread_mutex_lock(&g_view_mu);
	g_view = (struct pad_ctl_view){ .screen = "title", .title_pid = 4242, .title_name = "Gamma", .flips = 9 };
	pthread_mutex_unlock(&g_view_mu);
	sleep_ms(40);
	send_cmd("status", reply, sizeof reply);
	check(strstr(reply, " screen=title ") && strstr(reply, " title=4242:\"Gamma\" ") && strstr(reply, " focus=- "),
	      "status: a title on the screen", reply);
	send_cmd("frame", reply, sizeof reply);
	check(!strcmp(reply, "error title on screen: not available"), "frame: refused while a title is on the screen",
	      reply);
	/* the overlay is still on (the HUD's plane over the title) and reachable: still refused, no overlay alone */
	check(g_ov.visible && g_ov.px && !strcmp(reply, "error title on screen: not available"),
	      "frame: refused with a title on the screen even with the overlay on", reply);

	/* end: the launcher's end */
	send_cmd("end", reply, sizeof reply);
	sleep_ms(20);
	check(!strcmp(reply, "ok end") && atomic_load(&g_ended), "end: the launcher's end called", reply);

	atomic_store(&g_quit, 1);
	pthread_join(th, NULL);
	ariel_pad_control_stop();
	ariel_pad_control_cleanup();
	char cdir[96];
	snprintf(cdir, sizeof cdir, "/tmp/ariel-ctl-%d", (int)getpid());
	check(stat(cdir, &sb) != 0, "cleanup: the channel's directory removed", cdir);
	unlink(file);
	rmdir(dir);
	printf("pad_ctl_test: %u checks, %u bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
