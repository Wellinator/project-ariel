/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's Home screen as a quad list (sdk/PROPOSAL-game-library.md, point 5;
 * DESIGN.md, Layout). Shared by the launcher and ui_layout_test, which checks the text against the
 * prototype's anchors (launcher/layout.h).
 */
#ifndef ARIEL_LAUNCHER_HOME_H
#define ARIEL_LAUNCHER_HOME_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "backdrop.h"
#include "boot_scene.h"
#include "copy_run.h"
#include "report_run.h"     /* the notice's Save report: NOTE_SAVE and its status words */
#include "launch.h"
#include "layout.h"
#include "library.h"
#include "move.h"
#include "page_shapes.h"
#include "patches.h"
#include "power.h"
#include "rate_cap_text.h"
#include "settings.h"
#include "pkg_screen.h"     /* the Package Installer's page and the Installation Location's: their rules (launcher/pkg_draw.h draws them) */
#include "notif_list.h"     /* the bell's notification list: its rules (launcher/notif_list_draw.h draws it) */
#include "slide.h"
#include "ui.h"

/* A title: a line of titles.conf, or a folder of --games (game: its folder is the command's last
 * argument, as one word even with spaces). tile: its cover in the image atlas, -1 the empty card.
 * A game's id and version: its param.json's titleId and contentVersion ("": none); its size: the bytes of the
 * folder's files, counted when the Information sheet first asks (launcher/dirsize.h; step (e2)). */
enum title_size { SIZE_NONE, SIZE_COUNTING, SIZE_DONE, SIZE_FAILED };
struct title {
	char name[128], cmd[192], dir[512], facts[128];
	bool game;
	bool ps4;                       /* a PS4 title, as the library's read found it (library.h lib_title.ps4): title_cannot_run */
	int tile;
	char id[64], version[32];       /* id: ARIEL_TITLE_ID_MAX (system/libs/title_id_rule.h; launcher.c asserts it) */
	enum title_size size_state;
	unsigned long long size;
	unsigned long long largest;     /* its largest file's length (launcher/dirsize.h), known with the size */
	struct copy_place at;           /* a game's folder as its name was read (launcher/place.h) */
};

/* A title that Ariel lists and cannot start (sdk/CONTRACT-package-installer.md section 7, cannot-run-yet): a PS4 one. The one place that says so: the
 * page's Play, the focus, the facts, the hints, and the launcher's refusal (launcher.c play_refused). Wrong, a game that runs could not be started;
 * one missed goes to its launch screen and ends in the notice of title_image.h. */
enum { TCR_CTL_BLIND = 1u << 0, TCR_CTL_FOCUS = 1u << 1, TCR_CTL_FACTS = 1u << 2 };     /* ui_layout_test's: none is; the focus on Play; the facts "Ready" */
static unsigned tcr_ctl;
static inline bool title_cannot_run(const struct title *t) { return t->ps4 && !(tcr_ctl & TCR_CTL_BLIND); }

/* Why the last title ended, shown over Home until closed (sdk/PROPOSAL-title-end-notice.md; a plain
 * drawing in the existing grammar, the final design is the UI track's). */
struct home_notice {
	char title[128];                /* the title's name */
	char code[16];                  /* "AR-201" (docs/ERROR-CODES.md) */
	char summary[128];              /* the code's summary (ariel/title_end.h) */
	char subject[160];              /* what stopped: "libSceNet sceNetSocket" */
	char detail[768];               /* the log's line, shown by Details */
};
#define NOTE_CLOSE      "Close"
#define NOTE_DETAILS    "Details"
/* the third row, between them (sdk/PROPOSAL-error-reports.md option 7): NOTE_SAVE, and its status line's words
 * NOTE_SAVING, NOTE_SAVED, NOTE_SAVED_USB, NOTE_SAVE_FAIL, NOTE_NO_DRIVE: launcher/report_run.h */
#define NOTE_HIDE       "Hide details"
#define NOTE_SAVED_ROW  "Report saved"  /* the third row once this notice's report is saved (confirming does nothing) */

/* The notice's save as its drawing needs it (the look: DESIGN.md "Why a title ended"): NONE, no status line; SAVING,
 * this notice's save going (a pulsing dot before the line); SAVED and FAILED, its result (the line in ink; SAVED also
 * names the row NOTE_SAVED_ROW and drops the confirm hint on it); NO_DRIVE, nothing to write to; BUSY, an older
 * notice's save going or ariel_copy writing a drive (both dim, no dot). note_at_of derives it from the run with exactly report_status_text's branches
 * (launcher/report_run.h), so the phase and the sentence never disagree (ui_layout_test section 31 checks every state
 * against it). note_ctl: the controls of that check (NOTE_CTL_*). */
enum note_at { NOTE_AT_NONE, NOTE_AT_SAVING, NOTE_AT_SAVED, NOTE_AT_FAILED, NOTE_AT_NO_DRIVE, NOTE_AT_BUSY };
enum {
	NOTE_CTL_BUSY_AS_NONE = 1u << 0,        /* note_at_of: an older notice's save going read as no status */
	NOTE_CTL_DOT_ALWAYS = 1u << 1,          /* notice_scene: the dot before every status line, not only while saving */
	NOTE_CTL_RESULT_DIM = 1u << 2,          /* notice_scene: the result (saved, failed) dim like the others */
	NOTE_CTL_ROW_KEPT = 1u << 3,            /* notice_scene: the row still "Save report" once saved */
	NOTE_CTL_HINT_KEPT = 1u << 4,           /* notice_scene: the confirm hint kept on the saved row */
};
static unsigned note_ctl;
static inline enum note_at note_at_of(const struct report_run *r, unsigned gen, unsigned ctl)
{
	if (r->at == REPORT_RUNNING && r->gen != gen && r->busy_gen == gen && !(ctl & REPORT_CTL_STALE_GEN))
		return (note_ctl & NOTE_CTL_BUSY_AS_NONE) ? NOTE_AT_NONE : NOTE_AT_BUSY;
	if (r->at == REPORT_IDLE || (r->gen != gen && !(ctl & REPORT_CTL_STALE_GEN)))
		return NOTE_AT_NONE;
	return r->at == REPORT_RUNNING ? NOTE_AT_SAVING : r->at == REPORT_NO_DRIVE ? NOTE_AT_NO_DRIVE :
	       r->at == REPORT_COPY_BUSY ? NOTE_AT_BUSY :
	       r->at == REPORT_FAILED ? NOTE_AT_FAILED : NOTE_AT_SAVED;
}
/* The status line's dot (while NOTE_AT_SAVING): the USB sign's (launcher/usb_sign.h: the same atlas shape, colour and
 * pulse), in the column's left padding so the line's text never moves: centred in NOTE_PAD_X, centred on the line's
 * Label line box (its top at y). */
#define NOTE_DOT_X      (NOTE_COL_X + (NOTE_PAD_X - USB_DOT_D) / 2)
static inline int note_dot_y(int y) { return y + ((int)ui_styles[UI_LABEL].line - USB_DOT_D) / 2; }
/* DESIGN.md "Why a title ended"; the prototype's .tend (home.html ?run=1&tend=1, teLayout()). */
#define NOTE_STOPPED    " \xc2\xb7 stopped"     /* .te-from: "<title> · stopped" */
#define NOTE_CODE       "Error code "           /* .te-code */
#define NOTE_VEIL       72      /* .tend .veil: color-mix(deep 72%, transparent) */
#define NOTE_FROM_X     96      /* .te-from: left 96px, top 56px, max-width 1154px, Label, dim, one line */
#define NOTE_FROM_Y     56
#define NOTE_COL_X      96      /* .te-col: left 96px, top 176px, width 1154px, a column, gap 32px */
#define NOTE_COL_Y      176
#define NOTE_COL_W      1154
#define NOTE_COL_GAP    32
#define NOTE_PAD_X      28      /* .te-text, .te-code, .te-log: padding 0 28px */
#define NOTE_TEXT_H     160     /* .te-text: max-height 160px, overflow hidden (4 Body lines) */
#define NOTE_TEXT_MAX   4
#define NOTE_CODE_UP    16      /* .te-code: margin-top -16px */
#define NOTE_ROW_W      740     /* .te-rows: width 740px, the rows 8 px apart (SET_GAP) */
#define NOTE_LOG_H      360     /* .te-log: max-height 360px, overflow hidden */
#define NOTE_DETAIL_MAX 10      /* 360 / 36: Label lines of the log */

/* The sections the launcher has, the tabs' order, and where the focus is: in the section's content (Home's row, the
 * Library's grid, Settings' rail or rows) or on the top bar's tab of the section (home.html st.zone "bar"; the
 * section switches as the focus lands on a tab). */
enum ui_sec { SEC_HOME, SEC_LIBRARY, SEC_SETTINGS, SEC_N };
enum ui_zone { ZONE_CONTENT, ZONE_BAR };
/* The title page's actions (home.html #tp-acts without Favorite: the system records none yet), left to right Play,
 * Options (a game's storage actions, launcher/settings.h set_opts, then its own settings, page_opts: every library
 * game with a title id has Options; a titles.conf entry has none, and no Options) and Information; numbered in the
 * order they came. */
enum page_act { PACT_PLAY, PACT_INFO, PACT_OPT, PACT_N };

/* ariel_copy's run on a title as its page shows it (DESIGN.md "Storage", Progress (the title page); home.html
 * pageStore): made by copy_view_make from the helper's lines (launcher/copy_run.h), drawn by page_copy_draw. */
enum copy_kind { COPY_KIND_DELETE, COPY_KIND_COPY, COPY_KIND_MOVE };
struct copy_view {
	int title;                      /* the library's index of the title worked on (-1: not in the library now) */
	enum copy_kind kind;
	bool bar;                       /* the bar and the amount: every run, and a copy or a move that waits */
	bool no_cancel;                 /* no Cancel row: a delete that runs, a move that deletes its source */
	bool sweep;                     /* no rate to show (counting, finishing): a segment sweeps the track */
	bool still;                     /* paused: nothing moves */
	bool waiting;                   /* not started: it waits for the error report's save (copy_view_wait) or for the open
	                                 * title to close (copy_view_held); a delete
	                                 * then has its cancel row too, under its line */
	char head[64];                  /* "Copying to console storage", "Moving to USB drive 1", "Deleting from ..." */
	char pct[8];                    /* the rate at the bar's right: "33%" (home.html tps-pct: floor of the share) */
	unsigned long long done, total; /* the fill: done / total of the track (0 total: none); bytes, a delete's files */
	char amount[200];               /* "23.2 of 70.3 GB", a move: " · USB drive 1: do not remove it" (tps-n); a delete:
	                                 * "312 of 721 files" (copy_view_removal); not answering: how the run ends */
	bool silent;                    /* a storage it works on does not answer (copy_view_silent) */
	char chip[24];                  /* Home's card chip (home.html copyChip): "Copying 33%", "Moving 33%", "Paused"
	                                 * while a title plays (copy_view_pause); "Deleting 43%" */
};

/* The ariel_copy operation of an Options answer (launcher.c copy_begin): Copy to console storage copies, a drive's row of
 * Move moves, Delete deletes. ctl: the test's control COPY_CTL_SWAP_OPS (copy and move swapped), 0 in the launcher. */
static inline enum copy_op copy_op_of(enum set_act a, unsigned ctl)
{
	const bool swap = (ctl & COPY_CTL_SWAP_OPS) != 0;
	return a == SET_ACT_COPY ? (swap ? COPY_OP_MOVE : COPY_OP_COPY) : a == SET_ACT_MOVE ? (swap ? COPY_OP_COPY : COPY_OP_MOVE)
	                                                                                      : COPY_OP_DELETE;
}

/* The storage an ariel_copy target names, as the page says it: "console" -> "console storage", "usb<N>" -> "USB drive
 * <N + 1>" (home.html STORES, Settings > Storage's rows), "ext1" -> "the internal SSD" (no answer names it yet). */
static inline void copy_target_name(const char *target, char *out, size_t n)
{
	if (!strcmp(target, "console"))
		snprintf(out, n, "console storage");
	else if (!strncmp(target, "usb", 3) && target[3] >= '0' && target[3] <= '9')
		snprintf(out, n, "USB drive %d", atoi(target + 3) + 1);
	else
		snprintf(out, n, "%s", SET_SSD_WORD);
}

#define COPY_COUNTING_LINE "Counting the files"         /* a delete until its "total" line */
#define COPY_READY_LINE    "Preparing"                  /* until its first file: its drive is made writable */
#define COPY_FINISH_LINE   "Finishing"                  /* the last file gone, the end not said: links, sync, drive closed */
#define COPY_DELETE_CHIP   "Deleting"
/* The view of a run: op "copy" / "move" / "delete", its target, the storage the title is on (for delete's line),
 * the bytes written and to write (total 0: not known yet; size_hint then, the title's counted size, 0 none). The
 * amounts as Settings writes sizes (launcher/settings.h set_gb_short; home.html gb()): "23.2 of 70.3 GB". */
static inline void copy_view_make(struct copy_view *v, int title, const char *op, const char *target, const char *from,
                                  unsigned long long done, unsigned long long total, unsigned long long size_hint)
{
	memset(v, 0, sizeof *v);
	v->title = title;
	char to[32];
	copy_target_name(target, to, sizeof to);
	const bool move = !strcmp(op, "move"), del = !strcmp(op, "delete");
	v->kind = del ? COPY_KIND_DELETE : move ? COPY_KIND_MOVE : COPY_KIND_COPY;
	v->bar = true;
	if (del) {                      /* its count: copy_view_removal */
		snprintf(v->head, sizeof v->head, "Deleting from %.40s", from);
		snprintf(v->amount, sizeof v->amount, "%s", COPY_COUNTING_LINE);
		snprintf(v->chip, sizeof v->chip, "%s", COPY_DELETE_CHIP);
		v->no_cancel = v->sweep = true;
		return;
	}
	snprintf(v->head, sizeof v->head, move ? "Moving to %s" : "Copying to %s", to);
	const unsigned long long t = total ? total : size_hint;
	v->done = done > t ? t : done;
	v->total = t;
	snprintf(v->pct, sizeof v->pct, "%u%%", t ? (unsigned)(v->done * 100ull / t) : 0u);
	snprintf(v->chip, sizeof v->chip, "%s %s", move ? "Moving" : "Copying", v->pct);
	char a[24], b[24];
	set_gb_short(v->done, a, sizeof a);
	const size_t la = strlen(a);
	if (la > 3 && !strcmp(a + la - 3, " GB"))
		a[la - 3] = 0;          /* home.html: gb(cp.done).replace(" GB", "") */
	if (t) {
		set_gb_short(t, b, sizeof b);
		snprintf(v->amount, sizeof v->amount, "%s of %s", a, b);
	}
	if (move) {
		size_t l = strlen(v->amount);
		snprintf(v->amount + l, sizeof v->amount - l, "%s%s: do not remove it", l ? SET_SEP : "", to);
	}
}

/* A removal's part of the view, after copy_view_make: a delete, or a move whose source goes (from: the storage that is
 * on). The fill is the files gone (ariel_copy's "removed"), "312 of 721 files"; with none to show the segment sweeps.
 * 100 % is only the end's (copy_view_done): the last file gone is "Finishing". A move's keeps its own state line, and
 * says what the count is. */
static inline void copy_view_removal(struct copy_view *v, const struct copy_run *r, const char *from)
{
	if (!copy_removing(r))
		return;
	const bool move = r->op == COPY_OP_MOVE, last = r->removing && r->gone >= r->gone_of;
	v->no_cancel = true;
	v->done = v->total = 0;
	v->pct[0] = 0;
	v->sweep = !r->removing || last || !strcmp(r->state, "closing");
	snprintf(v->chip, sizeof v->chip, "%s", move ? "Moving" : COPY_DELETE_CHIP);
	if (v->sweep) {
		snprintf(v->amount, sizeof v->amount, "%s", r->removing || !strcmp(r->state, "closing") ? COPY_FINISH_LINE
		                                            : r->counted ? COPY_READY_LINE : COPY_COUNTING_LINE);
		return;
	}
	v->done = r->gone;
	v->total = r->gone_of;
	snprintf(v->pct, sizeof v->pct, "%u%%", (unsigned)((double)v->done * 100.0 / (double)v->total));
	if (!move)
		snprintf(v->chip, sizeof v->chip, "%s %s", COPY_DELETE_CHIP, v->pct);
	snprintf(v->amount, sizeof v->amount, "%s%.40s%s%llu of %llu file%s", move ? "Deleting from " : "", move ? from : "",
	         move ? ": " : "", v->done, v->total, v->total == 1 ? "" : "s");
}

/* A delete's end that was ok, held on its page (launcher/copy_run.h copy_hold_start): the bar full. files: the count. */
static inline void copy_view_done(struct copy_view *v, int title, const char *from, unsigned long long files)
{
	copy_view_make(v, title, "delete", "", from, 0, 0, 0);
	v->sweep = false;
	v->done = v->total = files ? files : 1;
	snprintf(v->head, sizeof v->head, "Deleted from %.40s", from);
	snprintf(v->pct, sizeof v->pct, "100%%");
	snprintf(v->chip, sizeof v->chip, "Deleted");
	snprintf(v->amount, sizeof v->amount, "%llu of %llu file%s", files, files, files == 1 ? "" : "s");
}

/* The sweeping segment's time (state.copy_ms) at each frame: it runs while the segment moves, and stands while the run
 * is paused or its storage does not answer. */
struct copy_sweep { uint64_t last, run; };
static inline unsigned copy_sweep_ms(struct copy_sweep *c, const struct copy_view *v, uint64_t now)
{
	if (!v || !v->sweep)
		c->run = 0;
	else if (!v->silent && !v->still)
		c->run += now - c->last;
	c->last = now;
	return (unsigned)(c->run / 1000000ull % LAUNCH_SWEEP_MS);
}
/* The segment's part [*a, *b) px of a track w px wide (launcher/launch.h: a quarter of it, one sweep in 1.4 s). */
static inline void copy_sweep_seg(int w, unsigned ms, int *a, int *b)
{
	launch_seg((unsigned)w, (unsigned)w / 4, ms, a, b);
}

/* The view of a run paused while a title plays (launcher/copy_run.h copy_paused, 3A; DESIGN.md "Storage": the state
 * line "Paused while playing", Home's chip "Paused"; home.html pageStore's tps-h and copyChip with st.open): the line
 * and the chip say so; the bar, the rate and the amount stand where the helper stopped (the prototype keeps them), and
 * Cancel copy stays. A delete paused is the same, with no Cancel.
 * ctl: COPY_PCTL_VIEW_RUNNING (the test's control: the paused run drawn as running), 0 in the launcher. */
#define COPY_PAUSED_LINE "Paused while playing"
#define COPY_PAUSED_CHIP "Paused"
static inline void copy_view_pause(struct copy_view *v, bool paused, unsigned ctl)
{
	if (!paused || (ctl & COPY_PCTL_VIEW_RUNNING))
		return;
	v->still = true;
	snprintf(v->head, sizeof v->head, "%s", COPY_PAUSED_LINE);
	if (v->bar)
		snprintf(v->chip, sizeof v->chip, "%s", COPY_PAUSED_CHIP);
}

/* The view of an answer kept until the error report is saved (launcher/copy_wait.h): in the paused run's grammar, its line
 * and chip say it waits, the bar at 0 stays, and it can be cancelled, a delete too, with no question (nothing was
 * written or removed yet). wctl: COPY_WCTL_VIEW_RUNNING (the test's control), 0 in the launcher. */
#define COPY_WAIT_LINE "Waiting for the report"
#define COPY_WAIT_CHIP "Waiting"
/* Not started: it can be cancelled; a waiting delete has its line and its row alone, no bar and no chip. */
static inline void copy_view_waits(struct copy_view *v)
{
	v->waiting = true;
	v->no_cancel = v->sweep = false;
	if (v->kind == COPY_KIND_DELETE) {
		v->bar = false;
		v->chip[0] = 0;
	}
}
static inline void copy_view_wait(struct copy_view *v, unsigned wctl)
{
	if (wctl & COPY_WCTL_VIEW_RUNNING)
		return;
	copy_view_waits(v);
	snprintf(v->head, sizeof v->head, "%s", COPY_WAIT_LINE);
	if (v->bar)
		snprintf(v->chip, sizeof v->chip, "%s", COPY_WAIT_CHIP);
}

/* The view of an answer kept until the open title closes (launcher/copy_wait.h): a paused run's words, as it goes on when
 * that title ends; but nothing was started, so it can be cancelled as one that waits. */
static inline void copy_view_held(struct copy_view *v, unsigned wctl)
{
	if (wctl & COPY_WCTL_VIEW_RUNNING)
		return;
	copy_view_pause(v, true, 0);
	copy_view_waits(v);
}

/* The view of an answer whose drive (name: "USB drive 1") has not answered yet, a sleeping disk (launcher/slow_io.h): in the
 * grammar of one that waits, and it can be cancelled. */
static inline void copy_view_drive(struct copy_view *v, const char *name)
{
	copy_view_waits(v);
	snprintf(v->head, sizeof v->head, "Waiting for %.40s", name);
	if (v->bar)
		snprintf(v->chip, sizeof v->chip, "%s", COPY_WAIT_CHIP);
}

/* The view of a run whose storage (name: "USB drive 1") does not answer (launcher/slow_io.h): the line and the chip say so,
 * the bar stands where it was, and the amount's line says how the run ends, which is not known until then. */
#define COPY_SILENT_CHIP "Not answering"
static inline void copy_view_silent(struct copy_view *v, const char *name)
{
	v->silent = true;
	snprintf(v->head, sizeof v->head, "%.40s is not answering", name);
	if (v->head[0] >= 'a' && v->head[0] <= 'z')
		v->head[0] = (char)(v->head[0] - 'a' + 'A');
	if (!v->waiting)
		snprintf(v->amount, sizeof v->amount, "The %s ends when it answers or is removed.", v->kind == COPY_KIND_DELETE ? "delete"
		         : v->kind == COPY_KIND_MOVE ? "move" : "copy");
	if (v->bar)
		snprintf(v->chip, sizeof v->chip, "%s", COPY_SILENT_CHIP);
}

/* The run as Settings > Storage's titles say it (DESIGN.md "Storage", A storage's titles: "Copying 33%" as the value of
 * the one copying; home.html slV = copyChip, slPreview's note): the row's value, the chip's words ("Copying 33%",
 * "Moving 33%", "Paused", "Deleting 43%", "Deleting" with no rate; the prototype's delete is at once, so it has no word
 * for one under way: the UI track's, 2026-12-01); the panel's note, the page's line with the rate
 * ("Copying to console storage: 33%.", "Moving to USB drive 1: 33%.", "Paused while playing.", "Deleting from console
 * storage."). One that waits for the error report, a delete too: "Waiting", "Waiting for the report." */
static inline void copy_list_text(const struct copy_view *v, char *value, size_t nv, char *note, size_t nn)
{
	const bool paused = !strcmp(v->head, COPY_PAUSED_LINE);
	if (v->silent) {
		snprintf(value, nv, "%s", COPY_SILENT_CHIP);
		if (v->waiting)
			snprintf(note, nn, "%.50s.", v->head);
		else
			snprintf(note, nn, "%.40s. %.52s", v->head, v->amount);
		return;
	}
	if (v->waiting) {
		snprintf(value, nv, "%s", paused ? COPY_PAUSED_CHIP : COPY_WAIT_CHIP);
		snprintf(note, nn, "%s.", v->head);
		return;
	}
	snprintf(value, nv, "%s", v->chip);
	if (paused || !v->pct[0] || v->sweep)
		snprintf(note, nn, "%.60s.", v->head);
	else
		snprintf(note, nn, "%.60s: %s.", v->head, v->pct);
}

/* The folder a Delete answered in Settings > Storage's titles passes to ariel_copy (launcher.c copy_begin): title is the
 * library's index of the title asked about and store the storage's id (0 the console's, 1 + slot a drive's), both taken
 * when the question opened (nav_settings: while it is open no library read happens, launcher.c closes the list first).
 * The folder is that title's library folder only while the Storage model still puts the title on that storage
 * (set_game_of: its folder's file system); NULL otherwise (the answer starts nothing: "That storage is not there any
 * more"). A title on a drive has its link in user/app as its library folder (launcher/register.h); ariel_copy follows it
 * (realpath) to the folder on the drive and removes the links to it, so the copy on the storage asked about is the one
 * deleted, and only it. A damaged title (title -1: the library does not have it) is found by its folder in the Storage
 * model alone. ctl: COPY_LCTL_BY_NAME (the test's control: the first library title of the same name, whatever
 * storage it is on), 0 in the launcher. */
enum {
	COPY_LCTL_BY_NAME = 1u << 0,
	COPY_LCTL_FROM_SLGAME = 1u << 1,        /* set_del_index: the list's focused index taken as the title asked about */
	COPY_LCTL_NO_SYNC = 1u << 2,            /* set_del_sync: nothing done (the question left as it was) */
	COPY_LCTL_NO_IDENTITY = 1u << 3,        /* copy_list_dir, set_del_index: the folder not compared (the index trusted) */
	COPY_LCTL_NO_FOLLOW = 1u << 4,          /* set_store_follow, set_ask_follow: the row's number kept, not its storage */
};
/* want: the folder the question was opened on (its identity, state copy_dir): the title at that library index must
 * still have that folder, in the library (t) and in the Storage model (a model or a library read again moves the
 * indices: the title now at an index may be another one); else NULL, nothing deleted. */
static inline const char *copy_list_dir(const struct settings *s, int title, unsigned store, const char *want,
                                        const struct title *t, int nt, unsigned ctl)
{
	unsigned row = 0;
	if (s && title < 0 && want && s->store_cat < s->ncat) {
		for (unsigned r = 0; r < s->cat[s->store_cat].n && r < SET_ROWS_MAX; r++)
			for (unsigned k = 0; s->store_id[r] == store && k < s->nord[r]; k++) {
				const struct set_game *d = &s->game[s->ord[r][k]];
				if (d->bad[0] && !strcmp(d->dir, want))
					return d->dir;
			}
		return NULL;
	}
	const struct set_game *gm = s && title >= 0 && title < nt ? set_game_of(s, title, &row) : NULL;
	if (!gm || row >= SET_ROWS_MAX || s->store_id[row] != store || !t[title].game)
		return NULL;
	if (!(ctl & COPY_LCTL_NO_IDENTITY) && (!want || strcmp(t[title].dir, want) || strcmp(gm->dir, want)))
		return NULL;
	if (ctl & COPY_LCTL_BY_NAME)
		for (int k = 0; k < nt; k++)
			if (t[k].game && !strcmp(t[k].name, t[title].name))
				return t[k].dir;
	return t[title].dir;
}

/* An answer (NAV_COPY) as the launcher starts it: ariel_copy's operation, folder and target, and the title it is about.
 * From Options, the focused title's; from Settings > Storage's titles, the one its question named (copy_list_dir).
 * false: it names no storage or no title any more (dir and target then ""). */
struct copy_answer {
	enum copy_op op;
	const char *dir, *name, *id;
	char target[16], from[32];      /* from: the storage it is on, as a sentence names it */
	unsigned store;                 /* that storage's id */
	int title;                      /* the library's index (-1: a damaged title) */
	unsigned long long size;        /* 0: not counted */
};
struct state;
static inline bool copy_answer_of(const struct settings *s, const struct state *st, const struct title *t, int nt,
                                  struct copy_answer *a);

/* The toast (home.html .toast, toast()) is gone since 2026-12-22: the launcher's notifications go through
 * launcher/notify.h (one pop-up at a time, the others waiting, none replaced) and pop up as the banner
 * (launcher/notif_draw.h, included below; state.nb). Only its fill stays (toast_fill, the banner's glass). */
struct nb_box;

/* note: the notice over Home (NULL: none); note_focus 0 Close, 1 Save report, 2 Details; note_details: the detail
 * shown; note_status: the Save's status line (NULL: none; launcher/report_run.h report_status_text), note_status_gen
 * bumped by the owner when its text changes; note_at: the save's phase (note_at_of; its look), note_dot_a: the saving
 * dot's opacity, k / 2048 (usb_dot_a from the save's start; read only while NOTE_AT_SAVING). A state is compared field
 * by field to rebuild the reference (launcher.c). */
struct state {
	unsigned sel; int marked; const struct home_notice *note; int note_focus; bool note_details;
	const char *note_status; unsigned note_status_gen;
	enum note_at note_at; unsigned note_dot_a;
	/* sel is the Home row's position, not a title: the row lists the titles by the last time played, the latest
	 * first (launcher/played.h), and hord[pos] is the title at position pos (NULL: the library's order, pos itself;
	 * home_title). The Library's grid keeps the library's order (lsel is a title). marked, open, launch, copy->title
	 * and back_title are titles. hord_gen: bumped by the owner when *hord changes (state_eq compares it) */
	const unsigned *hord;
	unsigned hord_gen;
	enum ui_sec sec;                /* the section shown (the current tab) */
	enum ui_zone zone;              /* the focus: the content, or the bar (its tab bar_tab, or the power button) */
	/* The bar's focused tab (DESIGN.md "Navigation", the author, 2026-12-02): 0, the current one (sec); k + 1, tab k,
	 * focused but not current until the bottom button confirms it (the directions move the focus, never the section).
	 * Zero is the current tab, so a state that enters the bar from anywhere focuses sec; only in ZONE_BAR. */
	unsigned bar_tab;
	/* The move ui_nav is given is a held direction's repeat (DESIGN.md "Repeat"), not a fresh press: input, not drawn
	 * (state_eq ignores it). A repeat never takes the bar's focus from a tab to the power button (the review of
	 * 2026-12-02: a held up from the content stops on the tab). */
	bool nav_repeat;
	/* The bar's power button (launcher/power.h; DESIGN.md "Power"): pwr_on, the bar's focus is on it, past the
	 * Settings tab (only in ZONE_BAR); pwr, its menu; pwr_can, PID 1 is ArielOS's init (power_guard, read by the
	 * owner: otherwise the menu's items are off). */
	bool pwr_on, pwr_can;
	bool pwr_held;                  /* pwr_can is off because an update is installed: the words say so */
	struct power pwr;
	/* The bar's notification bell (launcher/notif_panel.h, DESIGN/components.md "Notification bell"; step 5, the
	 * author 2026-12-23): only with a store (nstore below). bell_on, the bar's focus is on it, between the last tab and
	 * the power button (only in ZONE_BAR); nlp, its panel (the notification list) is open, the bell keeping the focus
	 * under it; nlp_in while the panel's opening runs, nlp_e its factor this frame (launcher/move.h move_factor; drawn
	 * by the GPU from e alone, shell/ui_move.vert) */
	bool bell_on, nlp, nlp_in;
	float nlp_e;
	/* Settings > Power's question, in the rows' place (the same rules: power_nav): POWER_CLOSED but while it asks
	 * (POWER_ASK) and once its signal went (POWER_SENT); the row asked about is spw.act */
	struct power spw;
	bool page;                      /* the Library's focused title's page is open (step (e1); Home's ok plays) */
	unsigned pact;                  /* the page's focused action, PACT_PLAY or PACT_INFO (home.html page.act) */
	bool info;                      /* the page's Information sheet is open (home.html page.info; step (e2)) */
	bool pmenu;                     /* Options' menu is open (home.html page.menu), its item pmsel focused */
	unsigned pmsel;
	unsigned pask, pasel;           /* the question in the action row's place (an enum set_act; SET_ACT_NONE: none),
	                                 * its row pasel focused (home.html page.ask) */
	unsigned pask_store;            /* Move's focused row's storage (its id; 0: Keep): kept to it when the drives change */
	unsigned copy_act, copy_row;    /* the answer ui_nav gave with NAV_COPY: the question (an enum set_act) and its
	                                 * row (launcher/settings.h set_ask_target names the target) */
	const struct copy_view *copy;   /* ariel_copy's run as the page draws it (NULL: none); copy_gen bumped by the owner
	                                 * when its text or fill changes (state_eq compares it). Also the Library cover's
	                                 * bar and Home's card chip (copy->title's) */
	unsigned copy_gen;
	unsigned copy_ms;               /* the sweeping segment's time at this frame (copy_sweep_ms), when copy->sweep */
	/* The notification banner up now (launcher/notif_draw.h; NULL: none), laid out by the owner once per change
	 * (nb_layout_system), nb_gen bumped then; nb_a its alpha (k / 2048) and nb_dx its slide (px) at this frame's
	 * time (nb_live_turn), changing only while it slides in or fades out */
	const struct nb_box *nb;
	unsigned nb_gen, nb_a;
	int nb_dx;
	uint32_t nb_cue;                /* the pop-up whose Home cue is drawn, the one Home opens (home_open.h ho_cue; 0: none,
	                                 * the banner drawn without its cue) */
	unsigned lsel;                  /* the Library's focused title (home.html lib.sel; Home's is sel) */
	bool pad;                       /* pad 0 connected (Settings' pad row; not in the status pill) */
	char clock[8];                  /* the status pill: the local time, "21:40" ("": none) */
	bool usb_on;                    /* the status pill's USB sign: some drive being read (launcher/usb_sign.h) */
	unsigned usb_a;                 /* its dot's opacity, k / 2048 (usb_dot_a: the pulse at this frame's time) */
	unsigned back_n;                /* backdrop pictures drawn (launcher/backdrop.h; 0: none, the ground), in order: */
	unsigned back_slot[2];          /* each one's slot in the backdrop texture (its rows from slot x the height) */
	unsigned back_a[2];             /* each one's opacity, k / 2048 (2048: opaque; the cross-fade, back_fade) */
	int back_title[2];              /* the titles they are (they may lag the focus) */
	const struct settings *set;     /* Settings' rows (launcher/settings.h; NULL: none, the section is empty) */
	unsigned set_gen;               /* bumped by the owner when *set's text changes (state_eq compares it) */
	unsigned scat, srow;            /* Settings' category and row (home.html set.cat, set.row) */
	bool srows;                     /* the focus in Settings' rows, else its rail (home.html st.zone "rows" / "rail") */
	bool slist;                     /* Storage's row srow shows its titles (home.html set.sl) */
	int slgame;                     /* the focused title there: its index in set->game (-1: none); the focus follows
	                                 * the title when its place in the list changes (a size counted) */
	/* Its Delete question in the rows' place (home.html set.sl.del; DESIGN.md "Storage", A storage's titles): open
	 * (only with slist), its answer sdel_sel focused (0 Keep, 1 Delete), and what it asks about, taken when it opened:
	 * the title's library index (-1: a damaged title) and its storage's id (launcher/settings.h store_id) */
	bool sdel_on;
	unsigned sdel_sel;
	int sdel_title;
	unsigned sdel_store;
	char sdel_dir[512];             /* the title's library folder when it opened: its identity (set_del_index) */
	/* Settings > Advanced's WGP map (launcher/wgp_screen.h; NULL: none): its screen, owned by the launcher (open: the
	 * map in the rows' place of the Advanced category, its draft, focus and question); wgp_gen bumped on a change
	 * (state_eq compares it). nav_settings drives it; its toast is the owner's to post (wgp->toast). */
	struct wgp_view *wgp;
	unsigned wgp_gen;
	/* Settings > Advanced's GPU clock list and temperature limit adjustment (launcher/gclk_row.h): values only, so a
	 * copy of the state (ui_neighbours) never touches the launcher's; a pick (gcr.save) is written by launcher.c */
	struct gcr_ui gcr;
	/* Settings > Performance's HUD opacity, size and position adjustment (launcher/hud_opacity.h; one at a time,
	 * hudo.kind): values only, as gcr; a pick (hudo.save) is written by launcher.c */
	struct hudo_ui hudo;
	/* Settings > Notifications' adjustment (launcher/notif_set.h; nset.kind the row's setting): the same grammar and
	 * values only; a pick (nset.save) is written by launcher.c */
	struct hudo_ui nset;
	/* Settings > System's About (launcher/about_screen.h): the contributors' or the open-source projects' list or a
	 * licence's text in the rows' place, which list, its focus and the text's first line shown; values only, as gcr (the text's lines are the
	 * reader's cache, filled by the drawing) */
	struct about_ui about;
	/* Settings > System > System Software (launcher/update_screen.h): the update as launcher/update_run.h has it (the
	 * owner's, read only; NULL: none, the row opens nothing), its setting, the page (values only, as gcr; an act is
	 * NAV_UPDATE), upd_gen bumped by the owner when what is shown changes (state_eq compares it), upd_ms the install bar's
	 * time at this frame */
	const struct upd_run *upd;
	unsigned upd_on, upd_gen, upd_ms;
	struct upp_ui upp;
	/* Settings > Debug Settings > Game > Package Installer, and Storage's "Installation Location" (launcher/pkg_screen.h; drawn by
	 * pkg_draw.h). pkg: the launcher's own list, queue and location, read only (NULL: none, Storage has no such row and the installer's
	 * opens nothing); pkg_game, "Game"'s page is in the rows' place; pks, the installer's page, over it; sloc, Storage's focus is on
	 * "Installation Location", over its row 0 (srow is 0 then); pkl, its page. An act of either is NAV_PKG. pkg_now, this turn's time, and
	 * pkg_opt, Options pressed with this input: input, not drawn, the owner sets them. pkg_pics, the pictures put in the atlas; pkg_sig, what
	 * is drawn of all this (pkd_sig: state_eq compares it alone); pkg_ms, the time of the segment that moves, while one is seen */
	const struct pks_in *pkg;
	bool pkg_game, sloc, pkg_opt;
	struct pks_ui pks;
	struct pkl_ui pkl;
	uint64_t pkg_now, pkg_sig;
	const struct pkd_pics *pkg_pics;
	unsigned pkg_ms;
	/* The bell's notification list (launcher/notif_list.h; sdk/PROPOSAL-notifications.md 6A, step 5): the launcher's
	 * store (NULL: none, no bell), the list's rules' state (values only, as gcr: nav_panel changes the store through
	 * nstore, the drawing reads it), nl_gen bumped by the owner on every change of the store (state_eq compares it);
	 * nl_keys, Square and Options pressed with this input (NL_KEY_SQUARE, NL_KEY_OPTIONS; input, not drawn: the owner
	 * sets them around ui_nav) */
	struct notif_store *nstore;
	struct nl_ui nl;
	unsigned nl_gen, nl_keys;
	/* the focused Settings row's value slid left by slide px (launcher/slide.h: its value wider than its box; the
	 * launcher's slide_turn from the frame's time; 0 still, or no such row) */
	int slide;
	/* NAV_COPY from that question (copy_list): the answer is a Delete of the library's title copy_title on the storage
	 * copy_store (launcher/home.h copy_list_dir), not an Options answer on the focused title */
	bool copy_list;
	int copy_title;
	unsigned copy_store;
	char copy_dir[512];             /* the folder the question named (copy_list_dir's want) */
	/* The launch screen (the loading step): a title starting, the screen faded from the section to its art, icon,
	 * name and the loading bar's track, shown until the title's first picture. launch_a: the fade, k / 2048 (0: none;
	 * 2048: the launch screen alone); launch: the title. */
	unsigned launch_a;
	unsigned launch;
	/* The launch screen waits (its title's drive, the title open before it still closing): the bar's segment, drawn here
	 * as the overlay draws it once the title runs (launch.h launch_seg), 1 + the ms since the start; 0: not drawn. */
	unsigned launch_ms;
	/* The boot screen (launcher/boot.h; DESIGN.md "Boot"): its layer's opacity, k / 2048 (0: gone; 2048: the boot
	 * alone, nothing drawn under it), the layer over the section while it fades. */
	unsigned boot_a;
	/* The light shafts over the backdrop (launcher/shafts.h, drawn by launcher/ui_gpu.h after the backdrop, not by
	 * scene()): on or off, and each beam's strength this frame (shafts_breath). */
	bool shafts;
	float shaft_beam[4];
	/* The marine dust over the shafts (launcher/dust.h, drawn by launcher/ui_gpu.h, not by scene()): on or off, and
	 * the time its motes are placed at (dust_time). */
	bool dust;
	float dust_t;
	/* The Home row's eased move (DESIGN.md "Focus": the ring slides between targets with the move, 260 ms ease-out;
	 * the prototype's --move / --ease on the cards' and the ring's left, width and height): move_e the eased factor
	 * this frame (launcher/move.h; 1: at rest); row_from where each card began, card i's x and side at [2i] and
	 * [2i + 1] and the ring's at [2nt] and [2nt + 1] (screen px; NULL: no move); move_gen bumped by the owner when
	 * row_from changes (state_eq compares it). Drawn by the GPU from e alone (shell/ui_move.vert). */
	float move_e;
	const float *row_from;
	unsigned move_gen;
	/* The change of screens (home.html .view: the section shown fades in, opacity 0 to 1 over 220 ms with --ease, the
	 * one left hidden at once; the wordmark, the bar and the backdrop are outside the views): view_in while it fades,
	 * view_v its opacity this frame (launcher/move.h view_factor). Drawn by the GPU from v alone (the alpha of the
	 * view's quads times it, shell/ui_move.vert). The title page is a view too (#v-title): opening it fades it in and
	 * hides the Library at once, closing it fades the Library in and hides the page at once (measure/page-1920.txt);
	 * view_tabs while the Library comes back from the page: the bar's tabs (body.page .tabs: hidden on the page, opacity
	 * 220 ms --ease) fade in with it. rise_in while the page's logo, facts and action row come up (#v-title .rise),
	 * rise_e their factor this frame (launcher/move.h rise_factor; 1 at rest), the GPU's e on the page. */
	bool view_in;
	float view_v;
	bool view_tabs;
	bool rise_in;
	float rise_e;
	/* The backdrop under the title page (launcher/backdrop.h back_look_page; home.html body.page .bg img, .scrim,
	 * #shafts, .pscrim): page_f the filter's and the scrims' factor this frame (420 ms), page_o the art's opacity's
	 * (520 ms); 0 off the page, 1 at rest on it, between them while it opens or closes (launcher.c, back_sweep_at).
	 * Each slot's blurred picture is made by the GPU at these factors. */
	float page_f, page_o;
	/* The Library's focus moving in the grid with the same e (home.html .lc: transform scale(1.04) and filter
	 * brightness(.82) with --move / --ease; .lring: left / top with --move; .lgrid: transform translateY with --move,
	 * the grid's scroll by a row): lib_from how lifted each cover was shown when the move began, cover i's fraction at
	 * [i] (0 at rest unlifted and dimmed, 1 lifted and bright), the ring's box's left and top at [nt] and [nt + 1]
	 * (screen px), how far below its place at rest the grid was shown at [nt + 2] (screen px, any value); NULL: no
	 * move. move_gen as for row_from. */
	const float *lib_from;
	/* The title kept open behind Home (sdk/PROPOSAL-home-with-title-open.md 3A; the system's state,
	 * for the UI track's drawing of its mark; not drawn yet): its index in the titles (-1: none),
	 * whether Cross brings it back (false: its lease was revoked, or it is closing; it can only
	 * end). The Home menu and the Close title question over Home are not here: the overlay's layer
	 * (launcher/home_menu_draw.h, m->where == HM_OVER_HOME). Once scene() reads them, they join
	 * state_eq (launcher.c) so the reference is built again on a change. */
	int open;
	bool open_resumable;
	bool open_any;                  /* a title is open, also one that left the library (open is -1 then); the update's page */
	/* The "installed" event (sdk/PROPOSAL-homebrew-install.md, amendment of 2026-11-18, A3; the
	 * system's state for the UI track's notification, as ShadowMountPlus posts "Installed: <id>";
	 * not drawn yet): the title id of the latest app registered from the homebrew roots ("": none
	 * this session; its title is the one whose dir ends in "/<id>") and when (CLOCK_MONOTONIC ns),
	 * the title possibly on the screen then. Joins state_eq once scene() reads it. */
	char installed[10];
	uint64_t installed_ns;
	/* The title page's Options, the title's own setting after its storage actions (launcher/title_options.h, the
	 * frame-rate cap; DESIGN.md "Options"): rate_cap by library index, the value stored for each title (0..2;
	 * PAGE_CAP_NONE: no setting, a titles.conf entry or a game with no title id), rate_n of them (NULL: none at all);
	 * rate_hz the mode's refresh its labels come from (launcher/rate_cap_text.h; 0 not known: 60 Hz's); rate_gen
	 * bumped by the owner when a value changes (state_eq compares it). rate_pick: the value ui_nav gave with
	 * NAV_RATE_CAP (Confirm on the item: the next value, wrapping), for the owner to store (input, not drawn). */
	const unsigned char *rate_cap;
	unsigned rate_n;
	const struct title *lib;        /* the library itself, for the input to know a title that cannot start (page_cannot); NULL: all can */
	double rate_hz;
	unsigned rate_gen;
	unsigned rate_pick;
	/* The title's Patches (launcher/patches.h; DESIGN/screens.md "Patches"): pt the owner's rows of title pt_title (NULL
	 * or none: Options has no such item), kept to the page's title by the owner; pt_gen follows pt->gen (state_eq
	 * compares it). ptop: the screen is open over the page, Options' menu kept open under it (not drawn). */
	struct patches *pt;
	unsigned pt_title, pt_gen;
	bool ptop;
	bool pt_up;                     /* ptop as the turn began (the owner's, before anything of the turn may close it) */
	bool pt_lost;                   /* this turn the focus of the open screen, or the screen, went: ui_nav takes no input */
};

