/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the performance HUD's model on the CPU (launcher/hud.h; sdk/PROPOSAL-frame-
 * telemetry.md 3A, TODO/now.md T3).
 *
 * The records of a scripted title at 60 Hz (period 16 666 667 ns): 600 pictures, every 10th one
 * held 3 vblanks instead of 1 (a frame the GPU finished late), each shown on its vblank with a
 * jitter of up to 50 us, each submitted 1 ms after the previous picture was shown (a title paced
 * by its flips), and one flip of the buffer already shown in between (not a picture). Every
 * expected value is computed here from the script, not with frame_ring.h's statistics.
 *
 * Checks: level 1's count over the last second; level 2's slowest time (3 vblanks), its median
 * (1 vblank), its count of frames held 3; the graph's 240 bars, each one's vblanks, screen time
 * and title frame time against the script, finished pictures (MangoHud's way, 2026-11-17); the
 * text lines; the graph's line (MangoHud's frame_timing: the last 200 screen times, one foam-ink
 * line, no axes or grid) at the script's places on the scale 0..max(50 ms, the largest sample);
 * the title on time: the model and the drawing the same 5 and 16 ms after the last picture; the
 * picture on the screen late (hud.h: past median + 1/2 vblanks, 25.0 ms here): not late at
 * 25.000 ms, late at 25.001; a stall of 1.5 s: the model moves (0 fps, the head time 1.5 s, the
 * last bar live at 1.5 s, the finished bars one older) and the drawing with it; 1 us before the
 * next picture the live sample and, 5 ms after it, the finished one differ by that 1 us (no jump);
 * once the next picture is shown the 1.5 s sample is at the top with the 16.7 ms ones 1 px over
 * the bottom (the scale grown to it), and two long samples (1.5 s, 300 ms) at different rows;
 * the levels' gating. GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md, step 2): each picture's
 * GPU time scripted (6 to 12 ms, one in 50 unknown, the flip of the buffer already shown 2 ms):
 * level 2's p50 / p99 / max against a sort of the script's, the picture on the screen's, each bar's
 * own (control: the next picture's, HUD_CTL_GPU_NEXT).
 * Controls (each must be seen failing): the bars timed by the submissions (HUD_CTL_SUBMIT: one
 * picture off, so the held-3 bars land on the wrong pictures); the picture on the screen live at
 * all times (HUD_CTL_PENDING: the model and the drawing move between two pictures of the title on
 * time); never live (HUD_CTL_FINISHED, the model of the morning: the stall leaves it as it was);
 * the fixed 0..50 ms scale with the 49.9 clamp (HUD_DRAW_CTL_FIXED: the two long samples on one
 * row, the plateau the author saw on the board).
 *
 * The drawing (the three columns the author chose on 2026-12-18; the HUD's own table font/hud.afn:
 * Lead 40/600, Value 24/600, Unit 24/400, Group 18/600): the plates' sizes (level 1 "000 fps", 32 px,
 * "000 °C" plus the padding, 90 high; level 2 780 x 197; level 3 780 x 345), deep-trench at .80 with
 * no edge, transparent outside; the text inside the padding; the columns' heads, a 3 px rule and the
 * name in the group's hue and that hue nowhere else; the warning, amber on the heat lead at 5 C under
 * the user's limit and not at 6, nowhere else, none with no known limit; "limited" after the clock,
 * never warm; every value at a fixed x as its digits change (level 1's temperature after the widest
 * "000 fps"); the trace (the line in the frame hue at the script's places, the GPU time's area, the
 * 33.3 ms reference across it, nothing else in its box); the caption's two parts apart at their widest
 * values; colour means late: no coral while the title is on time, the last screen time, the caption's
 * count and max and the live segment in it while late, nothing else; no data, "--" in tide-dim.
 * Controls: the heads in tide-dim (HUD_DRAW_CTL_ONE_HUE), the warning only at the limit
 * (HUD_DRAW_CTL_WARN_AT), level 1's temperature following the FPS (HUD_DRAW_CTL_FLOW), the late state
 * in plain inks (HUD_DRAW_CTL_ONE_INK), the area from the screen time (HUD_DRAW_CTL_GPU_SCREEN), the
 * area of a model giving each bar the next picture's GPU time (HUD_CTL_GPU_NEXT).
 *
 * hud_draw8 (the launcher's per-picture drawing: the kept panel, the 8-bit mode) against hud_draw at
 * every level, in and after a stall and with no data: every channel within 2 / 255; its time per
 * call printed (this machine's CPU, not the board's). Control: the kept panel not redrawn when the
 * level's panel size changes (HUD_DRAW_CTL_STALE_PANEL) must be seen differing.
 *
 * The launcher's HUD thread (launcher/hud_live.h), one turn at a time on a scripted ring written
 * into a stand-in shown buffer: nothing before the title sets up its block, nor after it with no
 * picture yet (the launch screen is loading); a redraw on new records, none 1 ms later, one per vblank period
 * with no record (the late state counting through a 1.5 s hold); the level changed on the status
 * page drawn at once, a smaller level leaving nothing of a larger one, off written transparent
 * once, a level outside 0..3 taken as off; every drawing equal to hud_draw8 of the ring's model,
 * nothing written past the rectangle. Controls: no redraw without a record
 * (HUD_LIVE_CTL_NO_IDLE), only the panel copied (HUD_LIVE_CTL_PANEL_ONLY), the HUD drawn as soon as the
 * block is set up (HUD_LIVE_CTL_EARLY).
 *
 * The launch screen's loading bar in the same thread (hud_live_loading; launcher/launch.h), in a box of
 * the stand-in buffer beside the HUD's rectangle: nothing before the block is set up; once it is, with no
 * picture, the box written each vblank period and equal to launch_seg's segment at that time (empty at
 * the start, inside the track half a sweep later), not 1 ms later; at the first frame record the box
 * written transparent once and never again; nothing written outside the box. Control: the bar kept
 * after the first picture (HUD_LIVE_CTL_LOAD_KEPT).
 *
 * The Home menu's layer in the same thread (TODO/now.md M3), over a stand-in 1920 x 1080 shown buffer
 * with the title's records and the menu's rules driven as the launcher's loop does: at each step
 * (opened over the HUD, the title's next picture, the HUD row raised to the graph, the question,
 * Keep playing) every pixel of the screen against the menu drawn alone with the HUD of the ring's
 * model under it (menu + HUD x (1 - menu alpha), computed in doubles here), nothing past the
 * rows; closed, the veil gone and the HUD alone; then nothing written. The longest turn printed
 * (this machine). Controls: the HUD copied over the menu raw (HUD_LIVE_CTL_HUD_RAW), the layer
 * not written at the closing (HUD_LIVE_CTL_MENU_ONCE).
 *
 * A title's on-screen keyboard in the same layer (K3 1c, part c2; hud_live_osk_set), the same stand-in
 * buffer: a text field opened (the screen every pixel the keyboard drawn alone, osk_draw, the HUD
 * hidden); nothing drawn 1 ms later; the caret's blink at the time the drawing returned
 * (drawn again, the screen moved, equal to the reference then); a letter typed drawn at once; Home
 * over it (the menu drawn over the keyboard, the HUD hidden); Resume (the keyboard as before);
 * the keyboard closed (written once more transparent, the HUD alone); then nothing, no blink pending.
 * The HUD hidden under the keyboard (the author's rule, 2026-11-24): its rectangle the layer alone while
 * the keyboard is up, the HUD back once it closes.
 * Controls: HUD_LIVE_CTL_HUD_RAW, HUD_LIVE_CTL_MENU_UNDER (the keyboard over the menu),
 * HUD_LIVE_CTL_HUD_KEPT (the HUD composed under the keyboard),
 * HUD_LIVE_CTL_NO_BLINK (the caret stands), HUD_LIVE_CTL_MENU_ONCE (the keyboard left on the screen).
 * The keyboard moved (sdk/PROPOSAL-osk-move.md; hud_live_osk_move), the screen every pixel each time: to the
 * top left over the HUD's rectangle, with a strip open; one px further (the old place clean); the same place
 * handed again draws nothing, nor does a place with no keyboard up; the blink goes on from its own phase; a
 * panel of keys handed at another place (hud_live_osk_set); closed: nothing left. Controls:
 * HUD_LIVE_CTL_OSK_TRAIL, HUD_LIVE_CTL_OSK_FIXED, HUD_LIVE_CTL_OSK_EVERY. What one move of the panel costs on
 * this machine, copied and as a whole drawing, is printed, an indication: the board is not measured.
 * The move without a drawing (slide_run), a field with its strip open at 1920 and 2560 x 1080, 1280 x 720,
 * 2560 x 1440 and 3840 x 2160, a panel of keys at 1920 x 1080 and 1280 x 720: a chain of places (one px, overlapping up and down, diagonals, over
 * the HUD's rectangle, no overlap), each compared, the whole screen and the layer, with a second
 * struct hud_live that draws it all at that place; the shown buffer outside the rectangle around the two places
 * filled with a mark before each move and still marked after it; no drawing but the opening, a press handed with a move
 * and a blink due at a move, both right on the screen; nothing of the panel outside oskd_rect, and its four
 * sides reached. Controls: HUD_LIVE_CTL_OSK_ORDER, HUD_LIVE_CTL_OSK_TRAIL, HUD_LIVE_CTL_HUD_KEPT,
 * HUD_LIVE_CTL_OSK_WHOLE, HUD_LIVE_CTL_OSK_REDRAW, HUD_LIVE_CTL_OSK_STALE.
 * --png DIR also writes the keyboard over a stand-in title with the HUD, and the menu over it, at
 * 1920 x 1080 and 2560 x 1080 (osk-over-title-*, menu-over-osk-*).
 *
 * A title's message and error dialogs in the same layer (kinds 3 and 4; hud_live_msg_set), the same
 * stand-in buffer, the dialog host (launcher/dialog_host.h) fed from a page in memory: a Yes / No
 * message opened (the screen every pixel the message drawn alone, msg_draw with "Title A · message",
 * its veil in the layer, the HUD hidden under it, through the HUD's own redraw a vblank period later);
 * nothing drawn 1 ms later; the focus moved (a new generation: drawn again, the layer moved); Home over
 * it (the menu over the message, the HUD hidden); Resume (the message as before); chosen (closed:
 * written once more transparent, the HUD back); an error dialog opened ("Title A · error") and aborted
 * by the title (the layer cleared); then a closed state handed over again is no news: nothing drawn.
 * Controls: HUD_LIVE_CTL_MSG_OVER_MENU (the message over the menu), HUD_LIVE_CTL_HUD_KEPT (the HUD
 * composed under the message), HUD_LIVE_CTL_MENU_ONCE (the message left on the screen).
 *
 * A title's save data dialog in the same place (kind 5; hud_live_msg_set with hud_live_save_infos), the
 * same stand-in buffer: a list of 12 saves opened with their details handed over once (the screen
 * every pixel the list drawn alone, save_draw with "Title A · saved data" and the same details, its
 * veil in the layer, the HUD hidden under it, through the HUD's own redraw); nothing drawn 1 ms
 * later; the focus moved to the second save (the state alone handed: drawn again, the details not
 * copied again, the same request's details handed again no copy, the preview panel's pixels moved,
 * equal to the reference with the details); the focus on the tenth (the list scrolled, the thread's
 * scroll) then back on the sixth (the scroll kept: equal to the reference that keeps it, not to one
 * from 0); the layer set up anew as back from Home (hud_live_reset_menu, then the loop's dialog_show:
 * the details handed again, the scroll kept, every pixel); Home over it (the menu over the list, the
 * HUD hidden); Resume; the sixth chosen (answered OK with its name: the layer written once more
 * transparent, the HUD back); a progress bar request (mode 5, its one save's details) drawn alone,
 * its rate 40 then 70 (each drawn again at once, the fill longer: the layer moved, every pixel), then
 * aborted by the title (the layer cleared); then a closed state handed over again is no news.
 * Controls: HUD_LIVE_CTL_SAVE_OVER_MENU (the list over the menu), HUD_LIVE_CTL_HUD_KEPT (the HUD
 * composed under the list), HUD_LIVE_CTL_MENU_ONCE (the list left on the screen),
 * HUD_LIVE_CTL_SCROLL_RESET (the scroll dropped at the layer's reset), and the test's own: the details
 * never handed over (the loop's mistake: the drawing without them is seen).
 *
 * GPU % (launcher/hud.h, level 2): from the script with every fourth picture's GPU time taken away,
 * exactly the script's own sum of the GPU times of the pictures that carry one over the sum of THEIR
 * screen times, x 100, rounded, over level 2's 200 pictures; the window's edge (the picture just
 * before it and the one on the screen given 1 s of GPU time: GPU % unchanged); no GPU time in any
 * picture: not known. Controls: HUD_CTL_GPU_ALL (every picture's screen time in the denominator, known
 * with no GPU time), HUD_CTL_GPU_EDGE (the window one picture earlier). The HUD's text in the new
 * columns' grammar (hud_lines), the machine's readings known and not known ("--").
 *
 * The machine's readings in the HUD's thread (launcher/hud_live.h hud_live_machine): the temperature
 * from a temp1_input file in a temporary folder (its value; read at most once a second: the file
 * changed half a second later is not seen until a second has passed; a missing file and no path: not
 * known); the clock from a stand-in struct gclk and mutex (its applied clock; the limit copied; the
 * mutex held by the test: the turn returns without waiting and keeps the last copy, the new clock
 * taken a second after the release; not managed, or applied 0: not known); the CUs from scripted WGP
 * masks (counted once at the hand-over, 2 CUs a WGP, bits past the WGPs per SA ignored; no masks: not
 * known); the user's temperature limit from a gpu-clock-limit file in the same folder (85 with none, the
 * file's value once written; not known when the clock is not managed). Controls: HUD_LIVE_CTL_MACH_EVERY (read at every
 * turn), HUD_LIVE_CTL_TEMP_KEPT (a failed read keeps the value), HUD_LIVE_CTL_CLK_LOCK (the turn waits
 * for the mutex: seen still waiting after 300 ms, then released), HUD_LIVE_CTL_CLK_DROP (a busy mutex
 * drops the clock), HUD_LIVE_CTL_NO_LIMITED, HUD_LIVE_CTL_CLK_UNMANAGED, HUD_LIVE_CTL_CUS_WGPS,
 * HUD_LIVE_CTL_LIMIT_FIXED (the limit read as 85 whatever its file).
 *
 * The sizes and corners (launcher/hud_opacity.h; the author, 2026-12-19): Large's geometry is the macros and its
 * drawings (the eight hud_draw8 cases, hud_draw and hud_draw8) hash to what the code before the sizes gave (control:
 * the same cases at Medium); the plates 780 / 624 / 468 wide; each size draws only with its own styles of the table
 * (control: Medium with Large's, HUD_DRAW_CTL_LARGE_TYPE); every size's text inside its padding, each column's widest
 * row before the next column, the caption's parts apart; every size x level x corner on 2560 x 1080 and 1920 x 1080:
 * the plate's drawn pixels at its corner, 96 px from the side and 64 from the top or bottom, hud_draw8 the same
 * (control: HUD_DRAW_CTL_NO_ANCHOR); the size's and the position's files: defaults, round trips, refusals (control:
 * HUDO_CTL_ANY); in the thread, the rectangle moved to a new corner at once, its old place written back from the
 * layer, with and under the menu (control: HUD_LIVE_CTL_NO_MOVE).
 *
 * --png DIR writes the HUD over a stand-in title picture at 1920 x 1080 and 2560 x 1080: levels 1-3,
 * level 3 with no data, late, limited, warm, and over a bright sky (l1-1920.png .. l3-bright-2560.png);
 * at 2560 x 1080 each size at levels 2 and 3 (size-large-l2-2560.png ..) and Medium's level 3 at each
 * corner (corner-top-left-medium-l3-2560.png ..).
 *
 * Exit: 0 every check and control as expected, 1 otherwise.
 */
#define _GNU_SOURCE                     /* launcher/hud_live.h: the CPU affinity calls */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <math.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <zlib.h>

#include "launcher/hud_live.h"

#define P      16666667ull
#define NPIC   600u
#define T0     10000000000ull
#define MS     1000000ull

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static uint64_t vbl[NPIC], shown[NPIC], sub[NPIC];
static struct ariel_frame_rec rec[NPIC + 1], rec2[NPIC + 2];
static unsigned nrec, nrec2;
#define STALL_NS (1500 * MS)

/* the GPU time per frame of picture k (sdk/PROPOSAL-gpu-frame-time.md): 6 to 12 ms, unknown (0)
 * when k % 50 == 7; the flip of the buffer already shown 2 ms */
#define SAME_GPU_NS (2 * MS)
static uint32_t gpu_of(unsigned k)
{
	return k % 50u == 7u ? 0u : (uint32_t)((6u + k % 7u) * MS);
}

static void script(void)
{
	for (unsigned k = 0; k < NPIC; k++) {
		vbl[k] = k ? vbl[k - 1] + (k % 10u == 0 ? 3u : 1u) : 0;   /* picture k - 1 held 3 when k % 10 == 0 */
		const int64_t jit = ((int64_t)((k * 7919u) % 101u) - 50) * 1000;
		shown[k] = T0 + vbl[k] * P + (uint64_t)jit;
		sub[k] = k ? shown[k - 1] + 1 * MS : T0 - 5 * MS;
	}
	nrec = 0;
	for (unsigned k = 0; k < NPIC; k++) {
		struct ariel_frame_rec r = { .n = nrec, .submitted_ns = sub[k], .shown_ns = shown[k],
		                             .vblank_seq = (uint32_t)vbl[k], .held = k ? (uint32_t)(vbl[k] - vbl[k - 1]) : 0,
		                             .flags = ARIEL_FR_SCREEN, .index = (int32_t)(k & 1),
		                             .gpu_ns = gpu_of(k), .gpu_flags = gpu_of(k) ? ARIEL_FR_GPU : 0u };
		rec[nrec++] = r;
		if (k == 590) {                 /* the buffer already shown, asked again: no picture */
			struct ariel_frame_rec s = r;
			s.n = nrec;
			s.flags = ARIEL_FR_SCREEN | ARIEL_FR_SAME;
			s.submitted_ns += 2 * MS;
			s.shown_ns += P;
			s.held = 0;
			s.gpu_ns = SAME_GPU_NS;         /* its GPU work: in the statistics, not a bar */
			s.gpu_flags = ARIEL_FR_GPU;
			rec[nrec++] = s;
		}
	}
}

/* the script with the stall over: one more picture STALL_NS after the last one (90 vblanks) */
static void script_after_stall(void)
{
	memcpy(rec2, rec, sizeof rec[0] * nrec);
	nrec2 = nrec;
	struct ariel_frame_rec r = rec[nrec - 1];
	r.n = nrec2;
	r.submitted_ns = shown[NPIC - 1] + STALL_NS - 2 * MS;
	r.shown_ns = shown[NPIC - 1] + STALL_NS;
	r.vblank_seq += (uint32_t)(STALL_NS / P);
	r.held = (uint32_t)(STALL_NS / P);
	r.flags = ARIEL_FR_SCREEN;
	r.index ^= 1;
	rec2[nrec2++] = r;
}

/* every bar against the script: the last finished pictures, HUD_BARS of them, or HUD_BARS - 1
 * and then the live sample of the picture on the screen, live_ns on it (0: no live sample) */
static bool bars_match(const struct hud_model *m, unsigned *wrong, uint64_t live_ns)
{
	*wrong = 0;
	if (m->nbars != HUD_BARS)
		return false;
	const unsigned nf = live_ns ? HUD_BARS - 1 : HUD_BARS;
	const unsigned k0 = NPIC - 1 - nf;
	for (unsigned i = 0; i < nf; i++) {
		const unsigned k = k0 + i;
		const struct hud_bar *b = &m->bar[i];
		const bool ok = b->frame_ns == sub[k] - sub[k - 1] && b->held == vbl[k + 1] - vbl[k] &&
		                b->screen_ns == shown[k + 1] - shown[k] && !b->live;
		*wrong += !ok;
	}
	if (live_ns) {
		const struct hud_bar *b = &m->bar[HUD_BARS - 1];
		*wrong += !(b->live && b->held == 0 && b->screen_ns == live_ns && b->frame_ns == sub[NPIC - 1] - sub[NPIC - 2]);
	}
	return *wrong == 0;
}

/* the title on time: the model 5 ms and 16 ms after the last picture is the same */
static bool still_between_pictures(unsigned ctl)
{
	static struct hud_model a, b;
	hud_model_build(&a, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + 5 * MS, ctl);
	hud_model_build(&b, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + 16 * MS, ctl);
	return !memcmp(&a, &b, sizeof a) && a.fps > 0 && !a.late;
}

/* the stall as it happens: STALL_NS after the last picture the model is late, reads 0 fps, the
 * head time STALL_NS, the last bar live at STALL_NS, the finished bars one older */
static bool stall_live(unsigned ctl, unsigned *wrong)
{
	static struct hud_model m;
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + STALL_NS, ctl);
	const bool bars = bars_match(&m, wrong, STALL_NS);
	return m.late && m.fps == 0 && m.last_ns == STALL_NS && bars;
}

/* GPU time per frame: each finished bar carries its own picture's GPU time (known or not), against
 * the script; how many bars differ */
static unsigned gpu_bars_wrong(const struct hud_model *m)
{
	unsigned wrong = m->nbars != HUD_BARS;
	const unsigned k0 = NPIC - 1 - HUD_BARS;
	for (unsigned i = 0; i < m->nbars && i < HUD_BARS; i++) {
		const struct hud_bar *b = &m->bar[i];
		wrong += b->gpu_known != (gpu_of(k0 + i) != 0) || b->gpu_ns != gpu_of(k0 + i);
	}
	return wrong;
}

/* the script's GPU statistics over level 2's window (the last HUD_HISTORY pictures, the flip of the
 * buffer already shown inside it), computed here with a sort of its own */
static void gpu_script(unsigned *known, unsigned *flips, uint64_t *p50, uint64_t *p99, uint64_t *max)
{
	uint64_t v[HUD_HISTORY + 1];
	unsigned n = 0;
	for (unsigned k = NPIC - HUD_HISTORY; k < NPIC; k++)
		if (gpu_of(k))
			v[n++] = gpu_of(k);
	v[n++] = SAME_GPU_NS;
	for (unsigned i = 0; i < n; i++)
		for (unsigned j = i + 1; j < n; j++)
			if (v[j] < v[i]) {
				uint64_t t = v[i];
				v[i] = v[j];
				v[j] = t;
			}
	*known = n;
	*flips = HUD_HISTORY + 1;
	*p50 = v[(unsigned)(0.50 * (n - 1) + 0.5)];
	*p99 = v[(unsigned)(0.99 * (n - 1) + 0.5)];
	*max = v[n - 1];
}

/* ---- the drawing (launcher/hud_draw.h) ---- */

static struct hud_canvas cv;
static uint32_t img[HUD_H * HUD_W];

static uint32_t img8[HUD_H * HUD_W];

/* the largest channel difference between img (hud_draw) and img8 (hud_draw8), and how many pixels differ */
static unsigned diff8(unsigned *npx)
{
	unsigned worst = 0;
	*npx = 0;
	for (unsigned i = 0; i < HUD_H * HUD_W; i++) {
		unsigned d = 0;
		for (unsigned sh = 0; sh < 32; sh += 8) {
			const int a = (int)(img[i] >> sh & 0xff), b = (int)(img8[i] >> sh & 0xff);
			const unsigned e = (unsigned)(a > b ? a - b : b - a);
			d = e > d ? e : d;
		}
		*npx += d != 0;
		worst = d > worst ? d : worst;
	}
	return worst;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	*len = 0;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(n > 0 ? (size_t)n : 1u);
	if (p && fread(p, 1, (size_t)n, f) == (size_t)n)
		*len = (size_t)n;
	fclose(f);
	return p;
}

static void draw(const struct hud_model *m, unsigned ctl)
{
	cv.ctl = ctl;
	hud_draw(&cv, m);
	hud_store(&cv, img, HUD_W);
}

static uint32_t at(int x, int y) { return img[(size_t)y * HUD_W + (unsigned)x]; }

#define INK   0xFFEAF7F5u   /* foam-ink, opaque, premultiplied */
#define CORAL 0xFFF2726Bu   /* hud-held-3 */
#define AMBER 0xFFF2B84Bu   /* hud-held-2 */
#define FHUE  0xFF7CC4F4u   /* the frame column's hue: the trace's line */
static const uint32_t hues[HUD_NCOLS] = { 0xFF7CC4F4u, 0xFFB4A2F6u, 0xFFE3CFA2u };
#define GX(i) (HUD_GRAPH_X + (int)((unsigned)(i) * (unsigned)HUD_GRAPH_W / 200u))   /* sample i's column */
#define GH    (HUD_GRAPH_H - HUD_LINE_PX)                                             /* the line's travel */

/* a straight colour (rgb, alpha a) over a premultiplied pixel, computed here in doubles */
static uint32_t over(unsigned rgb, double a, uint32_t dst)
{
	const double da = (dst >> 24) / 255.0;
	uint32_t v = (uint32_t)lround(255 * (a + da * (1 - a))) << 24;
	for (int c = 0; c < 3; c++) {
		const double s = (rgb >> (16 - 8 * c) & 0xff), d = (dst >> (16 - 8 * c) & 0xff);
		v |= (uint32_t)lround(s * a + d * (1 - a)) << (16 - 8 * c);
	}
	return v;
}

/* the plate: deep-trench at .80 over nothing */
static uint32_t plate(void) { return over(0x020A10, 0.80, 0); }
/* the GPU time's area over the plate; the 33.3 ms reference over the plate and over the area */
static uint32_t area_px(void) { return over(0xB4A2F6, 0.38, plate()); }
static uint32_t ref_px(void) { return over(0xEAF7F5, 0.18, plate()); }
static uint32_t ref_area_px(void) { return over(0xEAF7F5, 0.18, area_px()); }

/* two pixels equal within 1 / 255 a channel (the canvas composes in floats) */
static bool near(uint32_t a, uint32_t b)
{
	for (unsigned sh = 0; sh < 32; sh += 8) {
		const int x = (int)(a >> sh & 0xff), y = (int)(b >> sh & 0xff);
		if (x - y > 1 || y - x > 1)
			return false;
	}
	return true;
}

/* the line against the script: the newest 200 finished pictures' screen times, sample i at x =
 * GX(i), its top row on 0..top over the graph's height less the 2 px line, top = the largest of
 * the 200 and at least 50 ms; both rows in the frame hue */
static bool line_matches(unsigned *wrong)
{
	*wrong = 0;
	const unsigned k0 = NPIC - 1 - 200;
	double top = 50.0;
	for (unsigned k = k0; k < k0 + 200; k++)
		top = (shown[k + 1] - shown[k]) / 1e6 > top ? (shown[k + 1] - shown[k]) / 1e6 : top;
	for (unsigned i = 0; i < 200; i++) {
		const unsigned k = k0 + i;
		const double ms = (shown[k + 1] - shown[k]) / 1e6;
		const int x = GX(i);
		const int y = HUD_GRAPH_Y + HUD_GRAPH_H - HUD_LINE_PX - (int)lround(ms / top * GH);
		*wrong += !(at(x, y) == FHUE && at(x, y + 1) == FHUE);
	}
	return *wrong == 0;
}

/* the topmost row of the line (frame hue or coral) in the graph's column x (-1: none) */
static int top_ink(int x)
{
	for (int y = HUD_GRAPH_Y; y < HUD_GRAPH_Y + HUD_GRAPH_H; y++)
		if (at(x, y) == FHUE || at(x, y) == CORAL)
			return y;
	return -1;
}

/* two long samples, 300 ms then the 1.5 s one, drawn after the stall: their rows apart (true) or
 * the same (the plateau); *rows: the two rows */
static bool long_apart(unsigned ctl, int rows[2])
{
	static struct hud_model m;
	hud_model_build(&m, HUD_GRAPH, rec2, nrec2, P, shown[NPIC - 1] + STALL_NS + 5 * MS, 0);
	m.bar[m.nbars - 2].screen_ns = 300 * MS;
	m.bar[m.nbars - 2].held = 18;
	draw(&m, ctl);
	rows[0] = top_ink(GX(198));
	rows[1] = top_ink(GX(199));
	return rows[0] >= 0 && rows[1] >= 0 && rows[0] != rows[1];
}

/* the caption at its widest values (count ">999", max ">9999") on its row: a gutter of 24 px or
 * more between "frame time, last 200" and the right part, those columns plate, and the right
 * padding plate; *gap: the px between them (negative: overlap) */
static bool caption_clear(int *gap, unsigned *between, unsigned *outside)
{
	static struct hud_model m;
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + 5 * MS, 0);
	m.late_vblanks = 5000;
	m.bar[m.nbars - 1].screen_ns = 12000 * MS;
	draw(&m, 0);
	const struct ui_font *f = cv.cv.font;
	const int cw = ui_text_width(f, HUD_ST_UNIT, ">999") + ui_text_width(f, HUD_ST_UNIT, " vbl late \xc2\xb7 max ") +
	               ui_text_width(f, HUD_ST_UNIT, ">9999") + ui_text_width(f, HUD_ST_UNIT, " ms");
	const int word_end = HUD_PAD_X + ui_text_width(f, HUD_ST_UNIT, "frame time, last 200"), cap_x = HUD_W - HUD_PAD_X - cw;
	const uint32_t pl = plate();
	*gap = cap_x - word_end;
	*between = *outside = 0;
	for (int y = HUD_KEY_Y; y < HUD_KEY_Y + HUD_KEY_LINE; y++) {
		for (int x = word_end + 2; x < cap_x - 2; x++)
			*between += !near(at(x, y), pl);
		for (int x = HUD_W - HUD_PAD_X; x < HUD_W - 8; x++)
			*outside += !near(at(x, y), pl);
	}
	return *gap >= 24 && *between == 0 && *outside == 0;
}

/* the graph's box holds only the plate, the GPU time's area, the reference and the line: no axes,
 * grid or other colour */
static unsigned graph_others(void)
{
	const uint32_t pl = plate(), ar = area_px(), rf = ref_px(), ra = ref_area_px();
	unsigned n = 0;
	for (int y = HUD_GRAPH_Y; y < HUD_GRAPH_Y + HUD_GRAPH_H; y++)
		for (int x = HUD_GRAPH_X; x < HUD_GRAPH_X + HUD_GRAPH_W; x++) {
			const uint32_t p = at(x, y);
			n += p != FHUE && !near(p, pl) && !near(p, ar) && !near(p, rf) && !near(p, ra);
		}
	return n;
}

/* the GPU time's area against the script (the image drawn from the script at 'now', on time): for
 * each of the 200 samples, known: the column's topmost area pixel at the GPU time's row on the
 * line's scale, unless the line covers that row there (*covered); unknown: no area pixel in its
 * column. The reference's row counts as area where it lies over it. *wrong: samples off */
static bool area_matches(unsigned *wrong, unsigned *covered, unsigned *unknown)
{
	const uint32_t ar = area_px(), ra = ref_area_px();
	const unsigned k0 = NPIC - 1 - 200;
	double top = 50.0;
	for (unsigned k = k0; k < k0 + 200; k++)
		top = (shown[k + 1] - shown[k]) / 1e6 > top ? (shown[k + 1] - shown[k]) / 1e6 : top;
	*wrong = *covered = *unknown = 0;
	for (unsigned i = 0; i < 200; i++) {
		const unsigned k = k0 + i;
		const int x = GX(i);
		int first = -1;
		for (int y = HUD_GRAPH_Y; y < HUD_GRAPH_Y + HUD_GRAPH_H && first < 0; y++)
			if (near(at(x, y), ar) || near(at(x, y), ra))
				first = y;
		if (!gpu_of(k)) {
			*unknown += 1;
			*wrong += first >= 0;
			continue;
		}
		double u = gpu_of(k) / 1e6 / top;
		u = u > 1.0 ? 1.0 : u;
		const int want = HUD_GRAPH_Y + HUD_GRAPH_H - HUD_LINE_PX - (int)lround(u * GH);
		if (at(x, want) == FHUE) {
			*covered += 1;
			continue;
		}
		*wrong += first != want || !near(at(x, HUD_GRAPH_Y + HUD_GRAPH_H - 1), ar);
	}
	return *wrong == 0;
}

/* level 1's plate width at a given FPS */
static unsigned hud_draw_width(unsigned fps)
{
	struct hud_model m = { .level = HUD_FPS, .fps = fps, .any = true };
	draw(&m, 0);
	return cv.w;
}

/* the pen x of every value drawn, for a model with few digits and one with many (*n: how many) */
static bool values_put(unsigned level, unsigned ctl, unsigned *n, unsigned *moved)
{
	static struct hud_model a, b;
	static int xa[HUD_MAX_NUMS];
	hud_model_build(&a, level, rec, nrec, P, shown[NPIC - 1] + 5 * MS, 0);
	b = a;
	struct hud_machine ma = { .temp_known = true, .temp_mc = 9000, .clock_known = true, .clock_mhz = 1000,
	                          .cus_known = true, .cus = 8, .limit_known = true, .limit_c = 65 };
	struct hud_machine mb = { .temp_known = true, .temp_mc = 100000, .clock_known = true, .clock_mhz = 2000,
	                          .limited = true, .cus_known = true, .cus = 40, .limit_known = true, .limit_c = 100 };
	a.fps = 9;
	a.last_ns = 9800000;
	b.fps = 120;
	b.last_ns = 99800000;
	hud_model_machine(&a, &ma);
	hud_model_machine(&b, &mb);
	draw(&a, ctl);
	const unsigned na = cv.nnums;
	memcpy(xa, cv.num_x0, sizeof xa);
	draw(&b, ctl);
	*n = na;
	*moved = 0;
	for (unsigned i = 0; i < na && i < cv.nnums; i++)
		*moved += xa[i] != cv.num_x0[i];
	return na == cv.nnums && na > 0 && *moved == 0;
}

/* opaque pixels of one colour inside a box */
static unsigned count(uint32_t argb, int x0, int y0, int x1, int y1)
{
	unsigned n = 0;
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			n += at(x, y) == argb;
	return n;
}

/* pixels other than the plate (within 1 / 255) inside a box */
static unsigned inked(int x0, int y0, int x1, int y1)
{
	const uint32_t pl = plate();
	unsigned n = 0;
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			n += !near(at(x, y), pl);
	return n;
}

/* ---- the previews: the HUD over a stand-in title picture at the mode's size, an RGB PNG ---- */

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static void png_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
	uint8_t h[8];
	put_be32(h, n);
	memcpy(h + 4, type, 4);
	fwrite(h, 1, 8, f);
	if (n)
		fwrite(d, 1, n, f);
	uLong crc = crc32(crc32(0L, Z_NULL, 0), (const Bytef *)type, 4);
	if (n)
		crc = crc32(crc, d, n);
	put_be32(h, (uint32_t)crc);
	fwrite(h, 1, 4, f);
}

/* the stand-in picture at (x, y) of w x h: a dusk sky over a dark sea (the decision sketch's), or a
 * bright overcast sky (the HUD's worst case) */
static void scene(unsigned x, unsigned y, unsigned w, unsigned h, bool bright, double bg[3])
{
	const double u = y / (double)(h - 1), t = x / (double)(w - 1);
	static const double dusk[4][4] = { { 0.00, 0x3a, 0x4d, 0x6b }, { 0.38, 0x8d, 0x7f, 0x8f }, { 0.56, 0xd8, 0xa2, 0x7c },
	                                   { 0.57, 0x2b, 0x3a, 0x45 } };
	if (bright) {
		bg[0] = 246 - 30 * u - 10 * t;
		bg[1] = 242 - 34 * u - 8 * t;
		bg[2] = 236 - 40 * u;
		return;
	}
	if (u >= 0.57) {
		const double v = (u - 0.57) / 0.43;
		bg[0] = 0x2b + (0x18 - 0x2b) * v;
		bg[1] = 0x3a + (0x26 - 0x3a) * v;
		bg[2] = 0x45 + (0x2f - 0x45) * v;
		return;
	}
	unsigned i = 0;
	while (i < 2 && u > dusk[i + 1][0])
		i++;
	const double v = (u - dusk[i][0]) / (dusk[i + 1][0] - dusk[i][0]);
	for (int c = 0; c < 3; c++)
		bg[c] = dusk[i][1 + c] + (dusk[i + 1][1 + c] - dusk[i][1 + c]) * v;
}

static int preview(const char *dir, const char *name, const struct hud_model *m, unsigned w, unsigned h, bool bright)
{
	uint8_t *raw = malloc((size_t)h * (w * 3 + 1));
	unsigned bx = HUD_X, by = HUD_Y;
	if (!raw || !hud_box(m->corner, w, h, &bx, &by)) {
		free(raw);
		return -1;
	}
	draw(m, 0);
	for (unsigned y = 0; y < h; y++) {
		uint8_t *r = raw + (size_t)y * (w * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < w; x++) {
			double bg[3];
			scene(x, y, w, h, bright, bg);
			const int hx = (int)x - (int)bx, hy = (int)y - (int)by;
			if (hx >= 0 && hy >= 0 && hx < HUD_W && hy < HUD_H) {
				const uint32_t p = at(hx, hy);
				const double a = (p >> 24) / 255.0;
				bg[0] = (p >> 16 & 0xff) + bg[0] * (1 - a);
				bg[1] = (p >> 8 & 0xff) + bg[1] * (1 - a);
				bg[2] = (p & 0xff) + bg[2] * (1 - a);
			}
			for (int c = 0; c < 3; c++)
				r[1 + x * 3 + c] = (uint8_t)lround(bg[c] < 0 ? 0 : bg[c] > 255 ? 255 : bg[c]);
		}
	}
	char path[512];
	snprintf(path, sizeof path, "%s/%s-%u.png", dir, name, w);
	FILE *f = fopen(path, "wb");
	if (!f) {
		printf("[warn] %s: cannot write\n", path);
		free(raw);
		return -1;
	}
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
	fwrite(sig, 1, 8, f);
	uint8_t ihdr[13] = { 0 };
	put_be32(ihdr, w);
	put_be32(ihdr + 4, h);
	ihdr[8] = 8;
	ihdr[9] = 2;
	png_chunk(f, "IHDR", ihdr, 13);
	const uLong rn = (uLong)h * (w * 3 + 1);
	uLongf zn = compressBound(rn);
	uint8_t *z = malloc(zn);
	compress2(z, &zn, raw, rn, 6);
	png_chunk(f, "IDAT", z, (uint32_t)zn);
	png_chunk(f, "IEND", NULL, 0);
	free(z);
	free(raw);
	fclose(f);
	printf("        %s\n", path);
	return 0;
}

/* the HUD drawn 5 ms and 'later' after the last picture: the same image (true); *moved: pixels apart */
static bool drawing_still(unsigned ctl, uint64_t later, unsigned *moved)
{
	static uint32_t a[HUD_H * HUD_W];
	static struct hud_model m;
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + 5 * MS, ctl);
	draw(&m, 0);
	memcpy(a, img, sizeof a);
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + later, ctl);
	draw(&m, 0);
	*moved = 0;
	for (unsigned i = 0; i < HUD_H * HUD_W; i++)
		*moved += a[i] != img[i];
	return *moved == 0;
}

/* ---- launcher/hud_live.h: one turn of the launcher's HUD thread on a scripted ring ---- */

/* the status page's opacity, size and corner into a reference model, as the thread reads them (hud_live_step) */
static void ring_place(struct hud_model *m, const struct ariel_frame_ring *ring)
{
	m->opacity = hudo_use(ring->hud_opacity);
	m->size = hudset_use(HUDSET_SIZE, ring->hud_size);
	m->corner = hudset_use(HUDSET_POSITION, ring->hud_corner);
}

#define LIVE_PITCH (HUD_W + 32u)        /* the shown buffer's rows: 32 pixels past the HUD's rectangle */
#define LIVE_SENT  0x5A5A5A5Au          /* what the buffer held before: must stay outside the rectangle */
static struct hud_live live;
static struct hud_canvas live_ref;
static uint32_t live_screen[HUD_H * LIVE_PITCH], live_want[HUD_H * HUD_W];
static struct ariel_frame_rec live_rec[ARIEL_FRAME_RING_N];

/* the rectangle against hud_draw8 of the model built from the ring at `now` (want_level OFF: all
 * transparent); the 32 pixels past it untouched */
static bool live_shows(struct ariel_frame_ring *ring, unsigned level, uint64_t now)
{
	if (level == HUD_OFF) {
		memset(live_want, 0, sizeof live_want);
	} else {
		const unsigned n = ariel_frame_copy(ring, live_rec, ARIEL_FRAME_RING_N);
		struct hud_model m;
		hud_model_build(&m, level, live_rec, n, ring->period_ns, now, 0);
		ring_place(&m, ring);
		hud_draw8(&live_ref, &m, live_want, HUD_W);
	}
	for (unsigned y = 0; y < HUD_H; y++) {
		if (memcmp(live_screen + (size_t)y * LIVE_PITCH, live_want + (size_t)y * HUD_W, HUD_W * 4u))
			return false;
		for (unsigned x = HUD_W; x < LIVE_PITCH; x++)
			if (live_screen[(size_t)y * LIVE_PITCH + x] != LIVE_SENT)
				return false;
	}
	return true;
}

static bool live_untouched(void)
{
	for (size_t i = 0; i < sizeof live_screen / sizeof live_screen[0]; i++)
		if (live_screen[i] != LIVE_SENT)
			return false;
	return true;
}

/* The scenario; ok[] gets each check's verdict. */
enum { LV_NOT_READY, LV_NODATA, LV_NODATA_STILL, LV_FRESH, LV_QUIET, LV_IDLE, LV_LATE, LV_UP, LV_OPA, LV_OPA_BACK,
       LV_DOWN, LV_OFF, LV_OFF_STILL, LV_BAD, LV_N };
static void live_run(const struct ui_font *font, unsigned ctl, bool ok[LV_N])
{
	static struct ariel_frame_ring ring;
	memset(&ring, 0, sizeof ring);
	for (size_t i = 0; i < sizeof live_screen / sizeof live_screen[0]; i++)
		live_screen[i] = LIVE_SENT;
	live.cv.cv.font = live_ref.cv.font = font;
	hud_live_reset(&live, &ring, live_screen, LIVE_PITCH);
	live.ctl = ctl;
	ring.hud = HUD_LIVE_DEFAULT;            /* the launcher's, before the title starts */
	ring.hud_size = 100;                     /* Large, corner 0 (the top left): as the launcher writes */
	const uint64_t t = T0 - 20 * MS;
	ok[LV_NOT_READY] = !hud_live_step(&live, t) && live_untouched();
	ariel_frame_ring_init(&ring);           /* the title sets up its block */
	ring.period_ns = P;
	ok[LV_NODATA] = !hud_live_step(&live, t + MS) && live_untouched();
	ok[LV_NODATA_STILL] = !hud_live_step(&live, t + 3 * P) && live_untouched();
	for (unsigned i = 0; i < nrec; i++)
		ariel_frame_push(&ring, &rec[i]);
	const uint64_t now = shown[NPIC - 1] + 5 * MS;
	ok[LV_FRESH] = hud_live_step(&live, now) && live_shows(&ring, HUD_TIMES, now);
	ok[LV_QUIET] = !hud_live_step(&live, now + MS);
	ok[LV_IDLE] = hud_live_step(&live, now + P) && live_shows(&ring, HUD_TIMES, now + P);
	/* the title holds its picture: one turn per period keeps drawing; at 1.5 s the stall counts */
	uint64_t at = now + P;
	bool kept = true;
	while (at + P <= shown[NPIC - 1] + STALL_NS) {
		at += P;
		kept &= hud_live_step(&live, at);
	}
	struct hud_model m;
	hud_model_build(&m, HUD_TIMES, rec, nrec, P, at, 0);
	ok[LV_LATE] = kept && m.late && live_shows(&ring, HUD_TIMES, at);
	__atomic_store_n(&ring.hud, HUD_GRAPH, __ATOMIC_RELEASE);
	ok[LV_UP] = hud_live_step(&live, at + MS) && live_shows(&ring, HUD_GRAPH, at + MS);
	__atomic_store_n(&ring.hud_opacity, 40u, __ATOMIC_RELEASE);
	ok[LV_OPA] = hud_live_step(&live, at + MS + MS / 4) && live_shows(&ring, HUD_GRAPH, at + MS + MS / 4);
	__atomic_store_n(&ring.hud_opacity, 100u, __ATOMIC_RELEASE);
	ok[LV_OPA_BACK] = hud_live_step(&live, at + MS + MS / 2) && live_shows(&ring, HUD_GRAPH, at + MS + MS / 2);
	__atomic_store_n(&ring.hud, HUD_FPS, __ATOMIC_RELEASE);
	ok[LV_DOWN] = hud_live_step(&live, at + 2 * MS) && live_shows(&ring, HUD_FPS, at + 2 * MS);
	__atomic_store_n(&ring.hud, HUD_OFF, __ATOMIC_RELEASE);
	ok[LV_OFF] = hud_live_step(&live, at + 3 * MS) && live_shows(&ring, HUD_OFF, at + 3 * MS);
	ok[LV_OFF_STILL] = !hud_live_step(&live, at + 3 * MS + 2 * P);
	__atomic_store_n(&ring.hud, 9u, __ATOMIC_RELEASE);
	ok[LV_BAD] = !hud_live_step(&live, at + 4 * MS + 2 * P);
}

static void live_checks(const struct ui_font *font)
{
	static const char *const what[LV_N] = {
		"the title's block not set up yet (a title that reports no frames): nothing written",
		"the block set up, no picture yet (the launch screen loading): nothing written",
		"no picture yet: still nothing two periods later",
		"the title's records: written again on the new records, equal to hud_draw8 of the ring's model",
		"1 ms later with no new record: not written",
		"one vblank period later with no new record: written again (the late state's clock)",
		"the title holding its picture 1.5 s: written every period, the late state on the screen",
		"the level raised to 3 on the status page: the graph written at once",
		"the opacity set to 40 % on the status page: written again at once, at 40 % (no new record)",
		"the opacity back to 100 %: written again at once, the HUD as before",
		"the level lowered to 1: the whole rectangle written, nothing of level 3 left",
		"the level off: the rectangle written transparent once",
		"off: nothing written after that",
		"a level outside 0..3 on the page: taken as off",
	};
	bool ok[LV_N], ctl_idle[LV_N], ctl_panel[LV_N], ctl_early[LV_N];
	printf("== the launcher's HUD thread, one turn at a time (launcher/hud_live.h)\n");
	live_run(font, 0, ok);
	for (unsigned i = 0; i < LV_N; i++)
		expect(ok[i], what[i]);
	printf("        %u drawings in the scenario\n", live.draws);
	printf("== controls of the HUD thread (each check must fail)\n");
	live_run(font, HUD_LIVE_CTL_NO_IDLE, ctl_idle);
	expect(!ctl_idle[LV_IDLE] && !ctl_idle[LV_LATE], "control: no redraw without a new record is seen (the late state "
	                                                  "would stand still on the screen)");
	live_run(font, HUD_LIVE_CTL_PANEL_ONLY, ctl_panel);
	expect(!ctl_panel[LV_DOWN], "control: only the panel copied is seen (level 3's pixels left beside level 1's panel)");
	live_run(font, HUD_LIVE_CTL_EARLY, ctl_early);
	expect(!ctl_early[LV_NODATA], "control: the HUD drawn once the block is set up, before the first picture, is seen");
	live_run(font, HUD_LIVE_CTL_OPA_LATE, ctl_early);
	expect(!ctl_early[LV_OPA], "control: an opacity change left until the next record is seen");
}

/* ---- launcher/hud_live.h: the launch screen's loading bar (hud_live_loading; launcher/launch.h) ---- */

#define LD_W     600u                   /* the bar at 1080 lines */
#define LD_H     4u
#define LD_X     (HUD_W + 8u)           /* the bar's box beside the HUD's rectangle */
#define LD_Y     20u
#define LD_PITCH (LD_X + LD_W + 8u)
#define LD_ROWS  (HUD_H > LD_Y + LD_H + 8u ? HUD_H : LD_Y + LD_H + 8u)
#define LD_COL   0xff78ebd7u            /* the segment's colour as the launcher passes it (premultiplied, opaque) */
static uint32_t ld_screen[LD_ROWS * LD_PITCH];
static struct hud_live lload;

/* the box against launch_seg at ms (clear: all transparent); every pixel outside the box and the HUD's rectangle
 * still the sentinel */
static bool load_shows(uint64_t ms, bool clear)
{
	int x0 = 0, x1 = 0;
	if (!clear)
		launch_seg(LD_W, LD_W / 4u, ms, &x0, &x1);
	for (unsigned y = 0; y < LD_ROWS; y++)
		for (unsigned x = 0; x < LD_PITCH; x++) {
			const uint32_t v = ld_screen[(size_t)y * LD_PITCH + x];
			if (x < HUD_W && y < HUD_H)
				continue;               /* the HUD's own rectangle */
			if (y >= LD_Y && y < LD_Y + LD_H && x >= LD_X && x < LD_X + LD_W) {
				const int bx = (int)(x - LD_X);
				if (v != (bx >= x0 && bx < x1 ? LD_COL : 0u))
					return false;
			} else if (v != LIVE_SENT) {
				return false;
			}
		}
	return true;
}

static bool ld_untouched(void)
{
	for (size_t i = 0; i < sizeof ld_screen / sizeof ld_screen[0]; i++)
		if (ld_screen[i] != LIVE_SENT)
			return false;
	return true;
}

enum { LD_NOT_READY, LD_FIRST, LD_MOVES, LD_QUIET, LD_CLEARED, LD_GONE, LD_N };
static void load_run(const struct ui_font *font, unsigned ctl, bool ok[LD_N], unsigned *draws)
{
	static struct ariel_frame_ring ring;
	memset(&ring, 0, sizeof ring);
	for (size_t i = 0; i < sizeof ld_screen / sizeof ld_screen[0]; i++)
		ld_screen[i] = LIVE_SENT;
	lload.cv.cv.font = font;
	hud_live_reset(&lload, &ring, ld_screen, LD_PITCH);
	hud_live_loading(&lload, ld_screen + (size_t)LD_Y * LD_PITCH + LD_X, LD_PITCH, LD_W, LD_H, LD_W / 4u, LD_COL);
	lload.ctl = ctl;
	ring.hud = HUD_LIVE_DEFAULT;
	ring.hud_size = 100;                     /* Large, corner 0 (the top left): as the launcher writes */
	const uint64_t t = T0 - 2000 * MS;
	ok[LD_NOT_READY] = !hud_live_step(&lload, t) && ld_untouched();
	ariel_frame_ring_init(&ring);           /* the title sets up its block: loading */
	ring.period_ns = P;
	const uint64_t t1 = t + MS;
	ok[LD_FIRST] = hud_live_step(&lload, t1) && load_shows(0, false);
	const uint64_t half = LAUNCH_SWEEP_MS / 2;
	int x0, x1;
	launch_seg(LD_W, LD_W / 4u, half, &x0, &x1);
	ok[LD_MOVES] = x1 > x0 && hud_live_step(&lload, t1 + half * MS) && load_shows(half, false);
	ok[LD_QUIET] = !hud_live_step(&lload, t1 + half * MS + MS) && load_shows(half, false);
	for (unsigned i = 0; i < nrec; i++)     /* the title's first picture, and the rest */
		ariel_frame_push(&ring, &rec[i]);
	const uint64_t now = shown[NPIC - 1] + 5 * MS;
	hud_live_step(&lload, now);
	ok[LD_CLEARED] = lload.load_cleared && load_shows(0, true);
	hud_live_step(&lload, now + 3 * P);
	ok[LD_GONE] = load_shows(0, true) && !lload.load_on;
	*draws = lload.load_draws;
}

static void load_checks(const struct ui_font *font)
{
	static const char *const what[LD_N] = {
		"the title's block not set up: nothing written",
		"the block set up, no picture: the box written, the segment not in the track yet, nothing outside the box",
		"half a sweep later: the box written again, the segment inside the track where launch_seg puts it",
		"1 ms later: not written",
		"the first frame record (the title's first picture): the box written transparent",
		"three periods after it: the box still transparent, the bar gone",
	};
	bool ok[LD_N], ctl_kept[LD_N];
	unsigned draws = 0, d2 = 0;
	printf("== the launch screen's loading bar in the HUD's thread (launcher/hud_live.h hud_live_loading)\n");
	load_run(font, 0, ok, &draws);
	for (unsigned i = 0; i < LD_N; i++)
		expect(ok[i], what[i]);
	printf("        %u drawings of the bar in the scenario\n", draws);
	printf("== controls of the loading bar (each check must fail)\n");
	load_run(font, HUD_LIVE_CTL_LOAD_KEPT, ctl_kept, &d2);
	expect(!ctl_kept[LD_CLEARED], "control: the bar kept after the title's first picture is seen");
}


/* ---- launcher/hud_live.h: the Home menu's layer, written by the same thread (TODO/now.md M3) ---- */

#define MW 1920u                        /* a 1080p mode: the design grid 1:1 */
#define MH 1080u
#define MPITCH (MW + 64u)               /* the shown buffer's rows: 64 pixels past the mode's width */
static uint32_t m_screen[MH * MPITCH], m_layer[MW * MH], m_lref[MW * MH], m_href[HUD_H * HUD_W];
static struct hud_live mlive;
static struct hud_canvas m_hcv;

/* a premultiplied pixel over another, in doubles, each channel rounded once (the reference of the
 * thread's integer composition) */
static uint32_t over_ref(uint32_t top, uint32_t under)
{
	const double ia = 1.0 - (top >> 24) / 255.0;
	uint32_t out = 0;
	for (unsigned sh = 0; sh < 32; sh += 8) {
		const long v = (long)(top >> sh & 0xff) + lround((under >> sh & 0xff) * ia);
		out |= (uint32_t)(v > 255 ? 255 : v) << sh;
	}
	return out;
}

/* the keyboard the reference draws under the menu (NULL or closed: none), with its view */
static const struct osk *ref_osk;
static struct osk_view ref_view;
/* the message the reference draws under the menu (NULL or not up: none), with its view */
static const struct dlg_host *ref_msg;
static struct msg_view ref_mview;

/* the save data dialog the reference draws under the menu (NULL or not up: none), its view (the
 * reference's own scroll, written back by save_draw as the thread's) and details */
static const struct dlg_host *ref_save;
static struct save_view ref_sview;
static const struct save_info *ref_infos;

static bool ref_dialog_up(void)
{
	return (ref_osk && ref_osk->on) || (ref_msg && dlg_host_message(ref_msg)) || (ref_save && dlg_host_save(ref_save));
}

/* the screen against the menu drawn alone (m_lref; over ref_osk's drawing when one is up) with the
 * HUD of the ring's model at `now` under it in the HUD's rectangle; the 64 pixels past each row
 * untouched. *bad: pixels wrong */
static bool menu_screen_ok(struct ariel_frame_ring *ring, const struct home_menu *m, const struct ui_font *uf,
                           unsigned level, uint64_t now, unsigned *bad)
{
	memset(m_lref, 0, sizeof m_lref);
	struct canvas c = { .px8 = m_lref, .pitch8 = MW, .w = MW, .h = MH, .font = uf };
	if (ref_osk && ref_osk->on) {
		cv_text_reset(&c);
		osk_draw(&c, ref_osk, &ref_view, &ui_themes[UI_AURORA], now);
	}
	if (ref_msg && dlg_host_message(ref_msg)) {
		cv_text_reset(&c);
		msg_draw(&c, ref_msg, &ref_mview, &ui_themes[UI_AURORA], now);
	}
	if (ref_save && dlg_host_save(ref_save)) {
		cv_text_reset(&c);
		save_draw(&c, ref_save, &ref_sview, ref_infos, &ui_themes[UI_AURORA], now);
	}
	cv_text_reset(&c);
	home_menu_draw(&c, m, &ui_themes[UI_AURORA], now);
	if (level == HUD_OFF) {
		memset(m_href, 0, sizeof m_href);
	} else {
		const unsigned n = ariel_frame_copy(ring, live_rec, ARIEL_FRAME_RING_N);
		struct hud_model hm;
		hud_model_build(&hm, level, live_rec, n, ring->period_ns, now, 0);
		ring_place(&hm, ring);
		hud_draw8(&m_hcv, &hm, m_href, HUD_W);
	}
	*bad = 0;
	unsigned bx = HUD_X, by = HUD_Y;        /* the HUD's rectangle at the status page's corner */
	hud_box(hudset_use(HUDSET_POSITION, ring->hud_corner), MW, MH, &bx, &by);
	for (unsigned y = 0; y < MH; y++)
		for (unsigned x = 0; x < MPITCH; x++) {
			const uint32_t got = m_screen[(size_t)y * MPITCH + x];
			uint32_t want;
			if (x >= MW)
				want = LIVE_SENT;
			else if (x >= bx && x < bx + HUD_W && y >= by && y < by + HUD_H)
				want = ref_dialog_up() ? m_lref[(size_t)y * MW + x]           /* the HUD hidden */
				                              : over_ref(m_lref[(size_t)y * MW + x],
				                                         m_href[(size_t)(y - by) * HUD_W + x - bx]);
			else
				want = m_lref[(size_t)y * MW + x];
			*bad += got != want;
		}
	return !*bad;
}

enum { MV_OPEN, MV_UNDER, MV_LEVEL, MV_ASK, MV_CLOSE, MV_STILL, MV_N };
static void menu_run(const struct ui_font *hf, const struct ui_font *uf, unsigned ctl, bool ok[MV_N], unsigned bad[MV_N])
{
	static struct ariel_frame_ring ring;
	memset(&ring, 0, sizeof ring);
	for (size_t i = 0; i < sizeof m_screen / sizeof m_screen[0]; i++)
		m_screen[i] = i % MPITCH < MW ? 0 : LIVE_SENT;  /* the plane turned on transparent */
	struct home_menu m;
	hm_init(&m, "Title A", HUD_TIMES);
	mlive.cv.cv.font = m_hcv.cv.font = hf;
	mlive.ui_font = uf;
	mlive.theme = &ui_themes[UI_AURORA];
	const bool made = hud_live_reset_menu(&mlive, &ring, m_screen, MW, MH, MPITCH, m_layer, &m);
	mlive.ctl = ctl;
	ariel_frame_ring_init(&ring);
	ring.period_ns = P;
	ring.hud = HUD_TIMES;
	ring.hud_size = 100;                     /* Large, corner 0 (the top left): as the launcher writes */
	unsigned k = 0;
	for (; k + 1 < nrec; k++)               /* every record but the last: the title running */
		ariel_frame_push(&ring, &rec[k]);
	uint64_t now = shown[NPIC - 2] + 5 * MS;
	const bool first = hud_live_step(&mlive, now);

	/* Home: the menu opens over the title and its HUD */
	hm_home(&m, true, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	const bool waits = hud_live_menu_drawn(&mlive) != hud_live_menu_handed(&mlive);        /* handed over, not drawn yet */
	ok[MV_OPEN] = made && first && waits && hud_live_step(&mlive, now) && mlive.layer_on &&
	              hud_live_menu_drawn(&mlive) == hud_live_menu_handed(&mlive) &&
	              menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MV_OPEN]);
	/* the title's next picture: the HUD drawn again, under the menu */
	ariel_frame_push(&ring, &rec[k]);
	now = shown[NPIC - 1] + 5 * MS;
	ok[MV_UNDER] = hud_live_step(&mlive, now) && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MV_UNDER]);
	/* the HUD row: the level raised to the graph from the menu */
	static const uint32_t to_hud[] = { ARIEL_PAD_BUTTON_LEFT, ARIEL_PAD_BUTTON_DOWN, ARIEL_PAD_BUTTON_RIGHT };  /* by the rail */
	for (unsigned i = 0; i < 3; i++) {
		hm_buttons(&m, to_hud[i], now);
		hm_buttons(&m, 0, now);
	}
	hm_buttons(&m, ARIEL_PAD_BUTTON_RIGHT, now);
	hm_buttons(&m, 0, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[MV_LEVEL] = m.hud == HUD_GRAPH && ring.hud == HUD_GRAPH && hud_live_step(&mlive, now) &&
	               menu_screen_ok(&ring, &m, uf, HUD_GRAPH, now, &bad[MV_LEVEL]);
	/* Close title: the question in place of the rows */
	static const uint32_t to_close[] = { ARIEL_PAD_BUTTON_CIRCLE, ARIEL_PAD_BUTTON_UP, ARIEL_PAD_BUTTON_RIGHT, ARIEL_PAD_BUTTON_DOWN };
	for (unsigned i = 0; i < 4; i++) {              /* the rail, Game, its second row */
		hm_buttons(&m, to_close[i], now);
		hm_buttons(&m, 0, now);
	}
	hm_buttons(&m, ARIEL_PAD_BUTTON_CROSS, now);
	hm_buttons(&m, 0, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[MV_ASK] = m.view == HM_ASK && hud_live_step(&mlive, now) &&
	             menu_screen_ok(&ring, &m, uf, HUD_GRAPH, now, &bad[MV_ASK]);
	/* Keep playing: the menu closes, the veil gone, the HUD alone again */
	hm_buttons(&m, ARIEL_PAD_BUTTON_CROSS, now);
	hm_buttons(&m, 0, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[MV_CLOSE] = m.view == HM_CLOSED && !(ring.system & ARIEL_SYS_UI_OVERLAID) && hud_live_step(&mlive, now) &&
	               !mlive.layer_on && menu_screen_ok(&ring, &m, uf, HUD_GRAPH, now, &bad[MV_CLOSE]);
	/* nothing new: nothing written, the menu not drawn again */
	const unsigned draws = mlive.menu_draws;
	ok[MV_STILL] = !hud_live_step(&mlive, now + MS) && mlive.menu_draws == draws && draws == 4;
}

/* The rectangle moved to another corner (hud_live.h hud_live_place): the HUD at the top left, Large; the status page
 * given Small at the bottom right with nothing up (the screen every pixel: the old place transparent, the new one the
 * HUD of the ring's model); then the menu opened, its position row moved left to the bottom left (the menu over the
 * screen, the HUD composed under it at the new corner, the old one the menu's own pixels). */
enum { MO_FIRST, MO_MOVED, MO_MENU, MO_N };
static void move_run(const struct ui_font *hf, const struct ui_font *uf, unsigned ctl, bool ok[MO_N], unsigned bad[MO_N])
{
	static struct ariel_frame_ring ring;
	memset(&ring, 0, sizeof ring);
	for (size_t i = 0; i < sizeof m_screen / sizeof m_screen[0]; i++)
		m_screen[i] = i % MPITCH < MW ? 0 : LIVE_SENT;
	struct home_menu m;
	hm_init(&m, "Title A", HUD_TIMES);
	mlive.cv.cv.font = m_hcv.cv.font = hf;
	mlive.ui_font = uf;
	mlive.theme = &ui_themes[UI_AURORA];
	const bool made = hud_live_reset_menu(&mlive, &ring, m_screen, MW, MH, MPITCH, m_layer, &m);
	mlive.ctl = ctl;
	ariel_frame_ring_init(&ring);
	ring.period_ns = P;
	ring.hud = HUD_TIMES;
	ring.hud_size = 100;
	for (unsigned k = 0; k + 1 < nrec; k++)
		ariel_frame_push(&ring, &rec[k]);
	uint64_t now = shown[NPIC - 2] + 5 * MS;
	ok[MO_FIRST] = made && hud_live_step(&mlive, now) && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MO_FIRST]);
	ring.hud_size = 60;
	ring.hud_corner = HUD_BOTTOM_RIGHT;
	now += MS;
	const unsigned moves = mlive.moves;
	const bool stepped = hud_live_step(&mlive, now);
	const bool screen = menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MO_MOVED]);    /* judged on its own */
	ok[MO_MOVED] = stepped && screen && mlive.moves == moves + 1u;
	m.size = 60;
	m.corner = HUD_BOTTOM_RIGHT;
	hm_home(&m, true, now);
	for (unsigned i = 0; i < 6; i++) {              /* the rail, HUD, its fourth row */
		hm_buttons(&m, i == 0 ? ARIEL_PAD_BUTTON_LEFT : i == 2 ? ARIEL_PAD_BUTTON_RIGHT : ARIEL_PAD_BUTTON_DOWN, now);
		hm_buttons(&m, 0, now);
	}
	hm_buttons(&m, ARIEL_PAD_BUTTON_LEFT, now);
	hm_buttons(&m, 0, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[MO_MENU] = m.corner == HUD_BOTTOM_LEFT && ring.hud_corner == HUD_BOTTOM_LEFT && ring.hud_size == 60 &&
	              hud_live_step(&mlive, now) && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MO_MENU]);
}