/* The page's Patches at the start of a turn, before its input: p kept to title ti (id NULL: it can have none). */
static inline void page_patches_turn(struct state *s, struct patches *p, const struct patch_src *src, const char *id, unsigned ti)
{
	patches_turn(p);
	patches_sync(p, src, id);
	s->pt = p;
	s->pt_title = ti;
	s->pt_gen = p->gen;
	s->ptop = s->ptop && p->n;
	s->pt_lost = s->pt_up && (p->lost || !s->ptop) && !(p->ctl & PTC_GONE);
}

/* A token's colour, each channel to the nearest k / 2048 so it is exact in FP16 (launcher/ui.h). */
static inline float ui_c8(unsigned v) { return (float)((v * 2048u + 127u) / 255u) / 2048.0f; }
static inline void ui_tok_rgba(struct ui_tok t, float out[4])
{
	out[0] = ui_c8(t.rgb >> 16 & 0xff);
	out[1] = ui_c8(t.rgb >> 8 & 0xff);
	out[2] = ui_c8(t.rgb & 0xff);
	out[3] = (float)((t.a100 * 2048u + 50u) / 100u) / 2048.0f;
}

/* The layers of a frame, drawn in this order: the backdrop (its own texture, launcher/backdrop.h; drawn first,
 * though last in the struct), solid rectangles (font atlas; the backdrop's scrim first), images (the image atlas:
 * covers, the empty cards' shape, the focus ring, the wordmark, the pad's prompt), text (font atlas). */
struct layers { struct ui_list under, img, over, back; };

/* The quads drawn into L from a mark on (lay_n) moved down by dy (launcher/ui.h ui_list_shift): the design grid laid out
 * from y 0, then put on the screen (layout.h ui_grid_oy; 0 on 16:9 and wider, nothing moves). */
struct lay_n { unsigned n[4]; };
static inline struct lay_n lay_n(const struct layers *L)
{
	return (struct lay_n){ { L->under.n, L->img.n, L->over.n, L->back.n } };
}
static inline void lay_shift(struct layers *L, struct lay_n m, int dy)
{
	ui_list_shift(&L->under, m.n[0], dy);
	ui_list_shift(&L->img, m.n[1], dy);
	ui_list_shift(&L->over, m.n[2], dy);
	ui_list_shift(&L->back, m.n[3], dy);
}

/* ---- the row (DESIGN.md "Layout", Home; home.html targets() and layout()) ---- */

#define ROW_SMALL       256     /* home.html W_SMALL: a square card's side; DESIGN.md title-card */
#define ROW_FOCUS       384     /* home.html W_FOCUS: the focused card's side; DESIGN.md title-card-focused */
#define ROW_H           384     /* .row: height (the focused card's; the others' tops aligned with it) */
#define ROW_RING_OUT    10      /* .ring: top -10px, left x - 10, width and height w + 20 (the 6 px gap and the 4 px
                                 * stroke) */
#define ROW_DIM         1679u   /* .card.dim-card: filter brightness(.82), to the nearest k / 2048 */
#define ROW_NOART_PAD   28      /* .card .noart: padding 28px, the name Title (t32) at the card's foot */
#define ROW_NOART_WIDE  40      /* .card.wide .noart (the focused card): padding 40px, the name Headline (48 / 56) */

/* Card i's box in the design grid for the focus on sel (home.html targets()): square cards w a side at the row's
 * top, from first = sel - 1 laid out from the left margin, the focused one larger, gutter between; the ones before
 * first further left. The right edge cuts the row (DESIGN.md "The Edge Cuts the Row Rule"). */
struct row_box { int x, w; };
static inline struct row_box row_box(unsigned sel, unsigned i)
{
	const unsigned first = sel ? sel - 1 : 0;
	struct row_box b = { UI_EDGE - (int)(first - i) * (ROW_SMALL + UI_GUTTER), ROW_SMALL };
	if (i >= first) {
		b.x = UI_EDGE + (int)(i - first) * (ROW_SMALL + UI_GUTTER) + (i > sel ? ROW_FOCUS - ROW_SMALL : 0);
		b.w = i == sel ? ROW_FOCUS : ROW_SMALL;
	}
	return b;
}

/* Card i's place on a w x h screen for the focus on sel: its x and side (px; the row's top is S(UI_HOME_ROW_Y)), as
 * scene_ui() draws it; the ring's box is this one grown by gap + ring_w on every side. */
static inline void row_px(const struct lib_geom *g, unsigned w, unsigned h, unsigned sel, unsigned i, int *x, int *side)
{
	const unsigned gh = ui_grid_h(w, h);        /* the grid fitted to the screen (layout.h) */
#define S(v) ((int)((long)(v) * (long)gh / 1080))
	const int ox = ui_grid_ox(w, h);
	*x = ox + S(row_box(sel, i).x);
#undef S
	*side = (int)(i == sel ? g->large : g->small);
}

/* The focus leaves old_sel: where each card and the ring (from, 2 (nt + 1) floats, as state.row_from) begin the next
 * move, the place each is shown at now. At rest (moving false) its place for old_sel; in a move, the point at factor
 * e between its from and that place, not snapped (CSS starts the new transition from the value computed now). */
static inline void row_retarget(const struct lib_geom *g, unsigned w, unsigned h, unsigned nt, unsigned old_sel,
                                bool moving, float e, float *from)
{
	const int o = (int)(g->gap + g->ring_w);
	for (unsigned i = 0; i <= nt; i++) {
		int x, side;
		row_px(g, w, h, old_sel, i < nt ? i : old_sel, &x, &side);
		if (i == nt) {
			x -= o;
			side += 2 * o;
		}
		if (moving) {
			from[2 * i] = from[2 * i] + ((float)x - from[2 * i]) * e;
			from[2 * i + 1] = from[2 * i + 1] + ((float)side - from[2 * i + 1]) * e;
		} else {
			from[2 * i] = (float)x;
			from[2 * i + 1] = (float)side;
		}
	}
}

/* A shape of tile t (lib_geom.tile or .cover px square, corners of radius r) drawn w x h at (x, y) px in nine parts:
 * its four r x r corners from the atlas (the image layer), the rest solid rectangles in rl. For the ring (tile 0)
 * the straight parts are the stroke, k px thick; for the card (tile 1) k 0 fills the middle. */
static inline void nine_draw(struct layers *L, struct ui_list *rl, const struct ui_font *f, const struct lib_geom *g,
                             unsigned tile, unsigned side, int r, int k, int x, int y, int w, int h, const float c[4])
{
	unsigned tx, ty;
	lib_tile_xy(g, tile, &tx, &ty);
	const unsigned e = side - (unsigned)r;
	ui_image_quad(&L->img, x, y, r, r, tx, ty, c);
	ui_image_quad(&L->img, x + w - r, y, r, r, tx + e, ty, c);
	ui_image_quad(&L->img, x, y + h - r, r, r, tx, ty + e, c);
	ui_image_quad(&L->img, x + w - r, y + h - r, r, r, tx + e, ty + e, c);
	if (k) {                        /* the stroke: top, bottom, left, right */
		ui_rect(rl, f, x + r, y, w - 2 * r, k, c);
		ui_rect(rl, f, x + r, y + h - k, w - 2 * r, k, c);
		ui_rect(rl, f, x, y + r, k, h - 2 * r, c);
		ui_rect(rl, f, x + w - k, y + r, k, h - 2 * r, c);
	} else {                        /* the fill: the middle column, the left and right strips */
		ui_rect(rl, f, x + r, y, w - 2 * r, h, c);
		ui_rect(rl, f, x, y + r, r, h - 2 * r, c);
		ui_rect(rl, f, x + w - r, y + r, r, h - 2 * r, c);
	}
}

/* c's colour through `filter: brightness(.82)` (the alpha kept). */
static inline void row_dim(const float c[4], float out[4])
{
	for (unsigned i = 0; i < 3; i++)
		out[i] = (float)((unsigned)(c[i] * 2048.0f + 0.5f) * ROW_DIM / 2048u) / 2048.0f;
	out[3] = c[3];
}

/* Cuts s to fit max_w px in size sz, ending in "..." when cut. */
static inline void fit_text(const struct ui_font *f, unsigned sz, const char *s, int max_w, char *out, size_t outsz)
{
	snprintf(out, outsz, "%.*s", (int)outsz - 1, s);
	if (ui_text_width(f, sz, out) <= max_w)
		return;
	size_t n = strlen(out);
	while (n > 0) {
		do                              /* drop one UTF-8 character */
			n--;
		while (n > 0 && ((unsigned char)out[n] & 0xc0) == 0x80);
		char tmp[256];
		snprintf(tmp, sizeof tmp, "%.*s...", (int)n, out);
		if (ui_text_width(f, sz, tmp) <= max_w || !n) {
			snprintf(out, outsz, "%.*s", (int)outsz - 1, tmp);
			return;
		}
	}
}

/* The Home's fixed strings (ui_layout_test looks for them). */
#define HOME_ROW_LABEL  "Your titles"
#define HOME_HINTS      "Play"          /* home.html #home-hint, beside the bottom button's prompt */

/* A hint: an action and its verb (DESIGN.md, "Hints and Button Prompts"; home.html `.hint data-a`). A row
 * lists its hints left to right in the role order (Home, the secondary actions, Sections, Back, the confirm
 * action last). */
struct hint { enum prompt_act act; const char *verb; };
static const struct hint home_hints[] = { { PROMPT_OK, HOME_HINTS } };
static const struct hint lib_hints_cannot[] = { { PROMPT_OK, "Select" } };      /* its page opens; on Home there is nothing to say */
#define HOME_NHINTS (sizeof home_hints / sizeof home_hints[0])
#define HINT_MAX    6

/* Where a hint sits in the design grid: its prompt's box, its verb (both x; the row's baseline is one,
 * hint_base()). */
struct hint_pos { int box_x, verb_x; };

/* The row right-aligned, ending at the right margin (home.html .hints: right 96, gap 40; .hint: gap 14), laid
 * out from the last hint leftwards. */
static inline void hint_row(const struct ui_font *f, const struct hint *h, unsigned n, struct hint_pos *out)
{
	int x = UI_GRID_W - UI_EDGE;
	for (unsigned i = n; i-- > 0;) {
		out[i].verb_x = x - ui_text_width(f, UI_LABEL, h[i].verb);
		out[i].box_x = out[i].verb_x - PROMPT_GAP - UI_PAD_PROMPT;
		x = out[i].box_x - PROMPT_HINT_GAP;
	}
}

/* The row's baseline: the verbs centred on the 48 px prompt (.hint: align-items center). */
static inline int hint_base(const struct ui_font *f)
{
	return ui_baseline(f, UI_LABEL, ui_centre_top(UI_LABEL, UI_HINT_Y, UI_PAD_PROMPT));
}
#define HOME_LAST       "   \xc2\xb7   Last played"
/* Title i's facts: under its name on Home and in the Library, over the actions on its page. One that cannot start: what it is, its size once counted,
 * and where it is. */
static inline void title_facts(const struct state *s, const struct title *t, unsigned i, char *out, size_t n)
{
	unsigned r = 0;
	if (!title_cannot_run(&t[i]) || tcr_ctl & TCR_CTL_FACTS) {
		snprintf(out, n, "%.127s%s", t[i].facts, (int)i == s->marked ? HOME_LAST : "");
		return;
	}
	const struct set_game *const g = set_game_of(s->set, (int)i, &r);
	const bool known = t[i].size_state == SIZE_DONE;
	char z[24], w[32];
	pks_size(t[i].size, z, sizeof z);
	snprintf(w, sizeof w, "%s", !g ? "" : !g->store ? "console storage" : set_store_the(s->set, r));
	snprintf(out, n, "PS4 game%s%s%s%s", known ? PKS_DOT : "", known ? z : "", g ? " on " : "", w);
}

/* The line under title i's name on Home and in the Library: one that cannot start says so before it is tried */
static inline void title_line(const struct state *s, const struct title *t, unsigned i, char *out, size_t n)
{
	if (title_cannot_run(&t[i]) && !(tcr_ctl & TCR_CTL_FACTS))
		snprintf(out, n, "%s", PKS_PS4);
	else
		title_facts(s, t, i, out, n);
}

/* The pen positions of the Home's text in the design grid (x, baseline), from layout.h's anchors. */
struct home_text_pos { int label_base, name_base, facts_base, hints_base, hints_x, prompt_x; };
static inline struct home_text_pos home_text_pos(const struct ui_font *f)
{
	struct home_text_pos p;
	p.label_base = ui_baseline(f, UI_BODY, UI_HOME_LABEL_Y);
	p.name_base = ui_baseline(f, UI_HEADLINE, UI_HOME_NAME_Y);
	p.facts_base = ui_baseline(f, UI_LABEL, UI_HOME_NAME_Y + (int)ui_styles[UI_HEADLINE].line + UI_HOME_META_GAP);
	/* the hint row (hint_row): the Home's one hint, "Play", its verb and prompt */
	struct hint_pos hp[HOME_NHINTS];
	hint_row(f, home_hints, HOME_NHINTS, hp);
	p.hints_base = hint_base(f);
	p.hints_x = hp[HOME_NHINTS - 1].verb_x;
	p.prompt_x = hp[HOME_NHINTS - 1].box_x;
	return p;
}

/* A prompt's circle alone, its box's corner at the screen's (x, y): its two layers in CSS's order. */
static inline void prompt_disc(struct layers *L, const struct lib_geom *g, int x, int y, const struct ui_theme *th)
{
	const struct ui_tok tok[PROMPT_NLAYERS] = { [PROMPT_DISC] = th->glass_strong, [PROMPT_BORDER] = th->line };
	const unsigned pp = prompt_px(g->lines);
	unsigned tx, ty;
	lib_prompt_xy(g, &tx, &ty);
	for (unsigned i = 0; i < PROMPT_NLAYERS; i++) {
		float col[4];
		ui_tok_rgba(tok[i], col);
		ui_image_quad(&L->img, x, y, (int)pp, (int)pp, tx + i * (pp + 1), ty, col);
	}
}

/* An action's prompt with its box's corner at the screen's (x, y): the circle and the button's shape in ink
 * (launcher/prompt.h's regions). */
static inline void prompt_draw(struct layers *L, const struct lib_geom *g, int x, int y, enum prompt_act act,
                               const struct ui_theme *th)
{
	const unsigned pp = prompt_px(g->lines);
	unsigned tx, ty;
	float col[4];
	prompt_disc(L, g, x, y, th);
	lib_prompt_xy(g, &tx, &ty);
	ui_tok_rgba(th->ink, col);
	if (act == PROMPT_OPTIONS) {    /* its mark, in the svg's place in the circle (launcher/pkg_shapes.h) */
		unsigned kx, ky;
		const int at = (int)((long)PROMPT_SHAPE_AT * (long)g->lines / 1080), px = (int)pkx_px(PKX_OPTIONS, g->lines);
		pkx_xy(PKX_OPTIONS, g->lines, &kx, &ky);
		lib_pkg_xy(g, &tx, &ty);
		ui_image_quad(&L->img, x + at, y + at, px, px, tx + kx, ty + ky, col);
		return;
	}
	ui_image_quad(&L->img, x, y, (int)pp, (int)pp, tx + (PROMPT_NLAYERS + prompt_shapes[act]) * (pp + 1), ty, col);
}

/* Draws a hint row: each prompt and its verb, in ink (DESIGN.md: one weight, every verb in ink). ox: the grid's
 * left on the screen. */
static inline void hint_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int ox, unsigned h,
                             const struct hint *hs, unsigned n, const struct ui_theme *th)
{
	float ink[4];
	ui_tok_rgba(th->ink, ink);
	struct hint_pos hp[HINT_MAX];
	n = n < HINT_MAX ? n : HINT_MAX;
	hint_row(f, hs, n, hp);
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int base = S(hint_base(f));
	for (unsigned i = 0; i < n; i++) {
		prompt_draw(L, g, ox + S(hp[i].box_x), S(UI_HINT_Y), hs[i].act, th);
		ui_text(&L->over, f, UI_LABEL, ox + S(hp[i].verb_x), base, hs[i].verb, ink);
	}
#undef S
}

/* One hint alone with its prompt's box at (box_x, box_y) in the design grid (home.html .hint: the 48 px .gb, gap 14,
 * the verb; align-items center), as hint_draw draws each of a row's. */
static inline void hint_at(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int ox, unsigned h,
                           const struct hint *hs, int box_x, int box_y, const struct ui_theme *th)
{
	float ink[4];
	ui_tok_rgba(th->ink, ink);
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int base = S(ui_baseline(f, UI_LABEL, ui_centre_top(UI_LABEL, box_y, UI_PAD_PROMPT)));
	prompt_draw(L, g, ox + S(box_x), S(box_y), hs->act, th);
	ui_text(&L->over, f, UI_LABEL, ox + S(box_x + UI_PAD_PROMPT + PROMPT_GAP), base, hs->verb, ink);
#undef S
}

/* ---- the top bar (DESIGN.md, "Navigation"): the wordmark, the tabs, the status pill ---- */

#define BAR_NTABS       3
#define BAR_CUR_LINE_DY 6               /* the current tab's underline: 6 px below its baseline, 2 px tall (Ariel's) */
#define BAR_CUR_LINE_H  2
static const char *const bar_tabs[BAR_NTABS] = { "Home", "Library", "Settings" };
#define BAR_SEP         " \xc2\xb7 "   /* home.html fillStatus(): space, U+00B7, space (the user, then the time) */

/* The status pill's text: the clock alone, with or without a pad (home.html statusText(); nobody is logged in,
 * the launcher has no users yet, so no avatar nor name before it). No clock: no text, and bar_pos() no pill (with the
 * USB sign up, the pill holds the sign alone). */
static inline void status_text(const struct state *s, char *out, size_t n)
{
	snprintf(out, n, "%s", s->clock);
}

/* The bar's boxes and pens in the design grid: the tabs laid out from .tabs' left (each tab its padding around
 * its text, the gap between tabs), the status pill from the right margin leftwards. */
/* The bar's focused tab: bar_tab's tab, or the current section's (sec) when bar_tab is 0 or out of range. */
static inline unsigned bar_focused(const struct state *s)
{
	const unsigned cur = s->sec < SEC_N ? (unsigned)s->sec : 0;
	return s->bar_tab && s->bar_tab <= SEC_N ? s->bar_tab - 1 : cur;
}

struct bar_pos {
	int bar_w;                      /* the tabs' glass pill: at (UI_BAR_X, UI_BAR_Y), PILL_BAR tall */
	int tab_x[BAR_NTABS], tab_w[BAR_NTABS];    /* each tab's box, PILL_TAB tall at UI_BAR_Y + UI_BAR_PAD */
	int text_x[BAR_NTABS], tab_base;            /* each tab's text, Body */
	int status_x, status_w;         /* the status pill, PILL_STATUS tall at UI_STATUS_Y (status_w 0: none) */
	int status_text_x, status_base; /* its text, Label */
	struct usb_place usb;           /* the USB sign left of its text (bar_pos_usb with usb; launcher/usb_sign.h) */
	int pwr_x, pwr_icon_x, pwr_icon_y;      /* the power button, a UI_PWR_D circle at UI_STATUS_Y, and its icon */
	int bell_x, bell_icon_x;                /* the bell (bar_pos_bell with bell; else bell_x 0), its icon at pwr_icon_y */
};
/* With usb, the USB sign (launcher/usb_sign.h) first in the pill: its icon and dot, USB_SIGN_GAP, then the text; the
 * pill grows to its left. With bell, the notification bell UI_PWR_GAP left of the power button (UI_BELL_X), the pill
 * UI_PWR_GAP left of the bell (step 5; Ariel's place). */
static inline struct bar_pos bar_pos_bell(const struct ui_font *f, const char *status, bool usb, bool bell)
{
	struct bar_pos p;
	int x = UI_BAR_X + UI_BAR_PAD;
	for (unsigned i = 0; i < BAR_NTABS; i++) {
		p.tab_x[i] = x;
		p.text_x[i] = x + UI_TAB_PAD_X;
		p.tab_w[i] = 2 * UI_TAB_PAD_X + ui_text_width(f, UI_BODY, bar_tabs[i]);
		x += p.tab_w[i] + (i + 1 < BAR_NTABS ? UI_TAB_GAP : 0);
	}
	p.bar_w = x + UI_BAR_PAD - UI_BAR_X;
	p.tab_base = ui_baseline(f, UI_BODY, UI_BAR_Y + UI_BAR_PAD + UI_TAB_PAD_Y);
	const int tw = status[0] ? ui_text_width(f, UI_LABEL, status) : 0;
	const int sw = usb ? USB_SIGN_W + (status[0] ? USB_SIGN_GAP : 0) : 0;
	p.status_w = status[0] || usb ? 2 * UI_STATUS_PAD_X + sw + tw : 0;
	/* the power button in the corner, always there; the pill to its left */
	p.pwr_x = UI_GRID_W - UI_EDGE - UI_PWR_D;
	p.pwr_icon_x = p.pwr_x + (UI_PWR_D - UI_PWR_ICON) / 2;
	p.pwr_icon_y = UI_STATUS_Y + (UI_PWR_D - UI_PWR_ICON) / 2;
	p.bell_x = bell ? UI_BELL_X : 0;
	p.bell_icon_x = UI_BELL_X + (UI_PWR_D - UI_PWR_ICON) / 2;
	p.status_x = (bell ? p.bell_x : p.pwr_x) - UI_PWR_GAP - p.status_w;
	p.usb = usb_place(p.status_x + UI_STATUS_PAD_X, UI_STATUS_Y, (int)pill_d[PILL_STATUS]);
	p.status_text_x = p.status_x + UI_STATUS_PAD_X + ((usb_sign_ctl & USB_CTL_OVER_CLOCK) ? 0 : sw);
	p.status_base = ui_baseline(f, UI_LABEL, UI_STATUS_Y + UI_STATUS_PAD_Y);
	return p;
}
static inline struct bar_pos bar_pos_usb(const struct ui_font *f, const char *status, bool usb)
{
	return bar_pos_bell(f, status, usb, false);
}
static inline struct bar_pos bar_pos(const struct ui_font *f, const char *status)
{
	return bar_pos_usb(f, status, false);
}

/* The bell and its counter (launcher/notif_list_draw.h, after the atlas's shapes) */
static inline void bell_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int ox, unsigned h,
                             const struct state *s, const struct bar_pos *p, bool on, const struct ui_theme *th);

/* A pill (launcher/pill.h) of kind k at (x, y) design px, w wide, in colour c: its two ends from the atlas, the
 * straight part between them a solid rectangle. ox: the grid's left on the screen. */
static inline void pill_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int ox, unsigned h,
                             unsigned k, int x, int y, int w, const float c[4])
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	unsigned tx, ty;
	lib_pill_xy(g, &tx, &ty);
	const int cw = (int)pill_cap_px(k, h), ch = (int)pill_h_px(k, h);
	const int x0 = ox + S(x), x1 = ox + S(x + w), y0 = S(y);
	ui_image_quad(&L->img, x0, y0, cw, ch, tx + pill_end_x(k, PILL_LEFT, h), ty, c);
	ui_image_quad(&L->img, x1 - cw, y0, cw, ch, tx + pill_end_x(k, PILL_RIGHT, h), ty, c);
	if (x1 - x0 > 2 * cw)
		ui_rect(&L->under, f, x0 + cw, y0, x1 - x0 - 2 * cw, S(y + (int)pill_d[k]) - y0, c);
#undef S
}

/* The tabs and the status pill. The section's tab is the current one (`.tab.current`: the line token's fill, ink),
 * the others dim; with the focus on the bar the focused tab (bar_focused: the current one or another, the author,
 * 2026-12-02) is `.tab.focused` (the focus token's fill, ground ink), the current one keeping its fill when the focus
 * is elsewhere. Glass is drawn flat: the backdrop's blur is a later step. */
static inline void bar_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int ox, unsigned h,
                            const struct state *s, const struct ui_theme *th)
{
	float glass[4], line[4], ink[4], dim[4], focus[4], ground[4];
	ui_tok_rgba(th->glass, glass);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	char st[64];
	status_text(s, st, sizeof st);
	const struct bar_pos p = bar_pos_bell(f, st, s->usb_on, s->nstore != NULL);
	const unsigned cur = s->sec < SEC_N ? (unsigned)s->sec : 0;
	/* the bar's focus on the power button (or its menu open): the button is the focused one, the tab only current;
	 * the same for the bell and its panel */
	const bool on_pwr = !s->page && (s->pwr.at != POWER_CLOSED || (s->zone == ZONE_BAR && s->pwr_on));
	const bool on_bell = !s->page && s->nstore && s->pwr.at == POWER_CLOSED && (s->nlp || (s->zone == ZONE_BAR && s->bell_on));
	const bool on_bar = s->zone == ZONE_BAR && !on_pwr && !on_bell;
	const unsigned foc = bar_focused(s);    /* the focused tab (on_bar), the current one or another */
#define S(v) ((int)((long)(v) * (long)h / 1080))
	if (!(s->page && s->info)) {    /* the power button (.pwr; .pwr.focused: the focus token's fill, the ground's icon):
		                         * the status pill's two ends with nothing between them are its disc */
		pill_draw(L, f, g, ox, h, PILL_STATUS, p.pwr_x, UI_STATUS_Y, UI_PWR_D, on_pwr ? focus : glass);
		unsigned tx, ty;
		lib_ps_xy(g, &tx, &ty);
		ui_image_quad(&L->img, ox + S(p.pwr_icon_x), S(p.pwr_icon_y), (int)ps_w_px(PS_POWER, h), (int)ps_h_px(PS_POWER, h),
		              tx + ps_x(PS_POWER, h), ty + ps_y(PS_POWER, h), on_pwr ? ground : ink);
		if (s->nstore)          /* the bell, the power button's twin, and its counter */
			bell_draw(L, f, g, ox, h, s, &p, on_bell, th);
	}
	if (!s->page) {                 /* on the title page the tabs give way to its crumb (body.page .tabs: hidden) */
		const unsigned t0[3] = { L->under.n, L->img.n, L->over.n };
		pill_draw(L, f, g, ox, h, PILL_BAR, UI_BAR_X, UI_BAR_Y, p.bar_w, glass);
		/* the current tab in surface-line (tab-current), the focused one in the focus fill (tab-focused): one pill
		 * when they are the same tab */
		pill_draw(L, f, g, ox, h, PILL_TAB, p.tab_x[cur], UI_BAR_Y + UI_BAR_PAD, p.tab_w[cur],
		          on_bar && foc == cur ? focus : line);
		if (on_bar && foc != cur) {
			pill_draw(L, f, g, ox, h, PILL_TAB, p.tab_x[foc], UI_BAR_Y + UI_BAR_PAD, p.tab_w[foc], focus);
			/* the current tab under another's focus: its text underlined in ink (the review of 2026-12-02: the
			 * line fill alone barely shows on the glass), so down and back say where they return */
			ui_rect(&L->over, f, ox + S(p.text_x[cur]), S(p.tab_base + BAR_CUR_LINE_DY),
			        S(ui_text_width(f, UI_BODY, bar_tabs[cur])), S(BAR_CUR_LINE_H) > 0 ? S(BAR_CUR_LINE_H) : 1, ink);
		}
		for (unsigned i = 0; i < BAR_NTABS; i++)
			ui_text(&L->over, f, UI_BODY, ox + S(p.text_x[i]), S(p.tab_base), bar_tabs[i],
			        on_bar && i == foc ? ground : i == cur ? ink : dim);
		if (s->view_in && s->view_tabs) {      /* back from the page: the tabs fade in with the Library */
			ui_view(&L->under, t0[0]);
			ui_view(&L->img, t0[1]);
			ui_view(&L->over, t0[2]);
		}
	}
	if (p.status_w && !(s->page && s->info)) {      /* the open sheet covers it (.tp-sheet: z-index 6) */
		pill_draw(L, f, g, ox, h, PILL_STATUS, p.status_x, UI_STATUS_Y, p.status_w, glass);
		ui_text(&L->over, f, UI_LABEL, ox + S(p.status_text_x), S(p.status_base), st, ink);
		if (s->usb_on) {        /* the USB sign: the icon in ink, the dot in the focus colour at its pulse */
			unsigned ux, uy;
			lib_usb_xy(g, &ux, &uy);
			usb_sign_draw(&L->img, ox, h, &p.usb, ux, uy, ink, focus, s->usb_a);
		}
	}
#undef S
}

/* The detail wrapped at spaces into lines of at most max_w px in size sz (a word longer than a line
 * is cut by fit_text). Returns the number of lines, at most nmax. */
static inline unsigned notice_wrap(const struct ui_font *f, unsigned sz, const char *s, int max_w, char out[][200],
                                   unsigned nmax)
{
	unsigned n = 0;
	char line[200] = "";
	while (*s && n < nmax) {
		while (*s == ' ')
			s++;
		const char *e = s;
		while (*e && *e != ' ')
			e++;
		if (e == s)
			break;
		char word[200], test[400];
		snprintf(word, sizeof word, "%.*s", (int)(e - s < 199 ? e - s : 199), s);
		snprintf(test, sizeof test, "%s%s%s", line, line[0] ? " " : "", word);
		if (ui_text_width(f, sz, test) <= max_w) {
			snprintf(line, sizeof line, "%.199s", test);
			s = e;
			continue;
		}
		if (line[0]) {                  /* the line is full: the word starts the next one */
			snprintf(out[n++], 200, "%s", line);
			line[0] = 0;
			continue;
		}
		fit_text(f, sz, word, max_w, out[n++], 200);   /* one word wider than a line */
		s = e;
	}
	if (line[0] && n < nmax)
		snprintf(out[n++], 200, "%s", line);
	return n;
}

/* s wrapped into lines of at most max_w px in a style, as the prototype's notice wraps (white-space normal or
 * pre-wrap with overflow-wrap: anywhere): at spaces, and a word wider than a whole line broken where it fills the
 * line. Returns the number of lines, at most nmax. */
static inline unsigned note_wrap(const struct ui_font *f, unsigned sz, const char *s, int max_w, char out[][200],
                                 unsigned nmax)
{
	unsigned n = 0;
	char line[200] = "";
	while (*s && n < nmax) {
		while (*s == ' ')
			s++;
		const char *e = s;
		while (*e && *e != ' ')
			e++;
		if (e == s)
			break;
		char word[200], test[400];
		snprintf(word, sizeof word, "%.*s", (int)(e - s < 199 ? e - s : 199), s);
		snprintf(test, sizeof test, "%s%s%s", line, line[0] ? " " : "", word);
		if (ui_text_width(f, sz, test) <= max_w) {
			snprintf(line, sizeof line, "%.199s", test);
			s = e;
			continue;
		}
		if (line[0]) {                  /* the line is full: the word starts the next one */
			snprintf(out[n++], 200, "%s", line);
			line[0] = 0;
			continue;
		}
		/* one word wider than a line: as many whole characters as fit, the rest starts the next line */
		size_t k = 0, fit = 0;
		while (s + k < e) {
			const char *c = s + k;
			ui_utf8_next(&c);
			const size_t k2 = (size_t)(c - s);
			char t[200];
			snprintf(t, sizeof t, "%.*s", (int)(k2 < 199 ? k2 : 199), s);
			if (fit && ui_text_width(f, sz, t) > max_w)
				break;
			fit = k = k2;
		}
		snprintf(out[n++], 200, "%.*s", (int)(fit < 199 ? fit : 199), s);
		s += fit;
	}
	if (line[0] && n < nmax)
		snprintf(out[n++], 200, "%s", line);
	return n;
}

/* Where the notice's parts sit in the design grid (line-box tops) and its wrapped lines (DESIGN.md "Why a title
 * ended"; home.html .tend): the summary's lines then the subject's, at most NOTE_TEXT_MAX together (.te-text's
 * 160 px); the code 16 px under them; the rows 32 px below: Close, Save report, Details (NOTE_ROWS, SET_GAP apart;
 * the prototype measured two, Close and Details: Save report is step 4b's stand-in, the UI track's to draw); the
 * Save's status line (Label, one line, cut to the column) 32 px under the rows when there is one (status non-NULL);
 * the log 32 px under the rows, or under the status line, when shown, at most NOTE_DETAIL_MAX lines and none past the
 * hint row's top (UI_HINT_Y). Wrapped at the
 * screen's widths (h lines: the atlas's widths are the screen's). */
#define NOTE_ROWS       3       /* Close, Save report, Details */
struct note_lay {
	char from[256];                 /* "<title> · stopped", cut to the column */
	char text[NOTE_TEXT_MAX][200]; unsigned ntext, nsum;   /* the first nsum lines are the summary's */
	char code[64];
	int text_y, code_y, row_y[NOTE_ROWS], status_y, log_y;
	char status[256];               /* the status line, cut to the column ("": none) */
	char log[NOTE_DETAIL_MAX][200]; unsigned nlog;
};

static inline void note_layout(const struct ui_font *f, unsigned h, const struct home_notice *n, bool details,
                               const char *status, struct note_lay *o)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	char s[400];
	snprintf(s, sizeof s, "%.200s" NOTE_STOPPED, n->title);
	fit_text(f, UI_LABEL, s, S(NOTE_COL_W), o->from, sizeof o->from);
	const int tw = S(NOTE_COL_W - 2 * NOTE_PAD_X);
	snprintf(s, sizeof s, "%.200s.", n->summary);
	o->nsum = note_wrap(f, UI_BODY, s, tw, o->text, NOTE_TEXT_MAX);
	o->ntext = o->nsum + note_wrap(f, UI_BODY, n->subject, tw, o->text + o->nsum, NOTE_TEXT_MAX - o->nsum);
	snprintf(o->code, sizeof o->code, NOTE_CODE "%.40s", n->code);
	const int body = (int)ui_styles[UI_BODY].line, label = (int)ui_styles[UI_LABEL].line;
	const int text_h = (int)o->ntext * body < NOTE_TEXT_H ? (int)o->ntext * body : NOTE_TEXT_H;
	const int row_h = 2 * SET_ROW_PAD_Y + body;
	o->text_y = NOTE_COL_Y;
	o->code_y = NOTE_COL_Y + text_h + NOTE_COL_GAP - NOTE_CODE_UP;
	o->row_y[0] = o->code_y + label + NOTE_COL_GAP;
	for (int i = 1; i < NOTE_ROWS; i++)
		o->row_y[i] = o->row_y[i - 1] + row_h + SET_GAP;
	o->status_y = o->row_y[NOTE_ROWS - 1] + row_h + NOTE_COL_GAP;
	o->status[0] = 0;
	if (status && status[0])
		fit_text(f, UI_LABEL, status, S(NOTE_COL_W - 2 * NOTE_PAD_X), o->status, sizeof o->status);
	o->log_y = o->status[0] ? o->status_y + label + NOTE_COL_GAP : o->status_y;
	/* the log's lines: at most NOTE_LOG_H of them (.te-log), and never past the hint row's top (UI_HINT_Y: the third
	 * row and the status line push the log down; the prototype's two-row log ends at 963, above its 964) */
	const int room = (UI_HINT_Y - o->log_y) / label;
	const int lcap = NOTE_LOG_H / label;
	const unsigned lmax = room <= 0 ? 0u : (unsigned)(room < lcap ? room : lcap);
	o->nlog = details && lmax ? note_wrap(f, UI_LABEL, n->detail, tw, o->log, lmax) : 0;
#undef S
}


/* ---- the title copy shown outside its page (DESIGN.md "Storage", "Progress elsewhere", "The end") ---- */

/* The part [x0, x1) px of a pill bar of page_shapes.h ends kl / kl + 1 from bl to br px, y0 to y0 + hh: its share of
 * the left end, of the straight middle and of the right end; an end's share is the baked end cut to it (the atlas's
 * texels 1:1). The ends go in ends (an image-atlas list), the middle in mid (a font list: under, or over to lie above
 * the image atlas's quads drawn before it, as a cover's art). */
static inline void bar_part_in(struct ui_list *ends, struct ui_list *mid, const struct ui_font *f, const struct lib_geom *g,
                               unsigned kl, int bl, int br, int y0, int hh, int x0, int x1, const float c[4])
{
	unsigned tx, ty;
	lib_ps_xy(g, &tx, &ty);
	const int cap = (int)ps_w_px(kl, g->lines);
	const int lo[3] = { bl, bl + cap, br - cap }, hi[3] = { bl + cap, br - cap, br };
	for (unsigned k = 0; k < 3; k++) {
		const int a = x0 > lo[k] ? x0 : lo[k], b = x1 < hi[k] ? x1 : hi[k];
		if (b <= a)
			continue;
		if (k == 1)
			ui_rect(mid, f, a, y0, b - a, hh, c);
		else {
			const unsigned kk = k ? kl + 1 : kl;
			ui_image_quad(ends, a, y0, b - a, hh, tx + ps_x(kk, g->lines) + (unsigned)(a - lo[k]),
			              ty + ps_y(kk, g->lines), c);
		}
	}
}

/* A pill of launcher/copy_shapes.h ends kl / kl + 1 from x0 to x1 px at y0 (the ends' height): the ends in ends (an
 * image-atlas list), the straight part in mid (a font list); sw 0: the fill, else the outline's two strips sw px. */
static inline void cs_pill(struct ui_list *ends, struct ui_list *mid, const struct ui_font *f, const struct lib_geom *g,
                           unsigned kl, int x0, int x1, int y0, int sw, const float c[4])
{
	unsigned tx, ty;
	lib_cs_xy(g, &tx, &ty);
	const int cap = (int)cs_w_px(kl, g->lines), ch = (int)cs_h_px(kl, g->lines);
	ui_image_quad(ends, x0, y0, cap, ch, tx + cs_x(kl, g->lines), ty, c);
	ui_image_quad(ends, x1 - cap, y0, cap, ch, tx + cs_x(kl + 1, g->lines), ty, c);
	if (x1 - x0 <= 2 * cap)
		return;
	if (!sw)
		ui_rect(mid, f, x0 + cap, y0, x1 - x0 - 2 * cap, ch, c);
	else {
		ui_rect(mid, f, x0 + cap, y0, x1 - x0 - 2 * cap, sw, c);
		ui_rect(mid, f, x0 + cap, y0 + ch - sw, x1 - x0 - 2 * cap, sw, c);
	}
}

/* Home's card chip (home.html .card .chip, shown on the focused card only: .card.wide .chip): a glass pill (.glass:
 * var(--glass); its blur not drawn, flat as the bar's glass) at right 20px, top 20px of the card, padding 2px 16px, its
 * text Label (t28) in ink. Read from the rules, not measured in Edge. */
#define CHIP_INSET      20      /* .card .chip: right 20px, top 20px */
#define CHIP_PAD_X      16      /* .card .chip: padding 2px 16px */
#define CHIP_PAD_Y      2
struct chip_box { int x0, x1, y0, text_x, base; };
/* The chip of a card whose box right edge is right px and top is top (design px, its line's baseline from it). */
static inline struct chip_box chip_box(const struct ui_font *f, unsigned h, int right, int top, const char *text)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	struct chip_box b;
	b.x1 = right - S(CHIP_INSET);
	b.x0 = b.x1 - ui_text_width(f, UI_LABEL, text) - 2 * S(CHIP_PAD_X);
	b.y0 = S(top + CHIP_INSET);
	b.text_x = b.x0 + S(CHIP_PAD_X);
	b.base = S(ui_baseline(f, UI_LABEL, top + CHIP_INSET + CHIP_PAD_Y));
#undef S
	return b;
}
static inline void chip_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int right,
                             int top, const char *text, const struct ui_theme *th)
{
	float glass[4], ink[4];
	ui_tok_rgba(th->glass, glass);
	ui_tok_rgba(th->ink, ink);
	const struct chip_box b = chip_box(f, h, right, top, text);
	cs_pill(&L->img, &L->over, f, g, CS_CHIP_L, b.x0, b.x1, b.y0, 0, glass);
	ui_text(&L->over, f, UI_LABEL, b.text_x, b.base, text, ink);
}

/* The Library cover's bar (home.html .lc .cbar: left 16px, right 16px, bottom 16px, height 6px, r-pill, overflow
 * hidden, on var(--glass-strong), DESIGN.md's sea-glass-strong in Aurora; its fill ink, scaleX(done / total) from the
 * left, cut by the track's ends as the page's .fbar). A cover of side px at (x, y) px: the inset scales with the cover
 * (the focused cover's scale(1.04) carries the bar: 16 x 279 / 268, to the nearest px), the height is the baked .fbar
 * ends' (6 px at 1080 lines). The fill's right edge at done / total of the track, cut down to the pixel. */
#define CBAR_IN         16      /* .lc .cbar: left 16px, right 16px, bottom 16px */
struct cbar_box { int x0, x1, y0, hh, fill_x1; };
static inline struct cbar_box cbar_box(const struct lib_geom *g, int x, int y, int side, unsigned long long done,
                                       unsigned long long total)
{
	struct cbar_box b;
	const long in_px = (long)CBAR_IN * (long)g->lines / 1080;        /* S(16): 16 px at 1080 lines */
	const int inset = (int)((in_px * side + (long)g->grid / 2) / (long)g->grid);
	b.hh = (int)ps_h_px(PS_FBAR_L, g->lines);
	b.x0 = x + inset;
	b.x1 = x + side - inset;
	b.y0 = y + side - inset - b.hh;
	b.fill_x1 = b.x0 + (total ? (int)((unsigned long long)(b.x1 - b.x0) * (done < total ? done : total) / total) : 0);
	return b;
}

/* ---- the Library's grid (DESIGN.md "Layout", Library; home.html layoutLib(); step (d)) ---- */

#define GRID_COLS       6       /* home.html COLS */
#define GRID_SIDE       268     /* home.html CW = CH: a square cover's side; DESIGN.md library-cover */
#define GRID_PITCH      292     /* CW + CG: the next column's, the next row's */
#define GRID_WIN_Y      240     /* .gridwrap: top 240px, height 620px, overflow hidden */
#define GRID_WIN_H      620
#define GRID_FADE_TOP   20      /* .gridwrap mask-image: transparent at its top, #000 20px down */
#define GRID_FADE_FOOT  120     /* ... #000 until calc(100% - 120px), transparent at its foot (860) */
#define GRID_Y          264     /* the focused row's top: .gridwrap's 240 + .lgrid's top 24 (the row scrolls there) */
#define GRID_NOART_PAD  24      /* .lc .noart: padding 24px, the name Title (t32, 600) at the cover's foot */
#define LIB_NAME_Y      836     /* .libinfo: top 836px, the name Headline (t48) */
#define LIB_FACTS_GAP   6       /* #lib-facts: margin-top 6px, Label (t28), dim */
#define LIB_EMPTY_Y     320     /* .libempty: top 320px, the heading Headline, the text Body dim 16 px under it */
#define LIB_EMPTY_GAP   16
#define LIB_EMPTY_H     "No titles yet"         /* home.html EMPTY[0], the filter All */
#define LIB_EMPTY_P     "Titles listed in titles.conf appear here."
/* .footscrim: top 740px, height 340px, linear-gradient(180deg, transparent, ground at 92 % 30 %): the ground's alpha
 * from 0 at 740 to .92 at 740 + 102, then .92 to the foot */
#define SCRIM_Y         740
#define SCRIM_RAMP      102     /* 30 % of 340 */
#define SCRIM_A100      92

/* Cover i's box in the design grid for the focus on lsel, not lifted: its column from the left margin, its row from
 * the focused one's (scrolled to GRID_Y). library_scene() clips the covers to the grid's window (the window's fades,
 * the mask, are not drawn yet). */
struct grid_box { int x, y; };
static inline struct grid_box grid_box(unsigned lsel, unsigned i)
{
	struct grid_box b;
	b.x = UI_EDGE + (int)(i % GRID_COLS) * GRID_PITCH;
	b.y = GRID_Y + ((int)(i / GRID_COLS) - (int)(lsel / GRID_COLS)) * GRID_PITCH;
	return b;
}

/* Cover i's box on a w x h screen for the focus on lsel, not lifted (px; its side g->grid), as library_scene() draws
 * it. */
static inline void grid_px(unsigned w, unsigned h, unsigned lsel, unsigned i, int *x, int *y)
{
	const unsigned gh = ui_grid_h(w, h);        /* the grid fitted to the screen (layout.h); y from the grid's top */
#define S(v) ((int)((long)(v) * (long)gh / 1080))
	const int ox = ui_grid_ox(w, h);
	const struct grid_box b = grid_box(lsel, i);
	*x = ox + S(b.x);
	*y = S(b.y);
#undef S
}

/* The Library's focus leaves old_lsel for new_lsel: how lifted each cover, where the ring and where the grid (from,
 * nt + 3 floats, as state.lib_from) begin the next move, as each is shown now. At rest (moving false) old_lsel's cover
 * lifted, the others not, the ring around it, the grid scrolled to old_lsel's row; in a move, the point at factor e
 * between its from and that (CSS starts the new transition from the value computed now). The grid's offset is then
 * taken to new_lsel's place at rest: the rows between the two rows of the focus, a pitch each (the ring, in screen
 * px, stays where it is shown: .lring's top and .lgrid's translateY move by the same amount the other way). */
static inline void lib_retarget(const struct lib_geom *g, unsigned w, unsigned h, unsigned nt, unsigned old_lsel,
                                unsigned new_lsel, bool moving, float e, float *from)
{
	for (unsigned i = 0; i < nt; i++) {
		const float t = i == old_lsel ? 1.0f : 0.0f;
		from[i] = moving ? from[i] + (t - from[i]) * e : t;
	}
	const int lo = (int)(g->lift - g->grid) / 2, o = (int)(g->gap + g->ring_w);
	int x, y;
	grid_px(w, h, old_lsel, old_lsel, &x, &y);
	const float r[2] = { (float)(x - lo - o), (float)(y - lo - o) };
	for (unsigned k = 0; k < 2; k++)
		from[nt + k] = moving ? from[nt + k] + (r[k] - from[nt + k]) * e : r[k];
	const float rows = (float)((int)(new_lsel / GRID_COLS) - (int)(old_lsel / GRID_COLS));
	from[nt + 2] = (moving ? from[nt + 2] + (0.0f - from[nt + 2]) * e : 0.0f) +
	               rows * (float)GRID_PITCH * (float)ui_grid_h(w, h) / 1080.0f;
}

/* The foot scrim's alpha on screen line y of h, in 2048ths: the gradient at the line's centre. */
static inline unsigned scrim_alpha(unsigned y, unsigned h)
{
	const double yd = ((double)y + 0.5) * 1080.0 / (double)h, t = (yd - SCRIM_Y) / SCRIM_RAMP;
	const double a = SCRIM_A100 / 100.0 * (t <= 0 ? 0 : t >= 1 ? 1 : t);
	return (unsigned)(a * 2048.0 + 0.5);
}

/* The Library: the grid of square covers (the focused one lifted, ringed, the others dimmed while the grid has the
 * focus; with the focus on the bar none: .lgrid.unfocused), the foot scrim, the focused title's name and facts, the
 * hint. The scrim is over the covers down to the second row's foot (the text layer, after them) and under the rest
 * (the solid layer: the hint's prompts, images, are above it, as in the prototype). */
static inline void library_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned w,
                                 unsigned h, int ox, const struct title *t, unsigned nt, const struct state *s,
                                 const struct ui_theme *th)
{
	float ink[4], dim[4], focus[4], empty[4], ground[4];
	const float white[4] = { 1, 1, 1, 1 };
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->empty, empty);
	ui_tok_rgba(th->ground, ground);
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const bool active = s->zone == ZONE_CONTENT && nt > 0;
	const int lo = (int)(g->lift - g->grid) / 2;        /* the lift's growth a side, whole pixels (5 at 1080) */
	/* the focus moving: each cover from how lifted it was shown (s->lib_from) to its state at rest, the box and the
	 * brightness, carried by the grid's scroll from where it was shown, and the ring from where it was, the GPU placing
	 * every corner and colour at the factor e (launcher/ui.h ui_move_quads, ui_move_colour; shell/ui_move.vert) */
	const bool mv = s->lib_from && s->move_e < 1.0f && active;
	L->under.e = L->img.e = L->over.e = mv ? s->move_e : 0.0f;
	const float scroll = mv ? s->lib_from[nt + 2] : 0.0f;
	/* the grid's window (.gridwrap, overflow hidden) from its top down to the second row's foot, where the foot
	 * scrim's solid layer begins (the covers are under the scrim in the prototype; below that line they would be
	 * drawn over it): every quad of the grid clipped to it (ui_clip, the GPU's scissor) */
	const int win0 = S(GRID_WIN_Y), win1 = S(GRID_Y + GRID_PITCH + GRID_SIDE);
	const unsigned c_under = L->under.n, c_img = L->img.n, c_over = L->over.n;
	unsigned tx, ty;
	for (unsigned i = 0; i < nt; i++) {
		const struct grid_box b = grid_box(s->lsel, i);
		const bool lift = active && i == s->lsel;
		int x0, y0;
		grid_px(w, h, s->lsel, i, &x0, &y0);
		const float fy0 = (float)y0 + scroll;
		const int side = (int)(lift ? g->lift : g->grid), x = x0 - (lift ? lo : 0), y = y0 - (lift ? lo : 0);
		const float k = mv ? s->lib_from[i] : 0.0f;      /* how lifted it was shown when the move began */
		struct ui_mbox mb = { (float)x, (float)y, (float)side, (float)side, x, y, side, side };
		if (mv) {
			mb.fx = (float)x0 - (float)lo * k;
			mb.fy = fy0 - (float)lo * k;
			mb.fw = mb.fh = (float)g->grid + (float)(g->lift - g->grid) * k;
		}
		/* drawn if the window shows it at rest or where the move began */
		if (fminf(mb.fx, (float)x) >= (float)w || fmaxf(mb.fx + mb.fw, (float)(x + side)) <= 0.0f ||
		    !((y + side > win0 && y < win1) || (mv && mb.fy + mb.fh > (float)win0 && mb.fy < (float)win1)))
			continue;
		const unsigned n_under = L->under.n, n_img = L->img.n;
		float art[4], fill[4], name[4], dart[4], dfill[4], dname[4];
		memcpy(art, white, sizeof art);
		memcpy(fill, empty, sizeof fill);
		memcpy(name, ink, sizeof name);
		row_dim(white, dart);
		row_dim(empty, dfill);
		row_dim(ink, dname);
		if (active && !lift) {          /* .lgrid:not(.unfocused) .lc:not(.focus): brightness(.82) */
			memcpy(art, dart, sizeof art);
			memcpy(fill, dfill, sizeof fill);
			memcpy(name, dname, sizeof name);
		}
		/* the colour it was shown in: the brightness linear in the amount between .82 and 1 (CSS filter interpolation;
		 * the two ends the colours at rest) */
		float fart[4], ffill[4], fname[4];
		for (unsigned c = 0; c < 4; c++) {
			fart[c] = dart[c] + (white[c] - dart[c]) * k;
			ffill[c] = dfill[c] + (empty[c] - dfill[c]) * k;
			fname[c] = dname[c] + (ink[c] - dname[c]) * k;
		}
		if (t[i].tile >= 0) {
			/* moving, the cover's art is the nearer of its two tiles in size, scaled to the box the GPU draws */
			const int shown = mv ? ui_move_snap(mb.fx + mb.fw, (float)(x + side), s->move_e) -
			                       ui_move_snap(mb.fx, (float)x, s->move_e) : side;
			const bool big = mv ? 2 * shown > (int)(g->grid + g->lift) : lift;
			lib_card_xy(g, (unsigned)t[i].tile - LIB_TILE_COVER, big ? LIB_CARD_LIFT : LIB_CARD_GRID, &tx, &ty);
			ui_image_quad(&L->img, x, y, side, side, tx, ty, art);
			if (mv && L->img.n > n_img) {
				L->img.q[L->img.n - 1].tw = L->img.q[L->img.n - 1].th = big ? g->lift : g->grid;
				ui_move_colour(&L->img, n_img, fart);
			}
		} else {                        /* the empty cover with the title's name at its foot (no invented art) */
			char nm[160];
			nine_draw(L, &L->under, f, g, 1, g->cover, (int)g->radius, 0, x, y, side, side, fill);
			if (mv) {
				ui_move_quads(&L->under, n_under, &mb, UI_ANCHOR_NEAR, UI_ANCHOR_NEAR);
				ui_move_colour(&L->under, n_under, ffill);
				ui_move_colour(&L->img, n_img, ffill);  /* the empty cover's corners */
			}
			const unsigned n_name = L->over.n;
			fit_text(f, UI_TITLE, t[i].name, side - 2 * S(GRID_NOART_PAD), nm, sizeof nm);
			/* the name's line box GRID_NOART_PAD above the foot; lifted, the foot moved down by the growth */
			ui_text(&L->over, f, UI_TITLE, x + S(GRID_NOART_PAD),
			        S(ui_baseline(f, UI_TITLE, b.y + GRID_SIDE - GRID_NOART_PAD - (int)ui_styles[UI_TITLE].line)) +
			                (lift ? side - (int)g->grid - lo : 0),
			        nm, name);
			if (mv) {               /* the name rides the cover's foot (.noart: flex-end, padding) */
				ui_move_quads(&L->over, n_name, &mb, UI_ANCHOR_LOW, UI_ANCHOR_HIGH);
				ui_move_colour(&L->over, n_name, fname);
			}
		}
		if (mv)                         /* the art and the empty cover's corners */
			ui_move_quads(&L->img, n_img, &mb, UI_ANCHOR_NEAR, UI_ANCHOR_NEAR);
		if (s->copy && s->copy->bar && s->copy->title == (int)i) {
			/* the title copying: the cover's bar (cbar_box), its ends over the art (the image list, after it), its
			 * straight parts in the text list (over the image list's quads); dimmed with the cover, riding its foot
			 * through a move (each edge to the nearer side, both of y to the foot) */
			float trk[4], fil[4], dtrk[4], dfil[4], ftrk[4], ffil[4];
			ui_tok_rgba(th->glass_strong, trk);
			const bool sweep = s->copy->sweep;      /* no rate: the launch bar's segment, in its colour */
			memcpy(fil, sweep ? focus : ink, sizeof fil);
			row_dim(trk, dtrk);
			row_dim(sweep ? focus : ink, dfil);
			for (unsigned c = 0; c < 4; c++) {
				ftrk[c] = dtrk[c] + (trk[c] - dtrk[c]) * k;
				ffil[c] = dfil[c] + (fil[c] - dfil[c]) * k;
			}
			if (active && !lift) {
				memcpy(trk, dtrk, sizeof trk);
				memcpy(fil, dfil, sizeof fil);
			}
			const struct cbar_box cb = cbar_box(g, x, y, side, s->copy->done, s->copy->total);
			const unsigned b_img = L->img.n, b_over = L->over.n;
			bar_part_in(&L->img, &L->over, f, g, PS_FBAR_L, cb.x0, cb.x1, cb.y0, cb.hh, cb.x0, cb.x1, trk);
			const unsigned f_img = L->img.n, f_over = L->over.n;
			int f0 = 0, f1 = cb.fill_x1 - cb.x0;
			if (sweep)
				copy_sweep_seg(cb.x1 - cb.x0, s->copy_ms, &f0, &f1);
			if (f1 > f0)
				bar_part_in(&L->img, &L->over, f, g, PS_FBAR_L, cb.x0, cb.x1, cb.y0, cb.hh, cb.x0 + f0, cb.x0 + f1, fil);
			if (mv) {
				ui_move_quads(&L->img, b_img, &mb, UI_ANCHOR_NEAR, UI_ANCHOR_HIGH);
				ui_move_quads(&L->over, b_over, &mb, UI_ANCHOR_NEAR, UI_ANCHOR_HIGH);
				ui_move_colour(&L->img, f_img, ffil);
				ui_move_colour(&L->over, f_over, ffil);
				const unsigned e_img = L->img.n, e_over = L->over.n;
				L->img.n = f_img;       /* the track's quads alone: their colour from the track's */
				L->over.n = f_over;
				ui_move_colour(&L->img, b_img, ftrk);
				ui_move_colour(&L->over, b_over, ftrk);
				L->img.n = e_img;
				L->over.n = e_over;
			}
		}
		if (lift) {                     /* .lring: 10 px outside the lifted cover, above it */
			const int o = (int)(g->gap + g->ring_w);
			const unsigned r_img = L->img.n, r_over = L->over.n;
			nine_draw(L, &L->over, f, g, 0, g->tile, (int)g->ring_r, (int)g->ring_w, x - o, y - o, side + 2 * o,
			          side + 2 * o, focus);
			if (mv) {               /* the ring slides (left / top), its size the same */
				const struct ui_mbox rb = { s->lib_from[nt], s->lib_from[nt + 1], (float)(side + 2 * o),
				                            (float)(side + 2 * o), x - o, y - o, side + 2 * o, side + 2 * o };
				ui_move_quads(&L->img, r_img, &rb, UI_ANCHOR_NEAR, UI_ANCHOR_NEAR);
				ui_move_quads(&L->over, r_over, &rb, UI_ANCHOR_NEAR, UI_ANCHOR_NEAR);
			}
		}
	}
	ui_clip(&L->under, c_under, win0, win1);
	ui_clip(&L->img, c_img, win0, win1);
	ui_clip(&L->over, c_over, win0, win1);
	/* and masked by the whole window's fades (.gridwrap mask-image: in over its top 20 px, out over its foot's
	 * 120 px, 740 to 860), each quad's alpha times the mask (launcher/ui.h ui_mask; shell/ui_move.frag) */
	const int m0 = S(GRID_WIN_Y), m1 = S(GRID_WIN_Y + GRID_WIN_H), mt = S(GRID_FADE_TOP), mf = S(GRID_FADE_FOOT);
	ui_mask(&L->under, c_under, m0, mt, m1, mf);
	ui_mask(&L->img, c_img, m0, mt, m1, mf);
	ui_mask(&L->over, c_over, m0, mt, m1, mf);
	/* the foot scrim, a rectangle a screen line over the ramp, one for the flat part; the lines above the second
	 * row's foot in the text layer (over the covers), the rest in the solid layer */
	const int split = S(GRID_Y + GRID_PITCH + GRID_SIDE);
	for (unsigned y = 0; y < h;) {
		const unsigned a = scrim_alpha(y, h);
		unsigned e = y + 1;
		while (e < h && scrim_alpha(e, h) == a && (int)e != split)
			e++;
		if (a) {
			float c[4] = { ground[0], ground[1], ground[2], (float)a / 2048.0f };
			ui_rect((int)y < split ? &L->over : &L->under, f, 0, (int)y, (int)w, (int)(e - y), c);
		}
		y = e;
	}
	if (!nt) {                      /* the empty Library (.libempty) */
		ui_text(&L->over, f, UI_HEADLINE, ox + S(UI_EDGE), S(ui_baseline(f, UI_HEADLINE, LIB_EMPTY_Y)), LIB_EMPTY_H, ink);
		ui_text(&L->over, f, UI_BODY, ox + S(UI_EDGE),
		        S(ui_baseline(f, UI_BODY, LIB_EMPTY_Y + (int)ui_styles[UI_HEADLINE].line + LIB_EMPTY_GAP)), LIB_EMPTY_P,
		        dim);
	} else if (s->lsel < nt) {      /* .libinfo: the focused title's name and facts */
		char nm[200], facts[200];
		fit_text(f, UI_HEADLINE, t[s->lsel].name, S(UI_GRID_W - 2 * UI_EDGE), nm, sizeof nm);
		ui_text(&L->over, f, UI_HEADLINE, ox + S(UI_EDGE), S(ui_baseline(f, UI_HEADLINE, LIB_NAME_Y)), nm, ink);
		title_line(s, t, s->lsel, facts, sizeof facts);
		ui_text(&L->over, f, UI_LABEL, ox + S(UI_EDGE),
		        S(ui_baseline(f, UI_LABEL, LIB_NAME_Y + (int)ui_styles[UI_HEADLINE].line + LIB_FACTS_GAP)), facts, dim);
	}
#undef S
	if (nt && s->lsel < nt && !s->note && s->pwr.at == POWER_CLOSED && s->zone != ZONE_BAR)
		hint_draw(L, f, g, ox, h, title_cannot_run(&t[s->lsel]) ? lib_hints_cannot : home_hints, HOME_NHINTS, th);
}

/* ---- the navigation (home.html move(), barMove(), enterContent(), switchSection(), back(), confirm(), libMove()) ---- */

/* NAV_POWER: the power menu's question was answered with its action (s->pwr.act, an enum power_act; the menu at
 * POWER_SENT): the caller sends it (launcher/power.h power_do). NAV_COPY: an Options question answered with an action
 * (s->copy_act, s->copy_row; the question closed): the caller starts ariel_copy. NAV_COPY_CANCEL: the copying title's
 * "Cancel copying?" answered Cancel copy: the caller sends the helper SIGTERM (launcher/copy_run.h copy_cancel). */
enum ui_nav_res { NAV_NONE, NAV_MOVED, NAV_PLAY, NAV_POWER, NAV_COPY, NAV_COPY_CANCEL, NAV_GCLK, NAV_HUD_OPACITY,
                  NAV_HUD_SIZE, NAV_HUD_POSITION, NAV_RATE_CAP, NAV_NOTIF_SET, NAV_NOTIF_LIST, NAV_UPDATE,      /* NAV_UPDATE: s->upp.act (launcher/update_screen.h) */
                  NAV_PKG };    /* s->pks.act, or with s->pkl open its pick (launcher/pkg_screen.h) */

/* The focused title's page shows its copy's progress (ariel_copy works on it). */
static inline unsigned ui_focused(const struct state *s);
static inline bool page_copying(const struct state *s)
{
	return s->page && s->copy && s->copy->title >= 0 && (unsigned)s->copy->title == ui_focused(s);
}

/* Does the section have content to focus: titles for Home and the Library, categories for Settings. */
static inline bool nav_has(const struct state *s, unsigned nt)
{
	return s->sec == SEC_SETTINGS ? s->set && s->set->ncat : nt > 0;
}

/* The WGP map closes when Settings' rows are left for another section or the bar (as a storage's titles close): its
 * draft is dropped, nothing was written (launcher/wgp_screen.h: only Apply writes). */
static inline void nav_wgp_close(struct state *s)
{
	if (s->wgp && s->wgp->open) {
		wgs_close(s->wgp);
		s->wgp_gen++;
	}
	s->gcr.list = s->gcr.adj = false;       /* the clock's list and the limit's adjustment close too, nothing saved */
	s->hudo.adj = false;                    /* and the HUD opacity's, size's or position's */
	s->nset.adj = false;                    /* and a Notifications row's */
	s->about.at = ABOUT_ROWS;               /* and System's contributors' or open-source list or licence text */
	s->about.top = 0;
	s->upp.open = s->upp.ask = false;       /* and the update's page: what goes, goes on */
	s->upp.refused = UPD_F_NONE;
	s->pks.open = s->pkl.open = s->pkg_game = false;        /* the Package Installer's, the location's, Game's: the same */
}

/* The bell's panel open (s->nlp; launcher/notif_list.h nl_nav): it takes every input; left, right and the shoulders
 * do nothing. Back on the list closes it, the focus on the bell (NL_EV_LEAVE). NAV_NOTIF_LIST: the store changed (Do
 * Not Disturb, an opening, a deletion), the owner's cue to tell its banner. */
static inline enum ui_nav_res nav_panel(struct state *s, int dx, int dy, int sh, bool back, bool ok)
{
	if (sh || (dx && !dy && !back && !ok && !s->nl_keys))
		return NAV_NONE;
	const unsigned keys = (dy < 0 ? NL_KEY_UP : 0u) | (dy > 0 ? NL_KEY_DOWN : 0u) | (ok ? NL_KEY_OK : 0u) |
	                      (back ? NL_KEY_BACK : 0u) | s->nl_keys;
	if (!keys)
		return NAV_NONE;
	if (!s->nstore) {
		s->nlp = false;
		return NAV_MOVED;
	}
	const enum nl_ev e = nl_nav(&s->nl, s->nstore, keys);
	if (e == NL_EV_LEAVE) {
		s->nlp = false;
		s->nlp_in = false;
		s->zone = ZONE_BAR;
		s->bell_on = !(s->nl.ctl & NL_CTL_LEAVE_LOST);
		s->pwr_on = false;
		return NAV_MOVED;
	}
	return e == NL_EV_NONE ? NAV_NONE : e == NL_EV_MOVED ? NAV_MOVED : NAV_NOTIF_LIST;
}

/* The bell's panel opened (Select on the bell): the list from its head, Do Not Disturb focused */
static inline void nav_panel_open(struct state *s)
{
	nl_enter(&s->nl);
	s->nlp = true;
	s->zone = ZONE_BAR;
	s->bell_on = true;
	s->pwr_on = false;
}

/* Settings > System's contributors' and open-source lists and the licence reader (launcher/about_screen.h about_nav):
 * the shoulders page the text; back from a list returns to System's rows on the row that opened it (focus kept). */
static inline enum ui_nav_res nav_about(struct state *s, int dx, int dy, int sh, bool back, bool ok)
{
	const struct about_data *d = s->set ? s->set->about : NULL;
	const unsigned np = about_list_n(d, s->about.list);
	const unsigned nl = d && s->about.at == ABOUT_TEXT && s->about.list == ABOUT_OSS && s->about.sel < np
	                    ? about_text_lines(d->proj[s->about.sel].path) : 0;
	const unsigned at0 = s->about.at;
	const bool moved = about_nav(&s->about, np, nl, dx, dy, sh, back, ok);
	if (at0 == ABOUT_LIST && s->about.at == ABOUT_ROWS)
		s->srow = (about_ctl & ABOUT_CTL_BACK_RESETS) ? 0
		        : s->about.list == ABOUT_PEOPLE ? s->set->by_row : s->set->oss_row;
	return moved ? NAV_MOVED : NAV_NONE;
}

/* Settings > System's System Software page is shown */
static inline bool upp_on(const struct state *s)
{
	return s->upd && s->upp.open && s->set && s->sec == SEC_SETTINGS && s->zone == ZONE_CONTENT && s->srows &&
	       s->scat == s->set->sys_cat;
}

/* A title is open behind Home, listed or not */
static inline bool ui_title_open(const struct state *s)
{
	return s->open >= 0 || (s->open_any && !(upp_ctl & UPP_CTL_LISTED_ONLY));
}

/* Its name for Power's question (NULL: none open); one that left the library has none here */
static inline const char *ui_open_name(const struct state *s, const struct title *t, unsigned nt)
{
	return s->open >= 0 && (unsigned)s->open < nt ? t[s->open].name : ui_title_open(s) && !(upp_ctl & UPP_CTL_UNNAMED) ? POWER_UNNAMED : NULL;
}

/* Restart and Power off for every place that offers them: guard, PID 1 is ArielOS's init (power_guard); held while the
 * drive is written (launcher/update_run.h upd_holds) */
static inline void ui_power_rule(struct state *s, struct sys_facts *f, const struct upd_run *r, bool guard)
{
	const bool held = upd_holds(r) && !(upp_ctl & UPP_CTL_POWER_FREE);
	s->pwr_held = f->power_held = guard && held;
	s->pwr_can = f->power_can = guard && !held;
}

/* Its input (launcher/update_screen.h upp_nav); Restart Now restarts, or with a title open asks Power's question first (it
 * closes that title), the safe answer focused, over the page */
static inline enum ui_nav_res nav_upp(struct state *s, int dx, int dy, bool back, bool ok)
{
	switch (upp_nav(&s->upp, s->upd, ui_title_open(s), s->pwr_can, dx, dy, back, ok)) {
	case UPP_EV_MOVED:
		return NAV_MOVED;
	case UPP_EV_ACT:
		return NAV_UPDATE;
	case UPP_EV_RESTART:
		s->spw.act = POWER_RESTART;
		if (ui_title_open(s) && !(upp_ctl & UPP_CTL_NO_QUESTION)) {
			s->spw.at = POWER_ASK;
			s->spw.sel = 0;
			return NAV_MOVED;
		}
		s->spw.at = POWER_SENT;
		s->spw.sel = 1;
		return NAV_POWER;
	default:
		return NAV_NONE;
	}
}

/* The Package Installer's page, the Installation Location's opened from Storage, Storage's row for it (over the storages' rows) and its
 * focus: each where it is shown */
static inline bool pkg_at(const struct state *s, bool debug)
{
	return s->pkg && s->set && s->sec == SEC_SETTINGS && s->zone == ZONE_CONTENT && s->srows &&
	       s->scat == (debug ? s->set->dbg_cat : s->set->store_cat);
}
static inline bool pkg_on(const struct state *s) { return s->pks.open && pkg_at(s, true); }
static inline bool pkl_on(const struct state *s) { return s->pkl.open && pkg_at(s, false); }
static inline bool pkg_loc_row(const struct state *s) { return s->pkg && s->set && s->set->loc_row; }
static inline bool pkg_loc_sel(const struct state *s) { return pkg_loc_row(s) && s->sloc && pkg_at(s, false); }

static inline enum ui_nav_res nav_pkg(enum pks_ev e) { return e == PKS_EV_ACT ? NAV_PKG : e == PKS_EV_MOVED ? NAV_MOVED : NAV_NONE; }

/* Into the section's content from the bar (enterContent): Home's row or the Library's grid, when it has titles;
 * Settings' rail on its category (home.html: the focus comes down to the rail). */
static inline enum ui_nav_res nav_enter(struct state *s, unsigned nt)
{
	if (!nav_has(s, nt))
		return NAV_NONE;
	s->zone = ZONE_CONTENT;
	s->pwr_on = false;
	s->bell_on = false;
	s->bar_tab = 0;
	s->srows = false;
	s->slist = false;
	nav_wgp_close(s);
	return NAV_MOVED;
}

/* Section n becomes the current one (switchSection; the shoulders, or the bottom button on its tab): its content
 * focused when it has any, else its tab. */
static inline void nav_switch(struct state *s, unsigned nt, enum ui_sec n)
{
	s->sec = n;
	s->zone = nav_has(s, nt) ? ZONE_CONTENT : ZONE_BAR;
	s->pwr_on = false;
	s->bell_on = false;
	s->bar_tab = 0;
	s->srows = false;
	s->slist = false;
	nav_wgp_close(s);
}

/* The bar's hint (the review of 2026-12-02: the bottom button's action named while the bar has the focus, the
 * sections' own hints not drawn under it): "Open" on a tab that is not the current one (ok makes it current),
 * "Select" on the current one when it has content to enter, on the power button (its menu) and on the bell (its
 * panel); none with the power menu or the bell's panel open (their own rows) or on the title page. The shoulders' "Sections" hint waits for a shoulder prompt in C
 * (enum prompt_act has none). */