static void move_checks(const struct ui_font *hf, const struct ui_font *uf)
{
	static const char *const what[MO_N] = {
		"the HUD at the top left (Large) over a 1920 x 1080 screen, nothing else written",
		"the status page given Small at the bottom right: the HUD moved there at once, its old place transparent, every "
		"pixel of the screen",
		"the menu's position row: Left to the bottom left, the page told, the HUD composed under the menu there, its old "
		"place the menu's own pixels",
	};
	bool ok[MO_N] = { false }, nm[MO_N] = { false };
	unsigned bad[MO_N] = { 0 }, bad_nm[MO_N] = { 0 };
	printf("== the HUD's corner in the thread (launcher/hud_live.h hud_live_place)\n");
	move_run(hf, uf, 0, ok, bad);
	for (unsigned i = 0; i < MO_N; i++)
		expect(ok[i], what[i]);
	printf("        pixels wrong per step: %u %u %u\n", bad[MO_FIRST], bad[MO_MOVED], bad[MO_MENU]);
	move_run(hf, uf, HUD_LIVE_CTL_NO_MOVE, nm, bad_nm);
	printf("        the rectangle kept at its old place: %u pixels wrong\n", bad_nm[MO_MOVED]);
	expect(nm[MO_FIRST] && !nm[MO_MOVED] && bad_nm[MO_MOVED] > 0,
	       "control: a new corner drawn in the old rectangle is seen (on the screen's pixels)");
}