#define BAR_HINT_OPEN   "Open"
#define BAR_HINT_SELECT "Select"
static inline const char *bar_hint_verb(const struct state *s, unsigned nt)
{
	if (s->zone != ZONE_BAR || s->page || s->note || s->pwr.at != POWER_CLOSED || s->nlp)
		return NULL;
	if (s->pwr_on || s->bell_on)
		return BAR_HINT_SELECT;
	if (bar_focused(s) != (unsigned)s->sec)
		return BAR_HINT_OPEN;
	return nav_has(s, nt) ? BAR_HINT_SELECT : NULL;
}
static inline void bar_hint(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int ox, unsigned h,
                            unsigned nt, const struct state *s, const struct ui_theme *th)
{
	const char *v = bar_hint_verb(s, nt);
	if (!v)
		return;
	const struct hint hs[1] = { { PROMPT_OK, v } };
	hint_draw(L, f, g, ox, h, hs, 1, th);
}

/* The focused title's place in Storage's row r's list (0 when it is not there). */
static inline unsigned set_list_pos(const struct settings *st, unsigned r, int game)
{
	for (unsigned k = 0; r < SET_ROWS_MAX && k < st->nord[r]; k++)
		if (st->ord[r][k] == game)
			return k;
	return 0;
}

/* The game a storage's Delete question asks about, by the folder and the storage it was opened on (sdel_dir,
 * sdel_store: its identity), never by an index: slgame indexes set->game, which launcher.c rebuilds every second from
 * the folders' file systems (storage_refresh), so a drive pulled moves the indices under an open question, and a
 * library read again moves the library's (sdel_title). Its index in set->game, or -1 when that folder is no longer
 * listed on that storage. ctl: COPY_LCTL_FROM_SLGAME (the test's control: the focused index taken as is),
 * COPY_LCTL_NO_IDENTITY (the library index matched, not the folder), 0 in the launcher. */
static inline int set_del_index(const struct settings *st, const struct state *s, unsigned ctl)
{
	if (!st || !s->slist || s->srow >= SET_ROWS_MAX)
		return -1;
	if (ctl & COPY_LCTL_FROM_SLGAME)
		return s->slgame >= 0 && (unsigned)s->slgame < st->ngames ? s->slgame : -1;
	if (st->store_cat >= st->ncat || s->srow >= st->cat[st->store_cat].n || st->store_id[s->srow] != s->sdel_store)
		return -1;
	for (unsigned k = 0; k < st->nord[s->srow]; k++) {
		const unsigned i = st->ord[s->srow][k];
		const bool same = (ctl & COPY_LCTL_NO_IDENTITY) ? st->game[i].title == s->sdel_title
		                                                : !strcmp(st->game[i].dir, s->sdel_dir);
		if (same && st->game[i].store == s->sdel_store)
			return (int)i;
	}
	return -1;
}

/* The Delete question kept true to the settings and the screen (home.html clears set.sl when Settings is left):
 * launcher.c calls it after every rebuild of the settings, nav_settings before the question answers. Closed when the
 * list is not shown (another section, the bar, the rail, the list closed, another category) or when its title is no
 * longer listed on its storage (a drive pulled, the list emptied); otherwise the list's focus is re-found on that
 * title (its new index). true: still open. ctl: COPY_LCTL_NO_SYNC (the test's control: nothing done), 0. */
static inline bool set_del_sync(struct state *s, unsigned ctl)
{
	if (!s->sdel_on || (ctl & COPY_LCTL_NO_SYNC))
		return s->sdel_on;
	const bool shown = s->sec == SEC_SETTINGS && s->zone == ZONE_CONTENT && s->srows && s->slist && s->set &&
	                   s->scat == s->set->store_cat && s->spw.at == POWER_CLOSED && s->pwr.at == POWER_CLOSED;
	const int i = shown ? set_del_index(s->set, s, ctl & COPY_LCTL_NO_IDENTITY) : -1;
	if (i < 0) {
		s->sdel_on = false;
		s->sdel_sel = 0;
		return false;
	}
	s->slgame = i;
	s->sdel_title = s->set->game[i].title;  /* the same folder's library index now */
	return true;
}

/* The Delete question opened on the game i of Storage's focused row, Keep focused. */
static inline void set_del_open(struct state *s, int i)
{
	const struct set_game *gm = &s->set->game[i];
	s->slgame = i;
	s->sdel_on = true;
	s->sdel_sel = 0;
	s->sdel_title = gm->title;
	s->sdel_store = s->set->store_id[s->srow];
	snprintf(s->sdel_dir, sizeof s->sdel_dir, "%s", gm->dir);
}

/* Storage's rows changed under the focus (a drive or the SSD came or went, a row above it included): the focus and an
 * open list stay on their storage, never on whatever took its row's place; the storage gone, the list closes and the
 * focus goes to the console's row. was: that storage's id, read before the change. ctl: COPY_LCTL_NO_FOLLOW, 0. */
static inline void set_store_follow(struct state *s, unsigned was, unsigned ctl)
{
	const struct settings *st = s->set;
	if (!st || st->store_cat >= st->ncat || s->scat != st->store_cat || !s->srows || (ctl & COPY_LCTL_NO_FOLLOW))
		return;
	const unsigned n = st->cat[st->store_cat].n;
	for (unsigned r = 0; r < n && r < SET_ROWS_MAX; r++)
		if (st->store_id[r] == was) {
			s->srow = r;
			return;
		}
	s->srow = 0;
	s->slist = s->sdel_on = false;
	s->sdel_sel = 0;
}

/* The same for Move's question: its focused drive kept, or Keep when it is gone. */
static inline void set_ask_follow(struct state *s, unsigned ctl)
{
	if (s->pask != SET_ACT_MOVE || !s->pasel || !s->set || (ctl & COPY_LCTL_NO_FOLLOW))
		return;
	for (unsigned d = 1, r; (r = set_move_row(s->set, d)); d++)
		if (s->set->store_id[r] == s->pask_store) {
			s->pasel = d;
			return;
		}
	s->pasel = s->pask_store = 0;
}

/* The folder of the title a question is open on (its Options question, or Settings > Storage's Delete), NULL with none;
 * *del: it is a Delete, whose folder is to be listed (launcher/copy_nested.h). */
static inline const char *set_quest_dir(const struct state *s, const struct title *t, int nt, bool *del)
{
	*del = true;
	if (s->sec == SEC_SETTINGS && s->slist && s->sdel_on)
		return s->sdel_dir;
	if (!s->page || s->pask == SET_ACT_NONE || s->pask == SET_ACT_CANCEL || (int)ui_focused(s) >= nt)
		return NULL;
	*del = s->pask == SET_ACT_DELETE;
	return t[ui_focused(s)].dir;
}

/* The Delete question asked again on dir (launcher/copy_run.h copy_end_reask), only where the user still looks at that
 * title: its page with nothing open over it, or its storage's list with it focused. false: not asked. */
static inline bool set_reask(struct state *s, const char *dir, const struct title *t, int nt)
{
	if (s->note || s->zone != ZONE_CONTENT || s->pwr.at != POWER_CLOSED || !s->set)
		return false;
	if (s->sec == SEC_LIBRARY && s->page && !s->info && !s->pmenu && s->pask == SET_ACT_NONE && (int)ui_focused(s) < nt &&
	    !strcmp(t[ui_focused(s)].dir, dir)) {
		s->pask = SET_ACT_DELETE;
		s->pasel = 0;
		s->pact = PACT_OPT;
		return true;
	}
	const bool list = s->sec == SEC_SETTINGS && s->srows && s->slist && !s->sdel_on && s->scat == s->set->store_cat;
	if (list && s->slgame >= 0 && (unsigned)s->slgame < s->set->ngames && !strcmp(s->set->game[s->slgame].dir, dir)) {
		set_del_open(s, s->slgame);
		return true;
	}
	return false;
}

static inline bool copy_answer_of(const struct settings *s, const struct state *st, const struct title *t, int nt,
                                  struct copy_answer *a)
{
	memset(a, 0, sizeof *a);
	a->op = copy_op_of((enum set_act)st->copy_act, 0);
	a->title = st->copy_list ? st->copy_title : (int)ui_focused(st);
	const struct set_game *gm = NULL;
	unsigned row = 0;
	const char *dir = NULL;
	if (st->copy_list) {
		dir = copy_list_dir(s, st->copy_title, st->copy_store, st->copy_dir, t, nt, 0);
		for (unsigned i = 0; dir && i < s->ngames && !gm; i++)
			if (s->game[i].store == st->copy_store && !strcmp(s->game[i].dir, dir))
				gm = &s->game[i];
		while (gm && row < SET_ROWS_MAX && s->store_id[row] != gm->store)
			row++;
	} else if ((gm = set_game_of(s, a->title, &row)) && a->title < nt && t[a->title].game && !strcmp(gm->dir, t[a->title].dir))
		dir = t[a->title].dir;
	if (!dir || !gm || row >= SET_ROWS_MAX || !set_ask_target(s, (enum set_act)st->copy_act, st->copy_row, a->target, sizeof a->target))
		return false;
	a->dir = dir;
	a->name = gm->name;
	a->id = gm->title >= 0 ? t[gm->title].id : "";
	a->store = gm->store;
	a->size = gm->state == SET_SIZE_DONE ? gm->size : 0;
	snprintf(a->from, sizeof a->from, "%s", set_store_word(s, row));
	return true;
}

/* Settings (home.html setMove, setConfirm, setBack, without what a read-only screen has no use for: no list, no
 * slider, no test): on the rail up / down change the category (its first row shown), right or ok go to its rows,
 * up from the first category and back go to the bar; on the rows up / down move, left and back go to the rail, up
 * from the first row goes to the bar, ok does nothing (every row is a fact) but on a storage, where it opens the
 * storage's titles: up / down move in them, left and back return to the storages. */
static inline enum ui_nav_res nav_settings(struct state *s, int dx, int dy, bool back, bool ok)
{
	const struct settings *st = s->set;
	if (!st || !st->ncat)
		return NAV_NONE;
	if (s->scat >= st->ncat)
		s->scat = 0;
	const unsigned nr = st->cat[s->scat].n;
	const bool power = s->scat == st->power_cat;
	if (s->spw.at != POWER_CLOSED) {
		/* Power's question (launcher/power.h's rules, the rows standing for its menu): up / down between the safe
		 * answer and the action; back and the safe answer return to the rows, on the one asked about; the action
		 * is NAV_POWER, and then nothing answers */
		const enum power_ev e = power_nav(&s->spw, s->pwr_can, dy, back, ok);
		if (s->spw.at == POWER_MENU || s->spw.at == POWER_CLOSED) {
			if (power)      /* asked from the WGP map's Restart now: back to the map as it was */
				s->srow = s->spw.act < nr ? s->spw.act : 0;
			s->spw.at = POWER_CLOSED;
		}
		return e == POWER_EV_ACT ? NAV_POWER : e == POWER_EV_MOVED ? NAV_MOVED : NAV_NONE;
	}
	if (!s->srows) {
		if (back || (dy < 0 && s->scat == 0)) {
			s->zone = ZONE_BAR;
			return NAV_MOVED;
		}
		if (ok || dx > 0) {
			if (!nr || (power && !s->pwr_can))      /* Power's rows where nothing can be signalled: off, no focus */
				return NAV_NONE;
			s->srows = true;
			s->srow = 0;
			s->sloc = true;         /* Storage's first row, where it has it (pkg_loc_row) */
			return NAV_MOVED;
		}
		const int n = (int)s->scat + (dy < 0 ? -1 : dy > 0 ? 1 : 0);
		if (!dy || n >= (int)st->ncat)
			return NAV_NONE;
		s->scat = (unsigned)n;
		s->srow = 0;
		return NAV_MOVED;
	}
	if (s->scat == st->adv_cat && s->wgp && s->wgp->open) {
		/* Advanced's WGP map in the rows' place (launcher/wgp_screen.h wgs_nav: home.html wgMove, wgConfirm, wgBack):
		 * Restart now opens Settings > Power's question on Restart (the safe answer focused), over the map */
		const enum wgs_res r = wgs_nav(s->wgp, s->pwr_can, dx, dy, back, ok);
		if (r == WGS_RESTART_ASK) {
			s->spw.at = POWER_ASK;
			s->spw.act = POWER_RESTART;
			s->spw.sel = 0;
		}
		if (r != WGS_NONE)
			s->wgp_gen++;
		return r == WGS_NONE ? NAV_NONE : NAV_MOVED;
	}
	if (pkg_on(s))                                              /* the Package Installer */
		return nav_pkg(pks_nav(&s->pks, s->pkg, s->pkg_now, dx, dy, back, ok, s->pkg_opt));
	if (pkl_on(s))                                              /* the Installation Location, from Storage */
		return nav_pkg(pkl_nav(&s->pkl, s->pkg->loc, s->pkg_now, dx, dy, back, ok));
	if (s->scat == st->dbg_cat && s->pkg_game) {                /* Game's page: one row, the installer's */
		if (back || dx < 0) {
			s->pkg_game = false;
			return NAV_MOVED;
		}
		if (!ok || !s->pkg)
			return NAV_NONE;
		pks_open(&s->pks, s->pkg);
		return NAV_MOVED;
	}
	if (pkg_loc_sel(s) && (ok || (dy && !back && !dx))) {       /* Storage's row over the storages'; left and back as on them */
		char v[32];
		struct pks_panel p;
		if (ok) {
			if (!pkl_storage(s->pkg->loc, v, sizeof v, &p))
				return NAV_NONE;
			pkl_open(&s->pkl, s->pkg->loc);
			return NAV_MOVED;
		}
		if (dy > 0)
			s->sloc = false;        /* the console's row */
		else {
			s->zone = ZONE_BAR;
			s->srows = false;
		}
		return NAV_MOVED;
	}
	if (upp_on(s))                                              /* System Software's page */
		return nav_upp(s, dx, dy, back, ok);
	if (s->scat == st->sys_cat && s->about.at != ABOUT_ROWS)    /* System's lists or a licence's text */
		return nav_about(s, dx, dy, 0, back, ok);
	if (s->slist && s->sdel_on) {   /* the Delete question (setMove / setConfirm with set.sl.del): up and down between
		                         * Keep and Delete; back and Keep close it (the list as it was); Delete is NAV_COPY,
		                         * for the title the question names (set_del_sync: closed if it is no longer listed) */
		if (!set_del_sync(s, 0))
			return NAV_MOVED;
		if (back || ok) {
			const bool del = ok && !back && s->sdel_sel == 1 && set_nest_ready(st, &st->game[s->slgame]);
			s->sdel_on = false;
			s->sdel_sel = 0;
			if (del) {
				s->copy_list = true;
				s->copy_act = SET_ACT_DELETE;
				s->copy_row = 1;        /* set_ask_target: Delete's answer, no target */
				s->copy_title = s->sdel_title;
				s->copy_store = s->sdel_store;
				snprintf(s->copy_dir, sizeof s->copy_dir, "%s", s->sdel_dir);
				return NAV_COPY;
			}
			return NAV_MOVED;
		}
		/* Delete is off until the title's folder is listed (set_nest_ready) */
		const unsigned n = dy < 0 ? 0 : dy > 0 && set_nest_ready(st, &st->game[s->slgame]) ? 1 : s->sdel_sel;
		if (n == s->sdel_sel)
			return NAV_NONE;
		s->sdel_sel = n;
		return NAV_MOVED;
	}
	if (s->slist) {                 /* a storage's titles (setMove / setBack with set.sl): up and down, left and back
		                         * return to the storages; ok on a title with an action asks Delete (Keep focused) */
		if (back || dx < 0 || s->srow >= nr || s->srow >= SET_ROWS_MAX) {
			s->slist = false;
			return NAV_MOVED;
		}
		if (ok) {
			if (set_list_cancel(st, s->srow, s->slgame))
				return NAV_COPY_CANCEL; /* not started: nothing to lose, no question (as on its page) */
			if (!set_list_can(st, s->srow, s->slgame))
				return NAV_NONE;        /* NTFS, the title ariel_copy works on, an empty list: no action */
			set_del_open(s, s->slgame);
			return NAV_MOVED;
		}
		const unsigned n = st->nord[s->srow], pos = set_list_pos(st, s->srow, s->slgame);
		const int to = (int)pos + (dy < 0 ? -1 : dy > 0 ? 1 : 0);
		if (!dy || !n || to < 0 || to >= (int)n)
			return NAV_NONE;
		s->slgame = st->ord[s->srow][to];
		return NAV_MOVED;
	}
	if (ok && power && s->srow < nr && s->srow < POWER_NACTS) {
		/* setConfirm on Restart or Power off: the row is the power menu's item, ok on it asks (the safe answer
		 * focused); where the system cannot be signalled, nothing */
		s->spw.at = POWER_MENU;
		s->spw.sel = s->srow;
		const enum power_ev e = power_nav(&s->spw, s->pwr_can, 0, false, true);
		if (s->spw.at == POWER_MENU)
			s->spw.at = POWER_CLOSED;
		return e == POWER_EV_ACT ? NAV_POWER : e == POWER_EV_MOVED ? NAV_MOVED : NAV_NONE;
	}
	if (s->scat == st->adv_cat && s->srow < nr && (s->gcr.list || s->gcr.adj || s->srow == st->gclk_row ||
	                                              s->srow == st->glim_row)) {
		/* Advanced's GPU clock (a choice: its list under the row) and temperature limit (a slider), launcher/gclk_row.h:
		 * a pick is NAV_GCLK, written by the launcher (gcr.save), never here */
		bool moved;
		s->gcr.save = GCR_SAVE_NONE;
		if (gcr_nav(&s->gcr, &st->gcr, s->srow == st->gclk_row, s->srow == st->glim_row, dx, dy, back, ok, &moved))
			return s->gcr.save != GCR_SAVE_NONE ? NAV_GCLK : moved ? NAV_MOVED : NAV_NONE;
	}
	if (s->scat == st->perf_cat && s->srow < nr &&
	    (s->hudo.adj || s->srow == st->hudo_row || s->srow == st->huds_row || s->srow == st->hudp_row)) {
		/* Performance's HUD opacity, size and position (launcher/hud_opacity.h): a pick is NAV_HUD_OPACITY,
		 * NAV_HUD_SIZE or NAV_HUD_POSITION, written by the launcher (hudo.save), never here */
		const unsigned kind = s->hudo.adj ? s->hudo.kind : s->srow == st->huds_row ? HUDSET_SIZE
		                    : s->srow == st->hudp_row ? HUDSET_POSITION : HUDSET_OPACITY;
		const unsigned saved = kind == HUDSET_SIZE ? st->huds : kind == HUDSET_POSITION ? st->hudp : st->hudo;
		bool moved;
		s->hudo.save = false;
		if (hudo_nav(&s->hudo, kind, saved, true, dx, back, ok, &moved))
			return !s->hudo.save ? (moved ? NAV_MOVED : NAV_NONE)
			     : s->hudo.kind == HUDSET_SIZE ? NAV_HUD_SIZE : s->hudo.kind == HUDSET_POSITION ? NAV_HUD_POSITION
			     : NAV_HUD_OPACITY;
	}
	if (s->scat == st->notif_cat && s->srow < nr && (s->nset.adj || s->srow < NSET_N)) {
		/* Notifications' rows (launcher/notif_set.h): row k is the setting k; a two-valued row flips on confirm,
		 * Display Time a slider (nset_nav); a pick is NAV_NOTIF_SET, written by the launcher (nset.save), never here */
		const unsigned kind = s->nset.adj ? s->nset.kind : (s->nset.ctl & NSET_UI_CTL_ROW_BLIND) ? 0u : s->srow;
		bool moved;
		s->nset.save = false;
		if (nset_nav(&s->nset, kind, st->nset[kind < NSET_N ? kind : 0], dx, back, ok, &moved))
			return s->nset.save ? NAV_NOTIF_SET : moved ? NAV_MOVED : NAV_NONE;
	}
	if (ok && s->scat == st->adv_cat && s->srow == st->wgp_row && s->wgp) {   /* setConfirm on the WGP map: it opens */
		wgs_open(s->wgp);
		s->wgp_gen++;
		return NAV_MOVED;
	}
	if (ok && s->scat == st->sys_cat && s->srow == st->sw_row && s->upd) {      /* System Software: its page */
		upp_open(&s->upp);
		return NAV_MOVED;
	}
	if (ok && s->scat == st->sys_cat && s->srow == st->oss_row && st->about && st->about->nproj) {
		/* setConfirm on "Open-source software": the projects' list in the rows' place, its first one focused */
		s->about.at = ABOUT_LIST;
		s->about.list = ABOUT_OSS;
		s->about.sel = 0;
		s->about.top = 0;
		return NAV_MOVED;
	}
	if (ok && s->scat == st->sys_cat && s->srow == st->by_row && about_list_n(st->about, ABOUT_PEOPLE)) {
		/* setConfirm on "Contributors": their list in the rows' place, the first (the creator) focused */
		s->about.at = ABOUT_LIST;
		s->about.list = (about_ctl & ABOUT_CTL_PEOPLE_AS_OSS) ? ABOUT_OSS : ABOUT_PEOPLE;
		s->about.sel = 0;
		s->about.top = 0;
		return NAV_MOVED;
	}
	if (ok && s->scat == st->dbg_cat && s->srow == st->dbg_game_row) {
		s->pkg_game = true;
		return NAV_MOVED;
	}
	if (ok && s->scat == st->store_cat && s->srow < nr) {       /* setConfirm on a storage: its titles */
		s->slist = true;
		s->sdel_on = false;
		s->slgame = s->srow < SET_ROWS_MAX && st->nord[s->srow] ? st->ord[s->srow][0] : -1;
		return NAV_MOVED;
	}
	if (back || dx < 0) {
		s->srows = false;
		return NAV_MOVED;
	}
	if (dy < 0 && s->srow == 0) {
		if (pkg_loc_row(s) && s->scat == st->store_cat) {
			s->sloc = true;
			return NAV_MOVED;
		}
		s->zone = ZONE_BAR;
		s->srows = false;
		return NAV_MOVED;
	}
	const int n = (int)s->srow + (dy < 0 ? -1 : dy > 0 ? 1 : 0);
	if (ok || !dy || n >= (int)nr)
		return NAV_NONE;
	s->srow = (unsigned)n;
	return NAV_MOVED;
}

static inline unsigned ui_focused(const struct state *s);

/* Options' items at most: the storage actions, then the frame-rate cap and the title's Patches */
#define PAGE_OPTS       (SET_OPTS + 2)
#define PAGE_CAP_NONE   0xffu   /* state.rate_cap: the title has no setting (a titles.conf entry, no title id) */

/* Title ti's stored frame-rate cap (0..2), or PAGE_CAP_NONE. */
static inline unsigned page_cap(const struct state *s, unsigned ti)
{
	return s->rate_cap && ti < s->rate_n && s->rate_cap[ti] < RCAP_N ? s->rate_cap[ti] : PAGE_CAP_NONE;
}

/* The controls of ui_layout_test 34b's Options checks (POPT_CTL_*; 0 in the launcher): the foot's note drawn whatever
 * is focused, and the rule before the cap with no storage action above it; 35b's: the page under the menu's box not
 * cut, its rise left to the GPU under the menu (the cut then takes the moving quads whole), and the page's scrim cut
 * with it. */
enum { POPT_CTL_FOOT_ALWAYS = 1u << 0, POPT_CTL_RULE_ALWAYS = 1u << 1, POPT_CTL_NO_CUT = 1u << 2,
       POPT_CTL_RISE_MOVES = 1u << 3, POPT_CTL_CUT_SCRIM = 1u << 4 };
static unsigned popt_ctl;

/* Options' items of the focused title (home.html optList): its storage actions (set_opts), then its own settings
 * after a 1 px rule (none above them with no storage action): the frame-rate cap, its value in the mode's words
 * ("Off", "30 fps"). Their count, into o (0: no Options). */
static inline unsigned page_opts(const struct state *s, unsigned nt, struct set_opt o[PAGE_OPTS])
{
	const unsigned ti = ui_focused(s);
	memset(o, 0, sizeof o[0] * PAGE_OPTS);
	if (!nt || ti >= nt)
		return 0;
	unsigned no = set_opts(s->set, (int)ti, o);
	const unsigned cap = page_cap(s, ti);
	if (cap != PAGE_CAP_NONE) {
		struct set_opt *c = &o[no];
		c->k = SET_ACT_RATE_CAP;
		c->label = RCAP_LABEL;
		rcap_text(cap, s->rate_hz, c->value, sizeof c->value);
		c->sep = no > 0 || (popt_ctl & POPT_CTL_RULE_ALWAYS);
		no++;
	}
	if (s->pt && s->pt->n && s->pt_title == ti) {   /* opens its own screen: a chevron, no value */
		struct set_opt *c = &o[no];
		c->k = SET_ACT_PATCHES;
		c->label = PATCH_LABEL;
		c->sep = no > 0 && cap == PAGE_CAP_NONE;
		no++;
	}
	return no;
}

/* The focused title is one that cannot start. */
static inline bool page_cannot(const struct state *s, unsigned nt)
{
	const unsigned ti = ui_focused(s);
	return s->lib && ti < nt && title_cannot_run(&s->lib[ti]);
}

/* The page's actions left to right for the focused title (Options for a game with storage actions or a setting; Play is
 * drawn and takes no focus for one that cannot start): their count, into a. */
static inline unsigned page_acts(const struct state *s, unsigned nt, unsigned a[PACT_N])
{
	struct set_opt o[PAGE_OPTS];
	unsigned n = 0;
	if (!page_cannot(s, nt) || tcr_ctl & TCR_CTL_FOCUS)
		a[n++] = PACT_PLAY;
	if (page_opts(s, nt, o))
		a[n++] = PACT_OPT;
	a[n++] = PACT_INFO;
	return n;
}
/* The one that has the focus: state.pact, else the first that can (the page opens on PACT_PLAY). */
static inline unsigned page_focus(const struct state *s, unsigned nt)
{
	unsigned a[PACT_N];
	const unsigned n = page_acts(s, nt, a);
	for (unsigned k = 0; k < n; k++)
		if (a[k] == s->pact)
			return s->pact;
	return a[0];
}

/* Options' menu and its question (home.html pageMove, pageConfirm, pageBack): up and down move, skipping what
 * cannot run; ok on a storage action asks its question (Keep focused); ok on the frame-rate cap gives NAV_RATE_CAP
 * with the next value in rate_pick (the last wraps to Off; home.html optList's go), the menu open, the owner storing
 * it; in the question ok and back close it, ok on an answer (not Keep, not off) giving NAV_COPY (the copying title's
 * Cancel question: NAV_COPY_CANCEL; sdk/PROPOSAL-title-copy.md, launcher/copy_run.h); back closes the menu. */
static inline enum ui_nav_res nav_options(struct state *s, unsigned nt, int dy, bool back, bool ok)
{
	const int ti = (int)ui_focused(s);
	struct set_opt o[PAGE_OPTS];
	const unsigned no = page_opts(s, nt, o);
	if (s->pask != SET_ACT_NONE) {
		static struct set_ask a;
		const bool made = set_ask_make(s->set, ti, (enum set_act)s->pask, &a);
		if (back || ok || !made) {
			const unsigned k = s->pask, row = s->pasel;
			s->pask = SET_ACT_NONE;
			s->pasel = 0;
			if (ok && !back && made && row > 0 && row < a.n && !a.row[row].off) {
				if (k == SET_ACT_CANCEL)
					return NAV_COPY_CANCEL;
				s->copy_act = k;
				s->copy_row = row;
				s->copy_list = false;   /* the focused title's (launcher.c copy_begin) */
				return NAV_COPY;
			}
			return NAV_MOVED;
		}
		bool off[SET_ASK_ROWS];
		for (unsigned k = 0; k < a.n; k++)
			off[k] = a.row[k].off;
		const unsigned n = dy ? set_next_on(off, a.n, s->pasel < a.n ? s->pasel : 0, dy) : s->pasel;
		if (n == s->pasel)
			return NAV_NONE;
		s->pasel = n;
		const unsigned r = s->pask == SET_ACT_MOVE ? set_move_row(s->set, n) : 0;
		s->pask_store = r ? s->set->store_id[r] : 0;
		return NAV_MOVED;
	}
	if (back || !no) {
		s->pmenu = false;
		return NAV_MOVED;
	}
	if (ok) {
		if (s->pmsel >= no || o[s->pmsel].off)
			return NAV_NONE;
		if (o[s->pmsel].k == SET_ACT_RATE_CAP) {
			s->rate_pick = rcap_next(page_cap(s, (unsigned)ti));
			return NAV_RATE_CAP;
		}
		if (o[s->pmsel].k == SET_ACT_PATCHES) {
			patches_open(s->pt);
			s->pt_gen = s->pt->gen;
			s->ptop = true;
			return NAV_MOVED;
		}
		s->pmenu = false;
		s->pask = o[s->pmsel].k;
		s->pasel = 0;
		return NAV_MOVED;
	}
	bool off[PAGE_OPTS];
	for (unsigned k = 0; k < no; k++)
		off[k] = o[k].off;
	const unsigned n = dy ? set_next_on(off, no, s->pmsel < no ? s->pmsel : 0, dy) : s->pmsel;
	if (n == s->pmsel)
		return NAV_NONE;
	s->pmsel = n;
	return NAV_MOVED;
}

/* One input on the state: a direction (dx, dy), a shoulder (sh -1 L1, +1 R1; switchSection), back (the east button) or
 * ok (the south one), one at a time in that order. Ok on Home's row plays the title (NAV_PLAY: the caller runs the
 * focused one, Home's sel or the Library's lsel; home.html confirm(): Home plays, the Library opens the page; the
 * PS5's Home starts the game from its tile, recalled, no source read). Ok on a Library cover opens its title page
 * (openPage, Play focused); on the page left / right move between Play and Information (pageMove), ok runs the
 * focused one (Play: NAV_PLAY; Information: the sheet opens), back closes the page (closePage: the grid as it was,
 * the same cover focused); with the sheet open, ok and back close it and nothing else moves (pageConfirm,
 * pageBack). Settings, the third tab (step (f)), moves as nav_settings says. With no toolbar yet (a later step) the grid's top row and back go up to the bar, where the prototype's go
 * to the toolbar. Home's row wraps at its ends, as the launcher's always has (the prototype's stops). */
static inline enum ui_nav_res ui_nav(struct state *s, unsigned nt, int dx, int dy, int sh, bool back, bool ok)
{
	if (s->zone != ZONE_BAR) {
		s->pwr_on = false;
		s->bell_on = false;
		s->bar_tab = 0;
	}
	if (s->pt_lost)
		return NAV_NONE;
	if (s->nlp)                             /* the bell's panel takes every input (left, right and the shoulders: none) */
		return nav_panel(s, dx, dy, sh, back, ok);
	if (s->pwr.at != POWER_CLOSED) {        /* the power menu takes every input (left, right and the shoulders: none) */
		if (sh || (dx && !dy && !back && !ok))
			return NAV_NONE;
		const enum power_ev e = power_nav(&s->pwr, s->pwr_can, dy, back, ok);
		return e == POWER_EV_ACT ? NAV_POWER : e == POWER_EV_MOVED ? NAV_MOVED : NAV_NONE;
	}
	if (s->sec == SEC_SETTINGS && s->zone == ZONE_CONTENT && s->srows && (s->gcr.list || s->gcr.adj || s->hudo.adj ||
	                                                                       s->nset.adj)) {
		/* Settings > Advanced's clock list or limit adjustment (launcher/gclk_row.h): no section changes under it */
		if (sh)
			return NAV_NONE;
		return nav_settings(s, dx, dy, back, ok);
	}
	if (s->spw.at != POWER_CLOSED ||       /* Settings > Power's question, the same: no section changes under it */
	    (upp_on(s) && s->upp.ask) ||        /* nor the update's */
	    (pkg_on(s) && (s->pks.ask || s->pks.menu)) ||       /* nor the Package Installer's, nor its options */
	    (s->sec == SEC_SETTINGS && s->zone == ZONE_CONTENT && s->srows && s->slist && s->sdel_on)) {  /* nor Delete's */
		if (sh || (dx && !dy && !back && !ok))
			return NAV_NONE;
		return nav_settings(s, 0, dy, back, ok);
	}
	if (s->page) {                  /* up, down and the shoulders do nothing */
		if (s->info) {
			if (!back && !ok)
				return NAV_NONE;
			s->info = false;
			return NAV_MOVED;
		}
		if (s->ptop && page_copying(s))         /* the progress takes the page */
			s->ptop = false;
		if (s->ptop && s->pt) { /* the title's Patches take every input; left, back in Options on their item */
			const enum patches_ev e = patches_nav(s->pt, dx, dy, back, ok);
			s->pt_gen = s->pt->gen;
			if (e == PTN_LEAVE)
				s->ptop = false;
			return e == PTN_NONE ? NAV_NONE : NAV_MOVED;
		}
		if (s->pmenu || s->pask != SET_ACT_NONE) {
			if (sh || (dx && !dy && !back && !ok))
				return NAV_NONE;
			return nav_options(s, nt, dy, back, ok);
		}
		if (page_copying(s)) {  /* the progress, one row: Cancel copy (home.html pageMove, pageConfirm) */
			if (back) {
				s->page = false;
				s->pact = PACT_PLAY;
				return NAV_MOVED;
			}
			if (!ok || s->copy->no_cancel)
				return NAV_NONE;
			if (s->copy->waiting)
				return NAV_COPY_CANCEL; /* not started: nothing to lose, no question */
			s->pask = SET_ACT_CANCEL;       /* asks first, Keep copying focused */
			s->pasel = 0;
			return NAV_MOVED;
		}
		if (back) {
			s->page = false;
			s->pact = PACT_PLAY;
			return NAV_MOVED;
		}
		unsigned acts[PACT_N];
		const unsigned na = page_acts(s, nt, acts);
		const unsigned fa = page_focus(s, nt);
		unsigned at = 0;
		for (unsigned k = 0; k < na; k++)
			if (acts[k] == fa)
				at = k;
		if (ok) {
			if (!nt)
				return NAV_NONE;
			if (acts[at] == PACT_PLAY)
				return NAV_PLAY;
			if (acts[at] == PACT_OPT) {
				/* the menu, its first item that can run focused (home.html firstOn) */
				struct set_opt o[PAGE_OPTS];
				const unsigned no = page_opts(s, nt, o);
				s->pmenu = true;
				s->pmsel = 0;
				while (s->pmsel + 1 < no && o[s->pmsel].off)
					s->pmsel++;
				return NAV_MOVED;
			}
			s->info = true;
			return NAV_MOVED;
		}
		if (sh || !dx)
			return NAV_NONE;
		const int n = (int)at + (dx < 0 ? -1 : 1);
		if (n < 0 || n >= (int)na)
			return NAV_NONE;
		s->pact = acts[n];
		return NAV_MOVED;
	}
	if (sh && s->sec == SEC_SETTINGS && s->zone == ZONE_CONTENT && s->srows && s->set && s->scat == s->set->sys_cat &&
	    s->about.at == ABOUT_TEXT)  /* a licence's text: the shoulders page it, no section changes under it */
		return nav_about(s, 0, 0, sh, false, false);
	if (sh) {
		const int n = (int)s->sec + (sh < 0 ? -1 : 1);
		if (n < 0 || n >= SEC_N)
			return NAV_NONE;
		nav_switch(s, nt, (enum ui_sec)n);
		return NAV_MOVED;
	}
	if (s->sec == SEC_SETTINGS && s->zone == ZONE_CONTENT)
		return nav_settings(s, dx, dy, back, ok);
	if (back) {
		if (s->zone == ZONE_BAR) {      /* into the current section's content; with none, the focus back on its tab */
			if (nav_enter(s, nt) == NAV_MOVED)
				return NAV_MOVED;
			const bool moved = s->pwr_on || s->bell_on || s->bar_tab;
			s->pwr_on = false;
			s->bell_on = false;
			s->bar_tab = 0;
			return moved ? NAV_MOVED : NAV_NONE;
		}
		if (s->sec == SEC_LIBRARY) {
			s->zone = ZONE_BAR;
			return NAV_MOVED;
		}
		return NAV_NONE;
	}
	if (ok) {
		if (s->zone == ZONE_BAR && s->pwr_on) {         /* Select on the power button: its menu */
			power_open(&s->pwr);
			return NAV_MOVED;
		}
		if (s->zone == ZONE_BAR && s->bell_on && s->nstore) {   /* Select on the bell: its panel */
			nav_panel_open(s);
			return NAV_MOVED;
		}
		if (s->zone == ZONE_BAR) {      /* the focused tab: the current one's content, or that section */
			const unsigned foc = bar_focused(s);
			if (foc == (unsigned)s->sec)
				return nav_enter(s, nt);
			nav_switch(s, nt, (enum ui_sec)foc);
			return NAV_MOVED;
		}
		if (!nt)
			return NAV_NONE;
		if (s->sec == SEC_HOME)
			return NAV_PLAY;
		s->page = true;
		s->pact = PACT_PLAY;
		s->info = s->pmenu = false;
		s->pask = SET_ACT_NONE;
		return NAV_MOVED;
	}
	/* The bar (DESIGN.md "Navigation", the author, 2026-12-02): left / right move the focus over the tabs and never
	 * switch the section (the bottom button does, the shoulders at once); past the last tab, and up from any tab, the
	 * power button (a fresh press, never a held direction's repeat); from it, left lands on the last tab, down on
	 * the tab it came from; down from a tab acts as ok on it (that section, its content). With a notification store the
	 * bell sits between the last tab and the power button (step 5, Ariel's order: the screen's left to right): past
	 * the last tab the bell, right from it the power button, left from the power button the bell, left from the bell
	 * the last tab; up from a tab is still the power button; down from the bell the tab it came from. */
	if (s->zone == ZONE_BAR) {
		if (s->bell_on) {
			if (!s->nstore) {
				s->bell_on = false;
				return NAV_MOVED;
			}
			if (dx < 0) {
				s->bell_on = false;
				s->bar_tab = SEC_N;     /* the last tab, Settings: the bell's neighbour */
				return NAV_MOVED;
			}
			if (dx > 0) {
				if (s->nav_repeat)
					return NAV_NONE;        /* a fresh press only */
				s->bell_on = false;
				s->pwr_on = true;
				return NAV_MOVED;
			}
			if (dy > 0) {
				s->bell_on = false;
				return NAV_MOVED;
			}
			return NAV_NONE;
		}
		if (s->pwr_on) {
			if (dx < 0) {
				s->pwr_on = false;
				if (s->nstore && !(s->nl.ctl & NL_CTL_NO_BELL))
					s->bell_on = true;      /* the bell: the button's neighbour */
				else
					s->bar_tab = SEC_N;     /* the last tab, Settings: the button's neighbour */
				return NAV_MOVED;
			}
			if (dy > 0 && !dx) {
				s->pwr_on = false;
				return NAV_MOVED;
			}
			return NAV_NONE;
		}
		if (dx) {
			const int n = (int)bar_focused(s) + (dx < 0 ? -1 : 1);
			if (n == SEC_N) {       /* past the last tab: the bell (with a store), else the power button */
				if (s->nav_repeat)
					return NAV_NONE;        /* a fresh press only */
				if (s->nstore && !(s->nl.ctl & NL_CTL_NO_BELL))
					s->bell_on = true;
				else
					s->pwr_on = true;
				s->bar_tab = SEC_N;
				return NAV_MOVED;
			}
			if (n < 0)
				return NAV_NONE;
			s->bar_tab = (unsigned)n + 1;
			return NAV_MOVED;
		}
		if (dy < 0) {                   /* up from the tabs: the power button, the tab kept for down (a fresh press) */
			if (s->nav_repeat)
				return NAV_NONE;
			s->pwr_on = true;
			return NAV_MOVED;
		}
		if (dy > 0) {                   /* down: into the focused tab's section, as ok (the review of 2026-12-02) */
			const unsigned foc = bar_focused(s);
			if (foc == (unsigned)s->sec)
				return nav_enter(s, nt);
			nav_switch(s, nt, (enum ui_sec)foc);
			return NAV_MOVED;
		}
		return NAV_NONE;
	}
	if (!nt)
		return NAV_NONE;
	if (s->sec == SEC_HOME) {
		if (dy < 0) {
			s->zone = ZONE_BAR;
			return NAV_MOVED;
		}
		if (!dx)
			return NAV_NONE;
		s->sel = (s->sel + nt + (dx < 0 ? nt - 1 : 1)) % nt;
		return NAV_MOVED;
	}
	/* the Library (libMove): left / right within the row, up / down a row; down into a shorter last row lands on its
	 * last title */
	if (dy < 0 && s->lsel < GRID_COLS) {
		s->zone = ZONE_BAR;
		return NAV_MOVED;
	}
	int n = (int)s->lsel;
	if (dx) {
		const int c = (int)(s->lsel % GRID_COLS) + (dx < 0 ? -1 : 1);
		if (c < 0 || c >= GRID_COLS)
			return NAV_NONE;
		n += dx < 0 ? -1 : 1;
	} else if (dy) {
		n += (dy < 0 ? -1 : 1) * GRID_COLS;
		if (dy > 0 && n >= (int)nt) {
			if (s->lsel / GRID_COLS == (nt - 1) / GRID_COLS)
				return NAV_NONE;
			n = (int)nt - 1;
		}
	}
	n = n < 0 ? 0 : n > (int)nt - 1 ? (int)nt - 1 : n;
	if (n == (int)s->lsel)
		return NAV_NONE;
	s->lsel = (unsigned)n;
	return NAV_MOVED;
}

/* The title at the Home row's position pos (struct state hord; the last played first). */
static inline unsigned home_title(const struct state *s, unsigned pos)
{
	return s->hord ? s->hord[pos] : pos;
}

/* The focused title of the section shown (the backdrop's, the one ok runs): Home's through its order. */
static inline unsigned ui_focused(const struct state *s)
{
	return s->sec == SEC_LIBRARY ? s->lsel : home_title(s, s->sel);
}

/* The titles the backdrop's cache keeps ready (launcher/backdrop.h): the focused one first, then each title one input
 * away, found by ui_nav itself on a copy of the state, in this order: right, left, down, up, R1, L1 (back and ok move
 * no focus). Each title once; at most max. Returns how many went into out. */
static inline unsigned ui_neighbours(const struct state *s, unsigned nt, unsigned *out, unsigned max)
{
	static const int in[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
	unsigned n = 0;
	if (!nt || !max)
		return 0;
	out[n++] = ui_focused(s);
	for (unsigned k = 0; k < 6 && n < max; k++) {
		struct state c = *s;
		/* the copy without the WGP map: s->wgp points at the launcher's one view (launcher.c g_wgp), which
		 * ui_nav changes in place (wgs_nav moves its focus or closes it, nav_switch closes it), so the probes moved
		 * and closed the real map in the frame it opened (the board, 2026-12-16; its log of 2026-12-17: wgs_close
		 * within the probes after the open). The map moves no title's focus: without it the answer is the same */
		if (!(s->wgp && (s->wgp->ctl & WGS_CTL_NEIGH_SHARED)))
			c.wgp = NULL;
		/* nor the title's Patches, for the same reason: s->pt points at the page's one screen, so the probes stepped the
		 * real choice right and left in every frame. At the last value the step right does nothing, so it never
		 * stayed there (the board, 2026-12-28); the last row of a category lost the focus the same way, and focused
		 * categories were left for the rows. A patch moves no title's focus either */
		if (!(s->pt && (s->pt->ctl & PTC_NEIGH)))
			c.pt = NULL;
		if (ui_nav(&c, nt, in[k][0], in[k][1], in[k][2], false, false) != NAV_MOVED)
			continue;
		const unsigned f = ui_focused(&c);
		bool dup = false;
		for (unsigned j = 0; j < n; j++)
			dup |= out[j] == f;
		if (!dup && f < nt)
			out[n++] = f;
	}
	return n;
}

/* ---- the title page (DESIGN.md "Layout", Title page; home.html #v-title, layoutPage(); step (e1)) ---- */

#define PAGE_CRUMB_X     360     /* .crumb: left 360px (the tabs' place), top 56px, Body (t32), dim */
#define PAGE_CRUMB_Y     56
#define PAGE_CRUMB_GAP   8       /* .crumb: gap 8px after the 24 px arrow; align-items center on the 40 px line */
#define PAGE_LOGO_X      96      /* .tp-logo: left 96px, top 300px, 600 x 200, its content at the box's foot */
#define PAGE_LOGO_Y      300
#define PAGE_LOGO_W      600
#define PAGE_LOGO_H      200
#define PAGE_LOGO_GAP    28      /* the icon to the name: cluster (the author's icon0 and name, 2026-11-17) */
#define PAGE_NAME_LINES  3       /* the name's Headline lines in the box: 3 x 56 = 168, inside its 200 */
#define PAGE_FACTS_Y     548     /* .tp-facts: top 548px, 1400 wide, Label (t28), ink */
#define PAGE_FACTS_W     1400
#define PAGE_WHY_GAP     24             /* why a title does not start, to its facts (spacing.gutter) */
#define PAGE_ACTS_Y      640     /* .tp-acts: top 640px, left 96px */
#define PAGE_PLAY_BORDER 1       /* .tp-play: border 1px (transparent when focused), padding 0 80px 0 64px, gap 16px */
#define PAGE_PLAY_PAD_L  64
#define PAGE_PLAY_PAD_R  80
#define PAGE_PLAY_GAP    16
#define PAGE_RING_OUT    10      /* layoutPage(): the ring at the pill's x - 10, y - 10, its w + 20 and h + 20 */
#define PAGE_PLAY        "Play"  /* .tp-play's text, Title (t32, 600) */
#define PAGE_CRUMB       "Library"      /* the page opens from the Library only (home.html: the crumb's text) */
#define PAGE_ACTS_GAP    28      /* .tp-acts: gap 28px (cluster) */
#define PAGE_B_MIN       96      /* .tp-b: a column, min-width 96px, align-items center, gap 10px; the label t28 */
#define PAGE_B_GAP       10
#define PAGE_INFO        "Information"  /* the round button's label (home.html #tp-acts data-a 3) */
#define PAGE_SELECT      "Select"       /* the ok hint on a round button (home.html ACT_HINT) */
#define PAGE_OPTIONS     "Options"      /* the round button's label (home.html #tp-acts data-a 2) */
#define PAGE_CHOOSE      "Choose"       /* the ok hint with Options' menu open (home.html layoutPage) */
#define PAGE_OPEN        "Open"         /* the same on an item that opens a screen (Patches) */
#define PATCH_CRUMB_W    1180           /* the title's name in Patches' crumb, at most */
/* Options' menu (.tp-menu: left the Options column's - 8, bottom 452px, width 600px with its padding 8px and border
 * 1px, radius 22px; .it: padding 8px 20px, radius 14px, the value right-aligned, Label) and the question in the
 * action row's place (.tp-store: left 96px, top 548px, width 740px, a column with gap 8px; .sq: padding 0 28px,
 * Title; .sub: padding 0 28px 14px, width 1154px, Label dim; then Settings' rows, 740px wide) */
#define POPT_MENU_OUT    8
#define POPT_MENU_FOOT   628
#define POPT_MENU_W      600
#define POPT_MENU_PAD    8
#define POPT_IT_PAD_X    20
#define POPT_IT_PAD_Y    8
/* .tp-menu .sep: height 1px, margin 8px 20px, the line token; .tp-menu .foot: margin-top 8px, border-top 1px line,
 * padding 12px 20px 8px, Label dim (the frame-rate cap's note, while it is focused) */
#define POPT_SEP_H       1
#define POPT_SEP_MY      8
#define POPT_SEP_MX      20
#define POPT_FOOT_MT     8
#define POPT_FOOT_PT     12
#define POPT_FOOT_PX     20
#define POPT_FOOT_PB     8
#define POPT_FOOT_LINES  4       /* the note's lines at most (two at 1080 lines) */
#define PASK_X           96
#define PASK_Y           548
#define PASK_W           740
#define PASK_PAD_X       28
#define PASK_GAP         8
#define PASK_SUB_W       1154
#define PASK_SUB_PAD_B   14
#define PASK_LINES       3       /* the question's and the sizes' lines at most (the last one cut) */
static const struct hint page_hints[] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, PAGE_PLAY } };
static const struct hint page_hints_info[] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, PAGE_SELECT } };
#define PAGE_NHINTS (sizeof page_hints / sizeof page_hints[0])

/* The Information sheet (.tp-sheet: right 48px, top 48px, bottom 48px, width 680px, padding 48px, border 1px, radius
 * r-ring; its title t48, the name t28 dim 8 px below, the dl 40 px below that: each dt t28 dim, each dd the sheet's
 * t32 with margins 2 and 22; .close: left 48px, bottom 44px, the Back hint). */
#define SHEET_W          680
#define SHEET_M          48
#define SHEET_PAD        48
#define SHEET_BORDER     1
#define SHEET_NAME_GAP   8
#define SHEET_DL_GAP     40
#define SHEET_DD_TOP     2
#define SHEET_DD_BOTTOM  22
#define SHEET_CLOSE_BOT  44
#define SHEET_TITLE      "Information"
#define SHEET_ROWS       4
#define SHEET_PATH_LINES 2       /* the folder's dd: wrapped after a '/', at most this many lines (the last cut) */
static const struct hint sheet_close = { PROMPT_BACK, "Back" };

/* The page's boxes and pens in the design grid. icon: the title has an icon0 (the name beside it, else alone in the
 * box). name_top: the first of n_lines lines' top, the last line box ending at the logo box's foot (align-items
 * flex-end). Information: its column right of Play (the label's width, at least 96), the round button centred in
 * it (whole pixels), the icon centred in the button, the label under it; its ring 10 px outside the button. */
struct page_pos {
	int crumb_icon_x, crumb_icon_y, crumb_x, crumb_base;
	int name_x, name_w;
	int facts_base;
	int play_w, play_icon_x, play_icon_y, play_text_x, play_base;
	int ring_x, ring_y, ring_w, ring_h;
	int info_col_x, info_col_w, info_x, info_icon_x, info_icon_y, info_label_x, info_label_base, info_ring_x, info_ring_y;
	int opt_col_x, opt_col_w, opt_x, opt_icon_x, opt_label_x, opt_ring_x;      /* Options, as Information */
};

/* The sheet's box and pens in the design grid: the content's left and width, the title's, the name's and the
 * first row's (dt) tops, the close hint's prompt box. */
struct sheet_pos {
	int x, y, w, h, cx, cw;
	int title_top, name_top, row_top, close_x, close_y;
};
static inline struct sheet_pos sheet_pos(void)
{
	struct sheet_pos p;
	p.x = UI_GRID_W - SHEET_M - SHEET_W;
	p.y = SHEET_M;
	p.w = SHEET_W;
	p.h = 1080 - 2 * SHEET_M;
	p.cx = p.x + SHEET_BORDER + SHEET_PAD;
	p.cw = SHEET_W - 2 * (SHEET_BORDER + SHEET_PAD);
	p.title_top = p.y + SHEET_BORDER + SHEET_PAD;
	p.name_top = p.title_top + (int)ui_styles[UI_HEADLINE].line + SHEET_NAME_GAP;
	p.row_top = p.name_top + (int)ui_styles[UI_LABEL].line + SHEET_DL_GAP;
	p.close_x = p.cx;
	p.close_y = p.y + p.h - SHEET_BORDER - SHEET_CLOSE_BOT - UI_PAD_PROMPT;
	return p;
}

/* A size in bytes as the sheet shows it: decimal units (1 GB = 10^9 bytes), one decimal from KB up. */
static inline void size_text(unsigned long long b, char *out, size_t n)
{
	if (b < 1000ull)
		snprintf(out, n, "%llu bytes", b);
	else if (b < 1000000ull)
		snprintf(out, n, "%.1f KB", (double)b / 1e3);
	else if (b < 1000000000ull)
		snprintf(out, n, "%.1f MB", (double)b / 1e6);
	else
		snprintf(out, n, "%.1f GB", (double)b / 1e9);
}

/* The sheet's rows for a title (only what the system knows: the author's choice, 2026-11-18): the titleId and
 * contentVersion of its param.json, its folder's size (counted on the first opening: "Counting..." until then) and
 * the folder. A titles.conf entry has none of them. */
static inline void sheet_rows(const struct title *t, const char *key[SHEET_ROWS], char val[SHEET_ROWS][520])
{
	key[0] = "Title ID";
	key[1] = "Version";
	key[2] = "Size on disk";
	key[3] = "Folder";
	snprintf(val[0], 520, "%s", t->game && t->id[0] ? t->id : "None");
	snprintf(val[1], 520, "%s", t->game && t->version[0] ? t->version : "None");
	if (!t->game)
		snprintf(val[2], 520, "None");
	else if (t->size_state == SIZE_DONE)
		size_text(t->size, val[2], 520);
	else if (t->size_state == SIZE_FAILED)
		snprintf(val[2], 520, "Not readable");
	else
		snprintf(val[2], 520, "Counting...");
	snprintf(val[3], 520, "%s", t->game ? t->dir : "None");
}

/* A path wrapped after its '/'s into lines of at most max_w px in size sz, at most nmax lines (the last one cut by
 * fit_text, as a part with no '/' wider than a line). Returns the number of lines. */
static inline unsigned path_wrap(const struct ui_font *f, unsigned sz, const char *s, int max_w, char out[][200],
                                 unsigned nmax)
{
	unsigned n = 0;
	while (*s && n < nmax) {
		if (n == nmax - 1 || ui_text_width(f, sz, s) <= max_w) {
			fit_text(f, sz, s, max_w, out[n++], 200);
			break;
		}
		size_t keep = 0;                /* the longest run of whole parts ("/a", "/b/") that fits */
		for (size_t i = 1; s[i - 1]; i++)
			if (s[i - 1] == '/' && i < 199) {
				char part[200];
				snprintf(part, sizeof part, "%.*s", (int)i, s);
				if (ui_text_width(f, sz, part) <= max_w)
					keep = i;
			}
		if (!keep) {
			fit_text(f, sz, s, max_w, out[n++], 200);
			break;
		}
		snprintf(out[n++], 200, "%.*s", (int)keep, s);
		s += keep;
	}
	return n;
}
static inline struct page_pos page_pos(const struct ui_font *f, bool icon, bool opt)
{
	struct page_pos p;
	p.crumb_icon_x = PAGE_CRUMB_X;
	p.crumb_icon_y = PAGE_CRUMB_Y + ((int)ui_styles[UI_BODY].line - PS_CHEVRON_PX) / 2;
	p.crumb_x = PAGE_CRUMB_X + PS_CHEVRON_PX + PAGE_CRUMB_GAP;
	p.crumb_base = ui_baseline(f, UI_BODY, PAGE_CRUMB_Y);
	p.name_x = PAGE_LOGO_X + (icon ? PAGE_LOGO_H + PAGE_LOGO_GAP : 0);
	p.name_w = PAGE_LOGO_X + PAGE_LOGO_W - p.name_x;
	p.facts_base = ui_baseline(f, UI_LABEL, PAGE_FACTS_Y);
	p.play_icon_x = UI_EDGE + PAGE_PLAY_BORDER + PAGE_PLAY_PAD_L;
	p.play_icon_y = PAGE_ACTS_Y + (PS_PLAY_D - PS_TRI_PX) / 2;
	p.play_text_x = p.play_icon_x + PS_TRI_PX + PAGE_PLAY_GAP;
	p.play_base = ui_baseline(f, UI_TITLE, ui_centre_top(UI_TITLE, PAGE_ACTS_Y, PS_PLAY_D));
	p.play_w = p.play_text_x + ui_text_width(f, UI_TITLE, PAGE_PLAY) + PAGE_PLAY_PAD_R + PAGE_PLAY_BORDER - UI_EDGE;
	p.ring_x = UI_EDGE - PAGE_RING_OUT;
	p.ring_y = PAGE_ACTS_Y - PAGE_RING_OUT;
	p.ring_w = p.play_w + 2 * PAGE_RING_OUT;
	p.ring_h = PS_PLAY_D + 2 * PAGE_RING_OUT;
	/* Options right of Play (a game's: opt), then Information */
	const int ow = ui_text_width(f, UI_LABEL, PAGE_OPTIONS);
	p.opt_col_x = UI_EDGE + p.play_w + PAGE_ACTS_GAP;
	p.opt_col_w = ow > PAGE_B_MIN ? ow : PAGE_B_MIN;
	p.opt_x = p.opt_col_x + (p.opt_col_w - PS_PLAY_D) / 2;
	p.opt_icon_x = p.opt_x + (PS_PLAY_D - PS_INFO_PX) / 2;
	p.opt_label_x = p.opt_col_x + (p.opt_col_w - ow) / 2;
	p.opt_ring_x = p.opt_x - PAGE_RING_OUT;
	const int lw = ui_text_width(f, UI_LABEL, PAGE_INFO);
	p.info_col_x = opt ? p.opt_col_x + p.opt_col_w + PAGE_ACTS_GAP : UI_EDGE + p.play_w + PAGE_ACTS_GAP;
	p.info_col_w = lw > PAGE_B_MIN ? lw : PAGE_B_MIN;
	p.info_x = p.info_col_x + (p.info_col_w - PS_PLAY_D) / 2;
	p.info_icon_x = p.info_x + (PS_PLAY_D - PS_INFO_PX) / 2;
	p.info_icon_y = PAGE_ACTS_Y + (PS_PLAY_D - PS_INFO_PX) / 2;
	p.info_label_x = p.info_col_x + (p.info_col_w - lw) / 2;
	p.info_label_base = ui_baseline(f, UI_LABEL, PAGE_ACTS_Y + PS_PLAY_D + PAGE_B_GAP);
	p.info_ring_x = p.info_x - PAGE_RING_OUT;
	p.info_ring_y = PAGE_ACTS_Y - PAGE_RING_OUT;
	return p;
}

/* The page's scrim (.pscrim, position fixed, inset 0: the whole window): two linear gradients of the ground over the
 * art, the one listed first on top (CSS backgrounds), so the vertical one is laid first. Each a run of colour stops
 * (position 0..1, the ground's alpha); a pixel takes the gradient at its centre, in 2048ths. */
struct page_stop { double at, a; };
static const struct page_stop page_scrim_h[] = { { 0, .88 }, { .38, .50 }, { .66, 0 } };      /* 90deg: x */
static const struct page_stop page_scrim_v[] = { { 0, .45 }, { .18, 0 }, { .66, 0 }, { 1, .92 } }; /* 180deg: y */
static inline unsigned page_grad(double t, const struct page_stop *st, unsigned n)
{
	double a = st[n - 1].a;
	if (t <= st[0].at)
		a = st[0].a;
	for (unsigned i = 0; i + 1 < n; i++)
		if (t >= st[i].at && t < st[i + 1].at)
			a = st[i].a + (st[i + 1].a - st[i].a) * (t - st[i].at) / (st[i + 1].at - st[i].at);
	return (unsigned)(a * 2048.0 + 0.5);
}
static inline unsigned page_scrim_x(unsigned x, unsigned w)
{
	return page_grad(((double)x + 0.5) / (double)w, page_scrim_h, sizeof page_scrim_h / sizeof page_scrim_h[0]);
}
static inline unsigned page_scrim_y(unsigned y, unsigned h)
{
	return page_grad(((double)y + 0.5) / (double)h, page_scrim_v, sizeof page_scrim_v / sizeof page_scrim_v[0]);
}

/* The number of rectangles page_scrim draws for a w x h window. */
static inline unsigned page_scrim_n(unsigned w, unsigned h)
{
	unsigned k = 0;
	for (unsigned pass = 0; pass < 2; pass++) {
		const unsigned n = pass ? w : h;
		for (unsigned i = 0; i < n;) {
			const unsigned a = pass ? page_scrim_x(i, w) : page_scrim_y(i, h);
			unsigned e = i + 1;
			while (e < n && (pass ? page_scrim_x(e, w) : page_scrim_y(e, h)) == a)
				e++;
			k += a != 0;
			i = e;
		}
	}
	return k;
}

/* The scrim as solid rectangles in the solid layer: a row (then a column) of the window for each run of one alpha. */
static inline void page_scrim(struct layers *L, const struct ui_font *f, unsigned w, unsigned h, const float ground[4])
{
	for (unsigned pass = 0; pass < 2; pass++) {
		const unsigned n = pass ? w : h;
		for (unsigned i = 0; i < n;) {
			const unsigned a = pass ? page_scrim_x(i, w) : page_scrim_y(i, h);
			unsigned e = i + 1;
			while (e < n && (pass ? page_scrim_x(e, w) : page_scrim_y(e, h)) == a)
				e++;
			if (a) {
				const float c[4] = { ground[0], ground[1], ground[2], (float)a / 2048.0f };
				if (pass)
					ui_rect(&L->under, f, (int)i, 0, (int)(e - i), (int)h, c);
				else
					ui_rect(&L->under, f, 0, (int)i, (int)w, (int)(e - i), c);
			}
			i = e;
		}
	}
}

/* A shape of launcher/page_shapes.h at (x, y) px in colour c (the image layer). */
static inline void ps_draw(struct layers *L, const struct lib_geom *g, unsigned k, int x, int y, const float c[4])
{
	unsigned tx, ty;
	lib_ps_xy(g, &tx, &ty);
	ui_image_quad(&L->img, x, y, (int)ps_w_px(k, g->lines), (int)ps_h_px(k, g->lines), tx + ps_x(k, g->lines),
	              ty + ps_y(k, g->lines), c);
}

/* A pill of ends kl / kr (PS_PLAY_*: filled, the middle solid; PS_EDGE_* or PS_RING_*: an outline, the middle two
 * strips of the outline's width) from x0 to x1 px, y0 to y1 px; a disc when x1 - x0 is the height. sw: the strips'
 * px (0 for a fill). */
static inline void ps_pill(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned kl, int x0,
                           int x1, int y0, int y1, int sw, const float c[4])
{
	const int cap = (int)ps_w_px(kl, g->lines);
	ps_draw(L, g, kl, x0, y0, c);
	ps_draw(L, g, kl + 1, x1 - cap, y0, c);
	if (x1 - x0 <= 2 * cap)
		return;
	if (!sw)
		ui_rect(&L->under, f, x0 + cap, y0, x1 - x0 - 2 * cap, y1 - y0, c);
	else {
		ui_rect(&L->under, f, x0 + cap, y0, x1 - x0 - 2 * cap, sw, c);
		ui_rect(&L->under, f, x0 + cap, y1 - sw, x1 - x0 - 2 * cap, sw, c);
	}
}

/* A rounded rectangle from a disc shape k (PS_SHEET, PS_SHEET_EDGE) in nine parts, as nine_draw: its quarters the
 * corners (r px), the rest solid rectangles in the under layer (k_px 0: the fill; else the outline k_px thick). */
static inline void ps_nine(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned k, int k_px,
                           int x, int y, int w, int h, const float c[4])
{
	unsigned tx, ty;
	lib_ps_xy(g, &tx, &ty);
	tx += ps_x(k, g->lines);
	ty += ps_y(k, g->lines);
	const int side = (int)ps_h_px(k, g->lines), r = side / 2;
	const unsigned e = (unsigned)(side - r);
	ui_image_quad(&L->img, x, y, r, r, tx, ty, c);
	ui_image_quad(&L->img, x + w - r, y, r, r, tx + e, ty, c);
	ui_image_quad(&L->img, x, y + h - r, r, r, tx, ty + e, c);
	ui_image_quad(&L->img, x + w - r, y + h - r, r, r, tx + e, ty + e, c);
	if (k_px) {
		ui_rect(&L->under, f, x + r, y, w - 2 * r, k_px, c);
		ui_rect(&L->under, f, x + r, y + h - k_px, w - 2 * r, k_px, c);
		ui_rect(&L->under, f, x, y + r, k_px, h - 2 * r, c);
		ui_rect(&L->under, f, x + w - k_px, y + r, k_px, h - 2 * r, c);
	} else {
		ui_rect(&L->under, f, x + r, y, w - 2 * r, h, c);
		ui_rect(&L->under, f, x, y + r, r, h - 2 * r, c);
		ui_rect(&L->under, f, x + w - r, y + r, r, h - 2 * r, c);
	}
}

/* The Information sheet over the page (flat: the prototype's blur and shadow are later steps): the glass and its
 * edge, the title, the name, the rows (sheet_rows), the close hint. */
static inline void sheet_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                               const struct title *t, const struct state *s, const struct ui_theme *th)
{
	float glass[4], line[4], ink[4], dim[4];
	ui_tok_rgba(th->glass_strong, glass);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	const struct sheet_pos p = sheet_pos();
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int x = ox + S(p.x), y = S(p.y), w = S(p.x + p.w) - S(p.x), hh = S(p.y + p.h) - y;
	ps_nine(L, f, g, PS_SHEET, 0, x, y, w, hh, glass);
	ps_nine(L, f, g, PS_SHEET_EDGE, S(SHEET_BORDER) ? S(SHEET_BORDER) : 1, x, y, w, hh, line);
	ui_text(&L->over, f, UI_HEADLINE, ox + S(p.cx), S(ui_baseline(f, UI_HEADLINE, p.title_top)), SHEET_TITLE, ink);
	char fit[200];
	fit_text(f, UI_LABEL, t->name, S(p.cw), fit, sizeof fit);
	ui_text(&L->over, f, UI_LABEL, ox + S(p.cx), S(ui_baseline(f, UI_LABEL, p.name_top)), fit, dim);
	const char *key[SHEET_ROWS];
	char val[SHEET_ROWS][520];
	sheet_rows(t, key, val);
	int top = p.row_top;
	for (unsigned r = 0; r < SHEET_ROWS; r++) {
		ui_text(&L->over, f, UI_LABEL, ox + S(p.cx), S(ui_baseline(f, UI_LABEL, top)), key[r], dim);
		top += (int)ui_styles[UI_LABEL].line + SHEET_DD_TOP;
		char lines[SHEET_PATH_LINES][200];
		const unsigned n = r == 3 ? path_wrap(f, UI_BODY, val[r], S(p.cw), lines, SHEET_PATH_LINES)
		                          : (fit_text(f, UI_BODY, val[r], S(p.cw), lines[0], 200), 1u);
		for (unsigned k = 0; k < n; k++) {
			ui_text(&L->over, f, UI_BODY, ox + S(p.cx), S(ui_baseline(f, UI_BODY, top)), lines[k], ink);
			top += (int)ui_styles[UI_BODY].line;
		}
		top += SHEET_DD_BOTTOM;
	}
#undef S
	hint_at(L, f, g, ox, h, &sheet_close, p.close_x, p.close_y, th);
}

/* The page's logo box for title t: the icon (a card, its corners cut) at the box's foot, the name's lines beside it
 * (the icon in art, the name in name; the launch screen draws the same box). */
static inline void page_logo(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                             const struct title *t, const float art[4], const float name[4])
{
	const bool icon = t->tile >= 0;
	const struct page_pos p = page_pos(f, icon, false);   /* the logo's box: Options does not move it */
#define S(v) ((int)((long)(v) * (long)h / 1080))
	if (icon) {
		unsigned tx, ty;
		lib_card_xy(g, (unsigned)t->tile - LIB_TILE_COVER, LIB_CARD_PAGE, &tx, &ty);
		ui_image_quad(&L->img, ox + S(PAGE_LOGO_X), S(PAGE_LOGO_Y + PAGE_LOGO_H) - (int)g->page, (int)g->page,
		              (int)g->page, tx, ty, art);
	}
	char lines[PAGE_NAME_LINES][200];
	const unsigned n = notice_wrap(f, UI_HEADLINE, t->name, S(p.name_w), lines, PAGE_NAME_LINES);
	const int line = (int)ui_styles[UI_HEADLINE].line, top = PAGE_LOGO_Y + PAGE_LOGO_H - (int)n * line;
	for (unsigned k = 0; k < n; k++)
		ui_text(&L->over, f, UI_HEADLINE, ox + S(p.name_x), S(ui_baseline(f, UI_HEADLINE, top + (int)k * line)),
		        lines[k], name);
#undef S
}

struct set_ask;
struct popt_box;
static inline void page_menu_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                  const unsigned from[3], const struct popt_box *bp, const struct set_opt *o, unsigned no,
                                  unsigned sel, char foot[][200], const struct ui_theme *th);
static inline void page_ask_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                 const struct set_ask *a, unsigned sel, const struct ui_theme *th);
static inline void patches_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                 const struct title *t, const struct patch_view *v, bool hints, const struct ui_theme *th);
static inline void page_copy_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                  const struct copy_view *v, unsigned ms, const struct ui_theme *th);

/* The copy's progress in the action row's place (DESIGN.md "Storage", Progress (the title page); home.html pageStore and
 * its rules, read, not measured in Edge): .tp-store (left 96px, top 548px, width 740px, a column, gap 8px, t32) holds
 * .sq (padding 0 28px, 600: Title), .pl (a row 40px tall, items centred, gap 24px, padding 0 28px: the .fbar track,
 * 6px, pill, the line colour, its fill ink, flex 1; then .pct, min-width 96px, right-aligned, Body), .sub.n (padding
 * 0 28px 14px, Label, dim: the amount), then ROW("Cancel copy", focused): a Settings row 740 wide. A delete that runs is
 * the same with no row; one that waits has its line and its row alone. */
#define PCOPY_PL_H      40      /* .tp-store .pl: height 40px */
#define PCOPY_PL_GAP    24      /* .tp-store .pl: gap 24px */
#define PCOPY_PCT_MIN_W 96      /* .tp-store .pct: min-width 96px, text-align right */
#define PCOPY_CANCEL    "Cancel copy"
#define PCOPY_CANCEL_D  "Cancel delete"         /* a delete that waits: its row under the line, at the question's distance (.sub.n's padding) */
struct pcopy_lay {
	int head_top;                   /* .sq's line box top */
	int pl_top, bar_top;            /* .pl's top; the track's top (centred in .pl) */
	int track_x0, track_x1, fill_x1;        /* design px: the track [x0, x1), the fill [x0, fill_x1) */
	int pct_right;                  /* the rate's right edge (design px), its text right-aligned there */
	int sub_top, row_y;             /* the amount's line box top; the row's top */
};
static inline void pcopy_layout(const struct ui_font *f, const struct copy_view *v, struct pcopy_lay *o)
{
	o->head_top = PASK_Y;
	o->pl_top = PASK_Y + (int)ui_styles[UI_TITLE].line + PASK_GAP;
	o->bar_top = o->pl_top + (PCOPY_PL_H - PS_FBAR_D) / 2;
	o->pct_right = PASK_X + PASK_W - PASK_PAD_X;
	const int tw = ui_text_width(f, UI_BODY, v->pct);
	o->track_x0 = PASK_X + PASK_PAD_X;
	o->track_x1 = o->pct_right - (tw > PCOPY_PCT_MIN_W ? tw : PCOPY_PCT_MIN_W) - PCOPY_PL_GAP;
	/* the fill: scaleX(done / total) of the track (home.html --v), cut down to the pixel */
	o->fill_x1 = o->track_x0 + (v->total ? (int)((unsigned long long)(o->track_x1 - o->track_x0) * v->done / v->total) : 0);
	o->sub_top = o->pl_top + PCOPY_PL_H + PASK_GAP;
	o->row_y = o->sub_top + (int)ui_styles[UI_LABEL].line + PASK_SUB_PAD_B + PASK_GAP;
}

/* A Delete question's words, then what the folder holds besides the title (nest_view.h nest_text; v NULL: nothing): as
 * many names as leave them whole in nmax lines of max_w px in Label, the rest counted ("and 9 more"); a text that does
 * not fit with no name is left to notice_wrap's cut. */
#define NEST_TEXT 4096          /* the names kept, 128 bytes each, and the words around them */
#define NEST_WRAP 12            /* lines measured at most: more than any question has */
static unsigned nest_ctl;       /* NEST_CTL_* (0; the tests' controls) */
enum { NEST_CTL_ALL_NAMES = 1u << 0 };  /* every name kept, whatever the lines */
static inline void nest_fit(const struct ui_font *f, const char *base, const struct nest_view *v, int max_w, unsigned nmax,
                            char out[NEST_TEXT])
{
	char lines[NEST_WRAP][200];
	snprintf(out, NEST_TEXT, "%s", base);
	const size_t l = strlen(out);
	if (!v || nest_with(v) < 0 || l + 1 >= NEST_TEXT)
		return;
	out[l] = ' ';
	for (unsigned k = v->nname + 1; k--;) {
		nest_text(v, k, out + l + 1, NEST_TEXT - l - 1);
		if (notice_wrap(f, UI_LABEL, out, max_w, lines, NEST_WRAP) <= nmax || (nest_ctl & NEST_CTL_ALL_NAMES))
			return;
	}
}

/* The question's lines and boxes in the design grid (px of a screen h lines tall for the wrap: the atlas's widths are
 * the screen's): the question's lines (nq, from PASK_Y, Title's line apart), the sizes' (ns, from sub_y, Label's
 * line apart), the first row's top (row_y; the next ones a row and PASK_GAP lower). */
struct pask_lay { unsigned nq, ns; int sub_y, row_y; char ql[PASK_LINES][200], sl[PASK_LINES][200]; };
static inline void pask_layout(const struct ui_font *f, const struct set_ask *a, unsigned h, struct pask_lay *o)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	o->nq = notice_wrap(f, UI_TITLE, a->q, S(PASK_W - 2 * PASK_PAD_X), o->ql, PASK_LINES);
	char sub[NEST_TEXT];
	nest_fit(f, a->sub, a->nest, S(PASK_SUB_W - 2 * PASK_PAD_X), PASK_LINES, sub);
	o->ns = notice_wrap(f, UI_LABEL, sub, S(PASK_SUB_W - 2 * PASK_PAD_X), o->sl, PASK_LINES);
	o->sub_y = PASK_Y + (int)o->nq * (int)ui_styles[UI_TITLE].line + PASK_GAP;
	o->row_y = o->sub_y + (int)o->ns * (int)ui_styles[UI_LABEL].line + PASK_SUB_PAD_B + PASK_GAP;
#undef S
}

/* Options' menu's box in the design grid for its no items o (NULL: storage actions alone) and nfoot lines of the
 * frame-rate cap's note: x, top, width, height (its foot at POPT_MENU_FOOT), an item's height; sep_k, the item with
 * the 1 px rule above it (-1: none); cap_k, the frame-rate cap's item (-1: none); with it, the foot (.foot): its
 * rule's top foot_y and nfoot lines. The foot's room is kept whenever the menu holds the cap's item, its rule and note
 * drawn only while that item is focused, so moving the focus moves nothing (the menu grows up from its fixed foot;
 * growing with the focus would move every item under it). */
struct popt_box { int x, y, w, h, it_h, sep_k, cap_k, pt_k, foot_y; unsigned nfoot; };   /* pt_k: Patches' item, its note
                                                                                  * in the foot too */
static inline struct popt_box popt_box_lay(const struct page_pos *p, const struct set_opt *o, unsigned no, unsigned nfoot)
{
	struct popt_box b;
	b.it_h = (int)ui_styles[UI_LABEL].line + 2 * POPT_IT_PAD_Y;
	b.x = p->opt_col_x - POPT_MENU_OUT;
	b.w = POPT_MENU_W;
	b.sep_k = b.cap_k = b.pt_k = -1;
	for (unsigned k = 0; o && k < no; k++) {
		if (o[k].sep)
			b.sep_k = (int)k;
		if (o[k].k == SET_ACT_RATE_CAP)
			b.cap_k = (int)k;
		if (o[k].k == SET_ACT_PATCHES)
			b.pt_k = (int)k;
	}
	b.nfoot = b.cap_k >= 0 || b.pt_k >= 0 ? nfoot : 0;
	const int sep_h = b.sep_k >= 0 ? 2 * POPT_SEP_MY + POPT_SEP_H : 0;
	const int foot_h = b.nfoot ? POPT_FOOT_MT + POPT_SEP_H + POPT_FOOT_PT + (int)b.nfoot * (int)ui_styles[UI_LABEL].line +
	                             POPT_FOOT_PB : 0;
	b.h = 2 * (PS_EDGE_W + POPT_MENU_PAD) + (int)no * b.it_h + sep_h + foot_h;
	b.y = POPT_MENU_FOOT - b.h;
	b.foot_y = b.y + PS_EDGE_W + POPT_MENU_PAD + (int)no * b.it_h + sep_h + POPT_FOOT_MT;
	return b;
}
static inline struct popt_box popt_box(const struct page_pos *p, unsigned no) { return popt_box_lay(p, NULL, no, 0); }
/* Item k's top in the grid (the rule's room above the items from sep_k on). */
static inline int popt_item_y(const struct popt_box *b, unsigned k)
{
	return b->y + PS_EDGE_W + POPT_MENU_PAD + (int)k * b->it_h +
	       (b->sep_k >= 0 && (int)k >= b->sep_k ? 2 * POPT_SEP_MY + POPT_SEP_H : 0);
}
/* The frame-rate cap's note in the foot, wrapped to the foot's text width at a screen h lines tall (the atlas's widths
 * are the screen's): its lines, into out. */