static void menu_checks(const struct ui_font *hf)
{
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font uf;
	printf("== the Home menu's layer in the HUD's thread (launcher/hud_live.h, M3)\n");
	if (!afn || !raw || ui_font_parse(&uf, afn, alen, err, sizeof err) || ui_font_styles_ok(&uf, err, sizeof err) ||
	    rlen != (size_t)uf.h->atlas_w * uf.h->atlas_h) {
		printf("        %s\n", err);
		expect(false, "the launcher's font: font/ui.afn and font/ui.r8 (run from shell/ after make)");
		free(afn);
		free(raw);
		return;
	}
	uf.atlas = raw;
	static const char *const what[MV_N] = {
		"Home over a title with its HUD: the whole 1920 x 1080 screen is the menu, the HUD composed under it "
		"(menu + HUD x (1 - menu alpha), every pixel, the veil where the HUD is transparent), nothing past the rows",
		"the title's next picture with the menu up: the HUD drawn again under the menu, the screen as the reference",
		"the level raised to the graph on the menu's HUD row: the status page told, the row and the HUD drawn again",
		"Close title: the question drawn in place of the rows, the HUD still under it",
		"Keep playing: the menu closed, the status page cleared, the veil gone, the HUD alone as before the menu",
		"nothing new after that: nothing written, the menu drawn 4 times in all (open, level, question, close)",
	};
	bool ok[MV_N] = { false }, raw_ok[MV_N] = { false }, once_ok[MV_N] = { false };
	unsigned bad[MV_N] = { 0 }, bad_raw[MV_N] = { 0 }, bad_once[MV_N] = { 0 };
	menu_run(hf, &uf, 0, ok, bad);
	for (unsigned i = 0; i < MV_N; i++)
		expect(ok[i], what[i]);
	printf("        pixels wrong per step: %u %u %u %u %u\n", bad[MV_OPEN], bad[MV_UNDER], bad[MV_LEVEL], bad[MV_ASK],
	       bad[MV_CLOSE]);
	printf("        the longest turn drawing and writing the 1080p layer: %.1f ms (this machine's CPU, system memory; "
	       "not the board's write-combined VRAM)\n", mlive.menu_max_ns / 1e6);
	printf("== controls of the menu's layer (each check must fail)\n");
	menu_run(hf, &uf, HUD_LIVE_CTL_HUD_RAW, raw_ok, bad_raw);
	printf("        the HUD copied over the menu raw: %u pixels wrong at the opening\n", bad_raw[MV_OPEN]);
	expect(!raw_ok[MV_OPEN] && !raw_ok[MV_UNDER], "control: the HUD's rectangle written over the menu with no "
	                                              "composition is seen (a hole in the veil)");
	menu_run(hf, &uf, HUD_LIVE_CTL_MENU_ONCE, once_ok, bad_once);
	printf("        the layer not written at the closing: %u pixels wrong\n", bad_once[MV_CLOSE]);
	expect(once_ok[MV_ASK] && !once_ok[MV_CLOSE], "control: the veil left over the title after the menu closed is seen");
	move_checks(hf, &uf);
	free(afn);
	free(raw);
}

/* ---- launcher/hud_live.h: a title's on-screen keyboard in the same layer (K3 1c, part c2) ---- */

static const uint16_t osk_given[] = { 'h', 'e', 'l', 'l', 'o' };

/* the layer's pixels (the keyboard and the menu, the HUD not in it) that differ from k_prev: the
 * blink's check, with the HUD's own redraws not counted */
static uint32_t k_prev[MW * MH];
static unsigned layer_moved(void)
{
	unsigned n = 0;
	for (size_t i = 0; i < sizeof m_layer / sizeof m_layer[0]; i++)
		n += m_layer[i] != k_prev[i];
	return n;
}

/* the HUD's rectangle of the screen: the layer alone (hidden) or the layer over the HUD of the ring's
 * model at `now` (shown) */
static bool hud_rect_is(struct ariel_frame_ring *ring, bool shown, uint64_t now)
{
	static struct ariel_frame_rec rr[ARIEL_FRAME_RING_N];
	static uint32_t href[HUD_H * HUD_W];
	const unsigned n = ariel_frame_copy(ring, rr, ARIEL_FRAME_RING_N);
	struct hud_model hm;
	hud_model_build(&hm, HUD_TIMES, rr, n, ring->period_ns, now, 0);
	ring_place(&hm, ring);
	hud_draw8(&m_hcv, &hm, href, HUD_W);
	bool any_hud = false;
	for (unsigned i = 0; i < HUD_H * HUD_W; i++)
		any_hud |= href[i] != 0;
	for (unsigned y = 0; y < HUD_H; y++)
		for (unsigned x = 0; x < HUD_W; x++) {
			const uint32_t l = m_layer[(size_t)(HUD_Y + y) * MW + HUD_X + x];
			const uint32_t want = shown ? over_ref(l, href[(size_t)y * HUD_W + x]) : l;
			if (m_screen[(size_t)(HUD_Y + y) * MPITCH + HUD_X + x] != want)
				return false;
		}
	return any_hud;
}

enum { KV_OPEN, KV_QUIET, KV_BLINK, KV_TYPED, KV_MENU, KV_MENU_GONE, KV_CLOSE, KV_STILL, KV_HIDDEN, KV_BACK, KV_N };
static void osk_run(const struct ui_font *hf, const struct ui_font *uf, unsigned ctl, bool ok[KV_N], unsigned bad[KV_N],
                    unsigned *blink_moved)
{
	static struct ariel_frame_ring ring;
	static struct osk k;
	memset(&ring, 0, sizeof ring);
	for (size_t i = 0; i < sizeof m_screen / sizeof m_screen[0]; i++)
		m_screen[i] = i % MPITCH < MW ? 0 : LIVE_SENT;
	struct home_menu m;
	hm_init(&m, "Title A", HUD_TIMES);
	mlive.cv.cv.font = m_hcv.cv.font = hf;
	mlive.ui_font = uf;
	mlive.theme = &ui_themes[UI_AURORA];
	const bool made = hud_live_reset_menu(&mlive, &ring, m_screen, MW, MH, MPITCH, m_layer, &m);
	mlive.ctl = ctl;
	ariel_frame_ring_init(&ring);
	ring.period_ns = P;
	ring.hud = HUD_TIMES;
	ring.hud_size = 100;                     /* Large, corner 0 (the top left): as the launcher writes */
	for (unsigned i = 0; i < nrec; i++)
		ariel_frame_push(&ring, &rec[i]);
	uint64_t now = shown[NPIC - 1] + 5 * MS;
	const bool first = hud_live_step(&mlive, now);
	ref_osk = &k;

	/* a request: the keyboard opened with the title's text, handed over as the loop does */
	memset(&k, 0, sizeof k);
	osk_open(&k, osk_given, 5, 5, 64, false, 0);
	const uint64_t since = now;
	ref_view = (struct osk_view){ .form = OSKD_FIELD, .enter = "Send", .corner = hf, .since_ns = since };
	hud_live_osk_set(&mlive, &k, OSKD_FIELD, "Send", since, 0, 0);
	now += MS;
	ok[KV_OPEN] = made && first && hud_live_step(&mlive, now) && mlive.layer_on && mlive.osk_draws == 1 &&
	              menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KV_OPEN]);
	/* the HUD's own redraw a vblank period later: its rectangle still the keyboard alone */
	now += P;
	hud_live_step(&mlive, now);
	ok[KV_HIDDEN] = hud_rect_is(&ring, false, now);
	/* 1 ms later, nothing new and the blink not due: the layer not drawn again */
	const unsigned d0 = mlive.menu_draws;
	hud_live_step(&mlive, now + MS);
	ok[KV_QUIET] = mlive.menu_draws == d0 && mlive.osk_due > now + MS;
	/* the caret's blink at the time the drawing returned: the layer drawn again, the caret gone */
	memcpy(k_prev, m_layer, sizeof k_prev);
	const uint64_t due = mlive.osk_due ? mlive.osk_due : since + OSKD_BLINK_NS / 2;
	hud_live_step(&mlive, due);
	*blink_moved = layer_moved();
	ok[KV_BLINK] = mlive.menu_draws == d0 + 1 && *blink_moved > 0 &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, due, &bad[KV_BLINK]);
	now = due + MS;
	/* a letter typed (the loop's change: a new generation, the blink's phase from the change) */
	osk_act(&k, OSK_TYPE_PRESS, now / 1000000u);    /* q is focused at open: it types on the press */
	ref_view.since_ns = now;
	hud_live_osk_set(&mlive, &k, OSKD_FIELD, "Send", now, 0, 0);
	now += MS;
	ok[KV_TYPED] = k.len == 6 && hud_live_step(&mlive, now) && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KV_TYPED]);
	/* Home: the menu over the keyboard (the keyboard under it, the HUD under both); its transition run out */
	hm_home(&m, true, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[KV_MENU] = hud_live_step(&mlive, now) && mlive.layer_on && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KV_MENU]);
	/* Resume: the menu gone, the keyboard still up */
	hm_buttons(&m, 0, now);
	hm_buttons(&m, ARIEL_PAD_BUTTON_CIRCLE, now);
	hm_buttons(&m, 0, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[KV_MENU_GONE] = hud_live_step(&mlive, now) && m.view == HM_CLOSED && mlive.layer_on &&
	                   menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KV_MENU_GONE]);
	/* Done: the keyboard closed, drawn once more transparent, the HUD alone */
	osk_end(&k);
	hud_live_osk_set(&mlive, &k, OSKD_FIELD, "Send", now, 0, 0);
	now += MS;
	ok[KV_CLOSE] = hud_live_step(&mlive, now) && !mlive.layer_on &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KV_CLOSE]);
	ok[KV_BACK] = hud_rect_is(&ring, true, now);
	const unsigned d1 = mlive.menu_draws;
	const bool quiet = !hud_live_step(&mlive, now + MS);
	hud_live_step(&mlive, now + 2000 * MS); /* the HUD's own redraw (a vblank period with no record) */
	ok[KV_STILL] = quiet && mlive.menu_draws == d1 && mlive.osk_due == 0 && !mlive.layer_on;
	ref_osk = NULL;
}

enum { KM_MOVED, KM_STEP, KM_SAME, KM_BLINK, KM_FORM, KM_CLOSE, KM_NONE, KM_N };
static int cmp_u64(const void *a, const void *b)
{
	const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}
/* cost: NULL, or the ns of each of KM_COST moves, a turn at full tilt each (13 px), sorted: [0] whole drawings, [1] copied */
enum { KM_COST = 60 };
static void osk_move_run(const struct ui_font *hf, const struct ui_font *uf, unsigned ctl, bool ok[KM_N], unsigned bad[KM_N],
                         uint64_t (*cost)[KM_COST])
{
	static struct ariel_frame_ring ring;
	static struct osk k;
	memset(&ring, 0, sizeof ring);
	for (size_t i = 0; i < sizeof m_screen / sizeof m_screen[0]; i++)
		m_screen[i] = i % MPITCH < MW ? 0 : LIVE_SENT;
	struct home_menu m;
	hm_init(&m, "Title A", HUD_TIMES);
	mlive.cv.cv.font = m_hcv.cv.font = hf;
	mlive.ui_font = uf;
	mlive.theme = &ui_themes[UI_AURORA];
	const bool made = hud_live_reset_menu(&mlive, &ring, m_screen, MW, MH, MPITCH, m_layer, &m);
	mlive.ctl = ctl;
	ariel_frame_ring_init(&ring);
	ring.period_ns = P;
	ring.hud = HUD_TIMES;
	ring.hud_size = 100;
	for (unsigned i = 0; i < nrec; i++)
		ariel_frame_push(&ring, &rec[i]);
	uint64_t now = shown[NPIC - 1] + 5 * MS;
	hud_live_step(&mlive, now);
	ref_osk = &k;
	memset(&k, 0, sizeof k);
	osk_open(&k, osk_given, 5, 5, 64, false, 0);
	osk_act(&k, OSK_RIGHT, 20);             /* w, then e: its strip open */
	osk_act(&k, OSK_RIGHT, 40);
	osk_act(&k, OSK_TYPE_PRESS, 60);
	osk_tick(&k, 60 + OSK_HOLD_MS);
	const uint64_t since = now;
	const struct oskd_geo g = oskd_geo(OSKD_FIELD);
	ref_view = (struct osk_view){ .form = OSKD_FIELD, .enter = "Send", .corner = hf, .since_ns = since };
	hud_live_osk_set(&mlive, &k, OSKD_FIELD, "Send", since, 0, 0);
	now += MS;
	const bool open = made && k.strip && hud_live_step(&mlive, now);
	/* to the top left, over the HUD's rectangle */
	ref_view.dx = 48 - g.x;
	ref_view.dy = 48 - g.y;
	hud_live_osk_move(&mlive, ref_view.dx, ref_view.dy);
	now += MS;
	ok[KM_MOVED] = open && hud_live_step(&mlive, now) && mlive.osk_draws == 1 &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KM_MOVED]);
	ref_view.dx++;
	ref_view.dy++;
	hud_live_osk_move(&mlive, ref_view.dx, ref_view.dy);
	now += MS;
	ok[KM_STEP] = hud_live_step(&mlive, now) && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KM_STEP]);
	const unsigned d0 = mlive.osk_draws;
	hud_live_osk_move(&mlive, ref_view.dx, ref_view.dy);
	now += MS;
	ok[KM_SAME] = !hud_live_step(&mlive, now) && mlive.osk_draws == d0 && mlive.osk_slides == 2;
	/* the blink at the time it had before the moves */
	const uint64_t due = since + OSKD_BLINK_NS / 2;
	const bool phase = mlive.osk_due == due;
	hud_live_step(&mlive, due);
	ok[KM_BLINK] = phase && menu_screen_ok(&ring, &m, uf, HUD_TIMES, due, &bad[KM_BLINK]);
	now = due + MS;
	for (unsigned r = 0; cost && r < 2; r++) {
		mlive.ctl = r ? ctl : HUD_LIVE_CTL_OSK_REDRAW;
		for (unsigned i = 0; i < KM_COST; i++) {
			struct timespec a, b;
			hud_live_osk_move(&mlive, ref_view.dx + 12 * (int)(i + 1), ref_view.dy + 5 * (int)(i + 1));
			clock_gettime(CLOCK_MONOTONIC, &a);
			hud_live_step(&mlive, now += MS);
			clock_gettime(CLOCK_MONOTONIC, &b);
			cost[r][i] = (uint64_t)((int64_t)(b.tv_sec - a.tv_sec) * 1000000000ll + b.tv_nsec - a.tv_nsec);
		}
		qsort(cost[r], KM_COST, sizeof cost[r][0], cmp_u64);
	}
	/* another keyboard, the keys alone, handed with its place */
	ref_view.form = OSKD_PANEL;
	ref_view.dx = 200;
	ref_view.dy = -300;
	ref_view.since_ns = now;
	hud_live_osk_set(&mlive, &k, OSKD_PANEL, "Send", now, ref_view.dx, ref_view.dy);
	now += MS;
	ok[KM_FORM] = hud_live_step(&mlive, now) && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KM_FORM]);
	osk_end(&k);
	hud_live_osk_set(&mlive, &k, OSKD_PANEL, "Send", now, ref_view.dx, ref_view.dy);
	now += MS;
	ok[KM_CLOSE] = hud_live_step(&mlive, now) && !mlive.layer_on &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[KM_CLOSE]);
	const unsigned d1 = mlive.menu_draws, g1 = mlive.osk_gen;
	hud_live_osk_move(&mlive, 1, 1);
	now += MS;
	ok[KM_NONE] = !hud_live_step(&mlive, now) && mlive.menu_draws == d1 && mlive.osk_gen == g1;
	ref_osk = NULL;
}