static inline unsigned popt_note_wrap(const struct ui_font *f, unsigned h, const char *note, char out[][200])
{
	const int w = POPT_MENU_W - 2 * (PS_EDGE_W + POPT_MENU_PAD) - 2 * POPT_FOOT_PX;
	return notice_wrap(f, UI_LABEL, note, (int)((long)w * (long)h / 1080), out, POPT_FOOT_LINES);
}
static inline unsigned popt_foot_wrap(const struct ui_font *f, unsigned h, char out[][200])
{
	return popt_note_wrap(f, h, RCAP_NOTE, out);
}
/* The foot for the items o: the focused one's note in out (the cap's, or Patches'), its unused lines empty; the count
 * is the longer note's, so the foot's room does not move with the focus. */
static inline unsigned popt_foot_lines(const struct ui_font *f, unsigned h, const struct set_opt *o, unsigned no,
                                       unsigned sel, char out[][200])
{
	char pn[POPT_FOOT_LINES][200];
	unsigned n = popt_foot_wrap(f, h, out);
	bool cap = false, pt = false;
	for (unsigned k = 0; k < no; k++) {
		cap |= o[k].k == SET_ACT_RATE_CAP;
		pt |= o[k].k == SET_ACT_PATCHES;
	}
	if (!pt)
		return n;
	const unsigned m = popt_note_wrap(f, h, PATCH_NOTE, pn);
	n = cap ? n : 0;
	for (unsigned k = n; k < POPT_FOOT_LINES; k++)
		out[k][0] = 0;
	if (sel < no && o[sel].k == SET_ACT_PATCHES) {
		for (unsigned k = 0; k < POPT_FOOT_LINES; k++) {
			if (k < m)
				memcpy(out[k], pn[k], sizeof pn[k]);
			else
				out[k][0] = 0;
		}
	}
	return m > n ? m : n;
}

/* The title page of the focused title (over the backdrop and its scrim, under the bar's status pill and wordmark,
 * which scene() draws): the crumb, the logo box (the title's icon and its name: the PS5's titles carry no separate
 * logo in sce_sys, so the author chose icon0 and the name, 2026-11-17), the facts, the action row (Play alone,
 * focused: the mint fill, the ground's ink, the ring) and the hints. Information is step (e2). */
static inline void page_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                              const struct title *t, unsigned nt, const struct state *s, const struct ui_theme *th)
{
	const unsigned i = ui_focused(s);
	if (i >= nt)
		return;
	const unsigned p0[3] = { L->under.n, L->img.n, L->over.n };    /* the page's own quads from here on (not the scrim) */
	float ink[4], dim[4], focus[4], ground[4];
	const float white[4] = { 1, 1, 1, 1 };
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	const bool icon = t[i].tile >= 0;
	struct set_opt o[PAGE_OPTS];
	const unsigned no = page_opts(s, nt, o);
	static struct set_ask ask;
	const bool asking = no && s->pask != SET_ACT_NONE && set_ask_make(s->set, (int)i, (enum set_act)s->pask, &ask);
	const bool copying = page_copying(s);   /* no Play, Options nor Information while it copies (DESIGN.md) */
	const bool patches = s->ptop && s->pt && s->pt->n && s->pt_title == i && !copying;
	const bool menu = no && s->pmenu && !asking && !copying && !patches;
	const struct page_pos p = page_pos(f, icon, no > 0);
	char foot[POPT_FOOT_LINES][200];
	const struct popt_box mb = popt_box_lay(&p, o, no, popt_foot_lines(f, h, o, no, s->pmsel, foot));
#define S(v) ((int)((long)(v) * (long)h / 1080))
	ps_draw(L, g, PS_CHEVRON, ox + S(p.crumb_icon_x), S(p.crumb_icon_y), dim);
	if (patches) {          /* a screen of its own: the crumb says whose, the page's logo, facts and actions are not drawn */
		char name[200];
		fit_text(f, UI_BODY, t[i].name, S(PATCH_CRUMB_W), name, sizeof name);
		ui_text(&L->over, f, UI_BODY, ox + S(p.crumb_x), S(p.crumb_base), name, dim);
		patches_scene(L, f, g, h, ox, &t[i], &s->pt->v, !s->note, th);
		return;
	}
	ui_text(&L->over, f, UI_BODY, ox + S(p.crumb_x), S(p.crumb_base), PAGE_CRUMB, dim);
	const unsigned r0[3] = { L->under.n, L->img.n, L->over.n };    /* the risen: the logo, the facts, the action row */
	page_logo(L, f, g, h, ox, &t[i], white, ink);
	float glass[4], edge[4];
	ui_tok_rgba(th->glass_strong, glass);
	ui_tok_rgba(th->line, edge);
	/* the question and the progress take the facts', the action row's and the ring's place (body.page-store:
	 * visibility hidden) */
	if (!asking && !copying) {
		char facts[200], fit[200];
		title_facts(s, t, i, facts, sizeof facts);
		/* the facts stop short of the open sheet and of the open menu (in the prototype they pass under its glass,
		 * blurred) */
		const int fw = s->info ? sheet_pos().x - SHEET_M - UI_EDGE : menu ? mb.x - PAGE_ACTS_GAP - UI_EDGE : PAGE_FACTS_W;
		const bool cannot = page_cannot(s, nt);
		int fx = 0;
		if (cannot) {           /* first why it does not start, then the facts, dim */
			fit_text(f, UI_LABEL, PKS_PS4, S(fw), fit, sizeof fit);
			ui_text(&L->over, f, UI_LABEL, ox + S(UI_EDGE), S(p.facts_base), fit, ink);
			fx = ui_text_width(f, UI_LABEL, fit) + S(PAGE_WHY_GAP);
		}
		if (S(fw) - fx > S(PAGE_WHY_GAP)) {
			fit_text(f, UI_LABEL, facts, S(fw) - fx, fit, sizeof fit);
			ui_text(&L->over, f, UI_LABEL, ox + S(UI_EDGE) + fx, S(p.facts_base), fit, cannot ? dim : ink);
		}
		/* the action row: the focused button in the focus colour, its icon and text in the ground's; the others in
		 * glass with their 1 px edge in line, icon and text in ink (a round one's label dim, ink when focused); the
		 * ring 10 px outside the focused one */
		const unsigned fa = page_focus(s, nt);
		const bool on_play = fa == PACT_PLAY;
		const float *const play_ink = on_play ? ground : cannot ? dim : ink;
		float off[4];           /* Play that cannot: a row's look that cannot run (.srow.off: glass at 55 %) */
		memcpy(off, glass, sizeof off);
		off[3] = (float)(((unsigned)(glass[3] * 2048.0f + 0.5f) * 55u + 50u) / 100u) / 2048.0f;
		const int sw = S(PS_EDGE_W) ? S(PS_EDGE_W) : 1, y0 = S(PAGE_ACTS_Y), y1 = S(PAGE_ACTS_Y + PS_PLAY_D);
		const int x0 = ox + S(UI_EDGE), x1 = ox + S(UI_EDGE + p.play_w);
		ps_pill(L, f, g, PS_PLAY_L, x0, x1, y0, y1, 0, on_play ? focus : cannot ? off : glass);
		if (!on_play)
			ps_pill(L, f, g, PS_EDGE_L, x0, x1, y0, y1, sw, edge);
		ps_draw(L, g, PS_TRI, ox + S(p.play_icon_x), S(p.play_icon_y), play_ink);
		ui_text(&L->over, f, UI_TITLE, ox + S(p.play_text_x), S(p.play_base), PAGE_PLAY, play_ink);
		for (unsigned k = 0; k < 2; k++) {
			const bool opt = k == 0;
			if (opt && !no)
				continue;
			const bool on = fa == (opt ? PACT_OPT : PACT_INFO);
			const int bx = opt ? p.opt_x : p.info_x;
			const int i0 = ox + S(bx), i1 = ox + S(bx + PS_PLAY_D);
			ps_pill(L, f, g, PS_PLAY_L, i0, i1, y0, y1, 0, on ? focus : glass);
			if (!on)
				ps_pill(L, f, g, PS_EDGE_L, i0, i1, y0, y1, sw, edge);
			ps_draw(L, g, opt ? PS_DOTS : PS_INFO, ox + S(opt ? p.opt_icon_x : p.info_icon_x), S(p.info_icon_y),
			        on ? ground : ink);
			ui_text(&L->over, f, UI_LABEL, ox + S(opt ? p.opt_label_x : p.info_label_x), S(p.info_label_base),
			        opt ? PAGE_OPTIONS : PAGE_INFO, on ? ink : dim);
		}
		const int rx = on_play ? p.ring_x : fa == PACT_OPT ? p.opt_ring_x : p.info_ring_x,
		          rwid = on_play ? p.ring_w : PS_RING_D;
		ps_pill(L, f, g, PS_RING_L, ox + S(rx), ox + S(rx + rwid), S(p.ring_y), S(p.ring_y + p.ring_h),
		        S(p.ring_y + PS_RING_W) - S(p.ring_y), focus);
	}
#undef S
	/* the rise (#v-title .rise: translateY(16px) to none): the three carried together from RISE_PX lower (scaled to
	 * the screen's lines) to their place, the move's anchor snapped to whole pixels as the move's (Chromium composites
	 * the transform at a fraction of a pixel: here the nearest whole one, within half a pixel) */
	if (s->rise_in) {
		const struct ui_mbox rb = { 0, (float)RISE_PX * (float)h / 1080.0f, 0, 0, 0, 0, 0, 0 };
		L->under.e = L->img.e = L->over.e = s->rise_e;
		ui_move_quads(&L->under, r0[0], &rb, UI_ANCHOR_LOW, UI_ANCHOR_LOW);
		ui_move_quads(&L->img, r0[1], &rb, UI_ANCHOR_LOW, UI_ANCHOR_LOW);
		ui_move_quads(&L->over, r0[2], &rb, UI_ANCHOR_LOW, UI_ANCHOR_LOW);
		if (menu && !(popt_ctl & POPT_CTL_RISE_MOVES)) {
			/* Options opened before the rise ends: the same places this frame, still, so the menu can cut them */
			ui_still(&L->under, r0[0]);
			ui_still(&L->img, r0[1]);
			ui_still(&L->over, r0[2]);
		}
	}
	/* Options' menu over the page, or the question (neither rises: home.html .tp-menu, .tp-store) */
	if (menu)
		page_menu_draw(L, f, g, h, ox, p0, &mb, o, no, s->pmsel, foot, th);
	if (asking)
		page_ask_draw(L, f, g, h, ox, &ask, s->pasel < ask.n ? s->pasel : 0, th);
	else if (copying)
		page_copy_draw(L, f, g, h, ox, s->copy, s->copy_ms, th);
	/* the hints: Back, and ok's verb: the question's focused row's (home.html askRows' hint, else its label), Choose
	 * with the menu open, Play or Select on the action row, Cancel copy on the progress (layoutPage; a delete's line:
	 * Back alone) */
	const unsigned fa = page_focus(s, nt);
	struct hint hs[2] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, PAGE_PLAY } };
	hs[1].verb = asking ? ask.row[s->pasel < ask.n ? s->pasel : 0].hint : copying ? (s->copy->kind != COPY_KIND_DELETE ? PCOPY_CANCEL : PCOPY_CANCEL_D) : menu ? (s->pmsel < no && o[s->pmsel].k == SET_ACT_PATCHES ? PAGE_OPEN : PAGE_CHOOSE)
	             : fa == PACT_PLAY ? PAGE_PLAY : PAGE_SELECT;
	if (s->info)            /* the sheet covers the hint row and brings its own Back */
		sheet_scene(L, f, g, h, ox, &t[i], s, th);
	else if (!s->note)
		hint_draw(L, f, g, ox, h, hs, copying && !asking && s->copy->no_cancel ? 1 : 2, th);
}

/* ---- Settings (DESIGN.md "Layout", Settings; home.html #v-set, layoutSet(), layoutPreview(); step (f)) ---- */

static const struct hint set_hints_rail[] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, "Select" } };
static const struct hint set_hints_rows[] = { { PROMPT_BACK, "Back" } };
static const struct hint set_hints_open[] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, "Open" } };        /* the packages' rows that open a page */

/* Where Settings' parts sit in the design grid (tops of line boxes; baselines from them). */
struct set_pos { int cat_h, row_h, text_x, title_top, note_top, src_top, dot_x, dot_y, src_x, note_w; };
static inline struct set_pos set_pos(void)
{
	struct set_pos p;
	p.cat_h = 2 * SET_CAT_PAD_Y + (int)ui_styles[UI_BODY].line;
	p.row_h = 2 * SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line;
	p.text_x = SET_PREV_X + SET_PREV_BORDER + SET_PREV_PAD;
	p.title_top = SET_PREV_Y + SET_PREV_BORDER + SET_PREV_PAD;
	p.note_top = p.title_top + (int)ui_styles[UI_TITLE].line + SET_NOTE_GAP;
	p.src_top = SET_PREV_Y + SET_PREV_H - SET_PREV_BORDER - SET_SRC_BOT - (int)ui_styles[UI_LABEL].line;
	p.dot_x = p.text_x;
	p.dot_y = p.src_top + ((int)ui_styles[UI_LABEL].line - PS_DOT_D) / 2;
	p.src_x = p.text_x + PS_DOT_D + SET_SRC_GAP;
	p.note_w = SET_PREV_W - 2 * (SET_PREV_BORDER + SET_PREV_PAD);
	return p;
}
static inline int set_cat_y(unsigned i) { return SET_RAIL_Y + (int)i * (set_pos().cat_h + SET_GAP); }
static inline int set_row_y(unsigned i) { return SET_ROWS_Y + (int)i * (set_pos().row_h + SET_GAP); }

/* Storage's panel (DESIGN.md "Storage", Settings > Storage; home.html storeVis, .stbar, .stkey, .stfacts), in design
 * px from the preview's note of n lines: the drawing (.sprev .vis, margin-top 28px) starts under the note; in it the
 * bar (472 x 16, a pill, the line token's track; the titles' part from its left in ink, the other files' after it
 * in dim, each CSS's width toFixed(2) %), the key 16 px under it (Label, dim, a row 28 px apart: a 12 px dot in
 * the part's colour, 10 px, the word; align-items center), the facts 32 px under the key (Label, a grid of rows 36
 * tall 10 apart: the label dim at the left, the value ink right-aligned at the drawing's right, 470 wide). */
#define SET_VIS_GAP     28      /* .sprev .vis: margin-top 28px */
#define SET_BAR_W       472     /* .stbar: width 472px (2 px past the drawing's 470: as the prototype) */
#define SET_BAR_KEY     16      /* .stkey: margin-top 16px */
#define SET_KEY_GAP     28      /* .stkey: gap 28px */
#define SET_KEY_DOT_GAP 10      /* .stkey span: gap 10px; .stkey i: 12 x 12 (PS_DOT_D) */
#define SET_FACTS_GAP   32      /* .stfacts: margin-top 32px */
#define SET_FACT_GAP    10      /* .stfacts: gap 10px 24px */
static const char *const set_key_words[2] = { "Titles", "Other" };
struct set_store_lay {
	int vis_y, bar_x, bar_y;                /* the drawing's top; the bar's box (SET_BAR_W x PS_BAR_D) */
	double ti_x1, ot_x1;                    /* the titles' part [bar_x, ti_x1), the other files' [ti_x1, ot_x1) */
	int key_top, dot_x[2], dot_y, word_x[2];        /* the key's line box, its dots and words */
	int fact_top[SET_FACTS], val_right;     /* each fact's line box; the values' right edge */
};
static inline void set_store_layout(const struct ui_font *f, unsigned note_lines, const struct set_store *st,
                                    struct set_store_lay *o)
{
	const struct set_pos p = set_pos();
	o->vis_y = p.note_top + (int)note_lines * (int)ui_styles[UI_LABEL].line + SET_VIS_GAP;
	o->bar_x = p.text_x;
	o->bar_y = o->vis_y;
	/* a part's width in Chromium's layout unit, 1/64 px, cut down (observed in store-1920.txt: 472 x 13.77 % =
	 * 64.994 lays out as 64.984) */
	o->ti_x1 = o->bar_x + floor(SET_BAR_W * st->bar_ti * 64 / 10000.0) / 64.0;
	o->ot_x1 = o->ti_x1 + floor(SET_BAR_W * st->bar_ot * 64 / 10000.0) / 64.0;
	o->key_top = o->bar_y + PS_BAR_D + SET_BAR_KEY;
	o->dot_y = ui_centre_top(UI_LABEL, o->key_top, (int)ui_styles[UI_LABEL].line) +
	           ((int)ui_styles[UI_LABEL].line - PS_DOT_D) / 2;
	int x = p.text_x;
	for (unsigned k = 0; k < 2; k++) {
		o->dot_x[k] = x;
		o->word_x[k] = x + PS_DOT_D + SET_KEY_DOT_GAP;
		x = o->word_x[k] + ui_text_width(f, UI_LABEL, set_key_words[k]) + SET_KEY_GAP;
	}
	const int top = o->key_top + (int)ui_styles[UI_LABEL].line + SET_FACTS_GAP;
	for (unsigned i = 0; i < SET_FACTS; i++)
		o->fact_top[i] = top + (int)i * ((int)ui_styles[UI_LABEL].line + SET_FACT_GAP);
	o->val_right = p.text_x + p.note_w;
}

/* A storage's titles in place of the rows (home.html layoutSet with set.sl; .srows .sq, .srow): the storage's
 * name as a question's line (Title: Body semibold; padding 6px 28px 14px: 60 tall), then its titles as rows, 8 px
 * apart, the largest first, the size as the value (no chevron). The rows' box (.srows: top 166, 788 tall, padding
 * 10, overflow hidden) scrolls the focused row into view (scrollTop = max(0, its foot + 10 - 788)) and, past its
 * ends, fades (mask-image: 6 % in at its top when scrolled, 12 % out at its foot when more is below). A storage's
 * rows carry the chevron (.srow .v svg 22 px, 12 px after the value). */
#define SET_SQ_PAD_TOP  6       /* .srows .sq: padding 6px 28px 14px */
#define SET_SQ_PAD_BOT  14
#define SET_SQ_H        60      /* 6 + 40 + 14 */
#define SET_BOX_Y       166     /* .srows: top 166px, height 788px (border box), padding 10px */
#define SET_BOX_H       788
#define SET_BOX_PAD     10
#define SET_FADE_TOP_PC 6       /* .srows mask-image: 6 %, 88 % */
#define SET_FADE_BOT_PC 12
#define SET_CHEV_GAP    12      /* .srow .v: gap 12px */
static inline int set_list_row_y(unsigned i, int scroll)
{
	return SET_ROWS_Y + SET_SQ_H + SET_GAP + (int)i * (set_pos().row_h + SET_GAP) - scroll;
}
static inline int set_list_scroll(unsigned pos)
{
	const int foot = SET_BOX_PAD + SET_SQ_H + SET_GAP + (int)pos * (set_pos().row_h + SET_GAP) + set_pos().row_h;
	return foot + SET_BOX_PAD - SET_BOX_H > 0 ? foot + SET_BOX_PAD - SET_BOX_H : 0;
}
/* more below (.srows.more) and scrolled (.srows.less) for n rows scrolled by scroll */
static inline bool set_list_more(unsigned n, int scroll)
{
	const int height = 2 * SET_BOX_PAD + SET_SQ_H + (int)n * (set_pos().row_h + SET_GAP);
	return scroll + SET_BOX_H < height - 1;
}

/* A storage's title in the preview (slPreview): its name (Title, wrapped in the column), the note, the cover (192 px,
 * the card radius; .stcov's margin-top 4px collapses into the drawing's 28: the cover at the drawing's top,
 * observed), then Size and Plays from as Storage's facts, 32 px under the cover. A storage with no titles: its label,
 * "No titles on this storage.", nothing drawn. */
#define SET_LIST_FACTS  2
struct set_list_lay { int note_top, vis_y, fact_top[SET_LIST_FACTS]; };
static inline void set_list_layout(unsigned head_lines, unsigned note_lines, unsigned cover, struct set_list_lay *o)
{
	const struct set_pos p = set_pos();
	const int extra = ((int)(head_lines ? head_lines : 1) - 1) * (int)ui_styles[UI_TITLE].line;
	o->note_top = p.note_top + extra;
	o->vis_y = o->note_top + (int)note_lines * (int)ui_styles[UI_LABEL].line + SET_VIS_GAP;
	for (unsigned i = 0; i < SET_LIST_FACTS; i++)
		o->fact_top[i] = o->vis_y + (int)cover + SET_FACTS_GAP +
		                 (int)i * ((int)ui_styles[UI_LABEL].line + SET_FACT_GAP);
}
static inline const char *set_list_note(bool ro, bool empty)
{
	return empty ? "No titles on this storage." : ro ? "Plays from here. NTFS is never written, so it cannot be deleted here."
	                                                 : "Plays from here.";
}
/* The panel's note of a listed game (slPreview): the run's for the one ariel_copy works on ("Copying to console
 * storage: 33%.", "Paused while playing.", "Deleting from console storage."), else set_list_note's. Every listed title
 * plays from the storage that lists it: the Storage model lists a title once, on the storage of its library folder
 * (DESIGN.md "Not drawn": a second copy is listed nowhere), so the prototype's "Plays from <other>; this is a second
 * copy." never comes. */
static inline const char *set_list_game_note(const struct settings *s, unsigned r, const struct set_game *gm)
{
	if (gm && set_game_busy(s, gm) && s->copy_note[0])
		return s->copy_note;
	if (gm && gm->bad[0]) {                 /* a damaged title: why, and why it is only here */
		static char note[200];
		snprintf(note, sizeof note, "%s: it cannot be played, so it is not in the Library.%s", gm->bad,
		         r < SET_ROWS_MAX && s->store_ro[r] ? " NTFS is never written, so it cannot be deleted here." : "");
		return note;
	}
	return set_list_note(r < SET_ROWS_MAX && s->store_ro[r], !gm);
}

/* The part [x0, x1) px of a pill bar from bl to br px, y0 to y0 + hh: its share of the left end, of the straight
 * middle and of the right end; an end's share is the baked end cut to it (the atlas's texels 1:1). */
static inline void set_bar_part_k(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned kl, int bl,
                                  int br, int y0, int hh, int x0, int x1, const float c[4]);
static inline void set_bar_part(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int bl, int br,
                                int y0, int hh, int x0, int x1, const float c[4])
{
	set_bar_part_k(L, f, g, PS_BAR_L, bl, br, y0, hh, x0, x1, c);
}
/* The same for the pill bar of ends kl / kl + 1 (PS_BAR_L: Storage's, PS_FBAR_L: the copy's progress). */
static inline void set_bar_part_k(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned kl, int bl,
                                  int br, int y0, int hh, int x0, int x1, const float c[4])
{
	bar_part_in(&L->img, &L->under, f, g, kl, bl, br, y0, hh, x0, x1, c);
}

/* One of Settings' rows at design y: the fill (the focused one's ring 10 px outside it), the label, the value
 * right-aligned at the padding (cut to what the label leaves), the chevron after it when chev (12 px, 22 px; in the
 * value's colour). */
/* Settings > Power's question in the rows' place (home.html layoutSet with set.pw; DESIGN.md "Power", Settings): the
 * question's lines (.sq: Title, wrapped to the rows' text width at a screen h lines tall) from q_top, then the two
 * answers as rows, SET_GAP apart, the safe one first; once sent (POWER_SENT) the one line and no row. The panel's
 * heading and note are the focused answer's (launcher/settings.h set_power_panel). open: the title open behind
 * Home's name (NULL: none). */
#define SET_PW_Q_LINES  4
struct set_pw_lay {
	unsigned nq, nrow;
	char ql[SET_PW_Q_LINES][200];
	int q_top, row_y[POWER_ASK_ROWS];
	const char *lab[POWER_ASK_ROWS];
	char head[64], note[400];
};
static inline void set_pw_layout(const struct ui_font *f, const struct power *p, const char *open, unsigned h,
                                 struct set_pw_lay *o)
{
	const unsigned a = p->act < POWER_NACTS ? p->act : 0;
	char q[400];
	if (p->at == POWER_SENT)
		snprintf(q, sizeof q, "%s", power_sent[a]);
	else
		power_question(a, open, q, sizeof q);
	o->nq = notice_wrap(f, UI_TITLE, q, (int)((long)(SET_ROW_W - 2 * SET_ROW_PAD_X) * (long)h / 1080), o->ql, SET_PW_Q_LINES);
	o->q_top = SET_ROWS_Y + SET_SQ_PAD_TOP;
	o->nrow = p->at == POWER_SENT ? 0 : POWER_ASK_ROWS;
	const int y = SET_ROWS_Y + SET_SQ_PAD_TOP + (int)o->nq * (int)ui_styles[UI_TITLE].line + SET_SQ_PAD_BOT + SET_GAP;
	for (unsigned k = 0; k < POWER_ASK_ROWS; k++)
		o->row_y[k] = y + (int)k * (set_pos().row_h + SET_GAP);
	o->lab[0] = open && open[0] ? POWER_SAFE_OPEN : POWER_SAFE;
	o->lab[1] = power_label[a];
	set_power_panel(p, open, o->head, sizeof o->head, o->note, sizeof o->note);
}

/* A storage's titles' Delete question in the rows' place (home.html layoutSet with set.sl.del: `<div class="sq">Delete
 * <title>?</div>` and ROW("Keep"), ROW("Delete"); DESIGN.md "Storage": "Confirm asks "Delete <title>?" in place of the
 * rows (Keep focused)"): laid out as Power's question (the same .sq and rows): the question's lines from q_top, the two
 * rows SET_GAP apart. The panel's heading and note: launcher/settings.h set_del_panel, and with Delete focused what the
 * folder holds besides the title (nest_fit), in the lines that leave the cover above the panel's source line. */
#define SET_DEL_COVER 192       /* home.html .stcov: 192 x 192 */
struct set_del_lay {
	unsigned nq;
	char ql[SET_PW_Q_LINES][200];
	int q_top, row_y[SET_DEL_ROWS];
	bool off;                       /* Delete cannot run yet, or at all: value says why */
	const char *value;
	char head[200], note[NEST_TEXT];
};
static inline void set_del_layout(const struct ui_font *f, const struct settings *s, unsigned r, const struct set_game *gm,
                                  unsigned sel, unsigned h, struct set_del_lay *o)
{
	char q[200];
	snprintf(q, sizeof q, "Delete %s?", gm ? gm->name : "");
	o->nq = notice_wrap(f, UI_TITLE, q, (int)((long)(SET_ROW_W - 2 * SET_ROW_PAD_X) * (long)h / 1080), o->ql, SET_PW_Q_LINES);
	o->q_top = SET_ROWS_Y + SET_SQ_PAD_TOP;
	const int y = SET_ROWS_Y + SET_SQ_PAD_TOP + (int)o->nq * (int)ui_styles[UI_TITLE].line + SET_SQ_PAD_BOT + SET_GAP;
	for (unsigned k = 0; k < SET_DEL_ROWS; k++)
		o->row_y[k] = y + (int)k * (set_pos().row_h + SET_GAP);
	o->off = gm && !set_nest_ready(s, gm);
	o->value = gm ? set_nest_value(s, gm) : "";
	char base[400], head[3][200];
	set_del_panel(s, r, gm, sel, o->head, sizeof o->head, base, sizeof base);
	const struct set_pos p = set_pos();
	const int w = (int)((long)p.note_w * (long)h / 1080);
	const unsigned nh = notice_wrap(f, UI_TITLE, o->head, w, head, 3);
	const int room = p.src_top - SET_DEL_COVER - SET_VIS_GAP - (p.note_top + (int)(nh ? nh - 1 : 0) * (int)ui_styles[UI_TITLE].line);
	const unsigned nl = (unsigned)(room / (int)ui_styles[UI_LABEL].line);
	const bool named = sel == 1 && gm && nest_ready(&s->nest, gm->dir);
	nest_fit(f, base, named ? &s->nest : NULL, w, nl < SET_NOTE_LINES ? nl : SET_NOTE_LINES, o->note);
}

/* A row's value box (screen px from the row's left at ox + S(rx0)): from after the label and the gap to the right
 * padding (less the chevron's place). The value's span: how much wider than its box it is (0: it fits). */
static inline int set_row_room(const struct ui_font *f, unsigned h, int rw, const char *label, bool chev)
{
	const int chev_w = chev ? PS_CHEV_R_PX + SET_CHEV_GAP : 0;
	return (int)((long)(rw - 2 * SET_ROW_PAD_X - SET_ROW_VGAP - chev_w) * (long)h / 1080) - ui_text_width(f, UI_BODY, label);
}
static inline int set_row_span(const struct ui_font *f, unsigned h, int rw, const char *label, const char *value, bool chev)
{
	const int d = ui_text_width(f, UI_BODY, value) - set_row_room(f, h, rw, label, chev);
	return d > 0 ? d : 0;
}

/* The rows' order of drawing: the j-th of n is row j, but the focused one is the last: no row is over its ring, which is wider than the gap
 * between them. on: its number; n or more: none is focused */
static unsigned set_row_ctl;                    /* the tests' control: 1, each in its place */
static inline unsigned set_row_last(unsigned j, unsigned n, unsigned on)
{
	return on >= n || set_row_ctl ? j : j + 1 == n ? on : j + (j >= on);
}

/* One row: the fill, the ring when focused, the label, the value right-aligned at the padding, the chevron. A value
 * wider than its box (launcher/slide.h) starts at the box's left less slide px (0 .. its span), kept to the box and
 * faded over SLIDE_FADE px on each side where text is hidden (ui.h ui_hclip); never cut with "...". */
static inline void set_row_at(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                              int rx0, int rw, int y, bool on, const float fill[4], const float ring[4], const char *label,
                              const char *value, const float lc[4], const float vc[4], bool chev, int slide)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const struct set_pos p = set_pos();
	const int x0 = ox + S(rx0), y0 = S(y), w = S(rx0 + rw) - S(rx0),
	          hh = S(y + p.row_h) - y0;
	ps_nine(L, f, g, PS_SROW, 0, x0, y0, w, hh, fill);
	if (on) {
		const int o = SET_RING_OFF + PS_SROW_RING_W;
		const int rx = ox + S(rx0 - o), ry = S(y - o);
		ps_nine(L, f, g, PS_SROW_RING, S(y - o + PS_SROW_RING_W) - ry, rx, ry,
		        ox + S(rx0 + rw + o) - rx, S(y + p.row_h + o) - ry, ring);
	}
	const int base = S(ui_baseline(f, UI_BODY, y + SET_ROW_PAD_Y));
	ui_text(&L->over, f, UI_BODY, ox + S(rx0 + SET_ROW_PAD_X), base, label, lc);
	const int chev_w = chev ? PS_CHEV_R_PX + SET_CHEV_GAP : 0;
	/* px: the atlas's widths are the screen's */
	const int right = ox + S(rx0 + rw - SET_ROW_PAD_X - chev_w), span = set_row_span(f, h, rw, label, value, chev);
	if (span && (slide_ctl & SLIDE_CTL_ELLIPSIS)) {        /* the test's control: the old cut */
		char v[200];
		fit_text(f, UI_BODY, value, set_row_room(f, h, rw, label, chev), v, sizeof v);
		ui_text(&L->over, f, UI_BODY, right - ui_text_width(f, UI_BODY, v), base, v, vc);
	} else if (!span)
		ui_text(&L->over, f, UI_BODY, right - ui_text_width(f, UI_BODY, value), base, value, vc);
	else {
		const int left = (slide_ctl & SLIDE_CTL_BOX_ON_LABEL) ? ox + S(rx0 + SET_ROW_PAD_X)
		                 : right - set_row_room(f, h, rw, label, chev), off = slide < 0 ? 0 : slide > span ? span : slide;
		const unsigned first = L->over.n;
		ui_text(&L->over, f, UI_BODY, left - off, base, value, vc);
		ui_hclip(&L->over, first, left, right, off > 0 ? S(SLIDE_FADE) : 0, off < span ? S(SLIDE_FADE) : 0);
	}
	if (chev)
		ps_draw(L, g, PS_CHEV_R, ox + S(rx0 + rw - SET_ROW_PAD_X - PS_CHEV_R_PX),
		        S(y + (p.row_h - PS_CHEV_R_PX) / 2), vc);
#undef S
}
static inline void set_row_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                int y, bool on, const float fill[4], const float ring[4], const char *label,
                                const char *value, const float lc[4], const float vc[4], bool chev)
{
	set_row_at(L, f, g, h, ox, SET_ROWS_X, SET_ROW_W, y, on, fill, ring, label, value, lc, vc, chev, 0);
}

/* Options' menu (flat: the prototype's blur, shadow and 160 ms opening are polish, later): what the page drew under its
 * box (each list from its index in from on: the page's scrim, before it, stays) is cut first, as under the power
 * button's menu (launcher/ui.h ui_cut), then the glass and its 1 px
 * edge, each item's label and value (Label; the focused item's fill in the focus colour, its text in the ground's;
 * an item that cannot run in dim), the 1 px rule (line) between the storage actions and the title's settings, and
 * while the frame-rate cap is focused, the foot: its 1 px rule and the note (foot, b.nfoot lines; Label, dim). b:
 * popt_box_lay's for these items. */
static inline void page_menu_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                  const unsigned from[3], const struct popt_box *bp, const struct set_opt *o, unsigned no,
                                  unsigned sel, char foot[][200], const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	float glass[4], line[4], ink[4], dim[4], focus[4], ground[4];
	ui_tok_rgba(th->glass_strong, glass);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	const struct popt_box b = *bp;
	const int x = ox + S(b.x), y = S(b.y), w = S(b.x + b.w) - S(b.x), hh = S(b.y + b.h) - y;
	if (!(popt_ctl & POPT_CTL_NO_CUT)) {
		/* only the page's text (over) lies under the box today: the cuts of under and img are guards */
		ui_cut_from(&L->under, (popt_ctl & POPT_CTL_CUT_SCRIM) ? 0 : from[0], x, y, x + w, y + hh);
		ui_cut_from(&L->img, from[1], x, y, x + w, y + hh);
		ui_cut_from(&L->over, from[2], x, y, x + w, y + hh);
	}
	ps_nine(L, f, g, PS_MENU, 0, x, y, w, hh, glass);
	ps_nine(L, f, g, PS_MENU_EDGE, S(PS_EDGE_W) ? S(PS_EDGE_W) : 1, x, y, w, hh, line);
	const int ix = b.x + PS_EDGE_W + POPT_MENU_PAD, iw = b.w - 2 * (PS_EDGE_W + POPT_MENU_PAD);
	const int one = S(POPT_SEP_H) ? S(POPT_SEP_H) : 1;
	if (b.sep_k >= 0) {
		const int ry = popt_item_y(&b, (unsigned)b.sep_k) - POPT_SEP_MY - POPT_SEP_H;
		ui_rect(&L->over, f, ox + S(ix + POPT_SEP_MX), S(ry), S(ix + iw - POPT_SEP_MX) - S(ix + POPT_SEP_MX), one, line);
	}
	if (b.nfoot && ((b.cap_k >= 0 && sel == (unsigned)b.cap_k) || (b.pt_k >= 0 && sel == (unsigned)b.pt_k) ||
	                (popt_ctl & POPT_CTL_FOOT_ALWAYS))) {
		ui_rect(&L->over, f, ox + S(ix), S(b.foot_y), S(ix + iw) - S(ix), one, line);
		const int top = b.foot_y + POPT_SEP_H + POPT_FOOT_PT;
		for (unsigned k = 0; k < b.nfoot; k++)
			ui_text(&L->over, f, UI_LABEL, ox + S(ix + POPT_FOOT_PX),
			        S(ui_baseline(f, UI_LABEL, top + (int)k * (int)ui_styles[UI_LABEL].line)), foot[k], dim);
	}
	for (unsigned k = 0; k < no; k++) {
		const int iy = popt_item_y(&b, k);
		const bool on = k == sel && !o[k].off;
		if (on)
			ps_nine(L, f, g, PS_MENU_IT, 0, ox + S(ix), S(iy), S(ix + iw) - S(ix), S(iy + b.it_h) - S(iy), focus);
		const float *lc = on ? ground : o[k].off ? dim : ink, *vc = on ? ground : dim;
		const int base = S(ui_baseline(f, UI_LABEL, iy + POPT_IT_PAD_Y));
		ui_text(&L->over, f, UI_LABEL, ox + S(ix + POPT_IT_PAD_X), base, o[k].label, lc);
		if (o[k].k == SET_ACT_PATCHES)
			ps_draw(L, g, PS_CHEV_R, ox + S(ix + iw - POPT_IT_PAD_X - PS_CHEV_R_PX), S(iy + (b.it_h - PS_CHEV_R_PX) / 2), vc);
		if (o[k].value[0]) {    /* cut to what the label leaves ("<title> is copying" may be long) */
			char v[200];
			fit_text(f, UI_LABEL, o[k].value,
			         S(iw - 2 * POPT_IT_PAD_X - SET_ROW_VGAP) - ui_text_width(f, UI_LABEL, o[k].label), v, sizeof v);
			ui_text(&L->over, f, UI_LABEL, ox + S(ix + iw - POPT_IT_PAD_X) - ui_text_width(f, UI_LABEL, v), base, v, vc);
		}
	}
#undef S
}

/* The question in the action row's place: its lines (Title, ink), the sizes (Label, dim, up to the message
 * dialog's column), then Settings' rows 740 px wide: the focused one in the focus colour with its ring, the others
 * in glass, one that cannot run dim on glass at 55 % (.srow.off) with why as its value. */
static inline void page_ask_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                 const struct set_ask *a, unsigned sel, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	float glass[4], ink[4], dim[4], focus[4], ground[4], off[4];
	ui_tok_rgba(th->glass, glass);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	memcpy(off, glass, sizeof off);
	off[3] = (float)(((unsigned)(glass[3] * 2048.0f + 0.5f) * 55u + 50u) / 100u) / 2048.0f;
	static struct pask_lay l;
	pask_layout(f, a, h, &l);
	const int x = PASK_X + PASK_PAD_X;
	for (unsigned k = 0; k < l.nq; k++)
		ui_text(&L->over, f, UI_TITLE, ox + S(x),
		        S(ui_baseline(f, UI_TITLE, PASK_Y + (int)k * (int)ui_styles[UI_TITLE].line)), l.ql[k], ink);
	for (unsigned k = 0; k < l.ns; k++)
		ui_text(&L->over, f, UI_LABEL, ox + S(x),
		        S(ui_baseline(f, UI_LABEL, l.sub_y + (int)k * (int)ui_styles[UI_LABEL].line)), l.sl[k], dim);
	const struct set_pos sp = set_pos();
	int y = l.row_y;
	for (unsigned k = 0; k < a->n; k++, y += sp.row_h + PASK_GAP) {
		const bool on = k == sel;
		const struct set_ask_row *r = &a->row[k];
		set_row_at(L, f, g, h, ox, PASK_X, PASK_W, y, on, on ? focus : r->off ? off : glass, focus, r->label, r->value,
		           on ? ground : r->off ? dim : ink, on ? ground : dim, false, 0);
	}