static void osk_move_checks(const struct ui_font *hf, const struct ui_font *uf)
{
	static const char *const what[KM_N] = {
		"moved to the top left with its strip open, over the HUD's rectangle: every pixel the keyboard drawn there, "
		"nothing at the old place",
		"one px further right and down: the same",
		"the same place handed again: nothing drawn",
		"the caret's blink due when it was before the moves, drawn at the new place",
		"a panel of keys handed at another place: drawn there, the field gone",
		"closed: nothing left, the HUD back",
		"a place handed with no keyboard up: no news, nothing drawn",
	};
	bool ok[KM_N] = { false };
	unsigned bad[KM_N] = { 0 };
	static uint64_t cost[2][KM_COST];
	printf("== the keyboard moved (launcher/hud_live.h hud_live_osk_move, sdk/PROPOSAL-osk-move.md)\n");
	osk_move_run(hf, uf, 0, ok, bad, cost);
	for (unsigned i = 0; i < KM_N; i++)
		expect(ok[i], what[i]);
	printf("        pixels wrong per step: %u %u %u %u %u\n", bad[KM_MOVED], bad[KM_STEP], bad[KM_BLINK], bad[KM_FORM],
	       bad[KM_CLOSE]);
	for (unsigned r = 0; r < 2; r++)
		printf("        one move of the panel, %s, THIS MACHINE only (system memory, an indication; the board not "
		       "measured): median %.2f ms, %.2f to %.2f over %u\n", r ? "copied" : "a whole drawing", cost[r][KM_COST / 2] / 1e6,
		       cost[r][0] / 1e6, cost[r][KM_COST - 1] / 1e6, (unsigned)KM_COST);
	printf("== controls of the keyboard moved (each check must fail)\n");
	static const struct { unsigned ctl, at; const char *what; } c[] = {
		{ HUD_LIVE_CTL_OSK_TRAIL, KM_MOVED, "control: the old place left on the screen is seen" },
		{ HUD_LIVE_CTL_OSK_FIXED, KM_MOVED, "control: a keyboard that stays at the default place is seen" },
		{ HUD_LIVE_CTL_OSK_EVERY, KM_SAME, "control: a drawing for the same place is seen" },
	};
	for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
		bool o2[KM_N] = { false };
		unsigned b2[KM_N] = { 0 };
		osk_move_run(hf, uf, c[i].ctl, o2, b2, NULL);
		printf("        %u pixels wrong at the first move, the same place %s\n", b2[KM_MOVED],
		       o2[KM_SAME] ? "not drawn again" : "drawn again");
		expect(!o2[c[i].at], c[i].what);
	}
}

enum { KS_SAME, KS_ONLY, KS_COUNT, KS_KEY, KS_BLINK, KS_RECT, KS_N };
static struct hud_live slive;   /* the whole drawing each move is compared with */

/* the pixels of a w x h picture outside r */
static unsigned outside(const uint32_t *px, unsigned w, unsigned h, struct oskd_rect r)
{
	unsigned n = 0;
	for (int y = 0; y < (int)h; y++)
		for (int x = 0; x < (int)w; x++)
			n += px[(size_t)y * w + (unsigned)x] && (x < r.x || x >= r.x + r.w || y < r.y || y >= r.y + r.h);
	return n;
}

static void slide_run(const struct ui_font *hf, const struct ui_font *uf, unsigned W, unsigned H, enum oskd_form form,
                      unsigned ctl, bool ok[KS_N])
{
	enum { KEY = 5, BLINK = 9, MARK = 0x12345678 };
	/* the panel's top left in the grid */
	static const int to[][2] = { { 562, 470 }, { 555, 461 }, { 556, 461 }, { 563, 480 }, { 540, 499 }, { 547, 470 },
	                             { 101, 103 }, { 60, 301 }, { 77, 290 }, { 48, 48 }, { 49, 49 }, { 1079, 500 }, { 1067, 505 } };
	const unsigned N = sizeof to / sizeof to[0], P1 = W + 64;
	const size_t sb = (size_t)P1 * H * 4, lb = (size_t)W * H * 4;
	static struct ariel_frame_ring ring;
	uint32_t *scr[2] = { calloc(1, sb), calloc(1, sb) }, *lay[2] = { calloc(1, lb), calloc(1, lb) }, *was = malloc(sb);
	struct hud_live *const h[2] = { &mlive, &slive };
	static struct osk k;
	struct home_menu m;
	hm_init(&m, "Title A", HUD_TIMES);
	memset(&ring, 0, sizeof ring);
	ring.hud = HUD_TIMES;
	ring.hud_size = 100;
	ariel_frame_ring_init(&ring);
	ring.period_ns = P;
	for (unsigned i = 0; i < nrec; i++)
		ariel_frame_push(&ring, &rec[i]);
	for (unsigned i = 0; i < KS_N; i++)
		ok[i] = true;
	memset(&k, 0, sizeof k);
	osk_open(&k, osk_given, 5, 5, 64, false, 0);
	osk_act(&k, OSK_RIGHT, 20);
	osk_act(&k, OSK_RIGHT, 40);
	osk_act(&k, OSK_TYPE_PRESS, 60);        /* e, held: its strip */
	osk_tick(&k, 60 + OSK_HOLD_MS);
	uint64_t now = shown[NPIC - 1] + 5 * MS;
	const uint64_t since = now;
	for (unsigned i = 0; i < 2; i++) {
		h[i]->cv.cv.font = hf;
		h[i]->ui_font = uf;
		h[i]->theme = &ui_themes[UI_AURORA];
		h[i]->ctl = i ? HUD_LIVE_CTL_OSK_REDRAW : ctl;
		ok[KS_SAME] &= hud_live_reset_menu(h[i], &ring, scr[i], W, H, P1, lay[i], &m);
		hud_live_step(h[i], now);
		hud_live_osk_set(h[i], &k, form, NULL, since, 0, 0);
		ok[KS_SAME] &= hud_live_step(h[i], now + 1);
	}
	const struct oskd_geo g = oskd_geo(form);
	struct oskd_rect a = oskd_rect(form, W, H, 0, 0);
	const struct oskd_rect in[4] = { { a.x + 1, a.y, a.w - 1, a.h }, { a.x, a.y + 1, a.w, a.h - 1 },
	                                 { a.x, a.y, a.w - 1, a.h }, { a.x, a.y, a.w, a.h - 1 } };
	ok[KS_RECT] = !outside(lay[1], W, H, a);
	for (unsigned i = 0; i < 4; i++)
		ok[KS_RECT] &= outside(lay[1], W, H, in[i]) > 0;
	unsigned drawn = 1;
	for (unsigned i = 0; i < N; i++) {
		const int dx = to[i][0] - g.x, dy = to[i][1] - g.y;
		const bool blink = i == BLINK && form == OSKD_FIELD, whole = i == KEY || blink;
		now = blink ? since + OSKD_BLINK_NS / 2 : now + 10000;
		if (i == KEY)
			osk_act(&k, OSK_RIGHT, now / MS);       /* the strip's choice moves */
		for (unsigned j = 0; j < 2; j++)
			if (i == KEY)
				hud_live_osk_set(h[j], &k, form, NULL, since, dx, dy);
			else
				hud_live_osk_move(h[j], dx, dy);
		const struct oskd_rect b = oskd_rect(form, W, H, dx, dy);
		const int x0 = a.x < b.x ? a.x : b.x, x1 = (a.x > b.x ? a.x : b.x) + a.w;
		const int y0 = a.y < b.y ? a.y : b.y, y1 = (a.y > b.y ? a.y : b.y) + a.h;
		memcpy(was, scr[0], sb);
		for (int y = 0; y < (int)H && !whole; y++)
			for (int x = 0; x < (int)P1; x++)
				if (x < x0 || x >= x1 || y < y0 || y >= y1)
					scr[0][(size_t)y * P1 + (unsigned)x] = MARK;
		ok[KS_SAME] &= hud_live_step(h[0], now);
		ok[KS_SAME] &= hud_live_step(h[1], now);
		for (int y = 0; y < (int)H && !whole; y++)
			for (int x = 0; x < (int)P1; x++)
				if (x < x0 || x >= x1 || y < y0 || y >= y1) {
					uint32_t *p = &scr[0][(size_t)y * P1 + (unsigned)x];
					ok[KS_ONLY] &= *p == MARK;
					*p = was[(size_t)y * P1 + (unsigned)x];
				}
		ok[i == KEY ? KS_KEY : blink ? KS_BLINK : KS_SAME] &= !memcmp(scr[0], scr[1], sb) && !memcmp(lay[0], lay[1], lb);
		drawn += whole;
		ok[KS_COUNT] &= mlive.osk_draws == drawn && mlive.osk_slides == i + 2 - drawn && slive.osk_draws == i + 2;
		a = b;
	}
	free(was);
	for (unsigned i = 0; i < 2; i++) {
		free(scr[i]);
		free(lay[i]);
	}
}

static void slide_checks(const struct ui_font *hf, const struct ui_font *uf)
{
	static const char *const what[KS_N] = {
		"every place the same, screen and layer, as a whole drawing there",
		"nothing written outside the rectangle around the old and the new place",
		"no drawing during the moves (the opening, the press and the blink alone)",
		"a press handed with a move: drawn, at the new place",
		"a blink due at a move: drawn, at the new place",
		"the panel all inside oskd_rect, its four sides reached",
	};
	static const unsigned mode[][2] = { { 1920, 1080 }, { 2560, 1080 }, { 1280, 720 }, { 2560, 1440 }, { 3840, 2160 } };
	static const bool keys[] = { true, false, true, false, false };         /* the keys alone too */
	char s[256];
	printf("== the keyboard moved by a copy, not drawn (launcher/hud_live.h hud_live_osk_slide)\n");
	for (unsigned i = 0; i < sizeof mode / sizeof mode[0]; i++)
		for (unsigned f = OSKD_FIELD; f <= (keys[i] ? OSKD_PANEL : OSKD_FIELD); f++) {
			bool ok[KS_N];
			slide_run(hf, uf, mode[i][0], mode[i][1], (enum oskd_form)f, 0, ok);
			for (unsigned j = 0; j < KS_N; j++) {
				if (j == KS_BLINK && f == OSKD_PANEL)
					continue;       /* no caret */
				snprintf(s, sizeof s, "%u x %u, %s: %s", mode[i][0], mode[i][1], f == OSKD_FIELD ? "a field" : "the keys alone",
				         what[j]);
				expect(ok[j], s);
			}
		}
	printf("== controls of the move by a copy (each check must fail)\n");
	static const struct { unsigned ctl, at; const char *what; } c[] = {
		{ HUD_LIVE_CTL_OSK_ORDER, KS_SAME, "control: the rows copied in the wrong order over an overlap is seen" },
		{ HUD_LIVE_CTL_OSK_TRAIL, KS_SAME, "control: the old place not cleared is seen" },
		{ HUD_LIVE_CTL_HUD_KEPT, KS_SAME, "control: the HUD composed under a moved keyboard is seen" },
		{ HUD_LIVE_CTL_OSK_WHOLE, KS_ONLY, "control: a move that writes the whole screen is seen" },
		{ HUD_LIVE_CTL_OSK_REDRAW, KS_COUNT, "control: a move that draws the panel is seen" },
		{ HUD_LIVE_CTL_OSK_STALE, KS_KEY, "control: a press lost in a move is seen" },
		{ HUD_LIVE_CTL_OSK_STALE, KS_BLINK, "control: a blink lost in a move is seen" },
	};
	bool ok[KS_N];
	for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
		if (!i || c[i].ctl != c[i - 1].ctl)
			slide_run(hf, uf, 1920, 1080, OSKD_FIELD, c[i].ctl, ok);
		expect(!ok[c[i].at], c[i].what);
	}
	mlive.ctl = 0;
}

/* the stand-in title (sand to sea, as the HUD's preview) under the screen's premultiplied pixels, as RGB */
static int osk_png(const char *dir, const char *name, const uint32_t *scr, unsigned w, unsigned h, unsigned pitch)
{
	uint8_t *raw = malloc((size_t)h * (w * 3 + 1));
	if (!raw)
		return -1;
	for (unsigned y = 0; y < h; y++) {
		uint8_t *r = raw + (size_t)y * (w * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < w; x++) {
			const double t = x / (double)(w - 1), u = y / (double)(h - 1);
			double bg[3] = { 216 + (27 - 216) * t, 201 + (38 - 201) * t - 20 * u, 163 + (48 - 163) * t };
			const uint32_t px = scr[(size_t)y * pitch + x];
			const double a = (px >> 24) / 255.0;
			bg[0] = (px >> 16 & 0xff) + bg[0] * (1 - a);
			bg[1] = (px >> 8 & 0xff) + bg[1] * (1 - a);
			bg[2] = (px & 0xff) + bg[2] * (1 - a);
			for (int c = 0; c < 3; c++)
				r[1 + x * 3 + c] = (uint8_t)lround(bg[c] < 0 ? 0 : bg[c] > 255 ? 255 : bg[c]);
		}
	}
	char path[512];
	snprintf(path, sizeof path, "%s/%s.png", dir, name);
	FILE *f = fopen(path, "wb");
	if (!f) {
		printf("[warn] %s: cannot write\n", path);
		free(raw);
		return -1;
	}
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
	fwrite(sig, 1, 8, f);
	uint8_t ihdr[13] = { 0 };
	put_be32(ihdr, w);
	put_be32(ihdr + 4, h);
	ihdr[8] = 8;
	ihdr[9] = 2;
	png_chunk(f, "IHDR", ihdr, 13);
	const uLong rn = (uLong)h * (w * 3 + 1);
	uLongf zn = compressBound(rn);
	uint8_t *z = malloc(zn);
	compress2(z, &zn, raw, rn, 6);
	png_chunk(f, "IDAT", z, (uint32_t)zn);
	png_chunk(f, "IEND", NULL, 0);
	free(z);
	free(raw);
	fclose(f);
	printf("        %s\n", path);
	return 0;
}

/* the previews: the keyboard over a title with its HUD (level 3), and the Home menu over it, at w x h */
static struct hud_live plive;
static void osk_previews(const char *dir, const struct ui_font *hf, const struct ui_font *uf, unsigned w, unsigned h)
{
	static struct ariel_frame_ring ring;
	static struct osk k;
	uint32_t *scr = calloc((size_t)w * h, 4), *layer = calloc((size_t)w * h, 4);
	if (!scr || !layer) {
		free(scr);
		free(layer);
		return;
	}
	memset(&ring, 0, sizeof ring);
	struct home_menu m;
	hm_init(&m, "Title A", HUD_GRAPH);
	plive.cv.cv.font = hf;
	plive.cv.panel_w = 0;
	plive.ui_font = uf;
	plive.theme = &ui_themes[UI_AURORA];
	if (!hud_live_reset_menu(&plive, &ring, scr, w, h, w, layer, &m)) {
		free(scr);
		free(layer);
		return;
	}
	ariel_frame_ring_init(&ring);
	ring.period_ns = P;
	ring.hud = HUD_GRAPH;
	ring.hud_size = 100;                     /* Large, corner 0 (the top left): as the launcher writes */
	for (unsigned i = 0; i < nrec; i++)
		ariel_frame_push(&ring, &rec[i]);
	uint64_t now = shown[NPIC - 1] + 5 * MS;
	hud_live_step(&plive, now);
	memset(&k, 0, sizeof k);
	osk_open(&k, osk_given, 5, 5, 64, false, 0);
	hud_live_osk_set(&plive, &k, OSKD_FIELD, "Send", now, 0, 0);
	now += MS;
	hud_live_step(&plive, now);
	char name[64];
	snprintf(name, sizeof name, "osk-over-title-%ux%u", w, h);
	osk_png(dir, name, scr, w, h, w);
	hm_home(&m, true, now);
	hud_live_menu_set(&plive, &m);
	for (unsigned i = 0; i < 30; i++) {     /* the menu's transition run out, a turn per vblank */
		now += P;
		hud_live_step(&plive, now);
	}
	snprintf(name, sizeof name, "menu-over-osk-%ux%u", w, h);
	osk_png(dir, name, scr, w, h, w);
	free(scr);
	free(layer);
}

static void osk_checks(const struct ui_font *hf, const char *png_dir)
{
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font uf;
	printf("== a title's on-screen keyboard in the HUD's thread (launcher/hud_live.h hud_live_osk_set, K3 1c c2)\n");
	if (!afn || !raw || ui_font_parse(&uf, afn, alen, err, sizeof err) || ui_font_styles_ok(&uf, err, sizeof err) ||
	    rlen != (size_t)uf.h->atlas_w * uf.h->atlas_h) {
		printf("        %s\n", err);
		expect(false, "the launcher's font: font/ui.afn and font/ui.r8 (run from shell/ after make)");
		free(afn);
		free(raw);
		return;
	}
	uf.atlas = raw;
	static const char *const what[KV_N] = {
		"a text field opened over a title with its HUD: the whole 1920 x 1080 screen is the keyboard drawn alone "
		"(osk_draw, the text field, Done as Send), the HUD hidden under it, nothing past the rows",
		"1 ms later, nothing new and the caret's blink not due: the layer not drawn again",
		"at the time the drawing returned: the layer drawn again (the caret's blink), the screen moved and equal "
		"to the reference at that time",
		"a letter typed (a new generation): drawn again at once, the reference with the blink's phase from the change",
		"Home over the keyboard (its first drawing): the menu drawn over it, the keyboard under it, the HUD still hidden (every pixel)",
		"Resume: the menu gone, the keyboard as before the menu (the HUD hidden)",
		"the keyboard closed: the layer written once more transparent, the HUD alone",
		"nothing new after that: nothing written 1 ms later, the layer not drawn again 2 s later (no blink pending)",
		"the author's rule: the HUD hidden under the keyboard (its rectangle the keyboard alone, through the HUD's "
		"own redraw a vblank period later)",
		"the keyboard closed: the HUD back in its rectangle, composed as before the keyboard",
	};
	bool ok[KV_N] = { false }, c_raw[KV_N] = { false }, c_under[KV_N] = { false }, c_blink[KV_N] = { false },
	     c_once[KV_N] = { false };
	unsigned bad[KV_N] = { 0 }, b2[KV_N] = { 0 }, moved = 0, m2 = 0;
	osk_run(hf, &uf, 0, ok, bad, &moved);
	for (unsigned i = 0; i < KV_N; i++)
		expect(ok[i], what[i]);
	printf("        pixels wrong per step: %u %u %u %u %u %u; the blink moved %u pixels\n", bad[KV_OPEN], bad[KV_BLINK],
	       bad[KV_TYPED], bad[KV_MENU], bad[KV_MENU_GONE], bad[KV_CLOSE], moved);
	printf("== controls of the keyboard's layer (each check must fail)\n");
	osk_run(hf, &uf, HUD_LIVE_CTL_HUD_RAW, c_raw, b2, &m2);
	printf("        the HUD copied over the keyboard raw: %u pixels wrong at the opening\n", b2[KV_OPEN]);
	expect(!c_raw[KV_OPEN], "control: the HUD's rectangle written over the keyboard with no composition is seen");
	memset(b2, 0, sizeof b2);
	osk_run(hf, &uf, HUD_LIVE_CTL_MENU_UNDER, c_under, b2, &m2);
	printf("        the menu drawn under the keyboard: %u pixels wrong with the menu up\n", b2[KV_MENU]);
	expect(c_under[KV_OPEN] && !c_under[KV_MENU], "control: the keyboard drawn over the menu is seen (the order)");
	memset(b2, 0, sizeof b2);
	osk_run(hf, &uf, HUD_LIVE_CTL_NO_BLINK, c_blink, b2, &m2);
	printf("        the drawing's time not kept: the blink moved %u pixels\n", m2);
	expect(c_blink[KV_OPEN] && !c_blink[KV_BLINK], "control: a caret that does not blink is seen");
	memset(b2, 0, sizeof b2);
	{
		bool c_kept[KV_N] = { false };
		memset(b2, 0, sizeof b2);
		osk_run(hf, &uf, HUD_LIVE_CTL_HUD_KEPT, c_kept, b2, &m2);
		printf("        the HUD composed under the keyboard: %u pixels wrong at the opening\n", b2[KV_OPEN]);
		expect(!c_kept[KV_OPEN] && !c_kept[KV_HIDDEN] && c_kept[KV_BACK],
		       "control: the HUD composed under the keyboard is seen");
	}
	memset(b2, 0, sizeof b2);
	osk_run(hf, &uf, HUD_LIVE_CTL_MENU_ONCE, c_once, b2, &m2);
	printf("        the layer not written when the keyboard closes: %u pixels wrong\n", b2[KV_CLOSE]);
	expect(c_once[KV_MENU_GONE] && !c_once[KV_CLOSE], "control: the keyboard left over the title after it closed is seen");
	osk_move_checks(hf, &uf);
	slide_checks(hf, &uf);
	if (png_dir) {
		printf("== the keyboard's previews (a stand-in title, the HUD at level 3)\n");
		osk_previews(png_dir, hf, &uf, 1920, 1080);
		osk_previews(png_dir, hf, &uf, 2560, 1080);
	}
	free(afn);
	free(raw);
}

/* ---- launcher/hud_live.h: a title's message and error dialogs in the same layer (kinds 3 and 4) ---- */

#define MSG_FROM_S "Title A \xc2\xb7 message"
#define ERR_FROM_S "Title A \xc2\xb7 error"

/* a pixel of the layer in the veil (left of the column, between the head line and the text): the
 * message's deep veil, opaque enough to be seen (msg_draw.h: 72 %) */
static bool layer_veiled(void)
{
	const uint32_t px = m_layer[(size_t)140 * MW + 40];
	return (px >> 24) >= 0xB0u;
}

static bool layer_clear(void)
{
	for (size_t i = 0; i < sizeof m_layer / sizeof m_layer[0]; i++)
		if (m_layer[i])
			return false;
	return true;
}

enum { MG_OPEN, MG_HIDDEN, MG_QUIET, MG_FOCUS, MG_MENU, MG_MENU_GONE, MG_CLOSE, MG_BACK, MG_ERROR, MG_ERR_GONE,
       MG_STILL, MG_N };
static void msg_run(const struct ui_font *hf, const struct ui_font *uf, unsigned ctl, bool ok[MG_N], unsigned bad[MG_N],
                    unsigned *focus_moved)
{
	static struct ariel_frame_ring ring;
	static struct dlg_host h;
	static struct osk k;
	struct ariel_dialog_page *page = calloc(1, sizeof *page);
	if (!page)
		return;
	ariel_dialog_page_init(page);
	dlg_host_init(&h, DLG_SHOWS_ALL, 0);
	memset(&k, 0, sizeof k);
	memset(&ring, 0, sizeof ring);
	for (size_t i = 0; i < sizeof m_screen / sizeof m_screen[0]; i++)
		m_screen[i] = i % MPITCH < MW ? 0 : LIVE_SENT;
	struct home_menu m;
	hm_init(&m, "Title A", HUD_TIMES);
	mlive.cv.cv.font = m_hcv.cv.font = hf;
	mlive.ui_font = uf;
	mlive.theme = &ui_themes[UI_AURORA];
	const bool made = hud_live_reset_menu(&mlive, &ring, m_screen, MW, MH, MPITCH, m_layer, &m);
	mlive.ctl = ctl;
	ariel_frame_ring_init(&ring);
	ring.period_ns = P;
	ring.hud = HUD_TIMES;
	ring.hud_size = 100;                     /* Large, corner 0 (the top left): as the launcher writes */
	for (unsigned i = 0; i < nrec; i++)
		ariel_frame_push(&ring, &rec[i]);
	uint64_t now = shown[NPIC - 1] + 5 * MS;
	const bool first = hud_live_step(&mlive, now);
	ref_msg = &h;
	ref_mview = (struct msg_view){ .from = MSG_FROM_S };

	/* a Yes / No message: opened by the host, handed over as the loop does (dialog_show) */
	static const uint8_t text[] = "Overwrite the saved data in slot 2?";
	const uint32_t s1 = ariel_dialog_request_msg(page, ARIEL_DLG_KIND_MESSAGE, 0, ARIEL_MSG_MODE_USER,
	                                             ARIEL_MSG_BUTTONS_YES_NO, 0, text, sizeof text - 1);
	const bool opened = dlg_host_poll(&h, page, &k) == DLG_EV_OPENED && dlg_host_message(&h) && h.cur == s1;
	hud_live_msg_set(&mlive, &h, MSG_FROM_S);
	now += MS;
	ok[MG_OPEN] = made && first && opened && hud_live_step(&mlive, now) && mlive.layer_on && mlive.msg_draws == 1 &&
	              layer_veiled() && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MG_OPEN]);
	/* the HUD's own redraw a vblank period later: its rectangle still the message alone */
	now += P;
	hud_live_step(&mlive, now);
	ok[MG_HIDDEN] = hud_rect_is(&ring, false, now);
	/* 1 ms later, nothing new: the layer not drawn again (nothing of the message moves by itself) */
	const unsigned d0 = mlive.menu_draws;
	hud_live_step(&mlive, now + MS);
	ok[MG_QUIET] = mlive.menu_draws == d0;
	now += 2 * MS;
	/* Down: the focus on No, a new generation drawn at once */
	memcpy(k_prev, m_layer, sizeof k_prev);
	dlg_host_msg_act(&h, page, DLG_MSG_NEXT);
	hud_live_msg_set(&mlive, &h, MSG_FROM_S);
	now += MS;
	ok[MG_FOCUS] = h.focus == 1 && hud_live_step(&mlive, now) && mlive.msg_draws == 2 &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MG_FOCUS]);
	*focus_moved = layer_moved();
	ok[MG_FOCUS] = ok[MG_FOCUS] && *focus_moved > 0;
	/* Home: the menu over the message (the HUD still hidden) */
	hm_home(&m, true, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[MG_MENU] = hud_live_step(&mlive, now) && mlive.layer_on && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MG_MENU]);
	/* Resume: the menu gone, the message as before */
	hm_buttons(&m, 0, now);
	hm_buttons(&m, ARIEL_PAD_BUTTON_CIRCLE, now);
	hm_buttons(&m, 0, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[MG_MENU_GONE] = hud_live_step(&mlive, now) && m.view == HM_CLOSED && mlive.layer_on &&
	                   menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MG_MENU_GONE]);
	/* chosen: answered, closed, the layer written once more transparent, the HUD back */
	uint32_t end = 0, button = 0;
	const bool chose = dlg_host_msg_act(&h, page, DLG_MSG_CHOOSE) && ariel_dialog_answered_button(page, s1, &end, &button) &&
	                   button == 2;
	hud_live_msg_set(&mlive, &h, MSG_FROM_S);
	now += MS;
	ok[MG_CLOSE] = chose && hud_live_step(&mlive, now) && !mlive.layer_on && layer_clear() &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MG_CLOSE]);
	ok[MG_BACK] = hud_rect_is(&ring, true, now);
	/* an error dialog, its own head line; then aborted by the title */
	ref_mview = (struct msg_view){ .from = ERR_FROM_S };
	const uint32_t s2 = ariel_dialog_request_msg(page, ARIEL_DLG_KIND_ERROR, 0, 0, 0, 0x80020003u, NULL, 0);
	const bool eopen = dlg_host_poll(&h, page, &k) == DLG_EV_OPENED && dlg_host_message(&h);
	hud_live_msg_set(&mlive, &h, ERR_FROM_S);
	now += MS;
	ok[MG_ERROR] = eopen && hud_live_step(&mlive, now) && mlive.layer_on && layer_veiled() &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MG_ERROR]);
	ariel_dialog_abort(page, s2);
	const bool aborted = dlg_host_poll(&h, page, &k) == DLG_EV_CLOSED && !h.up;
	hud_live_msg_set(&mlive, &h, ERR_FROM_S);
	now += MS;
	ok[MG_ERR_GONE] = aborted && hud_live_step(&mlive, now) && !mlive.layer_on && layer_clear() &&
	                  menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[MG_ERR_GONE]);
	/* nothing up: a closed state handed over again (the loop's dialog_show) is no news */
	const unsigned d1 = mlive.menu_draws, g1 = mlive.msg_gen;
	hud_live_msg_set(&mlive, &h, NULL);
	const bool quiet = !hud_live_step(&mlive, now + MS);
	ok[MG_STILL] = quiet && mlive.msg_gen == g1 && mlive.menu_draws == d1 && !mlive.layer_on;
	ref_msg = NULL;
	free(page);
}