#undef S
}

/* The copy's progress in the action row's place (pcopy_layout): the state line (Title, ink), the track (the line
 * colour) and its fill (ink, the track's ends cut to it: overflow hidden in its rounded box) with the rate at its right
 * (Body, ink, right-aligned), the amount (Label, dim, cut to the message dialog's column), then Cancel copy, a focused
 * Settings row with its ring (none when it cannot be cancelled). ms: the sweeping segment's time. The fill stands at the latest line (the prototype eases it 240 ms between lines; the
 * launcher draws no motion here, as reduced motion and the message dialog's bar, launcher/msg_draw.h). */
static inline void page_copy_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                  const struct copy_view *v, unsigned ms, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	float ink[4], dim[4], focus[4], ground[4], line[4];
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	ui_tok_rgba(th->line, line);
	struct pcopy_lay l;
	pcopy_layout(f, v, &l);
	const int x = PASK_X + PASK_PAD_X;
	char fit[200];
	fit_text(f, UI_TITLE, v->head, S(PASK_W - 2 * PASK_PAD_X), fit, sizeof fit);
	ui_text(&L->over, f, UI_TITLE, ox + S(x), S(ui_baseline(f, UI_TITLE, l.head_top)), fit, ink);
	if (!v->bar) {
		if (!v->no_cancel)
			set_row_at(L, f, g, h, ox, PASK_X, PASK_W, l.pl_top + PASK_SUB_PAD_B, true, focus, focus, PCOPY_CANCEL_D, "", ground, ground,
			           false, 0);
		return;
	}
	const int bl = ox + S(l.track_x0), br = ox + S(l.track_x1), y0 = S(l.bar_top), hh = S(l.bar_top + PS_FBAR_D) - y0;
	set_bar_part_k(L, f, g, PS_FBAR_L, bl, br, y0, hh, bl, br, line);
	if (v->sweep) {                 /* no rate: the launch bar's segment, in its colour */
		int a, b;
		copy_sweep_seg(br - bl, ms, &a, &b);
		if (b > a)
			set_bar_part_k(L, f, g, PS_FBAR_L, bl, br, y0, hh, bl + a, bl + b, focus);
	} else if (l.fill_x1 > l.track_x0)
		set_bar_part_k(L, f, g, PS_FBAR_L, bl, br, y0, hh, bl, ox + S(l.fill_x1), ink);
	ui_text(&L->over, f, UI_BODY, ox + S(l.pct_right) - ui_text_width(f, UI_BODY, v->pct),
	        S(ui_baseline(f, UI_BODY, ui_centre_top(UI_BODY, l.pl_top, PCOPY_PL_H))), v->pct, ink);
	fit_text(f, UI_LABEL, v->amount, S(PASK_SUB_W - 2 * PASK_PAD_X), fit, sizeof fit);
	ui_text(&L->over, f, UI_LABEL, ox + S(x), S(ui_baseline(f, UI_LABEL, l.sub_top)), fit, dim);
	if (!v->no_cancel)
		set_row_at(L, f, g, h, ox, PASK_X, PASK_W, l.row_y, true, focus, focus, PCOPY_CANCEL, "", ground, ground, false, 0);
#undef S
}

/* Settings > Advanced's WGP map (launcher/wgp_draw.h: it draws with set_row_draw, ps_nine and notice_wrap above). */
#include "wgp_draw.h"
/* a title's Patches on its page (launcher/patches.h) */
#include "patches_draw.h"
/* Settings > System's open-source list and licence reader (launcher/about_draw.h: set_row_draw, the storage list's
 * scroll, note_wrap above). */
#include "about_draw.h"
/* Settings > System's System Software page (launcher/update_draw.h) */
#include "update_draw.h"
/* Settings > Debug Settings' Package Installer and Storage's Installation Location (launcher/pkg_draw.h) */
#include "pkg_draw.h"
/* The bell, its counter and its panel (launcher/notif_list_draw.h: the notification list) */
#include "notif_list_draw.h"

/* The banner's Home cue on the launcher's screens (launcher/notif_draw.h): the bell's panel opens on notification id,
 * opened (launcher/notif_list.h nl_cue_open); what was open on the screens closes as when the section changes, the
 * section itself kept. false: nothing to open (no store, or id no longer kept). */
static inline bool ui_open_notif(struct state *s, uint32_t id)
{
	if (!s->nstore || !notif_find(s->nstore, id))
		return false;
	nav_wgp_close(s);
	s->page = s->info = s->pmenu = false;
	s->pask = SET_ACT_NONE;
	s->slist = s->sdel_on = false;
	s->srows = false;
	s->spw.at = POWER_CLOSED;
	s->pwr.at = POWER_CLOSED;
	s->pwr_on = false;
	s->bar_tab = 0;
	s->zone = ZONE_BAR;
	s->bell_on = true;
	s->nlp = true;
	return nl_cue_open(&s->nl, s->nstore, id);
}

/* ---- Settings > Advanced's GPU clock and temperature limit (launcher/gclk_row.h; DESIGN.md "Settings, Advanced (the
 * GPU clock)"; home.html .smenu, CHEV_L and the slider's adjustment) ---- */
#define GCR_MENU_GAP    12      /* home.html layoutSet: the menu's top 12 px under the row */
#define GCR_MENU_PAD    8       /* .smenu: padding 8px, border-radius 22px (PS_MENU), border 1px */
#define GCR_IT_PAD_X    20      /* .smenu .it: padding 8px 20px, border-radius 14px (PS_MENU_IT) */
#define GCR_IT_PAD_Y    8
#define GCR_VIS_GAP     20      /* the limit's drawing: the value (Headline), 20 px, the scale's bar (PS_BAR_D) */
#define GCR_TICK_OUT    6       /* the tested value's tick: 2 px wide, 6 px past the bar each side */
#define GCR_STATUS_GAP  16      /* the clock's status: 16 px under the note */
#define GCR_KEY_GAP     12      /* the scale's numbers 12 px under the bar (Label, dim) */
static inline int gcr_it_h(void) { return 2 * GCR_IT_PAD_Y + (int)ui_styles[UI_BODY].line; }
static inline int gcr_menu_y(int row_y) { return row_y + set_pos().row_h + GCR_MENU_GAP; }
static inline int gcr_menu_h(void) { return 2 * (PS_EDGE_W + GCR_MENU_PAD) + GCLK_NPOINTS * gcr_it_h(); }

/* The clock's list under its row at design y row_y: the five points, the focused one (sel) in the focus colour, the
 * saved one's dot (.chk: 12 px, at the item's right padding). Flat, as Options' menu (the blur and the shadow are
 * polish, later), what Settings drew under its box (each list from its index in from on) cut first, as there. */
static inline void gcr_list_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                 const unsigned from[3], int row_y, unsigned sel, int saved, unsigned ctl,
                                 const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	float glass[4], line[4], ink[4], focus[4], ground[4];
	ui_tok_rgba(th->glass_strong, glass);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	const int bx = SET_ROWS_X, by = gcr_menu_y(row_y), bw = SET_ROW_W, bh = gcr_menu_h(), ih = gcr_it_h();
	const int x = ox + S(bx), y = S(by), w = S(bx + bw) - S(bx), hh = S(by + bh) - y;
	if (!(ctl & GCR_CTL_NO_CUT)) {
		ui_cut_from(&L->under, from[0], x, y, x + w, y + hh);
		ui_cut_from(&L->img, from[1], x, y, x + w, y + hh);
		ui_cut_from(&L->over, from[2], x, y, x + w, y + hh);
	}
	ps_nine(L, f, g, PS_MENU, 0, x, y, w, hh, glass);
	ps_nine(L, f, g, PS_MENU_EDGE, S(PS_EDGE_W) ? S(PS_EDGE_W) : 1, x, y, w, hh, line);
	const int ix = bx + PS_EDGE_W + GCR_MENU_PAD, iw = bw - 2 * (PS_EDGE_W + GCR_MENU_PAD);
	for (unsigned k = 0; k < GCLK_NPOINTS; k++) {
		const int iy = by + PS_EDGE_W + GCR_MENU_PAD + (int)k * ih;
		const bool on = k == sel;
		if (on)
			ps_nine(L, f, g, PS_MENU_IT, 0, ox + S(ix), S(iy), S(ix + iw) - S(ix), S(iy + ih) - S(iy), focus);
		char v[24];
		gcr_mhz_text(GCLK_POINTS[k], v, sizeof v);
		ui_text(&L->over, f, UI_BODY, ox + S(ix + GCR_IT_PAD_X), S(ui_baseline(f, UI_BODY, iy + GCR_IT_PAD_Y)), v,
		        on ? ground : ink);
		if (GCLK_POINTS[k] == saved)
			ps_draw(L, g, PS_DOT, ox + S(ix + iw - GCR_IT_PAD_X - PS_DOT_D), S(iy + (ih - PS_DOT_D) / 2),
			        on ? ground : ink);
	}
#undef S
}

/* A slider's row while it adjusts (home.html: CHEV_L, the value, CHEV, 12 px apart, at the value's place): the row
 * focused, its value v between the two chevrons, in the ground's colour (the limit's, the HUD opacity's). */
static inline void set_adj_row_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h,
                                    int ox, int y, const float focus[4], const char *label, const char *v,
                                    const float lc[4])
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	set_row_draw(L, f, g, h, ox, y, true, focus, focus, label, "", lc, lc, false);
	const int rh = set_pos().row_h, cy = S(y + (rh - PS_CHEV_R_PX) / 2);
	const int xr = ox + S(SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X - PS_CHEV_R_PX);
	ps_draw(L, g, PS_CHEV_R, xr, cy, lc);
	const int xv = xr - S(SET_CHEV_GAP) - ui_text_width(f, UI_BODY, v);
	ui_text(&L->over, f, UI_BODY, xv, S(ui_baseline(f, UI_BODY, y + SET_ROW_PAD_Y)), v, lc);
	ps_draw(L, g, PS_CHEV_L, xv - S(SET_CHEV_GAP + PS_CHEV_R_PX), cy, lc);
#undef S
}

/* The limit's row while it adjusts: its value c as the slider's. */
static inline void gcr_adj_row_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h,
                                    int ox, int y, const float focus[4], const char *label, int c, const float lc[4])
{
	char v[24];
	gcr_limit_text(c, v, sizeof v);
	set_adj_row_draw(L, f, g, h, ox, y, focus, label, v, lc);
}

/* The limit's drawing in the panel from design y vis_y: the value c in Headline, in its risk colour (ink while
 * neutral); under it the scale 65..100 (Storage's bar: the track in the line token, 65 to c filled, dim up to 85 and
 * the risk colour past it), the tested value's tick in ink, and 65, 85, 100 under the bar (Label, dim). */
static inline void gcr_limit_vis(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                 int vis_y, int c, unsigned ctl, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const struct set_pos p = set_pos();
	float line[4], ink[4], dim[4], risk[4];
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	const bool hot = gcr_risk_rgba(c, ctl, risk);
	char v[24];
	gcr_limit_text(c, v, sizeof v);
	ui_text(&L->over, f, UI_HEADLINE, ox + S(p.text_x), S(ui_baseline(f, UI_HEADLINE, vis_y)), v, hot ? risk : ink);
	const int bar_y = vis_y + (int)ui_styles[UI_HEADLINE].line + GCR_VIS_GAP;
	const int bl = ox + S(p.text_x), br = ox + S(p.text_x + p.note_w), by = S(bar_y), bh = S(bar_y + PS_BAR_D) - by;
	const int span = GCLK_LIMIT_MAX - GCLK_LIMIT_MIN;
#define GX(t) (bl + (int)lround((double)((t) - GCLK_LIMIT_MIN) * (br - bl) / span))
	const int cc = c < GCLK_LIMIT_MIN ? GCLK_LIMIT_MIN : c > GCLK_LIMIT_MAX ? GCLK_LIMIT_MAX : c;
	ps_pill(L, f, g, PS_BAR_L, bl, br, by, by + bh, 0, line);
	set_bar_part(L, f, g, bl, br, by, bh, bl, GX(cc < GCR_TESTED_C ? cc : GCR_TESTED_C), dim);
	if (hot)
		set_bar_part(L, f, g, bl, br, by, bh, GX(GCR_TESTED_C), GX(cc), risk);
	const int tx = GX(GCR_TESTED_C);
	ui_rect(&L->under, f, tx - S(1), S(bar_y - GCR_TICK_OUT), S(2) ? S(2) : 1, S(bar_y + PS_BAR_D + GCR_TICK_OUT) - S(bar_y - GCR_TICK_OUT), ink);
	const int base = S(ui_baseline(f, UI_LABEL, bar_y + PS_BAR_D + GCR_TICK_OUT + GCR_KEY_GAP));
	char k[3][8];
	snprintf(k[0], sizeof k[0], "%d", GCLK_LIMIT_MIN);
	snprintf(k[1], sizeof k[1], "%d", GCR_TESTED_C);
	snprintf(k[2], sizeof k[2], "%d", GCLK_LIMIT_MAX);
	ui_text(&L->over, f, UI_LABEL, bl, base, k[0], dim);
	ui_text(&L->over, f, UI_LABEL, tx - ui_text_width(f, UI_LABEL, k[1]) / 2, base, k[1], dim);
	ui_text(&L->over, f, UI_LABEL, br - ui_text_width(f, UI_LABEL, k[2]), base, k[2], dim);
#undef GX
#undef S
}

/* The rail (the current category in the line token, ink; focused: the focus colour, the ground's ink; the others
 * dim, no fill), the category's rows (glass, 70 % of it while the rail has the focus; the focused row in the focus
 * colour with the ring), the preview of the focused row (the rail's focus: its first row), the hints. Flat glass:
 * the blur is a later step. The preview's drawing (home.html sp-vis) is drawn for Storage only (storeVis). */
/* Settings' row i of category cur carries the chevron: a storage, Advanced's WGP map and GPU clock, Power's actions
 * where they can run, System's contributors and open-source software with entries listed. */
static inline bool set_row_chev(const struct settings *st, unsigned cur, unsigned i, bool pwr_can, bool upd)
{
	return (cur == st->sys_cat && i == st->sw_row && upd) || cur == st->store_cat || cur == st->dbg_cat || (cur == st->adv_cat && i != st->glim_row) || (cur == st->power_cat && pwr_can) ||
	       (cur == st->sys_cat && i == st->oss_row && st->about && st->about->nproj) ||
	       (cur == st->sys_cat && i == st->by_row && about_list_n(st->about, ABOUT_PEOPLE));
}

/* The span of the focused Settings row's value (launcher/slide.h: px wider than its box; 0: it fits, or no plain row
 * has the focus: the rail, a list, a question, the WGP map, an adjustment, the open-source list or reader). */
static inline int settings_slide_span(const struct ui_font *f, unsigned h, const struct state *s)
{
	const struct settings *st = s->set;
	if (!st || s->sec != SEC_SETTINGS || s->zone != ZONE_CONTENT || !s->srows || s->scat >= st->ncat || s->page ||
	    s->slist || s->spw.at != POWER_CLOSED || s->pwr.at != POWER_CLOSED || s->gcr.list || s->gcr.adj || s->hudo.adj ||
	    s->nset.adj || s->about.at != ABOUT_ROWS || s->upp.open || s->pkg_game || s->pks.open || s->pkl.open || pkg_loc_sel(s) || (s->scat == st->adv_cat && s->wgp && s->wgp->open))
		return 0;
	const struct set_cat *c = &st->cat[s->scat];
	if (s->srow >= c->n)
		return 0;
	return set_row_span(f, h, SET_ROW_W, c->row[s->srow].label, c->row[s->srow].value,
	                    set_row_chev(st, s->scat, s->srow, s->pwr_can, s->upd != NULL));
}

static inline void settings_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h,
                                  int ox, const struct title *t, unsigned nt, const struct state *s,
                                  const struct ui_theme *th)
{
	const struct settings *st = s->set;
	if (!st || !st->ncat)
		return;
	const unsigned p0[3] = { L->under.n, L->img.n, L->over.n };    /* Settings' own quads from here on */
	float glass[4], line[4], ink[4], dim[4], focus[4], ground[4];
	ui_tok_rgba(th->glass, glass);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	const unsigned cur = s->scat < st->ncat ? s->scat : 0;
	const struct set_cat *c = &st->cat[cur];
	const bool content = s->zone == ZONE_CONTENT, rail = content && !s->srows, rows = content && s->srows;
	const struct set_pos p = set_pos();
	static struct pkd_view pv;      /* the Package Installer's pages, or Storage's row "Installation Location" (pv.stor) */
	const bool pv_on = pkd_view_make(s, &pv), pk = pv_on && !pv.stor;
	if (pk && pv.own) {             /* the installer has its own left list */
		pkd_page(L, f, g, h, ox, s, &pv, th);
		return;
	}
#define S(v) ((int)((long)(v) * (long)h / 1080))
	for (unsigned i = 0; i < st->ncat; i++) {
		const int y = set_cat_y(i);
		if (i == cur)
			ps_nine(L, f, g, PS_SROW, 0, ox + S(SET_RAIL_X), S(y), S(SET_RAIL_X + SET_RAIL_W) - S(SET_RAIL_X),
			        S(y + p.cat_h) - S(y), rail ? focus : line);
		ui_text(&L->over, f, UI_BODY, ox + S(SET_RAIL_X + SET_CAT_PAD_X), S(ui_baseline(f, UI_BODY, y + SET_CAT_PAD_Y)),
		        st->cat[i].name, i != cur ? dim : rail ? ground : ink);
	}
	if (pk) {               /* the location's choices from Storage, Game's page: in the rows' place (launcher/pkg_draw.h) */
		pkd_page(L, f, g, h, ox, s, &pv, th);
		return;
	}
	float rest[4], off[4];          /* off: a row that cannot run or is empty (.srow.off: glass at 55 %) */
	memcpy(rest, glass, sizeof rest);
	memcpy(off, glass, sizeof off);
	off[3] = (float)(((unsigned)(glass[3] * 2048.0f + 0.5f) * 55u + 50u) / 100u) / 2048.0f;
	if (!rows)
		rest[3] = (float)(((unsigned)(glass[3] * 2048.0f + 0.5f) * SET_UNFOCUSED + 50u) / 100u) / 2048.0f;
	const unsigned fr = rows && s->srow < c->n ? s->srow : 0;
	const bool store = cur == st->store_cat;
	const bool list = store && rows && s->slist && fr < SET_ROWS_MAX;
	/* a storage's titles: the focused one (its place lpos), and its Delete question in the rows' place */
	const unsigned lpos = list ? set_list_pos(st, fr, s->slgame) : 0;
	/* the question names the title it was opened on (set_del_index), never the one now at the list's focus index */
	const int dgi = list && s->sdel_on ? set_del_index(st, s, 0) : -1;
	const bool sdel = dgi >= 0;
	const struct set_game *gm = sdel ? &st->game[dgi] : list && st->nord[fr] ? &st->game[st->ord[fr][lpos]] : NULL;
	const unsigned dsel = s->sdel_sel < SET_DEL_ROWS ? s->sdel_sel : 0;
	static struct set_del_lay dl;
	if (sdel) {
		set_del_layout(f, st, fr, gm, dsel, h, &dl);
		for (unsigned k = 0; k < dl.nq; k++)
			ui_text(&L->over, f, UI_TITLE, ox + S(SET_ROWS_X + SET_ROW_PAD_X),
			        S(ui_baseline(f, UI_TITLE, dl.q_top + (int)k * (int)ui_styles[UI_TITLE].line)), dl.ql[k], ink);
		for (unsigned j = 0; j < SET_DEL_ROWS; j++) {
			const unsigned k = set_row_last(j, SET_DEL_ROWS, dsel);
			const bool on = k == dsel, no = k == 1 && dl.off;
			set_row_draw(L, f, g, h, ox, dl.row_y[k], on, on ? focus : no ? off : rest, focus, set_del_label[k],
			             k == 1 ? dl.value : "", on ? ground : no ? dim : ink, on ? ground : dim, false);
		}
	}
	/* Advanced: the WGP map open in the rows' place (launcher/wgp_draw.h wgd_map) */
	const bool adv = cur == st->adv_cat;
	const struct wgp_view *wv = adv ? s->wgp : NULL;
	const bool wmap = rows && wv && wv->open;
	/* Power: its rows carry the chevron (ok asks); where the system cannot be signalled they are off (dim, why as
	 * the value, no chevron, no focus). Its question takes the rows' place: the lines in Title, the two answers; the
	 * WGP map's Restart now asks the same question over the map */
	const bool power = cur == st->power_cat, pw_off = power && !s->pwr_can;
	const bool upage = upp_on(s);           /* System Software's page (launcher/update_screen.h), its rows */
	struct upp_row uw[UPP_ROWS];
	const char *const uver = st->about ? st->about->version : "";
	const unsigned un = !upage ? 0 : upp_rows(s->upd, s->upd_on, uver, s->pwr_can, uw);
	struct upp_ui uu = s->upp;
	uu.ask = uu.ask && upage && upp_ask_stands(s->upd, ui_title_open(s));       /* as upp_nav closes it */
	uu.sel = uu.ask ? (uu.sel ? 1 : 0) : s->upp.ask ? 0 : un && uu.sel >= un ? un - 1 : uu.sel;
	const bool asking = (power || wmap || upage) && rows && s->spw.at != POWER_CLOSED;
	static struct set_pw_lay pl;
	if (asking) {
		set_pw_layout(f, &s->spw, ui_open_name(s, t, nt), h, &pl);
		for (unsigned k = 0; k < pl.nq; k++)
			ui_text(&L->over, f, UI_TITLE, ox + S(SET_ROWS_X + SET_ROW_PAD_X),
			        S(ui_baseline(f, UI_TITLE, pl.q_top + (int)k * (int)ui_styles[UI_TITLE].line)), pl.ql[k], ink);
		for (unsigned j = 0; j < pl.nrow; j++) {
			const unsigned k = set_row_last(j, pl.nrow, s->spw.sel < POWER_ASK_ROWS ? s->spw.sel : 0);
			const bool on = k == (s->spw.sel < POWER_ASK_ROWS ? s->spw.sel : 0);
			set_row_draw(L, f, g, h, ox, pl.row_y[k], on, on ? focus : rest, focus, pl.lab[k], "", on ? ground : ink,
			             on ? ground : dim, false);
		}
	}
	if (wmap && !asking)
		wgd_map(L, f, g, h, ox, wv, s->pwr_can, rows, th);
	/* Advanced's GPU clock list open under its row (the rows it covers not drawn: the list's glass would show their
	 * text through it), the temperature limit adjusting (launcher/gclk_row.h) */
	const bool glist = adv && rows && !wmap && !asking && s->gcr.list && fr == st->gclk_row;
	const bool gadj = adv && rows && !wmap && !asking && s->gcr.adj && fr == st->glim_row;
	/* the HUD opacity, size or position adjusting (its own row) */
	const unsigned hrow = s->hudo.kind == HUDSET_SIZE ? st->huds_row : s->hudo.kind == HUDSET_POSITION ? st->hudp_row
	                    : st->hudo_row;
	const bool hadj = cur == st->perf_cat && rows && s->hudo.adj && fr == hrow;
	/* a Notifications row adjusting (its own row: row k the setting k) */
	const bool nadj = cur == st->notif_cat && rows && s->nset.adj && fr == s->nset.kind;
	/* System's contributors' or open-source list or a licence's text in the rows' place (launcher/about_draw.h); the
	 * text read and wrapped once when it opens (about_text_sync: cached after) */
	const struct about_data *ad = cur == st->sys_cat && rows ? st->about : NULL;
	const bool apeople = s->about.list == ABOUT_PEOPLE;
	const unsigned anp = about_list_n(ad, s->about.list), asel = s->about.sel < anp ? s->about.sel : 0;
	const bool alist = anp && s->about.at == ABOUT_LIST, atext = anp && !apeople && s->about.at == ABOUT_TEXT;
	const struct about_project *ap = !apeople && (alist || atext) ? &ad->proj[asel] : NULL;
	const struct about_contributor *acn = apeople && alist ? &ad->contrib[asel] : NULL;
	if (alist)
		about_list_draw(L, f, g, h, ox, ad, s->about.list, asel, rest, focus, ink, dim, ground);
	if (atext) {
		const bool ok = about_text_sync(f, h, ap->path);
		const unsigned mx = about_max_top(ok ? about_txt.n : 0);
		about_text_draw(L, f, h, ox, ap, ok, s->about.top < mx ? s->about.top : mx, ink, dim, line);
	}
	if (upage && !asking)
		upp_rows_draw(L, f, g, h, ox, s->upd, &uu, uw, uu.ask ? 2 : un, rest, focus, ink, dim, ground);
	/* Storage's first row, over its storages (launcher/pkg_screen.h pkl_storage): no row of theirs has the focus with it */
	const bool loc = pv_on && pv.stor, locf = loc && rows && s->sloc;
	const int low = loc ? PKD_LOC_H : 0;
	if (loc)
		set_row_draw(L, f, g, h, ox, set_row_y(0), locf, locf ? focus : rest, focus, PKS_LOCATION, pv.value, locf ? ground : ink, locf ? ground : dim, true);
	if (!list && !asking && !wmap && !alist && !atext && !upage)
		for (unsigned j = 0; j < c->n; j++) {
			const unsigned i = set_row_last(j, c->n, rows && !locf ? fr : c->n);
			const bool on = rows && i == fr && !locf;
			if (glist && i > fr && !(s->gcr.ctl & GCR_CTL_ROWS_UNDER))
				continue;
			if (gadj && on) {
				gcr_adj_row_draw(L, f, g, h, ox, set_row_y(i), focus, c->row[i].label, s->gcr.lim, ground);
				continue;
			}
			if (hadj && on) {
				char v[16];
				hudset_text(s->hudo.kind, s->hudo.val, v, sizeof v);
				set_adj_row_draw(L, f, g, h, ox, set_row_y(i), focus, c->row[i].label, v, ground);
				continue;
			}
			if (nadj && on) {
				char v[24];
				uset_text(&nset_defs[s->nset.kind < NSET_N ? s->nset.kind : 0], s->nset.val, v, sizeof v);
				set_adj_row_draw(L, f, g, h, ox, set_row_y(i), focus, c->row[i].label, v, ground);
				continue;
			}
			float risk[4];
			const bool lim = adv && i == st->glim_row && !on && gcr_risk_rgba(st->gcr.limit, s->gcr.ctl, risk);
			/* the focused row's value slides when it does not fit (launcher/slide.h; s->slide from the launcher) */
			set_row_at(L, f, g, h, ox, SET_ROWS_X, SET_ROW_W, set_row_y(i) + low, on, on ? focus : rest, focus, c->row[i].label,
			           c->row[i].value, on ? ground : pw_off ? dim : ink, on ? ground : lim ? risk : dim,
			           set_row_chev(st, cur, i, s->pwr_can, s->upd != NULL), on ? s->slide : 0);
		}
	if (glist)
		gcr_list_draw(L, f, g, h, ox, p0, set_row_y(fr), s->gcr.sel, st->gcr.mhz, s->gcr.ctl, th);
	if (list && !sdel) {
		/* a storage's titles: the storage's name (Title, as a question's line), its titles, scrolled, clipped to the
		 * rows' box and faded past its ends; "No titles on this storage" (dim, glass at 55 %: .srow.off); the value of
		 * the title ariel_copy works on is the run's ("Copying 33%": set_list_value) */
		const unsigned n = st->nord[fr];
		const int scroll = set_list_scroll(lpos);
		const unsigned c_under = L->under.n, c_img = L->img.n, c_over = L->over.n;
		ui_text(&L->over, f, UI_TITLE, ox + S(SET_ROWS_X + SET_ROW_PAD_X),
		        S(ui_baseline(f, UI_TITLE, SET_ROWS_Y + SET_SQ_PAD_TOP - scroll)), c->row[fr].label, ink);
		if (!n) {
			set_row_draw(L, f, g, h, ox, set_list_row_y(0, scroll), false, off, focus, "No titles on this storage", "",
			             dim, dim, false);
		}
		for (unsigned j = 0; j < n; j++) {
			const unsigned i = set_row_last(j, n, lpos), k = st->ord[fr][i];
			const bool on = i == lpos;
			/* a damaged title's name is its folder's, of any length: cut to what its value leaves */
			char fit[200];
			const char *name = st->game[k].name;
			if (st->game[k].bad[0]) {
				fit_text(f, UI_BODY, name, S(SET_ROW_W - 2 * SET_ROW_PAD_X - SET_ROW_VGAP) -
				         ui_text_width(f, UI_BODY, set_list_value(st, k)), fit, sizeof fit);
				name = fit;
			}
			set_row_draw(L, f, g, h, ox, set_list_row_y(i, scroll), on, on ? focus : rest, focus, name,
			             set_list_value(st, k), on ? ground : ink, on ? ground : dim, false);
		}
		const int b0 = S(SET_BOX_Y), b1 = S(SET_BOX_Y + SET_BOX_H);
		ui_clip(&L->under, c_under, b0, b1);
		ui_clip(&L->img, c_img, b0, b1);
		ui_clip(&L->over, c_over, b0, b1);
		const bool more = set_list_more(n ? n : 1, scroll), less = scroll > 0;
		if (more || less) {
			/* the fades' lengths: 6 % and 12 % of the box, to whole lines; a side without its fade lies far out */
			const int ft = S(SET_BOX_H * SET_FADE_TOP_PC / 100), fb = S(SET_BOX_H * SET_FADE_BOT_PC / 100);
			const int m0 = less ? b0 : b0 - (int)h, m1 = more ? b1 : b1 + (int)h;
			ui_mask(&L->under, c_under, m0, ft, m1, fb);
			ui_mask(&L->img, c_img, m0, ft, m1, fb);
			ui_mask(&L->over, c_over, m0, ft, m1, fb);
		}
	}
	/* the preview: the focused row's (on the rail, the category's first); in a storage's titles, the focused title */
	const bool locp = loc && (locf || !rows);       /* Installation Location's: the rail's too, it is the first row */
	if (locp) {
		struct pkd_ink k;
		pkd_inks(&k, th, false);
		pkd_panel_draw(L, f, g, h, ox, NULL, &pv.p, false, 0, &k);
	} else if (c->n) {
		const struct set_row *r = &c->row[fr];
		const int x = ox + S(SET_PREV_X), y = S(SET_PREV_Y), w = S(SET_PREV_X + SET_PREV_W) - S(SET_PREV_X),
		          hh = S(SET_PREV_Y + SET_PREV_H) - y;
		ps_nine(L, f, g, PS_SHEET, 0, x, y, w, hh, glass);
		ps_nine(L, f, g, PS_SHEET_EDGE, S(SET_PREV_BORDER) ? S(SET_PREV_BORDER) : 1, x, y, w, hh, line);
		char head[3][200], lines[SET_NOTE_LINES][200];
		/* Advanced's panel (launcher/wgp_screen.h): the row's (the map closed), or the map's focused part */
		static struct wgs_panel wp;
		const bool wpanel = adv && wv && !asking && (wmap || fr == st->wgp_row);
		/* the GPU clock's and the limit's panels (launcher/gclk_row.h): the limit's note for the value shown */
		const bool gclk = adv && !asking && !wmap && fr == st->gclk_row, glim = adv && !asking && !wmap && fr == st->glim_row;
		static char gnote[sizeof c->row[0].note];
		if (glim)
			gcr_limit_note(&st->gcr, gadj ? s->gcr.lim : st->gcr.limit, s->gcr.ctl, gnote, sizeof gnote);
		if (wpanel) {
			if (wmap)
				wgs_map_panel(wv, s->pwr_can, rows, &wp);
			else
				wgs_row_panel(wv, &wp);
		}
		/* the open-source list's and the reader's panel: the project's name, its licence and what the keys do; the
		 * contributors' list's: the name and the role */
		static char anote[sizeof c->row[0].note];
		if (ap)
			snprintf(anote, sizeof anote, "Licence: %s. %s", ap->licence,
			         alist ? "Select to read its text." : "Up and down scroll a line, the shoulder buttons a page.");
		else if (acn && (acn->role[0] || (about_ctl & ABOUT_CTL_NONE_NOTE)))
			snprintf(anote, sizeof anote, "Role: %s.", acn->role);
		else if (acn)
			snprintf(anote, sizeof anote, "%s", ABOUT_BY_NONE);
		/* System Software: its row's panel, or its page's (launcher/update_draw.h) */
		const bool urow = !upage && cur == st->sys_cat && fr == st->sw_row && s->upd && !alist && !atext;
		const bool upanel = urow || (upage && !asking);
		static struct upp_panel up;
		if (upage)
			upp_panel(s->upd, &uu, uw[uu.ask ? 0 : uu.sel].act, uver, ui_title_open(s), &up);
		else if (urow)
			upp_row_panel(s->upd, uver, &up);
		if (upanel)
			upp_panel_draw(L, f, g, h, ox, &up, s->upd_ms, urow, urow ? p.src_top : p.src_top + (int)ui_styles[UI_LABEL].line,
			               line, ink, dim, focus);
		const unsigned nh = upanel ? 0 : notice_wrap(f, UI_TITLE, asking ? pl.head : sdel ? dl.head : gm ? gm->name : wpanel ? wp.head
		                                : ap ? ap->name : acn ? acn->name : r->label, S(p.note_w), head, 3);
		for (unsigned k = 0; k < nh; k++)
			ui_text(&L->over, f, UI_TITLE, ox + S(p.text_x),
			        S(ui_baseline(f, UI_TITLE, p.title_top + (int)k * (int)ui_styles[UI_TITLE].line)), head[k], ink);
		const char *note = asking ? pl.note : sdel ? dl.note : list ? set_list_game_note(st, fr, gm) : wpanel ? wp.note
		                   : glim ? gnote : ap || acn ? anote : r->note;
		const unsigned n = upanel ? 0 : notice_wrap(f, UI_LABEL, note, S(p.note_w), lines, SET_NOTE_LINES);
		struct set_list_lay ll;
		set_list_layout(nh, n, g->store * 1080 / h, &ll);
		for (unsigned k = 0; k < n; k++)
			ui_text(&L->over, f, UI_LABEL, ox + S(p.text_x),
			        S(ui_baseline(f, UI_LABEL, ll.note_top + (int)k * (int)ui_styles[UI_LABEL].line)), lines[k], dim);
		if (wpanel)
			wgd_panel_vis(L, f, g, h, ox, wv, &wp, ll.vis_y, th);
		if (glim)
			gcr_limit_vis(L, f, g, h, ox, ll.vis_y, gadj ? s->gcr.lim : st->gcr.limit, s->gcr.ctl, th);
		if (gclk) {
			/* the clock's status under the note, in ink (as the WGP map's status line) */
			char sline[320], sl[4][200];
			gcr_clock_status(&st->gcr, s->gcr.ctl, sline, sizeof sline);
			const unsigned ns = sline[0] ? notice_wrap(f, UI_LABEL, sline, S(p.note_w), sl, 4) : 0;
			for (unsigned k = 0; k < ns; k++)
				ui_text(&L->over, f, UI_LABEL, ox + S(p.text_x),
				        S(ui_baseline(f, UI_LABEL, ll.vis_y - SET_VIS_GAP + GCR_STATUS_GAP + (int)k * (int)ui_styles[UI_LABEL].line)),
				        sl[k], ink);
		}
		if (gm) {
			/* the cover (the title's 192 px card, its corners cut); with the question's Delete focused its greyed card
			 * (home.html .stcov.uav.gone: grayscale(1) brightness(.45), baked: launcher/library.h lib_gone_xy); the
			 * question's panel has no facts ("the note says it all") */
			if (gm->slot >= 0) {
				unsigned tx, ty;
				if (sdel && dsel == 1 && !(st->ctl & SET_CTL_NO_GONE))
					lib_gone_xy(g, (unsigned)gm->slot, &tx, &ty);
				else
					lib_card_xy(g, (unsigned)gm->slot, LIB_CARD_STORE, &tx, &ty);
				const float white[4] = { 1, 1, 1, 1 };
				ui_image_quad(&L->img, ox + S(p.text_x), S(ll.vis_y), (int)g->store, (int)g->store, tx, ty, white);
			}
			const char *fk[SET_LIST_FACTS] = { "Size", gm->bad[0] ? "Stored on" : "Plays from" };
			const char *fv[SET_LIST_FACTS] = { st->gval[st->ord[fr][lpos]], st->store_name[fr] };
			for (unsigned i = 0; i < SET_LIST_FACTS && !sdel; i++) {
				const int base = S(ui_baseline(f, UI_LABEL, ll.fact_top[i]));
				ui_text(&L->over, f, UI_LABEL, ox + S(p.text_x), base, fk[i], dim);
				ui_text(&L->over, f, UI_LABEL, ox + S(p.text_x + p.note_w) - ui_text_width(f, UI_LABEL, fv[i]), base,
				        fv[i], ink);
			}
		} else if (store && !list) {
			/* Storage's panel: the track, the titles' and the other files' parts, the key, the facts. The note's lines
			 * as wrapped at this scale (at 1080, the design's) */
			const struct set_store *so = &st->store[fr];
			struct set_store_lay sl;
			set_store_layout(f, n, so, &sl);
			const int bl = ox + S(sl.bar_x), br = ox + S(sl.bar_x + SET_BAR_W), by = S(sl.bar_y),
			          bh = S(sl.bar_y + PS_BAR_D) - by;
			const int t1 = ox + (int)lround(sl.ti_x1 * h / 1080.0), o1 = ox + (int)lround(sl.ot_x1 * h / 1080.0);
			ps_pill(L, f, g, PS_BAR_L, bl, br, by, by + bh, 0, line);
			set_bar_part(L, f, g, bl, br, by, bh, bl, t1, ink);
			set_bar_part(L, f, g, bl, br, by, bh, t1, o1, dim);
			/* the key: its words' widths are the screen's px (as the rows' values) */
			int kx = ox + S(sl.dot_x[0]);
			for (unsigned k = 0; k < 2; k++) {
				ps_draw(L, g, PS_DOT, kx, S(sl.dot_y), k ? dim : ink);
				kx += S(PS_DOT_D + SET_KEY_DOT_GAP);
				kx = ui_text(&L->over, f, UI_LABEL, kx, S(ui_baseline(f, UI_LABEL, sl.key_top)), set_key_words[k], dim) +
				     S(SET_KEY_GAP);
			}
			for (unsigned i = 0; i < SET_FACTS; i++) {
				const int base = S(ui_baseline(f, UI_LABEL, sl.fact_top[i]));
				ui_text(&L->over, f, UI_LABEL, ox + S(p.text_x), base, so->fact[i][0], dim);
				ui_text(&L->over, f, UI_LABEL,
				        ox + S(sl.val_right) - ui_text_width(f, UI_LABEL, so->fact[i][1]), base, so->fact[i][1], ink);
			}
		}
		/* the source: board in the focus colour, the SDK's and the design's in ink (.src-board i, .src-sdk i) */
		/* Power's question asked from the WGP map: ArielOS's, as Power's rows */
		/* SET_SRC_NONE (Advanced's GPU clock and limit): no source line */
		const enum set_src src = asking && !power ? SET_SRC_SYSTEM : upage ? SET_SRC_NONE : r->src;
		if (src < SET_NSRC) {
			ps_draw(L, g, PS_DOT, ox + S(p.dot_x), S(p.dot_y), src == SET_SRC_BOARD ? focus : ink);
			ui_text(&L->over, f, UI_LABEL, ox + S(p.src_x), S(ui_baseline(f, UI_LABEL, p.src_top)),
			        set_src_text[src], dim);
		}
	}
#undef S
	/* hints: Back and Select on the rail and on a storage's row (ok opens its titles), Back alone on the other rows
	 * (a storage's titles: below). Power: Select on its rows too (ok asks), Back alone
	 * where they are off; its question: Back and ok with the focused answer's own word; none once the signal went */
	const bool sel = (!rows || (locf ? pv.can : store && !list) || cur == st->dbg_cat || power || (adv && !wmap) ||
	                  (cur == st->sys_cat && fr == st->sw_row && s->upd) ||
	                  (cur == st->sys_cat && fr == st->oss_row && !atext && st->about && st->about->nproj) ||
	                  (cur == st->sys_cat && fr == st->by_row && !alist && about_list_n(st->about, ABOUT_PEOPLE))) &&
	                 !pw_off;
	if (s->note || !content || s->pwr.at != POWER_CLOSED)
		return;
	if (asking) {
		const struct hint hs[2] = { { PROMPT_BACK, "Back" },
		                            { PROMPT_OK, pl.lab[s->spw.sel < POWER_ASK_ROWS ? s->spw.sel : 0] } };
		if (s->spw.at != POWER_SENT)
			hint_draw(L, f, g, ox, h, hs, 2, th);
		return;
	}
	if (glist || gadj || hadj || nadj) {
		/* the clock's list or a slider's adjustment (the limit, the HUD opacity): Back keeps the saved value (the list)
		 * or the value shown (the slider), ok is Done (home.html: set.menu, set.adjust) */
		static const struct hint hs[2] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, "Done" } };
		hint_draw(L, f, g, ox, h, hs, 2, th);
		return;
	}
	if (upage) {            /* the update's page: Back, and Select where confirm does something; the question: its answer */
		const struct hint hs[2] = { { PROMPT_BACK, "Back" },
		                            { PROMPT_OK, uu.ask ? (uu.sel ? UPP_INSTALL : UPP_NOT_NOW) : "Select" } };
		hint_draw(L, f, g, ox, h, hs, uu.ask || upp_can(&uw[uu.sel], ui_title_open(s)) ? 2 : 1, th);
		return;
	}
	if (atext) {            /* a licence's text: Back alone (the shoulders' page has no prompt in C: enum prompt_act) */
		hint_draw(L, f, g, ox, h, set_hints_rows, 1, th);
		return;
	}
	if (wmap) {
		/* the WGP map: Back, and ok with what it does here (wgs_ok_verb: "Switch on", "Apply", the question's focused
		 * answer); Back alone on a slot while the map is not known, or on an off row */
		const char *verb = wgs_ok_verb(wv, s->pwr_can);
		const struct hint hs[2] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, verb ? verb : "" } };
		hint_draw(L, f, g, ox, h, hs, verb ? 2 : 1, th);
		return;
	}
	if (list) {
		/* a storage's titles: Back, and ok "Delete" on a title with the action (none on NTFS, on the title ariel_copy
		 * works on, in an empty list: home.html "no action: no confirm hint"); on one that waits, its page's Cancel; the
		 * question: the focused answer's word */
		const bool cancel = !sdel && set_list_cancel(st, fr, s->slgame);
		const struct hint hs[2] = { { PROMPT_BACK, "Back" },
		                            { PROMPT_OK, cancel ? (s->copy && s->copy->kind != COPY_KIND_DELETE ? PCOPY_CANCEL : PCOPY_CANCEL_D)
		                                         : sdel ? set_del_label[dsel] : set_del_label[1] } };
		hint_draw(L, f, g, ox, h, hs, sdel || cancel || set_list_can(st, fr, s->slgame) ? 2 : 1, th);
		return;
	}
	if (cur == st->notif_cat && rows) {
		/* Notifications: Back, and ok "Change" on a two-valued row (confirm flips it: nset_ok_verb); Back alone on
		 * Display Time (confirm adjusts, as the HUD's slider rows) */
		const char *verb = nset_ok_verb(&s->nset, fr);
		const struct hint hs[2] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, verb ? verb : "" } };
		hint_draw(L, f, g, ox, h, hs, verb ? 2 : 1, th);
		return;
	}
	hint_draw(L, f, g, ox, h, !sel ? set_hints_rows : locf || (rows && cur == st->dbg_cat) ? set_hints_open : set_hints_rail, sel ? 2 : 1, th);
}