static void msg_checks(const struct ui_font *hf)
{
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font uf;
	printf("== a title's message and error dialogs in the HUD's thread (launcher/hud_live.h hud_live_msg_set)\n");
	if (!afn || !raw || ui_font_parse(&uf, afn, alen, err, sizeof err) || ui_font_styles_ok(&uf, err, sizeof err) ||
	    rlen != (size_t)uf.h->atlas_w * uf.h->atlas_h) {
		printf("        %s\n", err);
		expect(false, "the launcher's font: font/ui.afn and font/ui.r8 (run from shell/ after make)");
		free(afn);
		free(raw);
		return;
	}
	uf.atlas = raw;
	static const char *const what[MG_N] = {
		"a Yes / No message opened over a title with its HUD: the whole 1920 x 1080 screen is the message drawn "
		"alone (msg_draw, \"Title A · message\"), its veil in the layer, the HUD hidden under it, nothing past the rows",
		"the HUD hidden under the message (its rectangle the message alone, through the HUD's own redraw a vblank "
		"period later)",
		"1 ms later, nothing new: the layer not drawn again",
		"the focus moved to No (a new generation): drawn again at once, the layer moved, equal to the reference",
		"Home over the message: the menu drawn over it, the message under it, the HUD still hidden (every pixel)",
		"Resume: the menu gone, the message as before the menu (the HUD hidden)",
		"No chosen (answered button 2): the layer written once more transparent, the HUD alone",
		"the message closed: the HUD back in its rectangle, composed as before the message",
		"an error dialog opened: \"Title A · error\" drawn alone with its veil, every pixel",
		"the error dialog aborted by the title: the layer written once more transparent",
		"nothing up: a closed state handed over again is no news (no generation, nothing written)",
	};
	bool ok[MG_N] = { false }, c_over[MG_N] = { false }, c_kept[MG_N] = { false }, c_once[MG_N] = { false };
	unsigned bad[MG_N] = { 0 }, b2[MG_N] = { 0 }, moved = 0, m2 = 0;
	msg_run(hf, &uf, 0, ok, bad, &moved);
	for (unsigned i = 0; i < MG_N; i++)
		expect(ok[i], what[i]);
	printf("        pixels wrong per step: %u %u %u %u %u %u %u; the focus moved %u pixels\n", bad[MG_OPEN], bad[MG_FOCUS],
	       bad[MG_MENU], bad[MG_MENU_GONE], bad[MG_CLOSE], bad[MG_ERROR], bad[MG_ERR_GONE], moved);
	printf("== controls of the message's layer (each check must fail)\n");
	msg_run(hf, &uf, HUD_LIVE_CTL_MSG_OVER_MENU, c_over, b2, &m2);
	printf("        the message drawn over the menu: %u pixels wrong with the menu up\n", b2[MG_MENU]);
	expect(c_over[MG_OPEN] && !c_over[MG_MENU], "control: the message drawn over the menu is seen (the order)");
	memset(b2, 0, sizeof b2);
	msg_run(hf, &uf, HUD_LIVE_CTL_HUD_KEPT, c_kept, b2, &m2);
	printf("        the HUD composed under the message: %u pixels wrong at the opening\n", b2[MG_OPEN]);
	expect(!c_kept[MG_OPEN] && !c_kept[MG_HIDDEN] && c_kept[MG_BACK], "control: the HUD composed under the message is seen");
	memset(b2, 0, sizeof b2);
	msg_run(hf, &uf, HUD_LIVE_CTL_MENU_ONCE, c_once, b2, &m2);
	printf("        the layer not written when the message closes: %u pixels wrong\n", b2[MG_CLOSE]);
	expect(c_once[MG_MENU_GONE] && !c_once[MG_CLOSE], "control: the message left over the title after it closed is seen");
	free(afn);
	free(raw);
}

/* ---- launcher/hud_live.h: a title's save data dialog in the message's place (kind 5) ---- */

#define SAVE_FROM_S "Title A \xc2\xb7 saved data"
enum { SV_SAVES = 12 };

/* the layer's pixels in the preview panel's box (save_draw.h: (1288, 176), 536 x 640) that differ from k_prev */
static unsigned panel_moved(void)
{
	unsigned n = 0;
	for (unsigned y = 176; y < 176 + 640; y++)
		for (unsigned x = 1288; x < 1288 + 536; x++)
			n += m_layer[(size_t)y * MW + x] != k_prev[(size_t)y * MW + x];
	return n;
}

enum { SV_OPEN, SV_HIDDEN, SV_QUIET, SV_FOCUS, SV_SCROLL, SV_KEPT, SV_REATTACH, SV_MENU, SV_MENU_GONE, SV_CLOSE,
       SV_BACK, SV_BAR, SV_RATE40, SV_RATE70, SV_BAR_GONE, SV_STILL, SV_N };
/* no_infos: the test's control, the details never handed over */
static void save_run(const struct ui_font *hf, const struct ui_font *uf, unsigned ctl, bool no_infos, bool ok[SV_N],
                     unsigned bad[SV_N], unsigned *panel_px, int *tops, unsigned *bar_px)
{
	static struct ariel_frame_ring ring;
	static struct dlg_host h;
	static struct osk k;
	static struct save_info infos[ARIEL_DIALOG_SAVES_MAX];
	static char names[SV_SAVES][ARIEL_DIALOG_SAVE_NAME];
	struct ariel_dialog_page *page = calloc(1, sizeof *page);
	if (!page)
		return;
	ariel_dialog_page_init(page);
	dlg_host_init(&h, DLG_SHOWS_ALL | DLG_SHOWS_SAVE, 0);
	memset(&k, 0, sizeof k);
	memset(&ring, 0, sizeof ring);
	memset(infos, 0, sizeof infos);
	for (unsigned i = 0; i < SV_SAVES; i++) {
		snprintf(names[i], sizeof names[i], "SAVE%02u", i);
		snprintf(infos[i].p.title, sizeof infos[i].p.title, "Chapter %u, the long road", i + 1);
		snprintf(infos[i].p.sub_title, sizeof infos[i].p.sub_title, "Slot %u", i + 1);
		snprintf(infos[i].p.detail, sizeof infos[i].p.detail, "Level %u\nPlay time %u h", 3 * i + 1, i + 2);
		infos[i].p.mtime = 1794700000 + 3600 * (int64_t)i;
		infos[i].has = true;
	}
	for (size_t i = 0; i < sizeof m_screen / sizeof m_screen[0]; i++)
		m_screen[i] = i % MPITCH < MW ? 0 : LIVE_SENT;
	struct home_menu m;
	hm_init(&m, "Title A", HUD_TIMES);
	mlive.cv.cv.font = m_hcv.cv.font = hf;
	mlive.ui_font = uf;
	mlive.theme = &ui_themes[UI_AURORA];
	const bool made = hud_live_reset_menu(&mlive, &ring, m_screen, MW, MH, MPITCH, m_layer, &m);
	mlive.ctl = ctl;
	ariel_frame_ring_init(&ring);
	ring.period_ns = P;
	ring.hud = HUD_TIMES;
	ring.hud_size = 100;                     /* Large, corner 0 (the top left): as the launcher writes */
	for (unsigned i = 0; i < nrec; i++)
		ariel_frame_push(&ring, &rec[i]);
	uint64_t now = shown[NPIC - 1] + 5 * MS;
	const bool first = hud_live_step(&mlive, now);
	ref_save = &h;
	ref_sview = (struct save_view){ .from = SAVE_FROM_S };
	ref_infos = infos;

	/* a list of 12 saves: opened by the host, its details then its state handed as the loop does (dialog_show) */
	/* a load list, one-line rows (item_style 2: the row height save_draw_scroll assumes below) */
	const struct ariel_dialog_save_fields sf = { .disp_type = ARIEL_SAVE_DISP_LOAD, .item_style = 2 };
	const uint32_t s1 = ariel_dialog_request_save_fields(page, 1, ARIEL_SAVE_MODE_LIST,
	                                                     (const char (*)[ARIEL_DIALOG_SAVE_NAME])names, SV_SAVES, &sf);
	const bool opened = dlg_host_poll(&h, page, &k) == DLG_EV_OPENED && dlg_host_save(&h) && h.cur == s1 &&
	                    h.save_rows == SV_SAVES;
	if (!no_infos)
		hud_live_save_infos(&mlive, infos, save_list_count(&h), h.cur);
	hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
	now += MS;
	ok[SV_OPEN] = made && first && opened && hud_live_step(&mlive, now) && mlive.layer_on && mlive.save_draws == 1 &&
	              layer_veiled() && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_OPEN]);
	now += P;
	hud_live_step(&mlive, now);
	ok[SV_HIDDEN] = hud_rect_is(&ring, false, now);
	const unsigned d0 = mlive.menu_draws;
	hud_live_step(&mlive, now + MS);
	ok[SV_QUIET] = mlive.menu_draws == d0;
	now += 2 * MS;
	/* Down: the second save, the state alone handed (the details once per request; handed again: no copy) */
	memcpy(k_prev, m_layer, sizeof k_prev);
	const unsigned ig = mlive.sinfo_gen;
	dlg_host_save_act(&h, page, DLG_MSG_NEXT);
	if (!no_infos)
		hud_live_save_infos(&mlive, infos, save_list_count(&h), h.cur);
	hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
	now += MS;
	ok[SV_FOCUS] = h.save_focus == 1 && hud_live_step(&mlive, now) && mlive.save_draws == 2 && mlive.sinfo_gen == ig &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_FOCUS]);
	*panel_px = panel_moved();
	ok[SV_FOCUS] = ok[SV_FOCUS] && *panel_px > 0;
	/* the tenth save: the list scrolled (the thread's scroll as the reference's) */
	for (unsigned i = 0; i < 8; i++)
		dlg_host_save_act(&h, page, DLG_MSG_NEXT);
	hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
	now += MS;
	ok[SV_SCROLL] = h.save_focus == 9 && hud_live_step(&mlive, now) &&
	                menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_SCROLL]) && mlive.save_top > 0 &&
	                mlive.save_top == ref_sview.top;
	tops[0] = mlive.save_top;
	/* back up to the sixth: still in view, the scroll kept (not the one from 0) */
	for (unsigned i = 0; i < 4; i++)
		dlg_host_save_act(&h, page, DLG_MSG_PREV);
	hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
	now += MS;
	ok[SV_KEPT] = h.save_focus == 5 && hud_live_step(&mlive, now) &&
	              menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_KEPT]) && mlive.save_top == ref_sview.top &&
	              mlive.save_top == tops[0] && save_draw_scroll(0, 5, SV_SAVES) != mlive.save_top;
	tops[1] = mlive.save_top;
	/* the layer set up anew as back from Home (hud_attach: hud_live_reset_menu), then the loop's dialog_show */
	const bool again = hud_live_reset_menu(&mlive, &ring, m_screen, MW, MH, MPITCH, m_layer, &m);
	if (!no_infos)
		hud_live_save_infos(&mlive, infos, save_list_count(&h), h.cur);
	hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
	now += MS;
	ok[SV_REATTACH] = again && hud_live_step(&mlive, now) && mlive.layer_on &&
	                  menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_REATTACH]) && mlive.save_top == tops[1] &&
	                  mlive.save_top == ref_sview.top;
	tops[2] = mlive.save_top;
	/* Home: the menu over the list */
	hm_home(&m, true, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[SV_MENU] = hud_live_step(&mlive, now) && mlive.layer_on && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_MENU]);
	/* Resume */
	hm_buttons(&m, 0, now);
	hm_buttons(&m, ARIEL_PAD_BUTTON_CIRCLE, now);
	hm_buttons(&m, 0, now);
	hm_publish(&m, &ring);
	hud_live_menu_set(&mlive, &m);
	now += MS;
	ok[SV_MENU_GONE] = hud_live_step(&mlive, now) && m.view == HM_CLOSED && mlive.layer_on &&
	                   menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_MENU_GONE]);
	/* the sixth chosen: answered OK with its name, closed, the layer cleared, the HUD back */
	uint32_t end = 0, button = 0;
	char dir[ARIEL_DIALOG_SAVE_NAME] = "";
	const bool chose = dlg_host_save_act(&h, page, DLG_MSG_CHOOSE) &&
	                   ariel_dialog_answered_save(page, s1, &end, &button, dir) && end == ARIEL_DLG_END_OK &&
	                   button == 1 && !strcmp(dir, "SAVE05");
	hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
	now += MS;
	ok[SV_CLOSE] = chose && hud_live_step(&mlive, now) && !mlive.layer_on && layer_clear() &&
	               menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_CLOSE]);
	ok[SV_BACK] = hud_rect_is(&ring, true, now);
	/* a progress bar (mode 5): its one save's details, a new request; then aborted by the title */
	static char one[1][ARIEL_DIALOG_SAVE_NAME] = { "SAVE03" };
	const uint32_t s2 = ariel_dialog_request_save_fields(page, 1, ARIEL_SAVE_MODE_PROGRESS,
	                                                     (const char (*)[ARIEL_DIALOG_SAVE_NAME])one, 1, &sf);
	const bool bopen = dlg_host_poll(&h, page, &k) == DLG_EV_OPENED && dlg_host_save(&h) && h.cur == s2 &&
	                   save_list_count(&h) == 1;
	ref_infos = &infos[3];
	ref_sview = (struct save_view){ .from = SAVE_FROM_S };
	if (!no_infos)
		hud_live_save_infos(&mlive, &infos[3], save_list_count(&h), h.cur);
	hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
	now += MS;
	ok[SV_BAR] = bopen && hud_live_step(&mlive, now) && mlive.layer_on && layer_veiled() &&
	             menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_BAR]);
	/* the title's bar block: 40 %, then 70 % (the loop hands the host's state on the bar's change) */
	static const uint8_t none[1] = { 0 };
	for (unsigned r = 0; r < 2; r++) {
		const uint32_t rate = r ? 70 : 40;
		memcpy(k_prev, m_layer, sizeof k_prev);
		ariel_dialog_bar_write(page, s2, rate, none, 0);
		const uint32_t bs = h.bar_seen;
		const bool taken = dlg_host_poll(&h, page, &k) == DLG_EV_NONE && h.bar_seen != bs && h.bar_rate == rate;
		hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
		now += MS;
		const unsigned i = r ? SV_RATE70 : SV_RATE40;
		ok[i] = taken && hud_live_step(&mlive, now) && menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[i]);
		bar_px[r] = layer_moved();
		ok[i] = ok[i] && bar_px[r] > 0;
	}
	ariel_dialog_abort(page, s2);
	const bool aborted = dlg_host_poll(&h, page, &k) == DLG_EV_CLOSED && !h.up;
	hud_live_msg_set(&mlive, &h, SAVE_FROM_S);
	now += MS;
	ok[SV_BAR_GONE] = aborted && hud_live_step(&mlive, now) && !mlive.layer_on && layer_clear() &&
	                  menu_screen_ok(&ring, &m, uf, HUD_TIMES, now, &bad[SV_BAR_GONE]);
	const unsigned d1 = mlive.menu_draws, g1 = mlive.msg_gen;
	hud_live_msg_set(&mlive, &h, NULL);
	const bool quiet = !hud_live_step(&mlive, now + MS);
	ok[SV_STILL] = quiet && mlive.msg_gen == g1 && mlive.menu_draws == d1 && !mlive.layer_on;
	ref_save = NULL;
	ref_infos = NULL;
	free(page);
}

static void save_checks(const struct ui_font *hf)
{
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font uf;
	printf("== a title's save data dialog in the HUD's thread (launcher/hud_live.h hud_live_msg_set, hud_live_save_infos)\n");
	if (!afn || !raw || ui_font_parse(&uf, afn, alen, err, sizeof err) || ui_font_styles_ok(&uf, err, sizeof err) ||
	    rlen != (size_t)uf.h->atlas_w * uf.h->atlas_h) {
		printf("        %s\n", err);
		expect(false, "the launcher's font: font/ui.afn and font/ui.r8 (run from shell/ after make)");
		free(afn);
		free(raw);
		return;
	}
	uf.atlas = raw;
	static const char *const what[SV_N] = {
		"a list of 12 saves opened over a title with its HUD, the details handed once: the whole 1920 x 1080 screen "
		"is the list drawn alone (save_draw, \"Title A · saved data\", the same details), its veil in the layer, "
		"the HUD hidden under it, nothing past the rows",
		"the HUD hidden under the list (its rectangle the list alone, through the HUD's own redraw a vblank period later)",
		"1 ms later, nothing new: the layer not drawn again",
		"the focus moved to the second save (the state alone handed): drawn again at once, the details not copied "
		"again (handed again for the same request: no copy), the preview panel moved, equal to the reference "
		"with the details",
		"the focus on the tenth save: the list scrolled, the thread's scroll equal to the reference's, every pixel",
		"back on the sixth: the scroll kept from the tenth's (not the one from 0), every pixel",
		"the layer set up anew as back from Home (hud_live_reset_menu), the state and details handed again: "
		"the list drawn with the same scroll, every pixel",
		"Home over the list: the menu drawn over it, the list under it, the HUD still hidden (every pixel)",
		"Resume: the menu gone, the list as before the menu (the HUD hidden)",
		"the sixth chosen (answered OK, \"SAVE05\"): the layer written once more transparent, the HUD alone",
		"the list closed: the HUD back in its rectangle, composed as before the list",
		"a progress bar request (mode 5) with its one save's details: drawn alone with its veil, every pixel",
		"the bar's rate 40 % (the title's bar block taken): drawn again at once, the fill moved, every pixel",
		"the bar's rate 70 %: drawn again, the fill longer (the layer moved), every pixel",
		"the progress bar aborted by the title: the layer written once more transparent",
		"nothing up: a closed state handed over again is no news (no generation, nothing written)",
	};
	bool ok[SV_N] = { false }, c_over[SV_N] = { false }, c_kept[SV_N] = { false }, c_once[SV_N] = { false },
	     c_none[SV_N] = { false };
	unsigned bad[SV_N] = { 0 }, b2[SV_N] = { 0 }, panel = 0, p2 = 0;
	int tops[3] = { 0, 0, 0 }, t2[3] = { 0, 0, 0 };
	unsigned bars[2] = { 0, 0 }, bb[2] = { 0, 0 };
	save_run(hf, &uf, 0, false, ok, bad, &panel, tops, bars);
	for (unsigned i = 0; i < SV_N; i++)
		expect(ok[i], what[i]);
	printf("        pixels wrong per step: %u %u %u %u %u %u %u %u %u %u %u %u; the panel moved %u pixels; the scroll %d "
	       "then %d, %d after the reset (from 0 it would be %d); the bar moved %u then %u pixels\n", bad[SV_OPEN],
	       bad[SV_FOCUS], bad[SV_SCROLL], bad[SV_KEPT], bad[SV_REATTACH], bad[SV_MENU], bad[SV_MENU_GONE], bad[SV_CLOSE],
	       bad[SV_BAR], bad[SV_RATE40], bad[SV_RATE70], bad[SV_BAR_GONE], panel, tops[0], tops[1], tops[2],
	       save_draw_scroll(0, 5, SV_SAVES), bars[0], bars[1]);
	printf("== controls of the save data dialog's layer (each check must fail)\n");
	save_run(hf, &uf, HUD_LIVE_CTL_SAVE_OVER_MENU, false, c_over, b2, &p2, t2, bb);
	printf("        the list drawn over the menu: %u pixels wrong with the menu up\n", b2[SV_MENU]);
	expect(c_over[SV_OPEN] && !c_over[SV_MENU], "control: the save data dialog drawn over the menu is seen (the order)");
	memset(b2, 0, sizeof b2);
	save_run(hf, &uf, HUD_LIVE_CTL_HUD_KEPT, false, c_kept, b2, &p2, t2, bb);
	printf("        the HUD composed under the list: %u pixels wrong at the opening\n", b2[SV_OPEN]);
	expect(!c_kept[SV_OPEN] && !c_kept[SV_HIDDEN] && c_kept[SV_BACK],
	       "control: the HUD composed under the save data dialog is seen");
	memset(b2, 0, sizeof b2);
	save_run(hf, &uf, HUD_LIVE_CTL_MENU_ONCE, false, c_once, b2, &p2, t2, bb);
	printf("        the layer not written when the list closes: %u pixels wrong\n", b2[SV_CLOSE]);
	expect(c_once[SV_MENU_GONE] && !c_once[SV_CLOSE], "control: the save list left over the title after it closed is seen");
	memset(b2, 0, sizeof b2);
	save_run(hf, &uf, 0, true, c_none, b2, &p2, t2, bb);
	printf("        the details never handed over: %u pixels wrong at the opening, %u after the focus moved\n", b2[SV_OPEN],
	       b2[SV_FOCUS]);
	expect(!c_none[SV_OPEN] && !c_none[SV_FOCUS] && !c_none[SV_BAR] && c_none[SV_HIDDEN],
	       "control: the list drawn without its details is seen");
	bool c_reset[SV_N] = { false };
	memset(b2, 0, sizeof b2);
	save_run(hf, &uf, HUD_LIVE_CTL_SCROLL_RESET, false, c_reset, b2, &p2, t2, bb);
	printf("        the scroll dropped at the layer's reset: %d after it, %u pixels wrong\n", t2[2], b2[SV_REATTACH]);
	expect(c_reset[SV_KEPT] && !c_reset[SV_REATTACH], "control: the list's scroll lost back from Home is seen");
	free(afn);
	free(raw);
}


/* ---- launcher/hud_live.h: the machine's readings (hud_live_machine) ---- */

static struct hud_live mlv;
static struct ariel_frame_ring mring;
static struct gclk mclk;
static pthread_mutex_t mmu = PTHREAD_MUTEX_INITIALIZER;
static uint32_t mscreen[HUD_H * LIVE_PITCH];
static char mdir[64], mtemp[96];
static const uint8_t m_masks[4] = { 0x1f, 0x07, 0xe0, 0x1e };   /* 5 + 3 + 0 (bits past the 5 WGPs) + 4 WGPs */
static volatile int mstep_done;
static uint64_t mstep_now;

static void mtemp_write(const char *text)
{
	FILE *f = fopen(mtemp, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static void *mstep_thread(void *arg)
{
	(void)arg;
	hud_live_step(&mlv, mstep_now);
	__atomic_store_n(&mstep_done, 1, __ATOMIC_RELEASE);
	return NULL;
}

/* the turn at `now` in its own thread: true when it returned within 300 ms; *joined_late when it had to
 * wait for the test's release of the mutex (released here) */
static bool mstep_unblocked(uint64_t now, bool *joined_late)
{
	pthread_t th;
	mstep_now = now;
	__atomic_store_n(&mstep_done, 0, __ATOMIC_RELEASE);
	*joined_late = false;
	if (pthread_create(&th, NULL, mstep_thread, NULL))
		return false;
	for (unsigned i = 0; i < 300 && !__atomic_load_n(&mstep_done, __ATOMIC_ACQUIRE); i++)
		usleep(1000);
	const bool done = __atomic_load_n(&mstep_done, __ATOMIC_ACQUIRE);
	if (!done) {
		pthread_mutex_unlock(&mmu);     /* the control's turn waits on it: let it go */
		*joined_late = true;
	}
	pthread_join(th, NULL);
	return done;
}

enum { MC_TEMP, MC_TEMP_ONCE, MC_TEMP_GONE, MC_CLOCK, MC_LIMITED, MC_NOWAIT, MC_KEPT, MC_UNMANAGED, MC_CUS, MC_LIMIT, MC_N };
static void mach_run(const struct ui_font *font, unsigned ctl, bool ok[MC_N], char note[MC_N][96])
{
	for (unsigned i = 0; i < MC_N; i++)
		note[i][0] = 0;
	memset(&mring, 0, sizeof mring);
	for (size_t i = 0; i < sizeof mscreen / sizeof mscreen[0]; i++)
		mscreen[i] = LIVE_SENT;
	mlv.cv.cv.font = font;
	hud_live_reset(&mlv, &mring, mscreen, LIVE_PITCH);
	mlv.ctl = ctl;
	ariel_frame_ring_init(&mring);
	mring.period_ns = P;
	for (unsigned i = 0; i < nrec; i++)
		ariel_frame_push(&mring, &rec[i]);
	mring.hud = HUD_TIMES;
	mring.hud_size = 100;                     /* Large, corner 0 (the top left): as the launcher writes */
	memset(&mclk, 0, sizeof mclk);
	mclk.managed = true;
	mclk.applied = 1500;
	snprintf(mclk.data_dir, sizeof mclk.data_dir, "%s", mdir);
	mtemp_write("61500\n");
	char lpath[128];
	snprintf(lpath, sizeof lpath, "%s/" GCLK_LIMIT_NAME, mdir);
	unlink(lpath);

	/* the CUs: counted at the hand-over; no masks: not known */
	hud_live_machine(&mlv, "", NULL, NULL, NULL, 4, 5, 2);
	const bool no_cus = !mlv.mach.cus_known;
	hud_live_machine(&mlv, mtemp, &mmu, &mclk, m_masks, 4, 5, 2);
	ok[MC_CUS] = no_cus && mlv.mach.cus_known && mlv.mach.cus == 24;
	snprintf(note[MC_CUS], sizeof note[0], "%u CUs (script 24)", mlv.mach.cus);

	const uint64_t t1 = shown[NPIC - 1] + 5 * MS, S = 1000 * MS;
	hud_live_step(&mlv, t1);
	ok[MC_TEMP] = mlv.mach.temp_known && mlv.mach.temp_mc == 61500;
	ok[MC_CLOCK] = mlv.mach.clock_known && mlv.mach.clock_mhz == 1500 && !mlv.mach.limited;
	const bool lim_default = mlv.mach.limit_known && mlv.mach.limit_c == 85;
	/* half a second later, a new temperature: not read; a second after the first read: read */
	mtemp_write("70000\n");
	hud_live_step(&mlv, t1 + S / 2);
	const int half = mlv.mach.temp_mc;
	hud_live_step(&mlv, t1 + S);
	ok[MC_TEMP_ONCE] = half == 61500 && mlv.mach.temp_known && mlv.mach.temp_mc == 70000;
	snprintf(note[MC_TEMP_ONCE], sizeof note[0], "0.5 s: %d m°C, 1 s: %d m°C (reads %u)", half, mlv.mach.temp_mc,
	         mlv.mach_reads);
	/* the user's limit written (Settings, Advanced): read at the next second */
	FILE *lf = fopen(lpath, "w");
	if (lf) {
		fputs("limit 72\n", lf);
		fclose(lf);
	}
	/* the limit: the watcher latched 1000 */
	mclk.applied = 1000;
	mclk.latched = true;
	hud_live_step(&mlv, t1 + 2 * S);
	ok[MC_LIMIT] = lim_default && mlv.mach.limit_known && mlv.mach.limit_c == 72;
	snprintf(note[MC_LIMIT], sizeof note[0], "the user's limit: %s with no file, %d with \"limit 72\"",
	         lim_default ? "85" : "not 85", mlv.mach.limit_c);
	ok[MC_LIMITED] = mlv.mach.clock_known && mlv.mach.clock_mhz == 1000 && mlv.mach.limited;
	snprintf(note[MC_LIMITED], sizeof note[0], "latched at %d MHz: limited %s", mlv.mach.clock_mhz,
	         mlv.mach.limited ? "yes" : "no");
	/* the watcher's mutex held: the turn returns at once and keeps the last copy */
	pthread_mutex_lock(&mmu);
	mclk.applied = 2000;
	mclk.latched = false;
	bool late = false;
	const bool quick = mstep_unblocked(t1 + 3 * S, &late);
	const bool kept = mlv.mach.clock_known && mlv.mach.clock_mhz == 1000 && mlv.mach.limited;
	if (!late)
		pthread_mutex_unlock(&mmu);
	ok[MC_NOWAIT] = quick && !late;
	hud_live_step(&mlv, t1 + 3 * S + S / 2);        /* the release seen only at the next second */
	const bool still = mlv.mach.clock_mhz == 1000;
	hud_live_step(&mlv, t1 + 4 * S);
	ok[MC_KEPT] = kept && still && mlv.mach.clock_known && mlv.mach.clock_mhz == 2000 && !mlv.mach.limited &&
	              mlv.clk_busy == 1u;
	snprintf(note[MC_KEPT], sizeof note[0], "held: %s; after the release: %d MHz; busy %u", kept ? "1000 limited kept"
	         : "the copy lost", mlv.mach.clock_mhz, mlv.clk_busy);
	snprintf(note[MC_NOWAIT], sizeof note[0], "%s", quick ? "returned within 300 ms" : "still waiting after 300 ms");
	/* not managed (a PC, no setter); managed with a failed write (applied 0) */
	mclk.managed = false;
	mclk.applied = 1000;
	hud_live_step(&mlv, t1 + 5 * S);
	const bool pc = !mlv.mach.clock_known && !mlv.mach.limited && !mlv.mach.limit_known;
	mclk.managed = true;
	mclk.applied = 0;
	hud_live_step(&mlv, t1 + 6 * S);
	ok[MC_UNMANAGED] = pc && !mlv.mach.clock_known;
	snprintf(note[MC_UNMANAGED], sizeof note[0], "not managed: clock %s", pc ? "not known" : "shown");
	/* the file gone: not known; no path: not known */
	unlink(mtemp);
	hud_live_step(&mlv, t1 + 7 * S);
	const bool gone = !mlv.mach.temp_known;
	hud_live_machine(&mlv, "", &mmu, &mclk, m_masks, 4, 5, 2);
	hud_live_step(&mlv, t1 + 8 * S);
	ok[MC_TEMP_GONE] = gone && !mlv.mach.temp_known;
	unlink(lpath);
	snprintf(note[MC_TEMP_GONE], sizeof note[0], "the file removed: %s", gone ? "not known" : "the last value kept");
}

static void mach_checks(const struct ui_font *font)
{
	static const char *const what[MC_N] = {
		"temperature: the temp1_input file's m°C (61500)",
		"temperature: read at most once a second (the file changed 0.5 s later not seen; seen at 1 s)",
		"temperature: a missing file, and no path, not known",
		"clock: the applied clock of a managed struct gclk (1500 MHz), not limited",
		"clock: the watcher's limit copied (1000 MHz, limited)",
		"clock: the watcher's mutex held, the turn returns without waiting",
		"clock: the mutex busy, the last copy kept; the new clock taken at the next second after the release",
		"clock: not managed (a PC, no setter), and applied 0 (a failed write), not known (the limit too)",
		"CUs: this boot's WGP masks, 2 CUs a WGP, bits past the 5 WGPs ignored (24); no masks: not known",
		"the user's temperature limit: 85 with no gpu-clock-limit file, the file's value once written (72)",
	};
	bool ok[MC_N], c[MC_N];
	char note[MC_N][96], cn[MC_N][96];
	printf("== the machine's readings in the HUD's thread (launcher/hud_live.h hud_live_machine)\n");
	snprintf(mdir, sizeof mdir, "/tmp/hud_test_XXXXXX");
	if (!mkdtemp(mdir)) {
		expect(false, "a temporary folder for the temperature file");
		return;
	}
	snprintf(mtemp, sizeof mtemp, "%s/temp1_input", mdir);
	mach_run(font, 0, ok, note);
	for (unsigned i = 0; i < MC_N; i++) {
		if (note[i][0])
			printf("        %s\n", note[i]);
		expect(ok[i], what[i]);
	}
	printf("== controls of the machine's readings (each check must fail)\n");
	static const struct { unsigned ctl, check; const char *what; } ctls[] = {
		{ HUD_LIVE_CTL_MACH_EVERY, MC_TEMP_ONCE, "control: the machine read at every turn is seen" },
		{ HUD_LIVE_CTL_TEMP_KEPT, MC_TEMP_GONE, "control: a failed temperature read keeping the last value is seen" },
		{ HUD_LIVE_CTL_NO_LIMITED, MC_LIMITED, "control: the limit not copied is seen" },
		{ HUD_LIVE_CTL_CLK_LOCK, MC_NOWAIT, "control: the turn waiting for the watcher's mutex is seen" },
		{ HUD_LIVE_CTL_CLK_DROP, MC_KEPT, "control: the clock dropped while the mutex is busy is seen" },
		{ HUD_LIVE_CTL_CLK_UNMANAGED, MC_UNMANAGED, "control: the clock shown with no setter is seen" },
		{ HUD_LIVE_CTL_CUS_WGPS, MC_CUS, "control: the WGPs counted as the CUs is seen" },
		{ HUD_LIVE_CTL_LIMIT_FIXED, MC_LIMIT, "control: the user's limit read as 85 whatever its file is seen" },
	};
	for (unsigned i = 0; i < sizeof ctls / sizeof ctls[0]; i++) {
		mach_run(font, ctls[i].ctl, c, cn);
		printf("        %s\n", cn[ctls[i].check][0] ? cn[ctls[i].check] : "(no note)");
		expect(!c[ctls[i].check], ctls[i].what);
	}
	unlink(mtemp);
	rmdir(mdir);
}

/* The opacity's drawing (launcher/hud_opacity.h, hud_draw.h hud_fade): a is the drawing at 100, b at pct; every
 * channel of b within 1 of a's times pct / 100. Returns the largest difference (0..255). */
static unsigned opa_worst(const uint32_t *a, const uint32_t *b, unsigned pct)
{
	unsigned worst = 0;
	for (size_t i = 0; i < (size_t)HUD_H * HUD_W; i++)
		for (unsigned k = 0; k < 32; k += 8) {
			const double want = (double)(a[i] >> k & 0xffu) * pct / 100.0;
			const double d = fabs((double)(b[i] >> k & 0xffu) - want);
			const unsigned e = (unsigned)ceil(d - 0.5 - 1e-9 > 0 ? d - 0.5 : 0);
			worst = e > worst ? e : worst;
		}
	return worst;
}

static void opacity_checks(struct hud_model *m, const struct hud_machine *mach, uint64_t now)
{
	static uint32_t f100[HUD_H * HUD_W], f40[HUD_H * HUD_W], e100[HUD_H * HUD_W], e40[HUD_H * HUD_W],
	                nofade[HUD_H * HUD_W], fctl[HUD_H * HUD_W];
	printf("== the HUD's opacity (launcher/hud_opacity.h; the author, 2026-12-18: the whole HUD, 100 to 20 %%)\n");
	bool same = true, scaled = true;
	unsigned worst_all = 0;
	for (unsigned lv = HUD_FPS; lv <= HUD_GRAPH; lv++) {
		hud_model_build(m, lv, rec, nrec, P, now, 0);
		hud_model_machine(m, mach);
		/* 100: the drawing with the fade's code switched off is the reference (N1's drawing: nothing faded) */
		m->opacity = 40;
		draw(m, HUD_DRAW_CTL_NO_FADE);
		memcpy(nofade, img, sizeof img);
		m->opacity = 100;
		draw(m, 0);
		memcpy(f100, img, sizeof img);
		same &= !memcmp(f100, nofade, sizeof img);
		cv.ctl = HUD_DRAW_CTL_NO_FADE;
		hud_draw8(&cv, m, e40, HUD_W);  /* N1's 8-bit drawing (no fade) */
		cv.ctl = 0;
		hud_draw8(&cv, m, e100, HUD_W);
		same &= !memcmp(e100, e40, sizeof e100);
		for (unsigned pct = 20; pct < 100; pct += 20) {
			m->opacity = pct;
			draw(m, 0);
			memcpy(f40, img, sizeof img);
			hud_draw8(&cv, m, e40, HUD_W);
			const unsigned w1 = opa_worst(f100, f40, pct), w2 = opa_worst(e100, e40, pct);
			worst_all = w1 > worst_all ? w1 : worst_all;
			worst_all = w2 > worst_all ? w2 : worst_all;
			scaled &= w1 <= 1 && w2 <= 1;
		}
	}
	/* the plate's own pixel at 40 % (inside the plate, away from text: the bottom-left corner's inner side) */
	hud_model_build(m, HUD_GRAPH, rec, nrec, P, now, 0);
	hud_model_machine(m, mach);
	m->opacity = 40;
	draw(m, 0);
	const uint32_t p40 = at(HUD_PAD_X / 2, (int)cv.h - HUD_RADIUS - 2), p100 = plate();
	printf("        the plate at 40 %%: alpha %u (at 100 %%: %u); every level, every step: largest difference %u / 255 "
	       "from 100 %%'s pixel times the step\n", p40 >> 24, p100 >> 24, worst_all);
	expect(same, "100 %: the drawing is the one before the opacity existed, bit for bit (hud_draw and hud_draw8, every "
	             "level)");
	expect(scaled && (unsigned)abs((int)(p40 >> 24) - (int)lround((p100 >> 24) * 0.4)) <= 1,
	       "80 / 60 / 40 / 20 %: every pixel, plate and text, its four premultiplied channels times the step within "
	       "1 / 255 (hud_draw and hud_draw8, every level); the plate's alpha at 40 % is .40 of 100 %'s");
	m->opacity = 40;
	draw(m, HUD_DRAW_CTL_NO_FADE);
	memcpy(fctl, img, sizeof img);
	m->opacity = 100;
	draw(m, 0);
	expect(opa_worst(img, fctl, 40) > 1, "control: an opacity the drawing ignores is seen");
}

/* The opacity's file (hud_opacity.h hudo_load / hudo_save) in a fresh folder: missing and refused read as 100, a step
 * written reads back, a value not a step is refused on both sides. ctl: hudo_load's (the control). */
static bool opa_file_run(unsigned ctl, bool *refused_ok)
{
	char base[] = "/tmp/hud-opa-XXXXXX", dir[600], path[700], why[PATH_MAX + 96];
	if (!mkdtemp(base))
		return false;
	snprintf(dir, sizeof dir, "%s/system_data/priv/arielos", base);
	unsigned pct = 7;
	bool ok = hudo_load(dir, &pct, ctl, why, sizeof why) == 1 && pct == 100;
	ok &= hudo_save(dir, 40, why, sizeof why) == 0;         /* the folder made */
	ok &= hudo_load(dir, &pct, ctl, why, sizeof why) == 0 && pct == 40;
	ok &= hudo_save(dir, 55, why, sizeof why) == -1 && hudo_save(dir, 120, why, sizeof why) == -1;
	ok &= hudo_load(dir, &pct, ctl, why, sizeof why) == 0 && pct == 40;     /* a refused save left the file */
	snprintf(path, sizeof path, "%s/" HUDO_NAME, dir);
	static const char *const bad[] = { "opacity 55\n", "opacity 0\n", "opacity 120\n", "opacity\n", "opa 40\n",
	                                   "opacity 40 x\n", "garbage" };
	*refused_ok = true;
	for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		FILE *f = fopen(path, "w");
		if (!f)
			return false;
		fputs(bad[i], f);
		fclose(f);
		*refused_ok &= hudo_load(dir, &pct, ctl, why, sizeof why) == -1 && pct == 100;
	}
	unlink(path);
	char cmd[700];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", base);
	ok &= system(cmd) == 0;
	return ok;
}

/* ---- the sizes and the corners (launcher/hud_opacity.h HUDSET_SIZE / HUDSET_POSITION; the author, 2026-12-19) ---- */

/* FNV-1a 64 of Large's drawings at the top left (hud_draw + hud_store and hud_draw8) for the eight hud_draw8 cases,
 * the model's size and corner as given. */
#define LARGE_HUD_DRAW  0x24f2d966857ee96aull   /* the code before the sizes (2026-12-18), the same cases and machine */
#define LARGE_HUD_DRAW8 0xc8a137d1295279deull
static void large_hashes(struct hud_model *m, const struct hud_machine *mach, uint64_t now, unsigned size,
                         uint64_t *hf, uint64_t *h8)
{
	struct hud_machine hot = *mach;
	hot.temp_mc = 82000;
	hot.clock_mhz = 1000;
	hot.limited = true;
	const struct { unsigned level; uint64_t at; unsigned n; const struct hud_machine *mc; } bc[] = {
		{ HUD_FPS, now, nrec, mach }, { HUD_TIMES, now, nrec, mach }, { HUD_GRAPH, now, nrec, mach },
		{ HUD_GRAPH, now, nrec, &hot }, { HUD_GRAPH, shown[NPIC - 1] + 550 * MS, nrec, mach },
		{ HUD_GRAPH, shown[NPIC - 1] + STALL_NS + 5 * MS, nrec2, mach }, { HUD_GRAPH, now, 0, NULL },
		{ HUD_FPS, now, nrec, &hot } };
	*hf = *h8 = 1469598103934665603ull;
	cv.panel_w = 0;
	for (unsigned i = 0; i < sizeof bc / sizeof bc[0]; i++) {
		hud_model_build(m, bc[i].level, bc[i].n == nrec2 ? rec2 : rec, bc[i].n, P, bc[i].at, 0);
		if (bc[i].mc)
			hud_model_machine(m, bc[i].mc);
		m->size = size;
		draw(m, 0);
		cv.ctl = 0;
		hud_draw8(&cv, m, img8, HUD_W);
		const uint8_t *a = (const uint8_t *)img, *b = (const uint8_t *)img8;
		for (size_t k = 0; k < sizeof img; k++) {
			*hf = (*hf ^ a[k]) * 1099511628211ull;
			*h8 = (*h8 ^ b[k]) * 1099511628211ull;
		}
	}
	cv.panel_w = 0;
}

static void large_same(struct hud_model *m, const struct hud_machine *mach, uint64_t now)
{
	printf("== the sizes: Large as before them\n");
	struct hud_geom g;
	hud_geom_of(&g, HUD_SIZE_LARGE);
	expect(g.pad_x == HUD_PAD_X && g.pad_top == HUD_PAD_TOP && g.pad_bot == HUD_PAD_BOT && g.radius == HUD_RADIUS &&
	       g.col_w == HUD_COL_W && g.col_gap == HUD_COL_GAP && g.w == HUD_W && g.rule_h == HUD_RULE_H &&
	       g.rule_gap == HUD_RULE_GAP && g.group_line == HUD_GROUP_LINE && g.lead_line == HUD_LEAD_LINE &&
	       g.row_line == HUD_ROW_LINE && g.line_gap == HUD_LINE_GAP && g.label_gap == HUD_LABEL_GAP &&
	       g.unit_gap == HUD_UNIT_GAP && g.tail_gap == HUD_TAIL_GAP && g.l1_gap == HUD_L1_GAP && g.name_y == HUD_NAME_Y &&
	       g.lead_y == HUD_LEAD_Y && g.rows_y == HUD_ROWS_Y && g.row_step == HUD_ROW_STEP && g.key_y == HUD_KEY_Y &&
	       g.key_line == HUD_KEY_LINE && g.line_px == HUD_LINE_PX && g.graph_x == HUD_GRAPH_X && g.graph_w == HUD_GRAPH_W &&
	       g.graph_h == HUD_GRAPH_H && g.graph_y == HUD_GRAPH_Y && g.h == HUD_H && g.h1 == HUD_H1 && g.h2 == HUD_H2,
	       "Large's geometry is the macros of the three columns, every value");
	uint64_t hf, h8, cf, c8;
	large_hashes(m, mach, now, 100, &hf, &h8);
	printf("        Large at the top left, the eight hud_draw8 cases: hud_draw %016llx (before %016llx), hud_draw8 %016llx "
	       "(before %016llx)\n", (unsigned long long)hf, (unsigned long long)LARGE_HUD_DRAW, (unsigned long long)h8,
	       (unsigned long long)LARGE_HUD_DRAW8);
	expect(hf == LARGE_HUD_DRAW && h8 == LARGE_HUD_DRAW8,
	       "Large at the top left is bit for bit the drawing before the sizes (hud_draw and hud_draw8, 8 cases, every "
	       "byte hashed against the hashes the code before the sizes gave)");
	large_hashes(m, mach, now, 80, &cf, &c8);
	expect(cf != LARGE_HUD_DRAW && c8 != LARGE_HUD_DRAW8, "control: Large drawn with Medium's geometry and type is seen");
}

/* the plate's pixels' bounding box in img (alpha above 0): false when none */
static bool ink_box(int *x0, int *y0, int *x1, int *y1)
{
	*x0 = *y0 = 1 << 30;
	*x1 = *y1 = -1;
	for (int y = 0; y < HUD_H; y++)
		for (int x = 0; x < HUD_W; x++)
			if (at(x, y) >> 24) {
				*x0 = x < *x0 ? x : *x0;
				*y0 = y < *y0 ? y : *y0;
				*x1 = x > *x1 ? x : *x1;
				*y1 = y > *y1 ? y : *y1;
			}
	return *x1 >= 0;
}

/* Every size, level and corner on a scr_w x scr_h screen: the plate drawn (its pixels' box, hud_draw; hud_draw8 the
 * same within 2 / 255) is the plate's size at its corner's place, 96 px from the side edge and 64 from the top or
 * bottom edge, inside the screen. ctl: the drawing's (the control). *bad: cases wrong */
static bool corners_ok(struct hud_model *m, const struct hud_machine *mach, uint64_t now, unsigned scr_w, unsigned scr_h,
                       unsigned ctl, unsigned *bad, unsigned *cases)
{
	*bad = *cases = 0;
	for (unsigned z = 0; z < HUD_NSIZES; z++)
		for (unsigned lv = HUD_FPS; lv <= HUD_GRAPH; lv++)
			for (unsigned k = 0; k < HUD_NCORNERS; k++) {
				hud_model_build(m, lv, rec, nrec, P, now, 0);
				hud_model_machine(m, mach);
				m->size = hud_size_pct[z];
				m->corner = k;
				draw(m, ctl);
				unsigned bx, by, npx;
				int x0, y0, x1, y1;
				const bool fits = hud_box(k, scr_w, scr_h, &bx, &by);
				const bool inked = ink_box(&x0, &y0, &x1, &y1);
				const int sx0 = (int)bx + x0, sy0 = (int)by + y0, sx1 = (int)bx + x1 + 1, sy1 = (int)by + y1 + 1;
				const bool right = k & 1u, bottom = k & 2u;
				bool ok = fits && inked && x1 - x0 + 1 == (int)cv.w && y1 - y0 + 1 == (int)cv.h &&
				          (right ? sx1 == (int)scr_w - HUD_X : sx0 == HUD_X) &&
				          (bottom ? sy1 == (int)scr_h - HUD_Y : sy0 == HUD_Y) && sx0 >= 0 && sy0 >= 0 &&
				          sx1 <= (int)scr_w && sy1 <= (int)scr_h;
				cv.ctl = ctl;
				hud_draw8(&cv, m, img8, HUD_W);
				cv.ctl = 0;
				ok &= diff8(&npx) <= 2;
				*bad += !ok;
				(*cases)++;
			}
	cv.panel_w = 0;
	return !*bad;
}

/* The widest text of each column at a size (the values at their caps), its end against the next column's edge. */
static int column_room(unsigned z, int *worst_col)
{
	struct hud_canvas *c = &cv;
	hud_geom_of(&c->g, z);
	const char *const rows[HUD_NCOLS][4][3] = {     /* label, value, unit: the widest each row can be */
		{ { NULL, ">999", "fps" }, { NULL, ">9999", "ms" }, { "1% low", ">999", "fps" }, { "p99", ">9999", "ms" } },
		{ { NULL, "100", "%" }, { NULL, "2000", "MHz" }, { NULL, "24", "CU" }, { "latency", ">9999", "ms" } },
		{ { NULL, "105", HUD_DEG }, { "limit", "100", HUD_DEG }, { NULL, NULL, NULL }, { NULL, NULL, NULL } },
	};
	int least = 1 << 30;
	for (unsigned i = 0; i < HUD_NCOLS; i++)
		for (unsigned r = 0; r < 4; r++) {
			if (!rows[i][r][1])
				continue;
			int wd = (rows[i][r][0] ? hud_tw(c, HUD_ST_UNIT, rows[i][r][0]) + c->g.label_gap : 0) +
			         hud_tw(c, r ? HUD_ST_VALUE : HUD_ST_LEAD, rows[i][r][1]) + c->g.unit_gap +
			         hud_tw(c, HUD_ST_UNIT, rows[i][r][2]);
			if (i == 1 && r == 1)           /* the clock's "limited" after it */
				wd += c->g.tail_gap + hud_tw(c, HUD_ST_UNIT, "limited");
			const int room = (i + 1 < HUD_NCOLS ? c->g.col_w + c->g.col_gap : c->g.col_w + c->g.pad_x) - wd;
			if (room < least) {
				least = room;
				*worst_col = (int)i;
			}
		}
	return least;
}

static bool place_file_run(unsigned kind, unsigned ctl, bool *refused_ok);

static void size_checks(struct hud_model *m, const struct hud_machine *mach, uint64_t now, const char *png_dir)
{
	printf("== the sizes (Large / Medium / Small = 100 / 80 / 60 %%) and the corners (the author, 2026-12-19)\n");
	bool geo = true;
	for (unsigned z = 0; z < HUD_NSIZES; z++) {
		struct hud_geom g;
		hud_geom_of(&g, z);
		printf("        %-6s plate %d wide, levels 1..3 %d / %d / %d high; pad %d / %d / %d, columns %d + %d, radius %d, "
		       "rule %d, lines %d / %d / %d, trace %d x %d, line %d px\n", hudset_defs[HUDSET_SIZE].text[z], g.w, g.h1,
		       g.h2, g.h, g.pad_x, g.pad_top, g.pad_bot, g.col_w, g.col_gap, g.radius, g.rule_h, g.lead_line,
		       g.row_line, g.group_line, g.graph_w, g.graph_h, g.line_px);
		geo &= g.w == (z == 0 ? 780 : z == 1 ? 624 : 468) && g.w <= HUD_W && g.h <= HUD_H;
	}
	expect(geo, "the plates 780 / 624 / 468 wide, each inside Large's buffers");

	/* (a) each size draws only with its own styles */
	bool own = true, ctl_seen = true;
	for (unsigned z = 0; z < HUD_NSIZES; z++) {
		unsigned want = 0;
		for (unsigned r = 0; r < HUD_NSTYLES; r++)
			want |= 1u << hud_styles[z][r].style;
		for (unsigned lv = HUD_FPS; lv <= HUD_GRAPH; lv++) {
			hud_model_build(m, lv, rec, nrec, P, now, 0);
			hud_model_machine(m, mach);
			m->size = hud_size_pct[z];
			draw(m, 0);
			const unsigned got = cv.used;
			cv.ctl = 0;
			hud_draw8(&cv, m, img8, HUD_W);
			own &= (got & ~want) == 0 && (cv.used & ~want) == 0 && got && (lv < HUD_TIMES || got == want);
			printf("        %-6s level %u: the table's styles drawn %#05x (its own %#05x)\n", hudset_defs[HUDSET_SIZE].text[z],
			       lv, got, want);
		}
	}
	cv.panel_w = 0;
	for (unsigned z = 0; z < HUD_NSIZES; z++)
		for (unsigned r = 0; r < HUD_NSTYLES; r++) {
			const struct afn_size *st = cv.cv.font->size[hud_styles[z][r].style];
			own &= st->px == hud_styles[z][r].px && st->weight == hud_styles[z][r].weight;
		}
	expect(own, "each size draws only with its own styles (Large 40/24/24/18, Medium 32/20/20/14, Small 24/16/16/12; "
	            "levels 2 and 3 all four), the table's px and weight as said");
	hud_model_build(m, HUD_GRAPH, rec, nrec, P, now, 0);
	m->size = 80;
	draw(m, HUD_DRAW_CTL_LARGE_TYPE);
	unsigned want_m = 0;
	for (unsigned r = 0; r < HUD_NSTYLES; r++)
		want_m |= 1u << hud_styles[HUD_SIZE_MEDIUM][r].style;
	ctl_seen = (cv.used & ~want_m) != 0;
	expect(ctl_seen, "control: Medium drawn with Large's styles is seen");

	/* the text inside each size's plate and padding, every level; each column's widest row before the next column */
	bool inside = true;
	for (unsigned z = 0; z < HUD_NSIZES; z++)
		for (unsigned lv = HUD_FPS; lv <= HUD_GRAPH; lv++) {
			hud_model_build(m, lv, rec, nrec, P, now, 0);
			hud_model_machine(m, mach);
			m->size = hud_size_pct[z];
			draw(m, 0);
			const int ylim = lv == HUD_GRAPH ? cv.g.graph_y : (int)cv.h - cv.g.pad_bot / 2;
			inside &= cv.cv.text_x0 >= cv.g.pad_x && cv.cv.text_x1 < (int)cv.w - cv.g.pad_x &&
			          cv.cv.text_y0 >= cv.g.pad_top / 2 && cv.cv.text_y1 < ylim;
		}
	expect(inside, "every size, every level: the text inside the plate's padding (above the trace at level 3)");
	bool room = true;
	for (unsigned z = 0; z < HUD_NSIZES; z++) {
		int col = 0;
		const int r = column_room(z, &col);
		printf("        %-6s the widest row of a column (values at their caps, \"2000 MHz limited\") leaves %d px before "
		       "the next column (column %d)\n", hudset_defs[HUDSET_SIZE].text[z], r, col);
		room &= r >= 0;
	}
	expect(room, "every size: each column's widest row ends before the next column (or the plate's padding)");
	{
		int gap_min = 1 << 30;
		for (unsigned z = 0; z < HUD_NSIZES; z++) {
			hud_model_build(m, HUD_GRAPH, rec, nrec, P, now, 0);
			m->size = hud_size_pct[z];
			draw(m, 0);
			const int cw = hud_tw(&cv, HUD_ST_UNIT, ">999") + hud_tw(&cv, HUD_ST_UNIT, " vbl late \xc2\xb7 max ") +
			               hud_tw(&cv, HUD_ST_UNIT, ">9999") + hud_tw(&cv, HUD_ST_UNIT, " ms");
			const int gap = cv.g.w - cv.g.pad_x - cw - (cv.g.pad_x + hud_tw(&cv, HUD_ST_UNIT, "frame time, last 200"));
			gap_min = gap < gap_min ? gap : gap_min;
		}
		printf("        the trace's caption at its widest values: its two parts at least %d px apart\n", gap_min);
		expect(gap_min >= 16, "every size: the caption's two parts apart (16 px or more) "
		       "at their widest values");
	}

	/* (c) the plate's place at every corner */
	unsigned bad, cases, bad1, cases1, badc, casesc;
	const bool c2560 = corners_ok(m, mach, now, 2560, 1080, 0, &bad, &cases);
	const bool c1920 = corners_ok(m, mach, now, 1920, 1080, 0, &bad1, &cases1);
	printf("        %u cases a screen (3 sizes x 3 levels x 4 corners): %u wrong at 2560 x 1080, %u at 1920 x 1080\n",
	       cases, bad, bad1);
	expect(c2560 && c1920, "every size, level and corner: the plate drawn at its corner, its edges 96 px from the side "
	       "and 64 from the top or bottom, inside the screen; hud_draw8 the same (2560 x 1080 and 1920 x 1080)");
	corners_ok(m, mach, now, 2560, 1080, HUD_DRAW_CTL_NO_ANCHOR, &badc, &casesc);
	printf("        the plate always at the rectangle's top left: %u of %u wrong\n", badc, casesc);
	expect(badc > 0, "control: a plate not anchored to its corner is seen");
	unsigned bx, by;
	expect(!hud_box(HUD_TOP_LEFT, HUD_X + HUD_W - 1, 1080, &bx, &by) && hud_box(HUD_BOTTOM_RIGHT, HUD_X + HUD_W, HUD_Y + HUD_H,
	       &bx, &by) && bx == 0 && by == 0, "a screen narrower than 96 + 780 has no HUD; one just as large fits at every corner");

	/* (d) the files: defaults, round trips, refusals */
	{
		bool r1, r2, c1, c2;
		const bool rt1 = place_file_run(HUDSET_SIZE, 0, &r1), rt2 = place_file_run(HUDSET_POSITION, 0, &r2);
		expect(rt1 && rt2, "the size's and the position's files: missing read Medium and Top left, each value written "
		       "(its folder made) reads back (\"size small\", \"position bottom-right\"), a value not in the list is not "
		       "written");
		expect(r1 && r2, "a refused file (another value, a number, no value, another word, a tail, garbage) reads as the "
		       "default");
		place_file_run(HUDSET_SIZE, HUDO_CTL_ANY, &c1);
		place_file_run(HUDSET_POSITION, HUDO_CTL_ANY, &c2);
		expect(!c1 && !c2, "control: a file whose value is not in the list, accepted, is seen (both)");
		expect(hudset_step(HUDSET_SIZE, 80, 1) == 100 && hudset_step(HUDSET_SIZE, 100, 1) == 100 &&
		       hudset_step(HUDSET_SIZE, 60, -1) == 60 && hudset_next(HUDSET_SIZE, 60) == 100 &&
		       hudset_use(HUDSET_SIZE, 0) == 80 && hudset_use(HUDSET_SIZE, 55) == 80 &&
		       hudset_step(HUDSET_POSITION, HUD_TOP_LEFT, -1) == HUD_TOP_LEFT &&
		       hudset_step(HUDSET_POSITION, HUD_TOP_LEFT, 1) == HUD_TOP_RIGHT &&
		       hudset_next(HUDSET_POSITION, HUD_BOTTOM_RIGHT) == HUD_TOP_LEFT && hudset_use(HUDSET_POSITION, 7) == HUD_TOP_LEFT,
		       "the steps: size right is larger and stops at Large, confirm wraps Small -> Large, anything else Medium; "
		       "position right is the next corner, confirm wraps, anything else Top left");
	}

	if (png_dir) {
		printf("== the previews of the sizes and corners (2560 x 1080)\n");
		static const char *const zn[HUD_NSIZES] = { "large", "medium", "small" };
		static const char *const kn[HUD_NCORNERS] = { "top-left", "top-right", "bottom-left", "bottom-right" };
		for (unsigned z = 0; z < HUD_NSIZES; z++)
			for (unsigned lv = HUD_TIMES; lv <= HUD_GRAPH; lv++) {
				char name[48];
				snprintf(name, sizeof name, "size-%s-l%u", zn[z], lv);
				hud_model_build(m, lv, rec, nrec, P, now, 0);
				hud_model_machine(m, mach);
				m->size = hud_size_pct[z];
				preview(png_dir, name, m, 2560, 1080, false);
			}
		for (unsigned k = 0; k < HUD_NCORNERS; k++) {
			char name[48];
			snprintf(name, sizeof name, "corner-%s-medium-l3", kn[k]);
			hud_model_build(m, HUD_GRAPH, rec, nrec, P, now, 0);
			hud_model_machine(m, mach);
			m->size = 80;
			m->corner = k;
			preview(png_dir, name, m, 2560, 1080, false);
		}
	}
	hud_model_build(m, HUD_GRAPH, rec, nrec, P, now, 0);
	cv.panel_w = 0;
}

/* The size's or the position's file (hud_opacity.h hudset_load / hudset_save) in a fresh folder: missing reads the
 * default, each value written reads back, a value not in the list is refused on both sides. ctl: hudset_load's. */
static bool place_file_run(unsigned kind, unsigned ctl, bool *refused_ok)
{
	char base[] = "/tmp/hud-place-XXXXXX", dir[600], path[700], why[PATH_MAX + 96], line[64];
	if (!mkdtemp(base))
		return false;
	snprintf(dir, sizeof dir, "%s/system_data/priv/arielos", base);
	const struct hudset_def *d = &hudset_defs[kind];
	unsigned v = 7;
	bool ok = hudset_load(kind, dir, &v, ctl, why, sizeof why) == 1 && v == d->dflt;
	snprintf(path, sizeof path, "%s/%s", dir, d->file);
	for (unsigned i = 0; i < d->n; i++) {
		ok &= hudset_save(kind, dir, d->val[i], why, sizeof why) == 0;
		ok &= hudset_load(kind, dir, &v, ctl, why, sizeof why) == 0 && v == d->val[i];
		FILE *f = fopen(path, "r");
		char want[48];
		snprintf(want, sizeof want, "%s %s\n", d->word, d->tok[i]);
		ok &= f && fgets(line, sizeof line, f) && !strcmp(line, want);
		if (f)
			fclose(f);
	}
	const unsigned last = d->val[d->n - 1];
	ok &= hudset_save(kind, dir, 55, why, sizeof why) == -1 && hudset_save(kind, dir, 9, why, sizeof why) == -1;
	ok &= hudset_load(kind, dir, &v, ctl, why, sizeof why) == 0 && v == last;      /* a refused save left the file */
	static const char *const bad_size[] = { "size huge\n", "size 80\n", "size\n", "opacity 80\n", "size small x\n",
	                                        "size Small\n", "garbage" };
	static const char *const bad_pos[] = { "position middle\n", "position 1\n", "position\n", "size top-left\n",
	                                       "position top-left x\n", "position Top-left\n", "garbage" };
	const char *const *bad = kind == HUDSET_SIZE ? bad_size : bad_pos;
	*refused_ok = true;
	for (unsigned i = 0; i < 7; i++) {
		FILE *f = fopen(path, "w");
		if (!f)
			return false;
		fputs(bad[i], f);
		fclose(f);
		*refused_ok &= hudset_load(kind, dir, &v, ctl, why, sizeof why) == -1 && v == d->dflt;
	}
	unlink(path);
	char cmd[700];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", base);
	ok &= system(cmd) == 0;
	return ok;
}

static void draw_checks(const uint64_t now, const char *png_dir)
{
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/hud.afn", &alen), *raw = read_all("font/hud.r8", &rlen);
	char err[128] = "";
	static struct ui_font font;
	printf("== the drawing (launcher/hud_draw.h, the three columns)\n");
	if (!afn || !raw || ui_font_parse(&font, afn, alen, err, sizeof err) || hud_font_ok(&font, err, sizeof err) ||
	    rlen != (size_t)font.h->atlas_w * font.h->atlas_h) {
		printf("        %s\n", err);
		expect(false, "the HUD's font: font/hud.afn and font/hud.r8 (run from shell/ after make)");
		free(afn);
		free(raw);
		return;
	}
	font.atlas = raw;
	cv.cv.font = &font;
	struct hud_model m;
	expect(font.size[HUD_ST_LEAD]->px == 40 && font.size[HUD_ST_LEAD]->weight == 600 &&
	       font.size[HUD_ST_VALUE]->px == 24 && font.size[HUD_ST_VALUE]->weight == 600 &&
	       font.size[HUD_ST_UNIT]->px == 24 && font.size[HUD_ST_UNIT]->weight == 400 &&
	       font.size[HUD_ST_GROUP]->px == 18 && font.size[HUD_ST_GROUP]->weight == 600,
	       "the HUD's table: Lead 40/600, Value 24/600, Unit 24/400, Group 18/600 (one scale, 2026-12-18)");
	const struct hud_machine mach = { .temp_known = true, .temp_mc = 61400, .clock_known = true, .clock_mhz = 1500,
	                                  .cus_known = true, .cus = 24, .limit_known = true, .limit_c = 85 };
	const uint32_t pl = plate();

	/* level 1: one line, its fixed width, the temperature at a fixed place */
	const int w9 = (int)hud_draw_width(9), w100 = (int)hud_draw_width(100);
	hud_model_build(&m, HUD_FPS, rec, nrec, P, now, 0);
	hud_model_machine(&m, &mach);
	draw(&m, 0);
	const int w1 = (int)cv.w, h1 = (int)cv.h;
	const int want_w1 = hud_l1_temp_x(&cv) + ui_text_width(&font, HUD_ST_VALUE, "000") + HUD_UNIT_GAP +
	                    ui_text_width(&font, HUD_ST_UNIT, HUD_DEG) + HUD_PAD_X;
	printf("        level 1: plate %d x %d (widths %d at 9 fps, %d at 100 fps); inside %#010x (plate %#010x), right of "
	       "it %#010x, below %#010x, corner %#010x\n", w1, h1, w9, w100, at(w1 / 2, 8), pl, at(w1 + 8, h1 / 2),
	       at(w1 / 2, h1), at(0, 0));
	expect(h1 == HUD_H1 && w1 == want_w1 && near(at(w1 / 2, 8), pl),
	       "level 1: \"000 fps\", 32 px, \"000 °C\" plus 28 px each side, 20 + 48 + 22 px high, deep-trench at .80");
	expect(w9 == w1 && w100 == w1, "level 1 keeps one width from 0 to 999 fps");
	expect(at(w1 + 8, h1 / 2) == 0 && at(w1 / 2, h1) == 0 && at(HUD_W - 1, HUD_H - 1) == 0 && at(0, 0) == 0,
	       "right of and below the plate and at its rounded corner: transparent (alpha 0)");
	expect(near(at(w1 / 2, 0), pl), "no edge: the plate's top row is the plate's colour");
	hud_model_build(&m, HUD_TIMES, rec, nrec, P, now, 0);
	draw(&m, 0);
	const int w2 = (int)cv.w, h2 = (int)cv.h;
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, 0);
	draw(&m, 0);
	printf("        level 2: %d x %d, level 3: %u x %u\n", w2, h2, cv.w, cv.h);
	expect(w2 == 780 && h2 == 197 && cv.w == 780 && cv.h == 345,
	       "level 2 is 780 x 197 and level 3 780 x 345 (three columns of 220, 32 apart, 28 inside; the trace)");

	/* the text inside the padding at every level */
	for (unsigned lv = HUD_FPS; lv <= HUD_GRAPH; lv++) {
		hud_model_build(&m, lv, rec, nrec, P, now, 0);
		hud_model_machine(&m, &mach);
		draw(&m, 0);
		char what[200];
		snprintf(what, sizeof what, "level %u: the text inside the plate's padding (x %d..%d of %d, y %d..%d of %u)", lv,
		         cv.cv.text_x0, cv.cv.text_x1, cv.w, cv.cv.text_y0, cv.cv.text_y1, cv.h);
		const int ylim = lv == HUD_GRAPH ? HUD_GRAPH_Y : (int)cv.h - HUD_PAD_BOT / 2;
		expect(cv.cv.text_x0 >= HUD_PAD_X && cv.cv.text_x1 < (int)cv.w - HUD_PAD_X && cv.cv.text_y0 >= HUD_PAD_TOP / 2 &&
		       cv.cv.text_y1 < ylim, what);
	}

	/* the columns' heads: the rule and the name in the group's hue, no other group's hue there */
	unsigned head_own[HUD_NCOLS], head_other[HUD_NCOLS];
	for (int pass = 0; pass < 2; pass++) {
		hud_model_build(&m, HUD_TIMES, rec, nrec, P, now, 0);
		hud_model_machine(&m, &mach);
		draw(&m, pass ? HUD_DRAW_CTL_ONE_HUE : 0);
		bool ok = true;
		for (unsigned i = 0; i < HUD_NCOLS; i++) {
			const int x0 = hud_col_x(&cv.g, i), x1 = x0 + HUD_COL_W;
			head_own[i] = count(hues[i], x0, HUD_PAD_TOP, x1, HUD_LEAD_Y);
			head_other[i] = 0;
			for (unsigned j = 0; j < HUD_NCOLS; j++)
				if (j != i)
					head_other[i] += count(hues[j], 0, 0, HUD_W, HUD_H) - count(hues[j], hud_col_x(&cv.g, j), HUD_PAD_TOP,
					                                                             hud_col_x(&cv.g, j) + HUD_COL_W, HUD_LEAD_Y);
			ok &= head_own[i] > (unsigned)(HUD_COL_W * HUD_RULE_H) && count(hues[i], x0, HUD_PAD_TOP, x1, HUD_PAD_TOP + HUD_RULE_H) ==
			      (unsigned)(HUD_COL_W * HUD_RULE_H) && head_other[i] == 0;
		}
		printf("        %scolumn heads: own hue pixels %u / %u / %u, hues elsewhere %u / %u / %u\n",
		       pass ? "control (one hue): " : "", head_own[0], head_own[1], head_own[2], head_other[0], head_other[1],
		       head_other[2]);
		expect(pass ? !ok : ok, pass ? "control: the heads drawn in tide-dim are seen"
		                             : "the columns' heads: a 3 px rule 220 wide and the name in the group's hue "
		                               "(frame, GPU, heat), each hue only in its own head");
	}

	/* the warning: amber on the heat column's lead within 5 C of the user's limit, nowhere else */
	{
		struct hud_machine hot = mach;
		unsigned lead79, lead80, elsewhere80, l1_80, ctl80;
		const int hx = hud_col_x(&cv.g, 2);
		hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, 0);
		hot.temp_mc = 79400;
		hud_model_machine(&m, &hot);
		draw(&m, 0);
		lead79 = count(AMBER, 0, 0, HUD_W, HUD_H);
		hot.temp_mc = 80000;
		hud_model_machine(&m, &hot);
		draw(&m, 0);
		lead80 = count(AMBER, hx, HUD_LEAD_Y, hx + HUD_COL_W, HUD_ROWS_Y);
		elsewhere80 = count(AMBER, 0, 0, HUD_W, HUD_H) - lead80;
		draw(&m, HUD_DRAW_CTL_WARN_AT);
		ctl80 = count(AMBER, 0, 0, HUD_W, HUD_H);
		struct hud_model m1;
		hud_model_build(&m1, HUD_FPS, rec, nrec, P, now, 0);
		hud_model_machine(&m1, &hot);
		draw(&m1, 0);
		l1_80 = count(AMBER, 0, 0, HUD_W, HUD_H);
		printf("        amber pixels: 79 C of 85 %u; 80 C %u on the heat lead, %u elsewhere; level 1 at 80 C %u; "
		       "control (at the limit only) %u\n", lead79, lead80, elsewhere80, l1_80, ctl80);
		expect(lead79 == 0 && lead80 > 50 && elsewhere80 == 0 && l1_80 > 20,
		       "the warning: the temperature amber at 5 C under the user's limit (80 of 85) and not at 79, on the heat "
		       "lead only (level 1: its temperature)");
		expect(ctl80 == 0, "control: the warning only at the limit itself is seen");
		hot.limit_known = false;
		hud_model_machine(&m, &hot);
		draw(&m, 0);
		expect(count(AMBER, 0, 0, HUD_W, HUD_H) == 0, "no warning without a known limit (a PC, no setter)");
	}

	/* "limited" beside the clock while the temperature limit holds it, in tide-dim, not coral */
	{
		struct hud_machine lim = mach;
		lim.clock_mhz = 1000;
		const int lx = hud_col_x(&cv.g, 1) + ui_text_width(&font, HUD_ST_VALUE, "1000") + HUD_UNIT_GAP +
		               ui_text_width(&font, HUD_ST_UNIT, "MHz") + 2;
		hud_model_build(&m, HUD_TIMES, rec, nrec, P, now, 0);
		hud_model_machine(&m, &lim);
		draw(&m, 0);
		const unsigned off = inked(lx, HUD_ROW_Y(0), hud_col_x(&cv.g, 1) + HUD_COL_W, HUD_ROW_Y(1));
		lim.limited = true;
		hud_model_machine(&m, &lim);
		draw(&m, 0);
		const unsigned on = inked(lx, HUD_ROW_Y(0), hud_col_x(&cv.g, 1) + HUD_COL_W, HUD_ROW_Y(1));
		const unsigned warm = count(CORAL, 0, 0, HUD_W, HUD_H) + count(AMBER, 0, 0, HUD_W, HUD_H);
		printf("        after \"1000 MHz\": %u pixels not limited, %u limited (inside the column); coral or amber %u\n",
		       off, on, warm);
		expect(off == 0 && on > 100 && warm == 0, "\"limited\" after the clock while the limit holds it, inside the GPU "
		                                         "column, never warm");
	}

	/* level 3: the trace */
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, 0);
	draw(&m, 0);
	unsigned wrong;
	const bool line = line_matches(&wrong);
	printf("        the line: %u of 200 samples off the script's place\n", wrong);
	expect(line, "the line: the last 200 finished pictures' screen times in the frame hue, oldest to newest, on "
	             "0..max(50 ms, the largest), at the script's places");
	const unsigned others = graph_others();
	printf("        graph box: %u pixels neither plate, area, reference nor line\n", others);
	expect(others == 0, "the trace: the frame-hue line, the GPU-hue area and the 33.3 ms reference on the plate, no axes, "
	                    "grid or other colour");
	{
		const int ry = hud_graph_y(&cv.g, (uint64_t)(HUD_REF_MS * 1e6), 0, 0) + HUD_LINE_PX - 1;
		unsigned refn = 0;
		for (int x = HUD_GRAPH_X; x < HUD_GRAPH_X + HUD_GRAPH_W; x++)
			refn += near(at(x, ry), ref_px()) || near(at(x, ry), ref_area_px()) || at(x, ry) == FHUE;
		printf("        the reference on row %d: %u of %d columns\n", ry, refn, HUD_GRAPH_W);
		expect(refn == (unsigned)HUD_GRAPH_W, "the 33.3 ms reference across the trace (under the line where they cross)");
	}
	unsigned awrong, acov, aunk;
	const bool area = area_matches(&awrong, &acov, &aunk);
	printf("        the GPU time's area: %u of 200 samples off the script's place (%u under the line, %u unknown)\n",
	       awrong, acov, aunk);
	expect(area && aunk > 0 && acov < 100, "the GPU time's area: each sample's top at its GPU time on the line's scale, "
	                                       "down to the graph's bottom; none in the column of an unknown one");
	{
		unsigned cwrong, ccov, cunk;
		draw(&m, HUD_DRAW_CTL_GPU_SCREEN);
		const bool carea = area_matches(&cwrong, &ccov, &cunk);
		printf("        control (the screen time as the GPU's): the area %u samples off\n", cwrong);
		expect(!carea, "control: the area drawn from the screen time is seen");
		static struct hud_model mg;
		hud_model_build(&mg, HUD_GRAPH, rec, nrec, P, now, HUD_CTL_GPU_NEXT);
		draw(&mg, 0);
		const bool narea = area_matches(&cwrong, &ccov, &cunk);
		printf("        control (each bar the next picture's GPU time): the area %u samples off\n", cwrong);
		expect(!narea, "control: the next picture's GPU time drawn on a sample is seen");
	}
	int gap;
	unsigned between, outside;
	const bool clear = caption_clear(&gap, &between, &outside);
	printf("        the caption at >999 vbl / max >9999 ms: %d px after \"frame time, last 200\", %u pixels between, %u "
	       "in the right padding\n", gap, between, outside);
	expect(clear, "the caption: \"frame time, last 200\" and \"N vbl late · max X ms\" on one row, 24 px or more "
	              "between them at the widest values, inside the padding");
	const int xl = GX(199);

	/* the values stay put */
	unsigned nv, mv;
	bool put = values_put(HUD_GRAPH, 0, &nv, &mv);
	printf("        level 3: %u values, %u moved between 9 fps / 9.8 ms / 9 C and 120 fps / 99.8 ms / 100 C\n", nv, mv);
	expect(put, "every value at a fixed x at level 3 (left-aligned on its column or after its label)");
	put = values_put(HUD_FPS, 0, &nv, &mv);
	printf("        level 1: %u values, %u moved\n", nv, mv);
	expect(put, "level 1: the temperature at a fixed x after the widest \"000 fps\"");
	put = values_put(HUD_FPS, HUD_DRAW_CTL_FLOW, &nv, &mv);
	printf("        control (level 1's temperature after the FPS as drawn): %u moved\n", mv);
	expect(!put, "control: the temperature following the FPS's digits is seen moving");

	/* the title on time: nothing moves between two pictures; a stall: the title stopped 1.5 s
	 * ago, the HUD moves with it; then the next picture */
	bool same_img;
	unsigned moved;
	same_img = drawing_still(0, 16 * MS, &moved);
	printf("        on time: %u pixels differ between 5 ms and 16 ms after the last picture\n", moved);
	expect(same_img, "the title on time: the HUD drawn 16 ms after the last picture equals the one drawn 5 ms after it");
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + 5 * MS, 0);
	hud_model_machine(&m, &mach);
	draw(&m, 0);
	const unsigned coral_on_time = count(CORAL, 0, 0, HUD_W, HUD_H);
	same_img = drawing_still(0, STALL_NS, &moved);
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + STALL_NS, 0);
	hud_model_machine(&m, &mach);
	draw(&m, 0);
	const int live_row = top_ink(xl);
	const int fx = hud_col_x(&cv.g, 0);
	const unsigned coral_last = count(CORAL, fx, HUD_ROW_Y(0), fx + HUD_COL_W, HUD_ROW_Y(1));
	const unsigned coral_caption = count(CORAL, HUD_W / 2, HUD_KEY_Y, HUD_W, HUD_KEY_Y + HUD_KEY_LINE);
	const unsigned coral_graph = count(CORAL, HUD_GRAPH_X, HUD_GRAPH_Y, HUD_GRAPH_X + HUD_GRAPH_W, HUD_GRAPH_Y + HUD_GRAPH_H);
	const unsigned coral_all = count(CORAL, 0, 0, HUD_W, HUD_H);
	const unsigned ink_live = count(FHUE, GX(198) + 1, HUD_GRAPH_Y, GX(199) + 1, HUD_GRAPH_Y + HUD_GRAPH_H);
	printf("        a stall of 1.5 s: %u pixels differ from 5 ms after the last picture; the live sample's row %d "
	       "(the graph's top %d); coral pixels: %u on time; late: %u on the last screen time, %u in the caption's "
	       "right half, %u in the trace (%u frame hue in the live segment's columns), %u elsewhere\n", moved, live_row,
	       HUD_GRAPH_Y, coral_on_time, coral_last, coral_caption, coral_graph, ink_live,
	       coral_all - coral_last - coral_caption - coral_graph);
	expect(!same_img && live_row == HUD_GRAPH_Y, "a stall as it happens: the HUD drawn 1.5 s after the last picture "
	                                             "has moved, the live sample at the trace's top");
	expect(coral_on_time == 0 && coral_last > 0 && coral_caption > 0 && coral_graph > 0 && ink_live == 0 &&
	       coral_all == coral_last + coral_caption + coral_graph,
	       "colour means late: no coral while on time; late: the last screen time, the caption's count and max and "
	       "the live segment in it, nothing else");
	draw(&m, HUD_DRAW_CTL_ONE_INK);
	const unsigned coral_one_ink = count(CORAL, 0, 0, HUD_W, HUD_H);
	printf("        control (the late state in plain inks): %u coral pixels\n", coral_one_ink);
	expect(coral_one_ink == 0, "control: the late state drawn in plain inks is seen");
	hud_model_build(&m, HUD_GRAPH, rec2, nrec2, P, shown[NPIC - 1] + STALL_NS + 5 * MS, 0);
	draw(&m, 0);
	uint64_t lo, hi;
	hud_graph_range(&m, &lo, &hi);
	const int x0 = GX(198);
	const int prev_row = HUD_GRAPH_Y + HUD_GRAPH_H - HUD_LINE_PX -
	                     (int)lround((shown[NPIC - 1] - shown[NPIC - 2]) / 1e6 / (STALL_NS / 1e6) * GH);
	bool top = at(xl, HUD_GRAPH_Y) == FHUE && at(xl, HUD_GRAPH_Y + 1) == FHUE && top_ink(x0) == prev_row;
	for (int y = HUD_GRAPH_Y; y < prev_row; y++) {
		bool row = false;
		for (int x = x0; x <= xl; x++)
			row |= at(x, y) == FHUE;
		top &= row;
	}
	printf("        after the stall: the last sample %.0f ms, the max %.0f ms; the line at the trace's top %s, the "
	       "sample before it on row %d (want %d); coral pixels %u\n",
	       m.nbars ? m.bar[m.nbars - 1].screen_ns / 1e6 : 0.0, hi / 1e6, top ? "yes" : "no", top_ink(x0), prev_row,
	       count(CORAL, 0, 0, HUD_W, HUD_H));
	expect(top && hi == STALL_NS && count(CORAL, 0, 0, HUD_W, HUD_H) == 0,
	       "the stall, once the next picture is shown: its 1.5 s sample at the top in the frame hue again, the scale "
	       "grown to it, a joined rise, the max reads it, no coral");
	int rows[2];
	const bool apart = long_apart(0, rows);
	printf("        two long samples, 300 ms and 1.5 s: rows %d and %d\n", rows[0], rows[1]);
	expect(apart, "two long samples on different rows (300 ms at a fifth of the 1.5 s one): no plateau");

	/* no data yet: no records at all, no machine */
	hud_model_build(&m, HUD_GRAPH, rec, 0, P, now, 0);
	draw(&m, 0);
	const unsigned ink_none = count(INK, 0, 0, HUD_W, HUD_H);
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, 0);
	hud_model_machine(&m, &mach);
	draw(&m, 0);
	const unsigned ink_data = count(INK, 0, 0, HUD_W, HUD_H);
	printf("        foam-ink pixels: %u with no records, %u with the script's\n", ink_none, ink_data);
	expect(ink_none == 0 && ink_data > 500, "no data yet: every value reads \"--\" in tide-dim, none looks measured");
	char s[16];
	hud_ms(s, sizeof s, 12000 * MS);
	bool caps = !strcmp(s, ">9999");
	hud_ms(s, sizeof s, 0);
	caps &= !strcmp(s, HUD_NONE);
	hud_count(s, sizeof s, 1500);
	caps &= !strcmp(s, ">999");
	hud_count(s, sizeof s, 999);
	caps &= !strcmp(s, "999");
	expect(caps, "values past their cap read \">9999\" / \">999\", 0 ms reads \"--\"");

	printf("== hud_draw8, the launcher's drawing (the kept plate, 8-bit blending)\n");
	{
		struct hud_machine hot = mach;
		hot.temp_mc = 82000;
		hot.clock_mhz = 1000;
		hot.limited = true;
		struct { unsigned level; uint64_t at; unsigned n; const struct hud_machine *mc; const char *what; } cases[] = {
			{ HUD_FPS, now, nrec, &mach, "level 1" }, { HUD_TIMES, now, nrec, &mach, "level 2" },
			{ HUD_GRAPH, now, nrec, &mach, "level 3" }, { HUD_GRAPH, now, nrec, &hot, "level 3, warm and limited" },
			{ HUD_GRAPH, shown[NPIC - 1] + 550 * MS, nrec, &mach, "level 3, a stall as it happens" },
			{ HUD_GRAPH, shown[NPIC - 1] + STALL_NS + 5 * MS, nrec2, &mach, "level 3, after a stall" },
			{ HUD_GRAPH, now, 0, NULL, "level 3, no data" },
			{ HUD_FPS, now, nrec, &hot, "level 1 again (the plate redrawn smaller)" },
		};
		bool all = true;
		for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
			hud_model_build(&m, cases[i].level, cases[i].n == nrec2 ? rec2 : rec, cases[i].n, P, cases[i].at, 0);
			if (cases[i].mc)
				hud_model_machine(&m, cases[i].mc);
			draw(&m, 0);
			cv.ctl = 0;
			hud_draw8(&cv, &m, img8, HUD_W);
			unsigned npx;
			const unsigned worst = diff8(&npx);
			printf("        %-42s %6u pixels differ, at most %u / 255\n", cases[i].what, npx, worst);
			all &= worst <= 2;
		}
		expect(all, "hud_draw8 equals hud_draw within 2 / 255 at every level, warm, limited, in and after a stall and "
		            "with no data");
		hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, 0);
		hud_model_machine(&m, &mach);
		struct timespec t0, t1;
		clock_gettime(CLOCK_MONOTONIC, &t0);
		for (int i = 0; i < 100; i++)
			hud_draw8(&cv, &m, img8, HUD_W);
		clock_gettime(CLOCK_MONOTONIC, &t1);
		const double d8 = ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 100;
		clock_gettime(CLOCK_MONOTONIC, &t0);
		for (int i = 0; i < 20; i++) {
			hud_draw(&cv, &m);
			hud_store(&cv, img, HUD_W);
		}
		clock_gettime(CLOCK_MONOTONIC, &t1);
		const double df = ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 20;
		printf("        level 3 per call on this CPU (not judged): hud_draw8 %.3f ms, hud_draw + hud_store %.3f ms\n", d8,
		       df);
	}

	large_same(&m, &mach, now);
	size_checks(&m, &mach, now, png_dir);
	opacity_checks(&m, &mach, now);
	{
		bool refused, refused_ctl;
		const bool rt = opa_file_run(0, &refused);
		expect(rt, "the opacity's file: missing reads 100, a step written (its folder made) reads back, a value not a "
		           "step is not written");
		expect(refused, "a refused file (55, 0, 120, no value, another word, a tail, garbage) reads as 100");
		opa_file_run(HUDO_CTL_ANY, &refused_ctl);
		expect(!refused_ctl, "control: a file whose value is not a step, accepted, is seen");
		expect(hudo_step(100, 1) == 100 && hudo_step(100, -1) == 80 && hudo_step(20, -1) == 20 &&
		       hudo_step(20, 1) == 40 && hudo_next(20) == 100 && hudo_next(100) == 80 && hudo_use(55) == 100 &&
		       hudo_use(0) == 100, "the steps: 20..100 by 20, left / right stop at the ends, confirm wraps 20 -> 100, "
		       "anything else draws at 100");
	}

	printf("== controls of the drawing (each check must fail)\n");
	{
		hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, 0);
		cv.ctl = 0;
		hud_draw8(&cv, &m, img8, HUD_W);        /* the kept plate at level 3's size */
		hud_model_build(&m, HUD_FPS, rec, nrec, P, now, 0);
		draw(&m, 0);
		cv.ctl = HUD_DRAW_CTL_STALE_PANEL;
		hud_draw8(&cv, &m, img8, HUD_W);
		cv.ctl = 0;
		unsigned npx;
		expect(!(diff8(&npx) <= 2), "control: the kept plate not redrawn on a size change is seen");
		cv.panel_w = 0;                         /* the next hud_draw8 draws the plate again */
	}
	const bool plateau = long_apart(HUD_DRAW_CTL_FIXED, rows);
	printf("        fixed 0..50 ms: the 300 ms and 1.5 s samples on rows %d and %d\n", rows[0], rows[1]);
	expect(!plateau, "control: the fixed 0..50 ms scale with the 49.9 clamp is seen (the two long samples on one row, "
	                 "the plateau)");
	same_img = drawing_still(HUD_CTL_PENDING, 16 * MS, &moved);
	printf("        live at all times: %u pixels differ between 5 ms and 16 ms after the last picture\n", moved);
	expect(!same_img, "control: the picture on the screen live at all times is seen moving with the title on time");
	same_img = drawing_still(HUD_CTL_FINISHED, STALL_NS, &moved);
	printf("        never live: %u pixels differ between 5 ms and 1.5 s after the last picture\n", moved);
	expect(same_img, "control: finished pictures only is seen (the HUD drawn 1.5 s into the stall as before it)");

	live_checks(&font);
	load_checks(&font);
	menu_checks(&font);
	osk_checks(&font, png_dir);
	msg_checks(&font);
	save_checks(&font);
	mach_checks(&font);

	if (png_dir) {
		printf("== the previews (the HUD over a stand-in title picture)\n");
		static const unsigned widths[2] = { 1920, 2560 };
		struct hud_machine limited = mach, warm = mach;
		limited.temp_mc = 86200;
		limited.clock_mhz = 1000;
		limited.limited = true;
		warm.temp_mc = 81000;
		for (unsigned wi = 0; wi < 2; wi++) {
			const unsigned W = widths[wi];
			for (unsigned lv = HUD_FPS; lv <= HUD_GRAPH; lv++) {
				char name[32];
				snprintf(name, sizeof name, "l%u", lv);
				hud_model_build(&m, lv, rec, nrec, P, now, 0);
				hud_model_machine(&m, &mach);
				preview(png_dir, name, &m, W, 1080, false);
			}
			hud_model_build(&m, HUD_GRAPH, rec, 0, P, now, 0);
			preview(png_dir, "l3-nodata", &m, W, 1080, false);
			hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + 550 * MS, 0);
			hud_model_machine(&m, &mach);
			preview(png_dir, "l3-late", &m, W, 1080, false);
			hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, 0);
			hud_model_machine(&m, &limited);
			preview(png_dir, "l3-limited", &m, W, 1080, false);
			hud_model_machine(&m, &warm);
			preview(png_dir, "l3-warm", &m, W, 1080, false);
			hud_model_machine(&m, &mach);
			preview(png_dir, "l3-bright", &m, W, 1080, true);
			for (unsigned pct = 100; pct >= 20 && W == 1920; pct -= 20) {
				char name[32];
				snprintf(name, sizeof name, "l3-bright-opacity-%u", pct);
				m.opacity = pct;
				preview(png_dir, name, &m, W, 1080, true);
			}
			m.opacity = 100;
		}
	}
	free(afn);
	free(raw);
}