/* ---- why a title ended (DESIGN.md "Why a title ended"; home.html .tend, teLayout()) ---- */

/* The notice over Home, in the message dialog's grammar: the veil (deep at NOTE_VEIL %) over the backdrop, Home's
 * own words not drawn under it; "<title> · stopped" (Label, dim) at the top; the column at x 96: the summary (Body,
 * ink) and the subject (Body, dim), "Error code AR-xxx" (Label, dim), the rows Close, Save report and Details / Hide
 * details (Settings' rows, NOTE_ROW_W wide, the focus fill and ring; Save report named NOTE_SAVED_ROW once this
 * notice's report is saved), the Save's status line when there is one (Label, main's sentence as it is: the result,
 * saved or failed, in ink; saving, no drive and busy dim; while this notice's save goes the USB sign's dot pulses in
 * the column's padding before it, the focus colour at s->note_dot_a), the log's lines when shown (Label, ink); the
 * hints Back "Close" and the confirm action with the focused row's name (none on the saved row: confirming it does
 * nothing). No motion but the dot: the rest is there when Home comes back. */
static inline void notice_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned w,
                                unsigned h, int ox, const struct state *s, const struct ui_theme *th)
{
	(void)w;                /* the veil over the whole window is scene_ui's */
	const struct home_notice *n = s->note;
	float ink[4], dim[4], glass[4], focus[4], ground[4];
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->glass, glass);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	struct note_lay p;
	note_layout(f, h, n, s->note_details, s->note_status, &p);
#define S(v) ((int)((long)(v) * (long)h / 1080))
	ui_text(&L->over, f, UI_LABEL, ox + S(NOTE_FROM_X), S(ui_baseline(f, UI_LABEL, NOTE_FROM_Y)), p.from, dim);
	const int tx = ox + S(NOTE_COL_X + NOTE_PAD_X), body = (int)ui_styles[UI_BODY].line,
	          label = (int)ui_styles[UI_LABEL].line;
	for (unsigned i = 0; i < p.ntext; i++)
		ui_text(&L->over, f, UI_BODY, tx, S(ui_baseline(f, UI_BODY, p.text_y + (int)i * body)), p.text[i],
		        i < p.nsum ? ink : dim);
	ui_text(&L->over, f, UI_LABEL, tx, S(ui_baseline(f, UI_LABEL, p.code_y)), p.code, dim);
	const bool saved = s->note_at == NOTE_AT_SAVED;
	const char *rows[NOTE_ROWS] = { NOTE_CLOSE, saved && !(note_ctl & NOTE_CTL_ROW_KEPT) ? NOTE_SAVED_ROW : NOTE_SAVE,
	                                s->note_details ? NOTE_HIDE : NOTE_DETAILS };
	const int row_h = 2 * SET_ROW_PAD_Y + body,
	          fr = s->note_focus >= 0 && s->note_focus < NOTE_ROWS ? s->note_focus : 0;
	for (int i = 0; i < NOTE_ROWS; i++) {
		const int y = p.row_y[i];
		const bool on = i == fr;
		const int x0 = ox + S(NOTE_COL_X), y0 = S(y), rw = S(NOTE_COL_X + NOTE_ROW_W) - S(NOTE_COL_X),
		          rh = S(y + row_h) - y0;
		ps_nine(L, f, g, PS_SROW, 0, x0, y0, rw, rh, on ? focus : glass);
		if (on) {
			const int o = SET_RING_OFF + PS_SROW_RING_W;
			const int rx = ox + S(NOTE_COL_X - o), ry = S(y - o);
			ps_nine(L, f, g, PS_SROW_RING, S(y - o + PS_SROW_RING_W) - ry, rx, ry,
			        ox + S(NOTE_COL_X + NOTE_ROW_W + o) - rx, S(y + row_h + o) - ry, focus);
		}
		ui_text(&L->over, f, UI_BODY, ox + S(NOTE_COL_X + SET_ROW_PAD_X), S(ui_baseline(f, UI_BODY, y + SET_ROW_PAD_Y)),
		        rows[i], on ? ground : ink);
	}
	if (p.status[0]) {
		/* the result that matters (saved, failed) in ink; saving, no drive and busy dim */
		const bool result = (saved || s->note_at == NOTE_AT_FAILED) && !(note_ctl & NOTE_CTL_RESULT_DIM);
		ui_text(&L->over, f, UI_LABEL, tx, S(ui_baseline(f, UI_LABEL, p.status_y)), p.status, result ? ink : dim);
		if (s->note_at == NOTE_AT_SAVING || (note_ctl & NOTE_CTL_DOT_ALWAYS)) {
			/* this notice's save going: the USB sign's dot, pulsing, in the padding before the line */
			unsigned ux, uy;
			lib_usb_xy(g, &ux, &uy);
			const int dc = (int)usb_px(USB_K_DOT, h);
			const float c[4] = { focus[0], focus[1], focus[2], focus[3] * (float)s->note_dot_a / 2048.0f };
			ui_image_quad(&L->img, ox + S(NOTE_DOT_X), S(note_dot_y(p.status_y)), dc, dc, ux + usb_x(USB_K_DOT, h), uy, c);
		}
	}
	for (unsigned i = 0; i < p.nlog; i++)
		ui_text(&L->over, f, UI_LABEL, tx, S(ui_baseline(f, UI_LABEL, p.log_y + (int)i * label)), p.log[i], ink);
#undef S
	/* Back "Close", and the confirm hint with the focused row's name; none on the saved row (confirming does nothing:
	 * launcher/report_run.h report_press_of, REPORT_PRESS_DONE) */
	const struct hint hs[2] = { { PROMPT_BACK, NOTE_CLOSE }, { PROMPT_OK, rows[fr] } };
	const bool no_ok = saved && fr == 1 && !(note_ctl & NOTE_CTL_HINT_KEPT);
	hint_draw(L, f, g, ox, h, hs, no_ok ? 1 : 2, th);
}

/* ---- the launch screen (DESIGN.md "Launch screen"; the loading step) ---- */

/* The title page with nothing left but its art (sharp, under the page's scrim; the ground without art), the logo box
 * (the icon and the name, where the page has them) and the loading bar on the facts' line: the track in the line
 * token, LAUNCH_BAR_W x LAUNCH_BAR_H, centred on the Label's line box at PAGE_FACTS_Y. The bar's moving segment
 * (LAUNCH_SEG_W, the focus colour, one sweep in LAUNCH_SWEEP_MS) is drawn by the HUD's thread on the overlay
 * (launcher/hud_live.h hud_live_loading), until the title's first picture. No progress: the title reports none. Before
 * the title runs, while its drive answers or the open title closes, launch_scene draws the same segment (launch_ms). */
struct launch_box { int x, y, w, h; };

/* The design grid's left on the screen: the 1920 x 1080 grid fitted to the screen, centred on a wider screen
 * (layout.h ui_grid_ox; on a narrower one 0, the grid centred down by ui_grid_oy). */
static inline int grid_ox(unsigned w, unsigned h)
{
	return ui_grid_ox(w, h);
}

/* The bar's box on the screen (px; ox the grid's left on a wider screen). */
static inline struct launch_box launch_bar(const struct ui_font *f, unsigned h, int ox)
{
	(void)f;
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int top = PAGE_FACTS_Y + ((int)ui_styles[UI_LABEL].line - LAUNCH_BAR_H) / 2;
	const struct launch_box b = { ox + S(PAGE_LOGO_X), S(top), S(LAUNCH_BAR_W), S(top + LAUNCH_BAR_H) - S(top) };
#undef S
	return b;
}

/* The backdrop slot that holds the title starting (-1: none). */
static inline int launch_slot(const struct state *s)
{
	int slot = -1;
	for (unsigned i = 0; i < s->back_n && i < 2; i++)
		if (s->back_title[i] == (int)s->launch)
			slot = (int)s->back_slot[i];
	return slot;
}

/* The launch screen of s->launch, appended to L. Its art from the backdrop slot that holds that title (the sharp
 * frame, as on the page) under the page's scrim (not drawn when scrim is false: the caller's already there); without
 * one, the ground over the whole window. */
static inline void launch_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned w,
                                unsigned h, int ox, const struct title *t, unsigned nt, const struct state *s,
                                const struct ui_theme *th, bool scrim)
{
	if (s->launch >= nt)
		return;
	float ink[4], ground[4], line[4];
	const float white[4] = { 1, 1, 1, 1 };
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->ground, ground);
	ui_tok_rgba(th->line, line);
	const int slot = launch_slot(s);
	if (slot >= 0) {
		const float sharp[4] = { BACK_BRIGHT / 2048.0f, BACK_BRIGHT / 2048.0f, BACK_BRIGHT / 2048.0f,
		                         BACK_OPACITY / 2048.0f };
		ui_image_quad(&L->back, 0, 0, (int)w, (int)h, back_margin(w), back_sharp_y((unsigned)slot, h), sharp);
		if (scrim)
			page_scrim(L, f, w, h, ground);
	} else {
		ui_rect(&L->under, f, 0, 0, (int)w, (int)h, ground);
	}
	/* the logo box and the bar in the design grid, moved down to its place (layout.h ui_grid_oy) */
	const struct lay_n m = lay_n(L);
	const unsigned gh = ui_grid_h(w, h);
	page_logo(L, f, g, gh, ox, &t[s->launch], white, ink);
	const struct launch_box b = launch_bar(f, gh, ox);
	ui_rect(&L->under, f, b.x, b.y, b.w, b.h, line);
	if (s->launch_ms && b.w > 0) {
		float focus[4];
		int x0, x1;
		ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
		launch_seg((unsigned)b.w, (unsigned)(b.w * LAUNCH_SEG_W / LAUNCH_BAR_W), s->launch_ms - 1u, &x0, &x1);
		if (x1 > x0)
			ui_rect(&L->under, f, b.x + x0, b.y, x1 - x0, b.h, focus);
	}
	lay_shift(L, m, ui_grid_oy(w, h));
}

/* The alpha of l's quads from `from` on, times k / 2048, to the nearest 1 / 2048 (exact in FP16, launcher/ui.h). */
static inline void ui_list_fade(struct ui_list *l, unsigned from, unsigned k)
{
	for (unsigned i = from; i < l->n; i++) {
		const unsigned a = (unsigned)(l->q[i].rgba[3] * 2048.0f + 0.5f);
		l->q[i].rgba[3] = (float)((a * k + 1024u) / 2048u) / 2048.0f;
	}
}

static inline void scene_ui(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned w,
                            unsigned h, const struct title *t, unsigned nt, const struct state *s,
                            const struct ui_theme *th);

/* ---- the power button's menu (DESIGN.md "Power"; home.html #pmenu, pmLayout(); launcher/power.h) ---- */

/* The menu's box and parts in the design grid (px of a screen h lines tall for the question's wrap): right-aligned at
 * the right margin under the button; the two items (Body), or the question's lines (Label, nq of them from q_y) over
 * its two rows, or the one line saying the signal went. open: the title open behind Home's name (NULL: none). */
struct pwr_lay { int x, y, w, h, it_x, it_w, it_h, it_y[POWER_ASK_ROWS], q_y; unsigned nq, nit; char ql[UI_PMENU_Q_LINES][200]; };
static inline void pwr_layout(const struct ui_font *f, const struct power *p, const char *open, unsigned h,
                              struct pwr_lay *o)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int in = UI_PMENU_BORDER + UI_PMENU_PAD;
	o->w = UI_PMENU_W;
	o->x = UI_GRID_W - UI_EDGE - o->w;
	o->y = UI_PMENU_Y;
	o->it_x = o->x + in;
	o->it_w = o->w - 2 * in;
	o->it_h = (int)ui_styles[UI_BODY].line + 2 * UI_PMENU_IT_PAD_Y;
	o->q_y = o->y + in + UI_PMENU_Q_PAD_T;
	o->nq = 0;
	o->nit = p->at == POWER_SENT ? 0 : POWER_ASK_ROWS;
	int y = o->y + in;
	if (p->at != POWER_MENU) {
		char q[400];
		if (p->at == POWER_SENT)
			snprintf(q, sizeof q, "%s", power_sent[p->act < POWER_NACTS ? p->act : 0]);
		else
			power_question(p->act, open, q, sizeof q);
		o->nq = notice_wrap(f, UI_LABEL, q, S(o->it_w - 2 * UI_PMENU_IT_PAD_X), o->ql, UI_PMENU_Q_LINES);
		y += UI_PMENU_Q_PAD_T + (int)o->nq * (int)ui_styles[UI_LABEL].line + UI_PMENU_Q_PAD_B;
	}
	for (unsigned k = 0; k < o->nit; k++, y += o->it_h)
		o->it_y[k] = y;
	o->h = y + in - o->y;
#undef S
}

/* The menu over the section: what the section drew under its box is cut first (launcher/ui.h ui_cut: flat glass, so
 * nothing shows through it but the backdrop), then the glass and its 1 px edge, the items (the focused one's fill in
 * the focus colour, its text in the ground's; off, when the system cannot be signalled: dim, the reason as the value,
 * no focus), or the question in dim Label over its rows, or the line saying the signal went; and the hint row:
 * Back, and ok with the focused row's own verb. Flat: the prototype's blur, shadow and 160 ms opening are polish. */
static inline void power_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                               const struct title *t, unsigned nt, const struct state *s, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	float glass[4], line[4], ink[4], dim[4], focus[4], ground[4];
	ui_tok_rgba(th->glass_strong, glass);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	const char *open = ui_open_name(s, t, nt);
	static struct pwr_lay l;
	pwr_layout(f, &s->pwr, open, h, &l);
	const int x = ox + S(l.x), y = S(l.y), w = S(l.x + l.w) - S(l.x), hh = S(l.y + l.h) - y;
	ui_cut(&L->under, x, y, x + w, y + hh);
	ui_cut(&L->img, x, y, x + w, y + hh);
	ui_cut(&L->over, x, y, x + w, y + hh);
	ps_nine(L, f, g, PS_MENU, 0, x, y, w, hh, glass);
	ps_nine(L, f, g, PS_MENU_EDGE, S(PS_EDGE_W) ? S(PS_EDGE_W) : 1, x, y, w, hh, line);
	for (unsigned k = 0; k < l.nq; k++)
		ui_text(&L->over, f, UI_LABEL, ox + S(l.it_x + UI_PMENU_IT_PAD_X),
		        S(ui_baseline(f, UI_LABEL, l.q_y + (int)k * (int)ui_styles[UI_LABEL].line)), l.ql[k], dim);
	const bool ask = s->pwr.at == POWER_ASK, can = s->pwr_can;
	const char *lab[POWER_ASK_ROWS] = { power_label[POWER_RESTART], power_label[POWER_OFF] };
	if (ask) {
		lab[0] = open ? POWER_SAFE_OPEN : POWER_SAFE;
		lab[1] = power_label[s->pwr.act < POWER_NACTS ? s->pwr.act : 0];
	}
	for (unsigned k = 0; k < l.nit; k++) {
		const bool on = can && k == s->pwr.sel;
		if (on)
			ps_nine(L, f, g, PS_MENU_IT, 0, ox + S(l.it_x), S(l.it_y[k]), S(l.it_x + l.it_w) - S(l.it_x),
			        S(l.it_y[k] + l.it_h) - S(l.it_y[k]), focus);
		const int base = S(ui_baseline(f, UI_BODY, l.it_y[k] + UI_PMENU_IT_PAD_Y));
		ui_text(&L->over, f, UI_BODY, ox + S(l.it_x + UI_PMENU_IT_PAD_X), base, lab[k], on ? ground : can ? ink : dim);
		if (!can)
			ui_text(&L->over, f, UI_BODY,
			        ox + S(l.it_x + l.it_w - UI_PMENU_IT_PAD_X) - ui_text_width(f, UI_BODY, s->pwr_held ? POWER_HELD : POWER_NOT_HERE), base,
			        s->pwr_held ? POWER_HELD : POWER_NOT_HERE, dim);
	}
#undef S
	if (s->pwr.at == POWER_SENT)
		return;
	const struct hint hs[2] = { { PROMPT_BACK, "Back" },
	                            { PROMPT_OK, ask ? lab[s->pwr.sel < POWER_ASK_ROWS ? s->pwr.sel : 0] : PAGE_CHOOSE } };
	hint_draw(L, f, g, ox, h, hs, can ? 2 : 1, th);
}

/* The screen for a state: DESIGN.md's 1920 x 1080 grid, fitted to the screen and centred (layout.h ui_grid_h), in the
 * theme th. A title starting (s->launch_a): the section's quads faded out by launch_a while the launch screen's
 * fade in (a cross-dissolve, each quad on its own: where two of the section's overlap, the lower one shows through
 * a little more than under one layer's fade); at 2048 the launch screen alone. From the title's own page, the page's
 * scrim is the launch screen's: it stays as it is (not faded, not drawn twice: twice would pass the quads' limit). */
static inline void scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned w, unsigned h,
                         const struct title *t, unsigned nt, const struct state *s, const struct ui_theme *th)
{
	const int ox = grid_ox(w, h);
	if (s->launch_a >= 2048u) {
		launch_scene(L, f, g, w, h, ox, t, nt, s, th, true);
		return;
	}
	scene_ui(L, f, g, w, h, t, nt, s, th);
	const struct lay_n m = lay_n(L);               /* the menus in the grid, moved down to its place as scene_ui's */
	if (s->pwr.at != POWER_CLOSED && !s->note && !s->page)
		power_scene(L, f, g, ui_grid_h(w, h), ox, t, nt, s, th);
	if (s->nlp && s->nstore && s->pwr.at == POWER_CLOSED && !s->note && !s->page)
		nlp_scene(L, f, g, ui_grid_h(w, h), ox, t, nt, s, th);       /* the bell's panel (launcher/notif_list_draw.h) */
	lay_shift(L, m, ui_grid_oy(w, h));
	if (!s->launch_a)
		return;
	const bool own_page = s->page && s->back_n && launch_slot(s) >= 0 && ui_focused(s) == s->launch;
	const unsigned kept = own_page ? page_scrim_n(w, h) : 0;
	ui_list_fade(&L->under, kept < L->under.n ? kept : L->under.n, 2048u - s->launch_a);
	ui_list_fade(&L->img, 0, 2048u - s->launch_a);
	ui_list_fade(&L->over, 0, 2048u - s->launch_a);
	const unsigned n0 = L->under.n, n1 = L->img.n, n2 = L->over.n, n3 = L->back.n;
	launch_scene(L, f, g, w, h, ox, t, nt, s, th, !own_page);
	ui_list_fade(&L->under, n0, s->launch_a);
	ui_list_fade(&L->img, n1, s->launch_a);
	ui_list_fade(&L->over, n2, s->launch_a);
	ui_list_fade(&L->back, n3, s->launch_a);
}

/* The toast's fill: opaque (the author, 2026-12-15: a translucent toast over a row let the row's text show through it),
 * the colour the prototype's glass-strong gave it over the bare ground, so over empty water it looks as before. Each
 * channel: glass_strong x a + ground x (1 - a), a = glass_strong's alpha (layout.h tokens; Aurora: 0A2430 at 74 % over
 * 07141C = 09202B, rounded to the nearest of 255), opaque. home.html .toast paints the same composite (a glass-strong
 * layer over a ground-coloured background). toast_ctl TOAST_CTL_GLASS (shell/wgp_screen_test's control): the old
 * translucent glass-strong. */
enum { TOAST_CTL_GLASS = 1u << 0 };
static unsigned toast_ctl;
static inline void toast_fill(const struct ui_theme *th, float o[4])
{
	if (toast_ctl & TOAST_CTL_GLASS) {
		ui_tok_rgba(th->glass_strong, o);
		return;
	}
	const unsigned a = th->glass_strong.a100;
	for (unsigned i = 0; i < 3; i++) {
		const unsigned sh = 16 - 8 * i, c = (th->glass_strong.rgb >> sh) & 255u, gr = (th->ground.rgb >> sh) & 255u;
		o[i] = ui_c8((c * a + gr * (100u - a) + 50u) / 100u);
	}
	o[3] = 1.0f;
}

/* The notification banner (launcher/notif_draw.h: toast_fill, grid_ox, fit_text and the atlas above). */
#include "notif_draw.h"

/* The launcher's screen for a state: scene(), the notification banner over it (state.nb at nb_a, slid by nb_dx; faded
 * with the section while a title starts; none on the launch screen alone), and the boot's layer (launcher/boot.h) into top, a list of the image atlas the launcher
 * draws over all the others: the boot alone at 2048 (nothing under it drawn), over the screen at its alpha while it
 * fades. */
static inline void scene_boot(struct layers *L, struct ui_list *top, const struct ui_font *f, const struct lib_geom *g,
                              unsigned w, unsigned h, const struct title *t, unsigned nt, const struct state *s,
                              const struct ui_theme *th)
{
	if (s->boot_a < 2048u) {
		scene(L, f, g, w, h, t, nt, s, th);
		if (s->nb && s->nb_a && s->launch_a < 2048u) {
			struct nb_box b = *s->nb;
			if (!s->nb_cue)
				b.cue_px = 0;           /* Home would not open it here: the cue's hint goes, its place kept */
			nb_scene(L, top, f, g, w, h, &b, (unsigned)(((uint64_t)s->nb_a * (2048u - s->launch_a) + 1024u) / 2048u),
			         s->nb_dx, 0, th);
		}
	}
	if (s->boot_a)
		boot_scene(top, g, w, h, grid_ox(w, h), s->boot_a);
}

/* The view's quads (home.html .view), those of each list from its index in v on: faded in by the state's view_v
 * (launcher/ui.h ui_view; 1 at rest). */
static inline void view_mark(struct layers *L, const unsigned v[3], const struct state *s)
{
	const float k = s->view_in ? s->view_v : 1.0f;
	L->under.vh = L->img.vh = L->over.vh = 1.0f - k;
	ui_view(&L->under, v[0]);
	ui_view(&L->img, v[1]);
	ui_view(&L->over, v[2]);
}

/* The section's screen (scene() without a launch). */
static inline void scene_grid(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned w,
                              unsigned h, const struct title *t, unsigned nt, const struct state *s,
                              const struct ui_theme *th);

/* The section's screen on a w x h screen: its full-screen layers (the backdrop, the page's scrim, the notice's veil)
 * over all of it, then the design grid's (scene_grid), laid out at the grid's height (layout.h ui_grid_h) and moved
 * down to the grid's place (ui_grid_oy; on 16:9 and wider the grid is the screen's height and nothing moves). */
static inline void scene_ui(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned w,
                            unsigned h, const struct title *t, unsigned nt, const struct state *s,
                            const struct ui_theme *th)
{
	/* the backdrop: the whole window (.bg is position fixed, inset 0), two pictures during a cross-fade, the one faded
	 * from first: each slot's blurred picture (the GPU's, launcher/backdrop.h back_blur_ref: the prototype's .bg, .depth
	 * and .scrim already in it), opaque, made at the page's factors (page_f, page_o: back_look_page; on the page at rest
	 * the frame's centre unblurred at brightness .9 with .depth, no .scrim). On the page and while it opens or closes,
	 * the page's own scrim (.pscrim) over it at opacity page_f (always drawn there, at 0 too: launch's count of it). Without
	 * art, the ground alone */
	if (s->back_n) {
		float scrim[4];
		ui_tok_rgba(th->ground, scrim);
		for (unsigned i = 0; i < s->back_n && i < 2; i++) {
			const float soft[4] = { 1, 1, 1, (float)s->back_a[i] / 2048.0f };
			ui_image_quad(&L->back, 0, 0, (int)w, (int)h, 0, back_soft_y(s->back_slot[i], h), soft);
		}
		if (s->page || s->page_f > 0.0f) {
			const unsigned n0 = L->under.n;
			page_scrim(L, f, w, h, scrim);
			if (s->page_f < 1.0f)
				ui_list_fade(&L->under, n0, (unsigned)(s->page_f * 2048.0f + 0.5f));
		}
	}
	/* why the last title ended: the notice's veil over the whole window (notice_scene draws the rest) */
	if (s->note) {
		float veil[4];
		ui_tok_rgba(th->deep, veil);
		veil[3] *= NOTE_VEIL / 100.0f;
		ui_rect(&L->under, f, 0, 0, (int)w, (int)h, veil);
	}
	const unsigned gh = ui_grid_h(w, h);
	const int oy = ui_grid_oy(w, h);
	const struct lay_n m = lay_n(L);
	scene_grid(L, f, g, w, gh, t, nt, s, th);
	lay_shift(L, m, oy);
	/* the Library's foot scrim (library_scene, to the grid's foot) on to the screen's: its last line's alpha over the
	 * band under the grid (the band over it: the ramp's top, alpha 0) */
	if (gh < h && !s->note && !s->page && s->sec == SEC_LIBRARY) {
		const unsigned a = scrim_alpha(gh - 1, gh), y0 = (unsigned)oy + gh;
		float c[4];
		ui_tok_rgba(th->ground, c);
		c[3] = (float)a / 2048.0f;
		if (a)
			ui_rect(&L->under, f, 0, (int)y0, (int)w, (int)(h - y0), c);
	}
}

/* The design grid's part of scene_ui on a w x h screen (h: the grid's height, layout.h ui_grid_h; y from its top). */
static inline void scene_grid(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned w,
                              unsigned h, const struct title *t, unsigned nt, const struct state *s,
                              const struct ui_theme *th)
{
	float ink[4], dim[4], focus[4], empty[4];
	const float white[4] = { 1, 1, 1, 1 };
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->empty, empty);
	const struct home_text_pos p = home_text_pos(f);
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int ox = grid_ox(w, h);
	/* why the last title ended: the notice over the backdrop (its veil drawn by scene_ui), Home's own words not drawn
	 * under it */
	if (s->note) {
		notice_scene(L, f, g, w, h, ox, s, th);
		return;
	}
	/* the wordmark (launcher/brand.h): its strokes in ink, the i's dot in focus, one position */
	unsigned tx, ty;
	lib_tile_xy(g, LIB_TILE_WORDMARK, &tx, &ty);
	const int bw = (int)brand_w(g->lines), bh = (int)brand_h(g->lines);
	ui_image_quad(&L->img, ox + S(BRAND_BOX_X), S(BRAND_BOX_Y), bw, bh, tx, ty, ink);
	ui_image_quad(&L->img, ox + S(BRAND_BOX_X), S(BRAND_BOX_Y), bw, bh, tx, ty + (unsigned)bh + 1, focus);
	bar_draw(L, f, g, ox, h, s, th);
	bar_hint(L, f, g, ox, h, nt, s, th);
	const unsigned v0[3] = { L->under.n, L->img.n, L->over.n };    /* the view shown from here on (the page's too) */
	if (s->page) {
#undef S
		page_scene(L, f, g, h, ox, t, nt, s, th);
		view_mark(L, v0, s);
		return;
	}
	if (s->sec == SEC_SETTINGS) {
#undef S
		settings_scene(L, f, g, h, ox, t, nt, s, th);
		view_mark(L, v0, s);
		return;
	}
	if (s->sec == SEC_LIBRARY) {
		library_scene(L, f, g, w, h, ox, t, nt, s, th);
		view_mark(L, v0, s);
		return;
	}
#define S(v) ((int)((long)(v) * (long)h / 1080))
	ui_text(&L->over, f, UI_BODY, ox + S(UI_EDGE), S(p.label_base), HOME_ROW_LABEL, dim);
	/* the row: each card on the screen (the wider screen's margins included, as the prototype's stage does not
	 * clip), square, the focused one larger; the others through brightness(.82) (.dim-card) */
	const int y0 = S(UI_HOME_ROW_Y);
	/* the eased move: each card's box and the ring's from where they began (s->row_from) to their place at rest, the
	 * GPU placing every corner at the factor e (launcher/ui.h ui_move_quads, shell/ui_move.vert) */
	const bool mv = s->row_from && s->move_e < 1.0f;
	L->under.e = L->img.e = L->over.e = mv ? s->move_e : 0.0f;
	for (unsigned i = 0; i < nt; i++) {          /* i: the row's position; ti: the title there */
		const unsigned ti = home_title(s, i);
		const struct row_box b = row_box(s->sel, i);
		const bool wide = i == s->sel;
		int x, cw;
		row_px(g, w, h, s->sel, i, &x, &cw);
		const int ch = cw;
		struct ui_mbox mb = { (float)x, (float)y0, (float)cw, (float)ch, x, y0, cw, ch };
		if (mv) {
			mb.fx = s->row_from[2 * i];
			mb.fw = mb.fh = s->row_from[2 * i + 1];
		}
		if (fminf(mb.fx, (float)x) >= (float)w || fmaxf(mb.fx + mb.fw, (float)(x + cw)) <= 0.0f)
			continue;
		const unsigned n_under = L->under.n, n_img = L->img.n;
		float art[4], fill[4], name[4];
		memcpy(art, white, sizeof art);
		memcpy(fill, empty, sizeof fill);
		memcpy(name, ink, sizeof name);
		if (!wide) {
			row_dim(white, art);
			row_dim(empty, fill);
			row_dim(ink, name);
		}
		if (t[ti].tile >= 0) {
			/* moving, the card's art is the nearer of its two tiles in size, scaled to the box the GPU draws */
			const int shown = mv ? ui_move_snap(mb.fx + mb.fw, (float)(x + cw), s->move_e) -
			                       ui_move_snap(mb.fx, (float)x, s->move_e) : cw;
			const bool big = mv ? 2 * shown > (int)(g->small + g->large) : wide;
			lib_card_xy(g, (unsigned)t[ti].tile - LIB_TILE_COVER, big, &tx, &ty);
			ui_image_quad(&L->img, x, y0, cw, ch, tx, ty, art);
			if (mv && L->img.n > n_img)
				L->img.q[L->img.n - 1].tw = L->img.q[L->img.n - 1].th = big ? g->large : g->small;
		} else {                        /* the empty card with the title's name (DESIGN.md: no invented art) */
			char nm[160];
			const unsigned st = wide ? UI_HEADLINE : UI_TITLE;
			const int pad = wide ? ROW_NOART_WIDE : ROW_NOART_PAD;
			nine_draw(L, &L->under, f, g, 1, g->cover, (int)g->radius, 0, x, y0, cw, ch, fill);
			if (mv)
				ui_move_quads(&L->under, n_under, &mb, UI_ANCHOR_NEAR, UI_ANCHOR_NEAR);
			const unsigned n_name = L->over.n;
			fit_text(f, st, t[ti].name, cw - 2 * S(pad), nm, sizeof nm);
			ui_text(&L->over, f, st, x + S(pad),
			        S(ui_baseline(f, st, UI_HOME_ROW_Y + b.w - pad - (int)ui_styles[st].line)), nm, name);
			if (mv)                 /* the name rides the card's foot, at its size (.noart: flex-end, padding) */
				ui_move_quads(&L->over, n_name, &mb, UI_ANCHOR_LOW, UI_ANCHOR_HIGH);
		}
		if (mv)                         /* the art and the empty card's corners */
			ui_move_quads(&L->img, n_img, &mb, UI_ANCHOR_NEAR, UI_ANCHOR_NEAR);
		/* the title copying, focused: its chip (Home's card chip; .card.wide .chip). At rest only: during the row's
		 * 260 ms move it is not drawn (the prototype fades it in over 220 ms; the launcher draws no fade there) */
		if (wide && !mv && s->copy && s->copy->title == (int)ti && s->copy->chip[0])
			chip_draw(L, f, g, h, x + cw, UI_HOME_ROW_Y, s->copy->chip, th);
		if (wide && s->zone != ZONE_BAR) {      /* the ring: 10 px outside the card, above everything; hidden while
		                                         * the bar has the focus (.zone-bar .ring) */
			const int o = (int)(g->gap + g->ring_w);
			const unsigned r_img = L->img.n, r_over = L->over.n;
			nine_draw(L, &L->over, f, g, 0, g->tile, (int)g->ring_r, (int)g->ring_w, x - o, y0 - o, cw + 2 * o,
			          ch + 2 * o, focus);
			if (mv) {
				const struct ui_mbox rb = { s->row_from[2 * nt], (float)(y0 - o), s->row_from[2 * nt + 1],
				                            s->row_from[2 * nt + 1], x - o, y0 - o, cw + 2 * o, ch + 2 * o };
				ui_move_quads(&L->img, r_img, &rb, UI_ANCHOR_NEAR, UI_ANCHOR_NEAR);
				ui_move_quads(&L->over, r_over, &rb, UI_ANCHOR_NEAR, UI_ANCHOR_NEAR);
			}
		}
	}
	if (s->sel < nt) {
		char nm[200], facts[200];
		const unsigned fi = home_title(s, s->sel);
		fit_text(f, UI_HEADLINE, t[fi].name, S(UI_GRID_W - 2 * UI_EDGE), nm, sizeof nm);
		ui_text(&L->over, f, UI_HEADLINE, ox + S(UI_EDGE), S(p.name_base), nm, ink);
		title_line(s, t, fi, facts, sizeof facts);
		ui_text(&L->over, f, UI_LABEL, ox + S(UI_EDGE), S(p.facts_base), facts, dim);
	}
#undef S
	/* the hint row (DESIGN.md, "Hints and Button Prompts"); none without titles, as the prototype's empty
	 * state */
	if (s->sel < nt && s->pwr.at == POWER_CLOSED && s->zone != ZONE_BAR && !title_cannot_run(&t[home_title(s, s->sel)]))
		hint_draw(L, f, g, ox, h, home_hints, HOME_NHINTS, th);
	view_mark(L, v0, s);
}

#endif /* ARIEL_LAUNCHER_HOME_H */