int main(int argc, char **argv)
{
	script();
	script_after_stall();
	const uint64_t now = shown[NPIC - 1] + 5 * MS;
	struct hud_model m;
	char line[HUD_LINES][HUD_LINE_MAX], want[HUD_LINE_MAX];

	/* the script's own answers */
	/* FPS: the pictures of the last whole 500 ms sample period at the last picture, times two
	 * (MangoHud's sampling, updated at a present) */
	const uint64_t se = shown[NPIC - 1] / HUD_FPS_SAMPLE_NS * HUD_FPS_SAMPLE_NS;
	unsigned fps = 0, held3 = 0;
	const unsigned first5 = NPIC - HUD_HISTORY;     /* the last 200 pictures */
	uint64_t max5 = 0;
	for (unsigned k = 0; k < NPIC; k++)
		fps += shown[k] >= se - HUD_FPS_SAMPLE_NS && shown[k] < se;
	fps *= 2;
	for (unsigned k = first5 + 1; k < NPIC; k++) {  /* the screen times inside the 200 pictures */
		held3 += vbl[k] - vbl[k - 1] == 3;
		if (shown[k] - shown[k - 1] > max5)
			max5 = shown[k] - shown[k - 1];
	}

	printf("== level 1 and 2 (now = the last picture + 5 ms)\n");
	hud_model_build(&m, HUD_TIMES, rec, nrec, P, now, 0);
	printf("        fps %u (script %u); 200 pictures: p50 %.3f ms, max %.3f ms (script %.3f), held 3: %u (script %u)\n", m.fps,
	       fps, m.times.p50_ns / 1e6, m.times.max_ns / 1e6, max5 / 1e6, m.times.held[3], held3);
	expect(m.fps == fps && fps >= 48 && fps <= 52,
	       "FPS: the last whole 500 ms sample period's pictures, times two, about 50 (60 Hz, one in ten held 3)");
	expect(m.times.max_ns == max5 && max5 > 3 * P - 100000 && max5 < 3 * P + 100000,
	       "frame time max: the slowest screen time of the last 200 pictures, 3 vblanks");
	expect(m.times.p50_ns > P - 100000 && m.times.p50_ns < P + 100000, "frame time p50: 1 vblank (within the jitter)");
	expect(m.times.held[3] == held3 && held3 > 0, "the frames held 3 in the last 200 pictures, by the flip events' count");
	expect(m.last_ns == shown[NPIC - 1] - shown[NPIC - 2], "the last frame time: the last two pictures shown");
	expect(m.nbars == 0, "level 2 has no graph");
	expect(hud_lines(&m, line) == 3, "level 2: three lines (the columns FRAME, GPU, HEAT)");
	snprintf(want, sizeof want, "FRAME %u fps  ", fps);
	expect(!strncmp(line[0], want, strlen(want)), "the first line reads the FPS");

	printf("== level 3, the graph\n");
	unsigned wrong;
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, 0);
	expect(bars_match(&m, &wrong, 0), "200 bars (level 2's window): each finished picture's vblanks, screen time and "
	                                  "frame time, none for the one still on the screen, on time (the flip of the "
	                                  "buffer already shown is not a bar)");
	unsigned h3 = 0, s3 = 0;
	for (unsigned i = 0; i < m.nbars; i++)
		h3 += m.bar[i].held == 3;
	for (unsigned k = NPIC - 1 - HUD_BARS; k + 1 < NPIC; k++)
		s3 += vbl[k + 1] - vbl[k] == 3;
	printf("        %u bars, %u held 3 (script %u), %u vblanks late, latency p50 %.2f ms\n", m.nbars, h3, s3,
	       m.late_vblanks, m.latency_p50_ns / 1e6);
	expect(h3 == s3 && s3 > 0 && m.late_vblanks == 2 * s3, "the bars held 3, each 2 vblanks beyond the median of 1");
	expect(m.latency_p50_ns > P - MS - 200000 && m.latency_p50_ns < P - MS + 200000,
	       "latency p50: submitted 1 ms after the previous picture, shown one vblank later");
	expect(hud_lines(&m, line) == 4, "level 3: four lines (the three columns and the trace's caption)");
	/* GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md, step 2: the model only) */
	{
		unsigned gk, gf;
		uint64_t g50, g99, gmax;
		gpu_script(&gk, &gf, &g50, &g99, &gmax);
		printf("        GPU: %u of %u flips known, p50 %.1f ms, p99 %.1f, max %.1f (script %u of %u, %.1f, %.1f, "
		       "%.1f); the picture on the screen %.1f ms\n", m.times.gpu_known, m.times.gpu_flips,
		       m.times.gpu_p50_ns / 1e6, m.times.gpu_p99_ns / 1e6, m.times.gpu_max_ns / 1e6, gk, gf, g50 / 1e6,
		       g99 / 1e6, gmax / 1e6, m.gpu_last_ns / 1e6);
		expect(m.times.gpu_known == gk && m.times.gpu_flips == gf && m.times.gpu_p50_ns == g50 &&
		       m.times.gpu_p99_ns == g99 && m.times.gpu_max_ns == gmax,
		       "GPU time: p50 / p99 / max over level 2's window, the unknown frames out, the flip of the buffer "
		       "already shown in");
		expect(m.gpu_last_known && m.gpu_last_ns == gpu_of(NPIC - 1), "GPU time: the picture on the screen's");
		const unsigned wrong = gpu_bars_wrong(&m);
		expect(wrong == 0, "GPU time: each bar carries its own picture's GPU time, unknown ones flagged");
		static struct hud_model gc;
		hud_model_build(&gc, HUD_GRAPH, rec, nrec, P, now, HUD_CTL_GPU_NEXT);
		const unsigned cw = gpu_bars_wrong(&gc);
		printf("        control (the next picture's GPU time): %u of %u bars wrong\n", cw, gc.nbars);
		expect(cw > 0, "control: the next picture's GPU time on a bar is seen");
	}
	expect(still_between_pictures(0), "the title on time: the model 16 ms after the last picture as it was 5 ms after "
	                                  "it (MangoHud updates at a present), not late");
	/* late: past median (1) + 1/2 vblanks = 25.000 ms on the screen */
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + 25000000ull, 0);
	const bool at25 = m.late;
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + 25000001ull, 0);
	printf("        late at 25.000 ms: %s, at 25.001 ms: %s (median held %u)\n", at25 ? "yes" : "no", m.late ? "yes" : "no",
	       m.times.held_median);
	expect(!at25 && m.late && m.times.held_median == 1, "the picture on the screen is late past median + 1/2 vblanks: "
	                                                    "not at 25.000 ms, late at 25.001 (median 1 at 60 Hz)");
	const bool live_ok = stall_live(0, &wrong);
	printf("        a stall of 1.5 s: %u bars wrong\n", wrong);
	expect(live_ok, "a stall as it happens (1.5 s): 0 fps, the head time 1.5 s, the last bar live at 1.5 s with no "
	                "vblank count, the 199 finished bars one picture older");
	/* no jump: the live sample 1 us before the next picture, the finished one 5 ms after it */
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, shown[NPIC - 1] + STALL_NS - 1000, 0);
	const uint64_t live_end = m.nbars ? m.bar[m.nbars - 1].screen_ns : 0;
	const bool was_live = m.nbars && m.bar[m.nbars - 1].live;
	hud_model_build(&m, HUD_GRAPH, rec2, nrec2, P, shown[NPIC - 1] + STALL_NS + 5 * MS, 0);
	printf("        the live sample 1 us before the next picture %.6f ms, the finished one %.6f ms\n", live_end / 1e6,
	       m.bar[HUD_BARS - 1].screen_ns / 1e6);
	expect(was_live && m.nbars == HUD_BARS && !m.bar[HUD_BARS - 1].live && m.bar[HUD_BARS - 1].screen_ns == STALL_NS &&
	       m.bar[HUD_BARS - 1].held == STALL_NS / P && live_end + 1000 == STALL_NS && !m.late,
	       "the next picture shown: the 1.5 s picture is finished at the value the live sample had reached (1 us "
	       "apart), its vblanks as the flip events counted, the HUD no longer late");
	hud_model_build(&m, HUD_FPS, rec, nrec, P, now, 0);
	expect(m.nbars == 0 && m.times.pictures == 0 && hud_lines(&m, line) == 2 && !strcmp(line[1], "--"),
	       "level 1: the FPS line and the temperature (not known: \"--\")");
	hud_model_build(&m, HUD_OFF, rec, nrec, P, now, 0);
	expect(m.fps == 0 && hud_lines(&m, line) == 0, "off: nothing");


	printf("== GPU %% (launcher/hud.h: GPU time over screen time, level 2's window)\n");
	{
		static struct ariel_frame_rec gr[NPIC + 1];
		/* the script with every fourth picture's GPU time taken away (record index == picture up to 590) */
		memcpy(gr, rec, sizeof rec[0] * nrec);
		for (unsigned i = 0; i < nrec; i++)
			if (ariel_frame_is_picture(&gr[i]) && i % 4u == 1u)
				gr[i].gpu_flags = 0, gr[i].gpu_ns = 0;
		/* the script's own: pictures 400..598 (599 on the screen has no screen time yet) */
		uint64_t gsum = 0, ssum = 0, sall = 0;
		unsigned ip = 0, pk[NPIC];
		for (unsigned i = 0; i < nrec; i++)
			if (ariel_frame_is_picture(&gr[i]))
				pk[ip++] = i;
		for (unsigned k = NPIC - HUD_HISTORY; k + 1 < NPIC; k++) {
			const struct ariel_frame_rec *a = &gr[pk[k]];
			sall += shown[k + 1] - shown[k];
			if (a->gpu_flags & ARIEL_FR_GPU) {
				gsum += a->gpu_ns;
				ssum += shown[k + 1] - shown[k];
			}
		}
		const double exact = gsum * 100.0 / ssum;
		const unsigned want_pct = (unsigned)(exact + 0.5);
		hud_model_build(&m, HUD_TIMES, gr, nrec, P, now, 0);
		printf("        %.3f ms of GPU time over %.3f ms of their screen time: %.3f %% (all pictures' screen time %.3f "
		       "ms); the model %u%%\n", gsum / 1e6, ssum / 1e6, exact, sall / 1e6, m.gpu_pct);
		const bool val_ok = m.gpu_pct_known && m.gpu_pct == want_pct;
		expect(val_ok, "GPU %: the GPU times over the screen times of the pictures that carry one, the last 200 "
		               "pictures, x 100, rounded");
		/* the edge: the picture just before the window, and the one on the screen, given 1 s */
		static struct ariel_frame_rec ge[NPIC + 1];
		memcpy(ge, gr, sizeof gr[0] * nrec);
		const unsigned before = pk[NPIC - HUD_HISTORY - 1], on = pk[NPIC - 1];
		ge[before].gpu_ns = ge[on].gpu_ns = 1000000000u;
		ge[before].gpu_flags = ge[on].gpu_flags = ARIEL_FR_GPU;
		hud_model_build(&m, HUD_TIMES, ge, nrec, P, now, 0);
		const bool edge_ok = m.gpu_pct_known && m.gpu_pct == want_pct;
		expect(edge_ok, "GPU %: the window's edge (the picture before it and the one on the screen given 1 s: "
		                "unchanged)");
		static struct ariel_frame_rec gn[NPIC + 1];
		memcpy(gn, rec, sizeof rec[0] * nrec);
		for (unsigned i = 0; i < nrec; i++)
			gn[i].gpu_flags = 0, gn[i].gpu_ns = 0;
		hud_model_build(&m, HUD_TIMES, gn, nrec, P, now, 0);
		const bool none_ok = !m.gpu_pct_known && m.gpu_pct == 0;
		expect(none_ok, "GPU %: no picture with a GPU time, not known");
		hud_model_build(&m, HUD_FPS, gr, nrec, P, now, 0);
		expect(!m.gpu_pct_known, "GPU %: not at level 1");

		/* the HUD's text, the layout's grammar */
		struct hud_machine mc = { .temp_known = true, .temp_mc = 61400, .clock_known = true, .clock_mhz = 1000,
		                          .limited = true, .cus_known = true, .cus = 24, .limit_known = true, .limit_c = 85 };
		hud_model_build(&m, HUD_GRAPH, gr, nrec, P, now, 0);
		hud_model_machine(&m, &mc);
		const unsigned nl = hud_lines(&m, line);
		char w0[HUD_LINE_MAX], w1[HUD_LINE_MAX], w2[HUD_LINE_MAX], w3[HUD_LINE_MAX];
		uint64_t ghi = 0;
		for (unsigned i = 0; i < m.nbars; i++)
			ghi = m.bar[i].screen_ns > ghi ? m.bar[i].screen_ns : ghi;
		snprintf(w0, sizeof w0, "FRAME %u fps  %.1f ms  1%% low %.0f fps  p99 %.1f ms", m.fps, m.last_ns / 1e6,
		         m.times.low1_fps, m.times.p99_ns / 1e6);
		snprintf(w1, sizeof w1, "GPU %u %%  1000 MHz limited  24 CU  latency %.1f ms", want_pct, m.latency_p50_ns / 1e6);
		snprintf(w2, sizeof w2, "HEAT 61 °C  limit 85 °C");
		snprintf(w3, sizeof w3, "%u vbl late  max %.1f ms", m.late_vblanks, ghi / 1e6);
		for (unsigned i = 0; i < nl; i++)
			printf("        \"%s\"\n", line[i]);
		expect(nl == 4 && !strcmp(line[0], w0) && !strcmp(line[1], w1) && !strcmp(line[2], w2) && !strcmp(line[3], w3),
		       "the HUD's text: the columns FRAME, GPU (GPU %, the clock and \"limited\", the CUs, the latency), HEAT "
		       "(the temperature, the user's limit), the trace's caption");
		const struct hud_machine none = { 0 };
		hud_model_build(&m, HUD_TIMES, gn, nrec, P, now, 0);
		hud_model_machine(&m, &none);
		hud_lines(&m, line);
		printf("        \"%s\" \"%s\"\n", line[1], line[2]);
		expect(!strcmp(line[1], "GPU --  --  --") && !strcmp(line[2], "HEAT --  limit --"),
		       "the HUD's text: \"--\" for what is not known");

		printf("== controls of GPU %% (each check must fail)\n");
		hud_model_build(&m, HUD_TIMES, gr, nrec, P, now, HUD_CTL_GPU_ALL);
		printf("        every picture's screen time: %u%% (want %u%%)\n", m.gpu_pct, want_pct);
		const bool c_all = m.gpu_pct_known && m.gpu_pct == want_pct;
		hud_model_build(&m, HUD_TIMES, gn, nrec, P, now, HUD_CTL_GPU_ALL);
		printf("        every picture's screen time, no GPU time: %s %u%%\n", m.gpu_pct_known ? "known" : "not known",
		       m.gpu_pct);
		expect(!c_all && m.gpu_pct_known, "control: every picture's screen time in the denominator is seen (the "
		                                  "value, and known with no GPU time)");
		hud_model_build(&m, HUD_TIMES, ge, nrec, P, now, HUD_CTL_GPU_EDGE);
		printf("        the window one picture earlier: %u%% (want %u%%)\n", m.gpu_pct, want_pct);
		expect(!(m.gpu_pct_known && m.gpu_pct == want_pct), "control: the window one picture earlier is seen");
	}

	printf("== controls (each check must fail)\n");
	hud_model_build(&m, HUD_GRAPH, rec, nrec, P, now, HUD_CTL_SUBMIT);
	const bool sub_ok = bars_match(&m, &wrong, 0);
	printf("        bars timed by the submissions: %u of %u wrong\n", wrong, HUD_BARS);
	expect(!sub_ok, "control: the bars timed by the submissions are seen (the held-3 bars one picture off)");
	expect(!still_between_pictures(HUD_CTL_PENDING), "control: the picture on the screen live at all times is seen "
	                                                  "moving between two pictures of the title on time");
	expect(!stall_live(HUD_CTL_FINISHED, &wrong), "control: finished pictures only (the morning's model) is seen: the "
	                                               "stall leaves the model as it was");

	draw_checks(now, argc == 3 && !strcmp(argv[1], "--png") ? argv[2] : NULL);

	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
