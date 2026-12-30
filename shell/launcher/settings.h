/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings' categories and rows, real values only (step (f), the author 2026-11-18: every row a
 * value the system has, read-only; no theme, users or language, which the launcher does not have). The one
 * category of actions is Power (the author, 2026-11-22: Restart and Power off "the same in Settings"; the rules
 * and the words are launcher/power.h's). Header-only: used by launcher/home.h (the screen), the launcher (the
 * facts) and shell/ui_layout_test.
 *
 * The facts come from three places, each row says which (the prototype's source line, home.html SRC):
 *   board   read on the board when the launcher starts: the display's connector and mode (DRM, sdk/src/display.c),
 *           pad 0's name (EVIOCGNAME, ariel_pad_get_device), the GPU (amdgpu_get_marketing_name, struct
 *           drm_amdgpu_info_device cu_active_number, AMDGPU_INFO_MEMORY vram), /proc/cpuinfo's "model name",
 *           sysconf(_SC_NPROCESSORS_ONLN), sysinfo(2) totalram, uname(2) release, /etc/os-release PRETTY_NAME
 *           (os-release(5)), statvfs(3) of the titles' folder, and the USB drives the image mounted: their
 *           /mnt/usb0..7 lines in /proc/mounts (proc(5); os/.../usr/lib/arielos/usb-mount mounts exfat, vfat or
 *           ntfs3 there, read only), the internal SSD's /mnt/ext1 line (os/.../usr/lib/arielos/ext1-mount) and
 *           statvfs(3) of each
 *   sdk     set by the SDK and the launcher: the audio format (ariel/audio.h ARIEL_AUDIO_RATE, S16 stereo), the
 *           navigation beep (launcher/sound.h), the repeat
 *           (launcher.c REPEAT_FIRST_NS, REPEAT_NEXT_NS), the HUD's level (--hud, launcher/hud.h)
 *   design  set by the design: the interface area (DESIGN.md "Layout")
 *   system  done by ArielOS's PID 1 when asked: Restart and Power off (launcher/power.h)
 * Advanced's WGP map (DESIGN.md "Settings, Advanced (the WGP map)") is read from the board's files through
 * system/libs/wgp_map.h (launcher/wgp_screen.h): board. Its GPU clock and temperature limit (DESIGN.md "Settings,
 * Advanced (the GPU clock)") are the user's files read through system/libs/gpu_clock.h and the launcher's running
 * state (launcher/gclk_row.h): system.
 *
 * settings_build turns the facts into the rows (pure: the test feeds it facts); sys_facts_read_os reads the
 * board's part that needs no device.
 */
#ifndef ARIEL_LAUNCHER_SETTINGS_H
#define ARIEL_LAUNCHER_SETTINGS_H

#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "about_screen.h"
#include "gclk_row.h"
#include "hud_opacity.h"
#include "nest_view.h"
#include "notif_set.h"
#include "power.h"
#include "update_screen.h"
#include "wgp_screen.h"

/* SET_SRC_SAMPLE: a row fed by samples (struct about_data sample: the tests' shell/about_samples.h), not by the
 * system: said as such (G3: no claim the data does not back) */
enum set_src { SET_SRC_BOARD, SET_SRC_SDK, SET_SRC_DESIGN, SET_SRC_SYSTEM, SET_SRC_SAMPLE, SET_NSRC,
	       SET_SRC_NONE = SET_NSRC };       /* no source line (Advanced's GPU clock and limit: the author, 2026-12-18) */
/* home.html SRC: the words under the preview, by source */
static const char *const set_src_text[SET_NSRC] = { "Read from the board", "Set by the SDK and the launcher",
	                                            "Set by the design", "Done by ArielOS",
	                                            "Sample data: the image does not carry it yet" };

#define SET_CATS        10
#define SET_ROWS_MAX    9       /* DESIGN.md: nine rows fit above the hints (no category here has more: no scroll) */
#define SET_DRIVES      8       /* /mnt/usb0 .. /mnt/usb7 (usb-mount's slots); Storage: the console + the SSD + 7 = 9
                                 * rows (an eighth drive beside the SSD has none); one fewer under "Installation
                                 * Location" (sys_facts loc_row), which is no storage: launcher/pkg_draw.h has its place */
/* A storage's id: 0 the console's, 1 + slot a USB drive's, SET_SSD the internal SSD's (/mnt/ext1). Not a row: the rows
 * are the storages there now, in Storage's order (struct settings store_id) */
#define SET_SSD         (1 + SET_DRIVES)
#define SET_STORES      (2 + SET_DRIVES)
#define SET_SSD_NAME    "Internal SSD"          /* its row; in a sentence, "the internal SSD" */
#define SET_SSD_WORD    "the internal SSD"
#define SET_SSD_MP      "/mnt/ext1"
static inline bool set_is_usb(unsigned store) { return store >= 1 && store <= SET_DRIVES; }
#define SET_FACTS       5       /* Storage's panel: Total, Titles, Other files, Free, File system (home.html storeVis) */
#define SET_GAMES       64      /* what Storage lists: the library's games (launcher/library.h LIB_MAX_TITLES is 32) and
                                 * the damaged titles (launcher/damaged.h DMG_MAX, 32) */
enum set_size { SET_SIZE_COUNTING, SET_SIZE_DONE, SET_SIZE_FAILED };
/* A game of the library as Storage lists it: its name, storage (a storage's id), cover slot in the atlas
 * (launcher/library.h lib_card_xy; -1 none), size and its largest file's length (known with the size:
 * launcher/dirsize.h), and its index in the library (title). Or a damaged title (launcher/damaged.h): its folder's
 * name, title -1 (the library does not have it) and why it cannot be played (bad). */
struct set_game {
	char name[128];
	char dir[512];                  /* its library folder (launcher/home.h struct title dir): its identity, which an
	                                 * index into a library read again does not keep */
	unsigned store;
	int slot;
	enum set_size state;
	unsigned long long size, largest;
	int title;
	char bad[24];                   /* "": a game; "No eboot.bin", "Damaged param.json", ... */
};
/* What ariel_copy does with the title it works on, as the others' off actions say it. COPY is 0. */
enum set_busy { SET_BUSY_COPY, SET_BUSY_MOVE, SET_BUSY_DELETE, SET_BUSY_WAIT, SET_NBUSY };
#define SET_COPYING  " is copying"      /* home.html optList: `${cp.t.name} is copying` */
/* A storage that does not answer: its row's value (busy: ariel_copy is at work there), its note, and why its titles'
 * actions and a move to it are off */
#define SET_SILENT      "Not answering"
#define SET_SILENT_BUSY "Busy, not answering"
#define SET_SILENT_NOTE "It is not answering. Its titles cannot be started, moved or deleted until it answers or is removed."
static const char *const set_busy_word[SET_NBUSY] = { SET_COPYING, " is moving", " is being deleted", " is waiting" };
struct set_row { char label[32]; char value[128]; char note[320]; enum set_src src; };
struct set_cat { const char *name; unsigned n; struct set_row row[SET_ROWS_MAX]; };
/* Storage's panel of a row (home.html storeVis): the bar's titles and other files as CSS writes their widths,
 * hundredths of a percent of the bar (toFixed(2)), and the facts, a label and a value each. */
struct set_store { unsigned bar_ti, bar_ot; char fact[SET_FACTS][2][48]; };
struct settings {
	unsigned ncat;
	struct set_cat cat[SET_CATS];
	unsigned store_cat;                     /* Storage's category (ncat: none) */
	bool loc_row;                           /* "Installation Location" stands over Storage's rows (launcher/pkg_draw.h): not
	                                         * one of them, so a row's number is its storage's in every array below */
	unsigned dbg_cat, dbg_game_row;         /* "Debug Settings": its row "Game" (its page, the Package Installer's row) */
	unsigned power_cat;                     /* Power's category: its rows are launcher/power.h's actions, in order */
	unsigned adv_cat;                       /* Advanced's category: the WGP map (launcher/wgp_screen.h), then the GPU clock
	                                         * and the temperature limit (launcher/gclk_row.h) */
	unsigned wgp_row, gclk_row, glim_row;   /* their rows in Advanced */
	unsigned perf_cat, hudo_row;            /* Performance's category and its HUD opacity row (a slider, hud_opacity.h) */
	unsigned sw_row;                        /* System's "System Software" row (launcher/update_screen.h: its page) */
	unsigned sys_cat, oss_row, by_row;      /* System's category, its "Open-source software" and "Contributors" rows
	                                         * (launcher/about_screen.h: confirm opens the projects' or the
	                                         * contributors' list in the rows' place) */
	const struct about_data *about;         /* the About data the rows were built from (NULL: none) */
	unsigned hudo;                          /* the opacity the row was built from, percent */
	unsigned huds_row, hudp_row;            /* its HUD size and HUD position rows (the same grammar) */
	unsigned huds, hudp;                    /* the size (percent of Large) and corner they were built from */
	unsigned notif_cat;                     /* Notifications' category: its rows are launcher/notif_set.h's, row k
	                                         * the setting k (enum nset_kind): a toggle, Display Time a slider */
	unsigned nset[NSET_N];                  /* the values they were built from (each one of its list) */
	struct gcr_facts gcr;                   /* the clock's and the limit's facts, as the rows were built from them */
	struct set_store store[SET_ROWS_MAX];   /* by Storage's row */
	/* a storage's titles (DESIGN.md "Storage", A storage's titles; home.html slTitles): by Storage's row, its
	 * storage's name ("Console storage", "USB drive 1"), read only (NTFS), and its games, the largest first (the
	 * ones not counted yet, then the ones that could not be, after them; equal sizes by name); each game's value
	 * (its size as gb(), "Counting", "Not known") */
	char store_name[SET_ROWS_MAX][16];
	bool store_ro[SET_ROWS_MAX];
	/* by Storage's row: its storage's id (0 the console's, 1 + slot a drive's, SET_SSD), its free bytes (f_bavail), whether
	 * its size is known (statvfs answered), and a FAT drive (a file of 4 GiB or more cannot go there) */
	unsigned store_id[SET_ROWS_MAX];
	unsigned long long store_free[SET_ROWS_MAX];
	bool store_known[SET_ROWS_MAX], store_fat[SET_ROWS_MAX];
	bool store_silent[SET_ROWS_MAX];        /* it does not answer (launcher/slow_io.h): listed, nothing can be done there */
	unsigned nord[SET_ROWS_MAX];
	unsigned char ord[SET_ROWS_MAX][SET_GAMES];
	unsigned ngames;
	struct set_game game[SET_GAMES];
	char gval[SET_GAMES][16];
	/* the title ariel_copy works on (sys_facts' copy_*; copy_title -1 with its folder in copy_dir: a damaged one):
	 * Options' actions of the others are off with "<name> is copying", "is moving", ... (one at a time: ariel_copy's
	 * lock, its status busy) */
	bool copy_on;
	int copy_title;
	enum set_busy copy_busy;
	char copy_name[128], copy_dir[512];
	/* the run as a storage's titles say it (launcher/home.h copy_list_text): the row's value in the size's place
	 * ("Copying 33%", "Moving 33%", "Paused", "Deleting") and the panel's note ("Copying to console storage: 33%.") */
	char copy_value[24], copy_note[96];
	struct nest_view nest;          /* what the folder of the title a Delete question is on holds besides it */
	unsigned ctl;                   /* SET_CTL_* (0; set by a test after settings_build) */
};
/* The tests' controls in struct settings (shell/copy_store_test), 0 in the launcher: a code defect each */
enum {
	SET_CTL_SIZE_VALUE = 1u << 0,   /* set_list_value: the size always, never the run's value */
	SET_CTL_NO_GONE = 1u << 1,      /* launcher/home.h settings_scene: the Storage card, never the greyed one */
	SET_CTL_BUSY_COPY = 1u << 2,    /* set_opts: every run named a copy */
	SET_CTL_ROW_IS_STORE = 1u << 3, /* set_move_row: the question's row d taken as Storage's row d */
	SET_CTL_NEST_ANY = 1u << 4,     /* set_nest_ready: Delete on before the folder was listed */
	SET_CTL_NO_CANCEL = 1u << 6,   /* set_list_cancel: no title of the list can be cancelled */
	SET_CTL_NTFS_ON = 1u << 5,      /* set_opts: Delete on for a title on NTFS */
};

/* What the rows show. Text fields "" and numbers 0: not known (the row says so). */
struct sys_facts {
	char conn[32];                  /* the display's connector, "DP-1" ("": no display, an image dump) */
	unsigned mode_w, mode_h;        /* its mode */
	double mode_hz;
	char audio_dev[16];             /* "C,D" from titles.conf ("": the system's default device) */
	bool beep;                      /* the navigation sound plays (--audio on or required) */
	char pad[64];                   /* pad 0's name ("": none connected) */
	unsigned hud;                   /* the HUD's level a title starts with, 0..3 */
	unsigned hud_opacity;           /* its opacity, percent (launcher/hud_opacity.h; 0: not known, read as 100) */
	unsigned hud_size;              /* its size, percent of Large (the same; 0: not known, read as Medium) */
	unsigned hud_position;          /* its corner (the same, enum hud_corner; 0 the top left) */
	unsigned notif[NSET_N];         /* Settings > Notifications' values (launcher/notif_set.h; 0: not known, read as
	                                 * the default) */
	char gpu[64];                   /* the GPU's name ("": the device was not opened) */
	unsigned cus;                   /* its active compute units */
	unsigned long long vram;        /* its memory, bytes */
	char cpu[96];                   /* /proc/cpuinfo model name */
	unsigned threads;
	unsigned long long ram;         /* sysinfo totalram x mem_unit */
	char os[96], kernel[64];        /* os-release PRETTY_NAME, uname release */
	unsigned long long disk_free, disk_total;       /* the titles' folder's file system (0 total: not read) */
	char disk_fs[16];               /* its type as /proc/mounts names it ("ext4"; "": not read) */
	unsigned ndrives;               /* the USB drives mounted, by slot */
	struct set_drive { unsigned slot; char fs[8]; unsigned long long free, total; } drive[SET_DRIVES];
	bool ssd;                       /* the internal SSD is mounted (slot unused in ssd_at) */
	struct set_drive ssd_at;
	/* the library's games on each storage (by its id): how many, the bytes of the ones
	 * counted (launcher/dirsize.h) and how many are not counted yet */
	struct set_tsum { unsigned n, counting; unsigned long long bytes; } tsum[SET_STORES];
	unsigned ngames;                /* the library's games and the damaged titles, each with its storage and size
	                                 * (Storage's lists; tsum counts the games alone) */
	struct set_game game[SET_GAMES];
	unsigned silent;                /* the storages that do not answer, bit by id (launcher/slow_io.h) */
	unsigned copy_stores;           /* those the run of copy_on works on */
	bool power_can;                 /* PID 1 is ArielOS's init (launcher/power.h power_guard): Power's rows can run */
	/* ariel_copy running (launcher/copy_run.h): on the library's title copy_title, named copy_name */
	bool copy_on;
	int copy_title;
	enum set_busy copy_busy;
	char copy_name[128], copy_dir[512];
	struct nest_view nest;                  /* the open Delete question's folder (launcher/copy_nested.h) */
	char copy_value[24], copy_note[96];     /* its value and note in a storage's titles (settings.copy_value) */
	const struct wgp_view *wgp;     /* Advanced's WGP map as last read (launcher/wgp_screen.h; NULL: not read) */
	struct gcr_facts gcr;           /* Advanced's GPU clock and limit: the files' values and the launcher's state */
	/* System's About (launcher/about.h, main's: the version stamped in the image, who made it, the
	 * open-source projects and their licence texts; NULL: none, the rows say "Not known") */
	const struct about_data *about;
	const struct upd_run *upd;      /* the system update (launcher/update_run.h; NULL: none, the version alone) */
	bool power_held;                /* an install goes: power_can is false for that, and the rows say so */
	bool loc_row;                   /* the Package Installer is there: Storage has its "Installation Location" */
};

/* Settings > Power's own words (home.html SPW): each row's note, the one when the system cannot be signalled, and
 * the panel of the question's two answers. The rows' labels, the question and its answers are launcher/power.h's. */
#define SET_PW_NOTE_RESTART "Restarts the console, after a question. " POWER_RESTART_NOTE
#define SET_PW_NOTE_OFF     "Turns the console off, after a question."
#define SET_PW_NOT_HERE     "This system is not ArielOS: the launcher does not restart it or turn it off."
#define SET_PW_HELD         "Not available while an update is installed. Do not turn the console off."
#define SET_PW_SENT         "The system is stopping."

/* The panel of Power's question p (at POWER_ASK or POWER_SENT): the focused answer as the heading and what it
 * does as the note; once sent, the action and that the system is stopping. open: the name of the title open
 * behind Home (NULL or "": none). */
static inline void set_power_panel(const struct power *p, const char *open, char *head, size_t nh, char *note, size_t nn)
{
	const bool t = open && open[0], off = p->act == POWER_OFF;
	const unsigned a = p->act < POWER_NACTS ? p->act : 0;
	if (p->at == POWER_SENT) {
		snprintf(head, nh, "%s", power_label[a]);
		snprintf(note, nn, "%s", SET_PW_SENT);
	} else if (p->sel != 1) {
		snprintf(head, nh, "%s", t ? POWER_SAFE_OPEN : POWER_SAFE);
		if (t)
			snprintf(note, nn, "Back to Settings; %s stays open.", open);
		else
			snprintf(note, nn, "Back to Settings, nothing done.");
	} else {
		snprintf(head, nh, "%s", power_label[a]);
		if (t)
			snprintf(note, nn, "%s closes, then the console %s.", strcmp(open, POWER_UNNAMED) ? open : "The open game", off ? "turns off" : "restarts");
		else
			snprintf(note, nn, "The console %s now.", off ? "turns off" : "restarts");
	}
}

/* A file system as /proc/mounts names it (the kernel's type: usb-mount's exfat, vfat, ntfs3) as Settings writes it,
 * or NULL (not a drive's). vfat is "FAT": the mount does not say FAT12, 16 or 32. */
static inline const char *set_fs_name(const char *type)
{
	return !strcmp(type, "exfat") ? "exFAT" : !strcmp(type, "vfat") ? "FAT" :
	       !strcmp(type, "ntfs3") || !strcmp(type, "ntfs") ? "NTFS" : NULL;
}

/* The internal SSD in a /proc/mounts text: a line whose mount point is /mnt/ext1 exactly, its type (btrfs today:
 * ext1-mount binds the volume's games folder there). With none, /mnt/ext1 is an empty folder of the system's. */
static inline bool set_ssd_parse(const char *text, char *fs, size_t nfs)
{
	for (const char *l = text; l && *l;) {
		const char *e = strchr(l, '\n');
		char line[512], src[256], mp[256], type[32];
		const size_t n = e ? (size_t)(e - l) : strlen(l);
		snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line ? n : sizeof line - 1), l);
		l = e ? e + 1 : NULL;
		if (sscanf(line, "%255s %255s %31s", src, mp, type) == 3 && !strcmp(mp, SET_SSD_MP)) {
			snprintf(fs, nfs, "%.7s", type);
			return true;
		}
	}
	fs[0] = 0;
	return false;
}

/* The drives in a /proc/mounts text (proc(5): source, mount point, type, options, 0, 0, a line each): the lines at
 * /mnt/usb0..7 exactly whose type is a drive's, by slot, the first line of a slot only. Sizes 0 (the caller's
 * statvfs). */
static inline void set_drives_parse(const char *text, struct sys_facts *f)
{
	f->ndrives = 0;
	bool have[SET_DRIVES] = { false };
	char type_of[SET_DRIVES][8];
	for (const char *l = text; l && *l;) {
		const char *e = strchr(l, '\n');
		char line[512], src[256], mp[256], type[32];
		const size_t n = e ? (size_t)(e - l) : strlen(l);
		snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line ? n : sizeof line - 1), l);
		l = e ? e + 1 : NULL;
		if (sscanf(line, "%255s %255s %31s", src, mp, type) != 3 || strncmp(mp, "/mnt/usb", 8) ||
		    mp[8] < '0' || mp[8] >= '0' + SET_DRIVES || mp[9] || !set_fs_name(type))
			continue;
		const unsigned slot = (unsigned)(mp[8] - '0');
		if (have[slot])
			continue;
		have[slot] = true;
		snprintf(type_of[slot], sizeof type_of[slot], "%.7s", type);
	}
	f->ssd = set_ssd_parse(text, f->ssd_at.fs, sizeof f->ssd_at.fs);
	for (unsigned k = 0; k < SET_DRIVES; k++)
		if (have[k]) {
			struct set_drive *d = &f->drive[f->ndrives++];
			memset(d, 0, sizeof *d);
			d->slot = k;
			memcpy(d->fs, type_of[k], sizeof d->fs);
		}
}

/* Bytes in decimal gigabytes with one decimal ("15.6 GB"), as the Information sheet's size (home.h size_text). */
static inline void set_gb(unsigned long long b, char *out, size_t n)
{
	const unsigned long long t = (b + 50000000ull) / 100000000ull;     /* tenths of a GB, rounded */
	snprintf(out, n, "%llu.%llu GB", t / 10, t % 10);
}

/* Free space as Storage writes it (home.html gb()): decimal GB, whole from 100 GB, else to a tenth without ".0"
 * ("303 GB", "60.9 GB", "64 GB"). */
static inline void set_gb_short(unsigned long long b, char *out, size_t n)
{
	if (b >= 100000000000ull) {
		snprintf(out, n, "%llu GB", (b + 500000000ull) / 1000000000ull);
		return;
	}
	const unsigned long long t = (b + 50000000ull) / 100000000ull;
	if (t % 10)
		snprintf(out, n, "%llu.%llu GB", t / 10, t % 10);
	else
		snprintf(out, n, "%llu GB", t / 10);
}

/* A refresh rate as the prototype writes it, "60 Hz"; two decimals when it is not whole ("59.94 Hz"). */
static inline void set_hz(double hz, char *out, size_t n)
{
	const long c = (long)(hz * 100 + 0.5);
	if (c % 100)
		snprintf(out, n, "%ld.%02ld Hz", c / 100, c % 100);
	else
		snprintf(out, n, "%ld Hz", c / 100);
}

static inline struct set_row *set_add(struct set_cat *c, const char *label, enum set_src src, const char *note)
{
	struct set_row *r = &c->row[c->n++];
	snprintf(r->label, sizeof r->label, "%.31s", label);
	snprintf(r->note, sizeof r->note, "%s", note);
	r->value[0] = 0;
	r->src = src;
	return r;
}

#define SET_SEP         " \xc2\xb7 "    /* home.html: space, U+00B7, space */
#define SET_TIMES       " \xc3\x97 "    /* U+00D7 */
static const char *const set_hud_names[4] = { "Off", "Frame rate", "Frame rate and frame time", "Frame-time graph" };

/* A share of total as the prototype's bar writes it: max(0, v / total x 100).toFixed(2), in hundredths of a percent
 * (toFixed rounds half away from zero; 0 when total is not known). */
static inline unsigned set_share(unsigned long long v, unsigned long long total)
{
	return total ? (unsigned)(((long double)v * 10000.0L) / (long double)total + 0.5L) : 0;
}

/* Storage's panel of one storage (home.html storeVis): the used share as titles (the library's games there) and
 * other files (the rest of what is used: the system, saves, any other file, and on the console the blocks kept for
 * root, as statvfs's f_bavail leaves them out), the facts. While a game's size is still counted, the titles' share
 * grows and "Titles" and "Other files" say so (DESIGN.md has no counting state: the author's call, 2026-11-21). */
static inline void set_store_make(const struct set_tsum *t, unsigned long long total, unsigned long long free,
                                  const char *fs, bool ro, struct set_store *o)
{
	char a[24], b[24];
	memset(o, 0, sizeof *o);
	const unsigned long long used = total > free ? total - free : 0, ti = t->bytes < used ? t->bytes : used;
	o->bar_ti = set_share(ti, total);
	o->bar_ot = set_share(used - ti, total);
	static const char *const k[SET_FACTS] = { "Total", "Titles", "Other files", "Free", "File system" };
	for (unsigned i = 0; i < SET_FACTS; i++)
		snprintf(o->fact[i][0], sizeof o->fact[i][0], "%s", k[i]);
	if (!total) {
		for (unsigned i = 0; i < SET_FACTS - 1; i++)
			snprintf(o->fact[i][1], sizeof o->fact[i][1], "Not known");
	} else {
		set_gb_short(total, a, sizeof a);
		snprintf(o->fact[0][1], sizeof o->fact[0][1], "%s", a);
		set_gb_short(ti, b, sizeof b);
		if (t->counting)
			snprintf(o->fact[1][1], sizeof o->fact[1][1], "%u %s, counting", t->n, t->n == 1 ? "title" : "titles");
		else
			snprintf(o->fact[1][1], sizeof o->fact[1][1], "%u %s, %s", t->n, t->n == 1 ? "title" : "titles", b);
		set_gb_short(used - ti, a, sizeof a);
		snprintf(o->fact[2][1], sizeof o->fact[2][1], "%s", t->counting ? "Counting" : !strcmp(a, "0 GB") ? "None" : a);
		set_gb_short(free, a, sizeof a);
		snprintf(o->fact[3][1], sizeof o->fact[3][1], "%s", a);
	}
	snprintf(o->fact[4][1], sizeof o->fact[4][1], "%.15s%s", fs && *fs ? fs : "Not known", ro ? SET_SEP "read only" : "");
}

/* Storage's lists' order: the size, the largest first, a size not known after every known one (counting, then
 * failed), then the name (strcmp), then the library's order. The damaged titles after the games, by name (their
 * value is why, not a size). */
static inline bool set_game_before(const struct set_game *a, unsigned ia, const struct set_game *b, unsigned ib)
{
	if (a->bad[0] || b->bad[0]) {
		if (!a->bad[0] != !b->bad[0])
			return !a->bad[0];
		const int c = strcmp(a->name, b->name);
		return c ? c < 0 : ia < ib;
	}
	const unsigned ra = a->state == SET_SIZE_DONE ? 0 : a->state == SET_SIZE_COUNTING ? 1 : 2,
	               rb = b->state == SET_SIZE_DONE ? 0 : b->state == SET_SIZE_COUNTING ? 1 : 2;
	if (ra != rb)
		return ra < rb;
	if (!ra && a->size != b->size)
		return a->size > b->size;
	const int c = strcmp(a->name, b->name);
	return c ? c < 0 : ia < ib;
}

/* The games of Storage's row r (storage id) into s->ord[r], in set_game_before's order (an insertion sort: at most
 * SET_GAMES). */
static inline void set_list_build(struct settings *s, unsigned r, unsigned id)
{
	unsigned n = 0;
	for (unsigned i = 0; i < s->ngames; i++) {
		if (s->game[i].store != id)
			continue;
		unsigned k = n++;
		while (k && set_game_before(&s->game[i], i, &s->game[s->ord[r][k - 1]], s->ord[r][k - 1])) {
			s->ord[r][k] = s->ord[r][k - 1];
			k--;
		}
		s->ord[r][k] = (unsigned char)i;
	}
	s->nord[r] = n;
}

/* Advanced's GPU clock and limit: the user's two files in data_dir (<root>/system_data/priv/arielos), through
 * system/libs/gpu_clock.h (a missing file reads as 1000 MHz and 85 C, a refused one too, and says so). The launcher's
 * running state (f->gcr.run) is the caller's. */
static inline void sys_facts_read_gcr(struct sys_facts *f, const char *data_dir)
{
	char why[PATH_MAX + 96];
	f->gcr.mhz_rc = gclk_choice_load(data_dir, &f->gcr.mhz, why, sizeof why);
	f->gcr.limit_rc = gclk_limit_load(data_dir, &f->gcr.limit, why, sizeof why);
}

static inline void settings_build(const struct sys_facts *f, struct settings *s)
{
	memset(s, 0, sizeof *s);
	s->copy_on = f->copy_on;
	s->copy_title = f->copy_title;
	s->copy_busy = f->copy_busy;
	snprintf(s->copy_name, sizeof s->copy_name, "%s", f->copy_name);
	snprintf(s->copy_dir, sizeof s->copy_dir, "%s", f->copy_dir);
	s->nest = f->nest;
	snprintf(s->copy_value, sizeof s->copy_value, "%s", f->copy_value);
	snprintf(s->copy_note, sizeof s->copy_note, "%s", f->copy_note);
	struct set_cat *c = &s->cat[s->ncat++];
	struct set_row *r;
	char a[48], b[48];
	c->name = "Display";
	r = set_add(c, "Output", SET_SRC_BOARD, "The connector the launcher drives, as the kernel's display driver names it.");
	snprintf(r->value, sizeof r->value, "%s", f->conn[0] ? f->conn : "None");
	r = set_add(c, "Mode", SET_SRC_BOARD,
	            "The monitor's preferred mode, the one the launcher drives. Another mode is not offered yet.");
	if (f->mode_w) {
		set_hz(f->mode_hz, a, sizeof a);
		snprintf(r->value, sizeof r->value, "%u%s%u%s%s", f->mode_w, SET_TIMES, f->mode_h, SET_SEP, a);
	} else
		snprintf(r->value, sizeof r->value, "Not known");
	set_add(c, "Interface area", SET_SRC_DESIGN,
	        "The interface is designed at 1920 \xc3\x97 1080; a wider screen centres it and grows the side margins.");
	snprintf(c->row[c->n - 1].value, sizeof c->row[0].value, "16:9, centred");

	c = &s->cat[s->ncat++];
	c->name = "Sound";
	r = set_add(c, "Output", SET_SRC_SDK,
	            "The device titles.conf's audio line names; the launcher and every title play there.");
	if (f->audio_dev[0])
		snprintf(r->value, sizeof r->value, "ALSA device %s", f->audio_dev);
	else
		snprintf(r->value, sizeof r->value, "The system's default");
	r = set_add(c, "Format", SET_SRC_SDK, "What every title's audio port plays.");
	snprintf(r->value, sizeof r->value, "48 kHz%sstereo%s16-bit", SET_SEP, SET_SEP);
	r = set_add(c, "Navigation sound", SET_SRC_SDK,
	            "A short tone (880 Hz, 80 ms) on every move. Every sound doubles a visible change.");
	snprintf(r->value, sizeof r->value, "%s", f->beep ? "On" : "Off");

	c = &s->cat[s->ncat++];
	c->name = "Controllers";
	r = set_add(c, "Pad 1", SET_SRC_BOARD, "The first pad, as its driver names it.");
	snprintf(r->value, sizeof r->value, "%s", f->pad[0] ? f->pad : "Not connected");
	r = set_add(c, "Repeat", SET_SRC_SDK, "How a held direction repeats in the launcher.");
	snprintf(r->value, sizeof r->value, "400 ms, then every 120 ms");

	c = &s->cat[s->ncat++];
	c->name = "Performance";
	r = set_add(c, "HUD over titles", SET_SRC_SDK,
	            "What every title starts with in its top corner. The launcher's --hud option sets it; it is not "
	            "kept across a restart yet.");
	snprintf(r->value, sizeof r->value, "%s", set_hud_names[f->hud < 4 ? f->hud : 0]);
	/* the HUD's opacity (launcher/hud_opacity.h; the author, 2026-12-18): a slider, confirm adjusts, kept in the user's
	 * file by the launcher; no source line, as Advanced's GPU clock and limit (the user's own settings) */
	s->perf_cat = s->ncat - 1;
	s->hudo_row = c->n;
	s->hudo = hudo_use(f->hud_opacity);
	r = set_add(c, HUDO_LABEL, SET_SRC_NONE, HUDO_NOTE);
	hudo_text(s->hudo, r->value, sizeof r->value);
	/* its size and position (the author, 2026-12-19): the same grammar, under the opacity */
	s->huds_row = c->n;
	s->huds = hudset_use(HUDSET_SIZE, f->hud_size);
	r = set_add(c, HUDS_LABEL, SET_SRC_NONE, HUDS_NOTE);
	hudset_text(HUDSET_SIZE, s->huds, r->value, sizeof r->value);
	s->hudp_row = c->n;
	s->hudp = hudset_use(HUDSET_POSITION, f->hud_position);
	r = set_add(c, HUDP_LABEL, SET_SRC_NONE, HUDP_NOTE);
	hudset_text(HUDSET_POSITION, s->hudp, r->value, sizeof r->value);

	/* Notifications (launcher/notif_set.h; sdk/PROPOSAL-notifications.md, the rows the author agreed on 2026-12-22):
	 * the console's Allow Pop-Up Notifications, Show Preview, Display Time, then each type's "during games" switch;
	 * a two-valued row flips on confirm, Display Time a slider in the HUD's grammar (notif_set.h nset_nav), kept in
	 * the user's files by the launcher; no source line */
	c = &s->cat[s->ncat++];
	c->name = "Notifications";
	s->notif_cat = s->ncat - 1;
	for (unsigned k = 0; k < NSET_N; k++) {
		s->nset[k] = uset_use(&nset_defs[k], f->notif[k]);
		r = set_add(c, nset_defs[k].label, SET_SRC_NONE, nset_note(k));
		uset_text(&nset_defs[k], s->nset[k], r->value, sizeof r->value);
	}

	c = &s->cat[s->ncat++];
	c->name = "System";
	/* About (launcher/about_screen.h; the author, 2026-12-19): Software is "ArielOS · <version>" (the commit stamped in
	 * the image), then who made it; the open-source projects come last, a chevron (confirm opens their list in the
	 * rows' place). The data is main's (launcher/about.h): read from the image, so the board's
	 * source line; the sample line when the data's sample is true (the tests' samples); Source code the same; "Contributors" has
	 * none (a fact of the project, not of this board; the author, 2026-12-22: the list, its creator marked, in place of
	 * 2026-12-19's "Created by"), a chevron (confirm opens their list in the rows' place) */
	s->sys_cat = s->ncat - 1;
	s->about = f->about;
	/* sample data (the tests' samples) says so in place of the board's source (ABOUT_CTL_SAMPLE_AS_BOARD: the test's control) */
	const enum set_src asrc = f->about && f->about->sample && !(about_ctl & ABOUT_CTL_SAMPLE_AS_BOARD) ? SET_SRC_SAMPLE
	                        : SET_SRC_BOARD;
	s->sw_row = c->n;
	r = set_add(c, ABOUT_SW_LABEL, asrc, ABOUT_SW_NOTE);
	upp_row_value(f->upd, r->value, sizeof r->value);
	if (r->value[0])
		;       /* the update's state in the version's place; the panel says both versions */
	else if (f->about && f->about->version[0])
		snprintf(r->value, sizeof r->value, ABOUT_SW_NAME SET_SEP "%.60s", f->about->version);
	else
		snprintf(r->value, sizeof r->value, "Not known");
	/* the value: the first contributor's name (the creator), with the others' count when there are more */
	s->by_row = c->n;
	r = set_add(c, ABOUT_BY_LABEL, SET_SRC_NONE, ABOUT_BY_NOTE);
	{
		const unsigned nb = about_list_n(f->about, ABOUT_PEOPLE);
		if (!(about_ctl & ABOUT_CTL_BY_NO_UNKNOWN) && (!nb || !f->about->contrib[0].name[0]))
			snprintf(r->value, sizeof r->value, "Not known");
		else {
			/* the name's first ABOUT_BY_NAME_MAX bytes, cut at a character's start (launcher/about.h
			 * about_utf8_fit, as about_copy cuts; ABOUT_CTL_BY_CUT_BYTE: the test's control, cut at a byte) */
			const char *nm = f->about->contrib[0].name;
			const size_t nl = strlen(nm);
			const int nk = (int)((about_ctl & ABOUT_CTL_BY_CUT_BYTE) ? (nl < ABOUT_BY_NAME_MAX ? nl : ABOUT_BY_NAME_MAX)
			                                                         : about_utf8_fit(nm, nl, ABOUT_BY_NAME_MAX));
			if (nb == 1)
				snprintf(r->value, sizeof r->value, "%.*s", nk, nm);
			else
				snprintf(r->value, sizeof r->value, ABOUT_BY_MORE, nk, nm,
				         (about_ctl & ABOUT_CTL_BY_COUNT_ALL) ? nb : nb - 1);
		}
	}
	/* the official repository (the author, 2026-12-19): shipped with the version and the credits, so the same source */
	{       /* the full address: the row's value (it slides when focused, launcher/slide.h) and the panel's note */
		const bool rk = f->about && f->about->repo[0];
		char note[sizeof r->note];
		snprintf(note, sizeof note, ABOUT_REPO_NOTE, rk ? f->about->repo : "not known yet");
		r = set_add(c, ABOUT_REPO_LABEL, asrc, note);
		snprintf(r->value, sizeof r->value, "%.120s", rk ? f->about->repo : "Not known");
	}
	r = set_add(c, "Graphics", SET_SRC_BOARD, "Read from the kernel's GPU driver, amdgpu.");
	if (f->gpu[0])
		snprintf(r->value, sizeof r->value, "%.60s%s%u compute units", f->gpu, SET_SEP, f->cus);
	else
		snprintf(r->value, sizeof r->value, "Not opened");
	r = set_add(c, "Processor", SET_SRC_BOARD, "Read from the kernel (/proc/cpuinfo).");
	snprintf(r->value, sizeof r->value, "%s%s%u threads", f->cpu[0] ? f->cpu : "Not known", SET_SEP, f->threads);
	r = set_add(c, "Memory", SET_SRC_BOARD,
	            "The memory the system sees, and the part set aside for the graphics before the system starts.");
	set_gb(f->ram, a, sizeof a);
	if (f->vram) {
		set_gb(f->vram, b, sizeof b);
		snprintf(r->value, sizeof r->value, "%s%s%s for graphics", a, SET_SEP, b);
	} else
		snprintf(r->value, sizeof r->value, "%s", a);
	r = set_add(c, "Base system", SET_SRC_BOARD, "The Linux system under the console today.");
	snprintf(r->value, sizeof r->value, "%.60s%skernel %.40s", f->os[0] ? f->os : "Linux", SET_SEP,
	         f->kernel[0] ? f->kernel : "not known");
	s->oss_row = c->n;
	r = set_add(c, ABOUT_OSS_LABEL, asrc, ABOUT_OSS_NOTE);
	if (f->about && f->about->nproj)
		snprintf(r->value, sizeof r->value, "%u %s", f->about->nproj, f->about->nproj == 1 ? "project" : "projects");
	else
		snprintf(r->value, sizeof r->value, "Not known");

	/* Storage (DESIGN.md "Storage", sdk/PROPOSAL-title-copy.md 5; the PS5's Settings > Storage): the console's
	 * storage (the titles' folder's file system), the internal SSD when it is mounted, then each drive mounted, by
	 * slot, "USB drive <slot + 1>". */
	c = &s->cat[s->ncat++];
	c->name = "Storage";
	r = set_add(c, "Console storage", SET_SRC_BOARD, "The console's own disk: its titles, every user's saves and the system.");
	if (f->disk_total) {
		set_gb_short(f->disk_free, a, sizeof a);
		snprintf(r->value, sizeof r->value, "%s free", a);
	} else
		snprintf(r->value, sizeof r->value, "Not known");
	s->store_cat = s->ncat - 1;
	s->loc_row = f->loc_row;
	set_store_make(&f->tsum[0], f->disk_total, f->disk_free, f->disk_fs, false, &s->store[0]);
	s->ngames = f->ngames < SET_GAMES ? f->ngames : SET_GAMES;
	memcpy(s->game, f->game, sizeof s->game[0] * s->ngames);
	for (unsigned i = 0; i < s->ngames; i++) {
		if (s->game[i].state == SET_SIZE_DONE)
			set_gb_short(s->game[i].size, s->gval[i], sizeof s->gval[i]);
		else
			snprintf(s->gval[i], sizeof s->gval[i], "%s", s->game[i].state == SET_SIZE_COUNTING ? "Counting" : "Not known");
	}
	snprintf(s->store_name[0], sizeof s->store_name[0], "Console storage");
	s->store_free[0] = f->disk_free;
	s->store_known[0] = f->disk_total != 0;
	set_list_build(s, 0, 0);
	if (f->ssd) {
		const struct set_drive *d = &f->ssd_at;
		const unsigned i = c->n;
		set_store_make(&f->tsum[SET_SSD], d->total, d->free, d->fs, false, &s->store[i]);
		snprintf(s->store_name[i], sizeof s->store_name[0], SET_SSD_NAME);
		s->store_id[i] = SET_SSD;
		s->store_free[i] = d->free;
		s->store_known[i] = d->total != 0;
		set_list_build(s, i, SET_SSD);
		r = set_add(c, SET_SSD_NAME, SET_SRC_BOARD,
		            "The SSD inside the console. Its titles play from it; it is written only while one is deleted.");
		if (d->total) {
			set_gb_short(d->free, a, sizeof a);
			snprintf(r->value, sizeof r->value, "%s free", a);
		} else
			snprintf(r->value, sizeof r->value, "Not known");
	}
	for (unsigned k = 0; k < f->ndrives && k < SET_DRIVES && c->n + f->loc_row < SET_ROWS_MAX; k++) {
		const struct set_drive *d = &f->drive[k];
		const char *fs = set_fs_name(d->fs);
		const bool ntfs = fs && !strcmp(fs, "NTFS");
		set_store_make(&f->tsum[1 + (d->slot < SET_DRIVES ? d->slot : 0)], d->total, d->free, fs ? fs : d->fs, ntfs,
		               &s->store[c->n]);
		snprintf(s->store_name[c->n], sizeof s->store_name[0], "USB drive %u", d->slot + 1);
		s->store_ro[c->n] = ntfs;
		s->store_id[c->n] = 1 + (d->slot < SET_DRIVES ? d->slot : 0);
		s->store_free[c->n] = d->free;
		s->store_known[c->n] = d->total != 0;
		s->store_fat[c->n] = fs && !strcmp(fs, "FAT");
		set_list_build(s, c->n, 1 + (d->slot < SET_DRIVES ? d->slot : 0));
		snprintf(b, sizeof b, "USB drive %u%s%.7s", d->slot + 1, SET_SEP, fs ? fs : d->fs);
		r = set_add(c, b, SET_SRC_BOARD, ntfs ? "NTFS is never written: its titles play from it. It can be removed at any time."
		                                      : "Read only, so it can be removed at any time.");
		if (ntfs)
			snprintf(r->value, sizeof r->value, "Read only");
		else if (d->total) {
			set_gb_short(d->free, a, sizeof a);
			snprintf(r->value, sizeof r->value, "%s free", a);
		} else
			snprintf(r->value, sizeof r->value, "Not known");
	}

	/* a storage that does not answer: said in the value and the note, whatever it held is still listed */
	for (unsigned i = 1; i < c->n && i < SET_ROWS_MAX; i++) {
		if (!(f->silent >> s->store_id[i] & 1u))
			continue;
		s->store_silent[i] = true;
		snprintf(c->row[i].value, sizeof c->row[i].value, "%s",
		         f->copy_on && (f->copy_stores >> s->store_id[i] & 1u) ? SET_SILENT_BUSY : SET_SILENT);
		snprintf(c->row[i].note, sizeof c->row[i].note, "%s", SET_SILENT_NOTE);
	}

	/* Advanced (DESIGN.md "Settings, Advanced (the WGP map)"; home.html CATS Advanced): after Storage, before Power;
	 * the WGP map, its value the shown map's compute units ("Not known yet" until the factory map is recorded), a
	 * chevron (confirm opens the map: launcher/wgp_screen.h); then the GPU clock and the temperature limit
	 * (launcher/gclk_row.h; no source line: the author, 2026-12-18; "Not known" while the facts were not read: a test's or a dump's facts) */
	c = &s->cat[s->ncat++];
	c->name = "Advanced";
	s->adv_cat = s->ncat - 1;
	{
		char note[sizeof c->row[0].note];
		wgs_row_note(f->wgp, note, sizeof note);
		s->wgp_row = c->n;
		r = set_add(c, WGS_ROW_LABEL, SET_SRC_BOARD, note);
		wgs_cus_text(f->wgp, r->value, sizeof r->value);
		/* the GPU clock (a choice: confirm opens the five points) and the temperature limit (a slider: confirm
		 * adjusts), launcher/gclk_row.h; the user's files, set by the system */
		s->gcr = f->gcr;
		s->gclk_row = c->n;
		r = set_add(c, GCR_CLOCK_LABEL, SET_SRC_NONE, GCR_CLOCK_NOTE);
		if (gclk_valid(f->gcr.mhz))
			gcr_mhz_text(f->gcr.mhz, r->value, sizeof r->value);
		else
			snprintf(r->value, sizeof r->value, "Not known");
		gcr_limit_note(&f->gcr, f->gcr.limit, 0, note, sizeof note);
		s->glim_row = c->n;
		r = set_add(c, GCR_LIMIT_LABEL, SET_SRC_NONE, note);
		if (gclk_limit_valid(f->gcr.limit))
			gcr_limit_text(f->gcr.limit, r->value, sizeof r->value);
		else
			snprintf(r->value, sizeof r->value, "Not known");
	}

	/* Debug Settings (after Advanced; the author, 2026-12-29): "Game", a chevron: confirm opens its page in the rows'
	 * place, the Package Installer's row (launcher/pkg_draw.h; the words are pkg_screen.h's PKS_DEBUG, _GAME, _GAME_NOTE,
	 * which reads this file: shell/pkg_draw_test holds them equal) */
	c = &s->cat[s->ncat++];
	c->name = "Debug Settings";
	s->dbg_cat = s->ncat - 1;
	s->dbg_game_row = c->n;
	set_add(c, "Game", SET_SRC_NONE, "Installs games from package files.");

	/* Power (DESIGN.md "Power", Settings; launcher/power.h): the power button's two items as rows, in power_act's
	 * order, the rail's last category. Where PID 1 is not ArielOS's init they say so and cannot run. */
	c = &s->cat[s->ncat++];
	c->name = "Power";
	s->power_cat = s->ncat - 1;
	for (unsigned k = 0; k < POWER_NACTS; k++) {
		r = set_add(c, power_label[k], SET_SRC_SYSTEM,
		            f->power_held ? SET_PW_HELD : !f->power_can ? SET_PW_NOT_HERE : k == POWER_OFF ? SET_PW_NOTE_OFF : SET_PW_NOTE_RESTART);
		snprintf(r->value, sizeof r->value, "%s", f->power_held ? POWER_HELD : f->power_can ? "" : POWER_NOT_HERE);
	}
}

/* ---- Options on a title page: its storage actions and their question (DESIGN.md "Storage", Options and The
 * question; home.html optList, askRows, sWhy; sdk/PROPOSAL-title-copy.md 5). An answer starts ariel_copy (the
 * launcher, launcher/copy_run.h; set_ask_target names its target). SET_ACT_CANCEL is the question on the page of the
 * title copying (home.html askRows "cancel"). SET_ACT_RATE_CAP is the title's own setting after the storage actions,
 * the frame-rate cap (launcher/home.h page_opts; it asks nothing, Confirm steps its value);
 * SET_ACT_PATCHES, after it, opens the title's Patches (launcher/patches.h). ---- */
enum set_act { SET_ACT_NONE, SET_ACT_MOVE, SET_ACT_DELETE, SET_ACT_COPY, SET_ACT_CANCEL, SET_ACT_RATE_CAP, SET_ACT_PATCHES };
#define SET_OPTS     2
#define SET_ASK_ROWS (1 + SET_ROWS_MAX)
#define SET_FAT_MAX  (1ull << 32)       /* FAT keeps a file's size in 32 bits (launcher/dirsize.h): 4 GiB is too large */
/* An item: its action, label, value (why when off), off (cannot run: dim, skipped), sep (the 1 px rule above it, between
 * the storage actions and the title's settings: home.html optList's { sep: true }) */
struct set_opt { enum set_act k; const char *label; char value[160]; bool off; bool sep; };
struct set_ask_row { char label[48]; char value[48]; bool off; const char *hint; };
/* nest: what the title's folder holds besides it, named after the sizes (launcher/home.h nest_fit; NULL: nothing) */
struct set_ask { char q[200]; char sub[240]; unsigned n; struct set_ask_row row[SET_ASK_ROWS]; const struct nest_view *nest; };

/* The game of library index title (NULL: none, a titles.conf entry or not on a storage listed) and its storage's
 * row in Storage (*row). */
static inline const struct set_game *set_game_of(const struct settings *s, int title, unsigned *row)
{
	if (!s || s->store_cat >= s->ncat || title < 0)         /* -1: a damaged title's, in no library */
		return NULL;
	for (unsigned i = 0; i < s->ngames; i++)
		if (s->game[i].title == title)
			for (unsigned r = 0; r < s->cat[s->store_cat].n && r < SET_ROWS_MAX; r++)
				if (s->store_id[r] == s->game[i].store) {
					*row = r;
					return &s->game[i];
				}
	return NULL;
}

/* Storage's row of the d-th USB drive (d from 1): Move's question lists the drives alone, in Storage's order. 0: none.
 * The console's row 0 and the SSD's are never a target: ariel_copy writes there, but the launcher does not offer it. */
static inline unsigned set_move_row(const struct settings *s, unsigned d)
{
	if (s->store_cat >= s->ncat)
		return 0;
	const unsigned n = s->cat[s->store_cat].n < SET_ROWS_MAX ? s->cat[s->store_cat].n : SET_ROWS_MAX;
	if (s->ctl & SET_CTL_ROW_IS_STORE)
		return d < n ? d : 0;
	for (unsigned r = 1; d && r < n; r++)
		if (set_is_usb(s->store_id[r]) && !--d)
			return r;
	return 0;
}

/* Options' storage actions of a title (home.html optList's first part; the title's settings after them are
 * launcher/home.h page_opts'): on the console, "Move to USB drive" (off, "No USB drive", with no drive) and "Delete"; on
 * a drive or the internal SSD, "Copy to console storage" and "Delete" (off, "Read only", on NTFS: it is never written).
 * Another title worked on: each off with what is done with it, "<title> is being deleted" (one ariel_copy at a time;
 * home.html optList puts it on the copy and the move, and Delete too here: ariel_copy deletes as well, and refuses a
 * second run, "busy"). Returns how many (0: none). */
static inline unsigned set_opts(const struct settings *s, int title, struct set_opt o[SET_OPTS])
{
	unsigned r;
	const struct set_game *gm = set_game_of(s, title, &r);
	if (!gm)
		return 0;
	memset(o, 0, sizeof o[0] * SET_OPTS);
	o[0].k = gm->store ? SET_ACT_COPY : SET_ACT_MOVE;
	o[0].label = gm->store ? "Copy to console storage" : "Move to USB drive";
	o[1].k = SET_ACT_DELETE;
	o[1].label = "Delete";
	const bool busy = s->copy_on && s->copy_title != title;
	const unsigned w = (s->ctl & SET_CTL_BUSY_COPY) || s->copy_busy >= SET_NBUSY ? SET_BUSY_COPY : s->copy_busy;
	for (unsigned k = 0; busy && k < SET_OPTS; k++) {
		o[k].off = true;
		snprintf(o[k].value, sizeof o[k].value, "%.120s%s", s->copy_name, set_busy_word[w]);
	}
	if (!busy && !gm->store && !set_move_row(s, 1)) {
		o[0].off = true;
		snprintf(o[0].value, sizeof o[0].value, "No USB drive");
	}
	if (s->store_ro[r] && !(s->ctl & SET_CTL_NTFS_ON)) {    /* whatever else goes on, it stays so */
		o[1].off = true;
		snprintf(o[1].value, sizeof o[1].value, "Read only");
	}
	for (unsigned k = 0; s->store_silent[r] && k < SET_OPTS; k++) {
		o[k].off = true;
		snprintf(o[k].value, sizeof o[k].value, "%s", SET_SILENT);
	}
	return SET_OPTS;
}

/* The target of the answer in row `row` of action k's question (set_ask_make's rows), as ariel_copy names it:
 * "console" (Copy's answer), "usb<slot>" (Move's row d is the d-th drive: set_move_row), "" (Delete: none). false: the
 * row is Keep or not an answer. */
static inline bool set_ask_target(const struct settings *s, enum set_act k, unsigned row, char *out, size_t n)
{
	if (!s || !row)
		return false;
	if (k == SET_ACT_COPY && row == 1) {
		snprintf(out, n, "console");
		return true;
	}
	if (k == SET_ACT_DELETE && row == 1) {
		snprintf(out, n, "%s", "");
		return true;
	}
	const unsigned r = k == SET_ACT_MOVE ? set_move_row(s, row) : 0;
	if (r && set_is_usb(s->store_id[r])) {
		snprintf(out, n, "usb%u", s->store_id[r] - 1);
		return true;
	}
	return false;
}

/* Why Storage's row r cannot take gm, or NULL (home.html sWhy; ariel-copy checks again before it starts): read only
 * (NTFS), a file over 4 GB on FAT, not enough space; while the size is counted (or could not be): "Counting" ("Not
 * known"); a storage whose size is not known: "Not known". */
static inline const char *set_why(const struct settings *s, unsigned r, const struct set_game *gm)
{
	if (s->store_ro[r])
		return "Read only";
	if (s->store_silent[r])
		return SET_SILENT;
	if (gm->state != SET_SIZE_DONE)
		return gm->state == SET_SIZE_COUNTING ? "Counting" : "Not known";
	if (s->store_fat[r] && gm->largest >= SET_FAT_MAX)
		return "A file is over 4 GB";
	if (!s->store_known[r])
		return "Not known";
	if (s->store_free[r] < gm->size)
		return "Not enough space";
	return NULL;
}

/* The storage of row r where a sentence names it as its row does ("Console storage", "USB drive 1"), the SSD with its
 * article. */
static inline const char *set_store_the(const struct settings *s, unsigned r)
{
	return s->store_id[r] == SET_SSD ? SET_SSD_WORD : s->store_name[r];
}

/* Delete's answer row can be taken: the folder's games were listed for this very folder (launcher/copy_nested.h);
 * else why it is off: the list still going (or not begun), held while the internal SSD is written, or a folder ariel_copy
 * would refuse. */
static inline bool set_game_silent(const struct settings *s, const struct set_game *gm)
{
	for (unsigned r = 0; r < SET_ROWS_MAX; r++)
		if (s->store_silent[r] && s->store_id[r] == gm->store)
			return true;
	return false;
}
static inline bool set_nest_ready(const struct settings *s, const struct set_game *gm)
{
	return !set_game_silent(s, gm) && ((s->ctl & SET_CTL_NEST_ANY) || nest_ready(&s->nest, gm->dir));
}
static inline const char *set_nest_value(const struct settings *s, const struct set_game *gm)
{
	return set_game_silent(s, gm) ? SET_SILENT : set_nest_ready(s, gm) ? "" : nest_failed(&s->nest, gm->dir) ? "Not available"
	       : nest_waits(&s->nest, gm->dir) ? "Waiting" : "Checking";
}
#define SET_NEST_WAITS "Its folder is read when the internal SSD is free."
#define SET_NO_DELETE "It cannot be deleted: %s."

/* The question of action k on a title (home.html askRows): the question, the sizes under it, then Keep and the
 * answers, each off with why. The size while counted: "Size counting" ("Size not known"); Delete then names only
 * the storage. */
static inline bool set_ask_make(const struct settings *s, int title, enum set_act k, struct set_ask *a)
{
	unsigned r;
	memset(a, 0, sizeof *a);
	const struct set_game *gm = set_game_of(s, title, &r);
	if (!gm || k == SET_ACT_NONE)
		return false;
	char sz[24], fr[24];
	const bool known = gm->state == SET_SIZE_DONE;
	if (known)
		set_gb_short(gm->size, sz, sizeof sz);
	else
		snprintf(sz, sizeof sz, "%s", gm->state == SET_SIZE_COUNTING ? "Size counting" : "Size not known");
	struct set_ask_row *w = &a->row[a->n++];
	if (k == SET_ACT_CANCEL) {      /* home.html askRows "cancel": Keep copying first (focused), then Cancel copy */
		snprintf(a->q, sizeof a->q, "Cancel copying %s?", gm->name);
		snprintf(a->sub, sizeof a->sub, "What was written is deleted. %.120s stays on %s.", gm->name, set_store_the(s, r));
		snprintf(w->label, sizeof w->label, "Keep copying");
		w->hint = "Keep copying";
		w = &a->row[a->n++];
		snprintf(w->label, sizeof w->label, "Cancel copy");
		w->hint = "Cancel copy";
		return true;
	}
	snprintf(w->label, sizeof w->label, "Keep");
	w->hint = "Keep";
	if (k == SET_ACT_COPY) {
		snprintf(a->q, sizeof a->q, "Copy %s to console storage?", gm->name);
		set_gb_short(s->store_free[0], fr, sizeof fr);
		snprintf(a->sub, sizeof a->sub, "%s" SET_SEP "%s free on console storage. The copy on %s stays.", sz, fr,
		         set_store_the(s, r));
		w = &a->row[a->n++];
		snprintf(w->label, sizeof w->label, "Copy");
		w->hint = "Copy";
		const char *why = s->store_silent[r] ? SET_SILENT : set_why(s, 0, gm);
		w->off = why != NULL;
		snprintf(w->value, sizeof w->value, "%s", why ? why : "");
	} else if (k == SET_ACT_MOVE) {
		snprintf(a->q, sizeof a->q, "Move %s to a USB drive?", gm->name);
		snprintf(a->sub, sizeof a->sub, "%s. It then plays from the drive; its saves stay on the console.", sz);
		for (unsigned i = 1, d; (d = set_move_row(s, i)) && a->n < SET_ASK_ROWS; i++) {
			w = &a->row[a->n++];
			snprintf(w->label, sizeof w->label, "%s", s->cat[s->store_cat].row[d].label);
			w->hint = "Move";
			const char *why = set_why(s, d, gm);
			w->off = why != NULL;
			if (why)
				snprintf(w->value, sizeof w->value, "%s", why);
			else {
				set_gb_short(s->store_free[d], fr, sizeof fr);
				snprintf(w->value, sizeof w->value, "%s free", fr);
			}
		}
	} else {
		snprintf(a->q, sizeof a->q, "Delete %s?", gm->name);
		if (nest_failed(&s->nest, gm->dir))
			snprintf(a->sub, sizeof a->sub, SET_NO_DELETE, s->nest.why);
		else if (nest_waits(&s->nest, gm->dir))
			snprintf(a->sub, sizeof a->sub, SET_NEST_WAITS);
		else if (known)
			snprintf(a->sub, sizeof a->sub, "%s on %s. Its saves stay; this cannot be undone.", sz, set_store_the(s, r));
		else
			snprintf(a->sub, sizeof a->sub, "On %s. Its saves stay; this cannot be undone.", set_store_the(s, r));
		if (nest_ready(&s->nest, gm->dir) && nest_with(&s->nest) >= 0)
			a->nest = &s->nest;
		w = &a->row[a->n++];
		snprintf(w->label, sizeof w->label, "Delete");
		w->hint = "Delete";
		w->off = !set_nest_ready(s, gm);
		snprintf(w->value, sizeof w->value, "%s", set_nest_value(s, gm));
	}
	return true;
}

/* ---- A storage's titles and their Delete (DESIGN.md "Storage", A storage's titles; home.html slPreview, layoutSet
 * with set.sl, setConfirm: "Delete asks first, Keep focused; NTFS and a title copying have no action") ---- */

/* The storage as a sentence names it: "console storage" (lower case mid-sentence, as the copy's toasts and the page's
 * "Deleting from console storage"), "the internal SSD", "USB drive 1". */
static inline const char *set_store_word(const struct settings *s, unsigned r)
{
	return !r || r >= SET_ROWS_MAX ? "console storage" : set_store_the(s, r);
}

/* The game `game` (an index in s->game) when it is in Storage's row r's list, else NULL. */
static inline const struct set_game *set_list_game(const struct settings *s, unsigned r, int game)
{
	if (!s || s->store_cat >= s->ncat || r >= s->cat[s->store_cat].n || r >= SET_ROWS_MAX || game < 0 ||
	    (unsigned)game >= s->ngames)
		return NULL;
	for (unsigned k = 0; k < s->nord[r]; k++)
		if (s->ord[r][k] == game)
			return &s->game[game];
	return NULL;
}

/* The game is the one ariel_copy works on (copying, moving or deleting it). */
static inline bool set_game_busy(const struct settings *s, const struct set_game *gm)
{
	return s->copy_on && (gm->title >= 0 ? gm->title == s->copy_title : !strcmp(gm->dir, s->copy_dir));
}

/* A title of Storage's row r's list has an action (Delete): it is listed, its storage is not NTFS (read only: never
 * written), and it is not the title ariel_copy works on. false: ok does nothing, and the hint has no ok. */
static inline bool set_list_can(const struct settings *s, unsigned r, int game)
{
	const struct set_game *gm = set_list_game(s, r, game);
	return gm && !s->store_ro[r] && !s->store_silent[r] && !set_game_busy(s, gm);
}

/* The title of Storage's row r's list whose answer waits, not started: ok cancels it, at once as on its page (nothing was
 * written or removed). A damaged title has no page: this is its only cancel. */
static inline bool set_list_cancel(const struct settings *s, unsigned r, int game)
{
	const struct set_game *gm = set_list_game(s, r, game);
	return gm && s->copy_busy == SET_BUSY_WAIT && set_game_busy(s, gm) && !(s->ctl & SET_CTL_NO_CANCEL);
}

/* A listed game's value: its size (gval; a damaged title's: why), or the run's ("Copying 33%", home.html slV: copyChip) for the one it works on. */
static inline const char *set_list_value(const struct settings *s, unsigned game)
{
	const struct set_game *gm = &s->game[game];
	return set_game_busy(s, gm) && s->copy_value[0] && !(s->ctl & SET_CTL_SIZE_VALUE) ? s->copy_value
	       : set_game_silent(s, gm) ? SET_SILENT : gm->bad[0] ? gm->bad : s->gval[game];
}

/* The question's panel (slPreview with set.sl.del): Keep focused, "Keep" and "Back to <storage's row>, nothing
 * deleted."; Delete focused, "Delete <title>" and what it frees ("48.6 GB freed on console storage. Its saves stay;
 * this cannot be undone."; a size not counted: "Deleted from console storage. ..."). */
#define SET_DEL_ROWS 2
static const char *const set_del_label[SET_DEL_ROWS] = { "Keep", "Delete" };
static inline void set_del_panel(const struct settings *s, unsigned r, const struct set_game *gm, unsigned sel, char *head,
                                 size_t nh, char *note, size_t nn)
{
	const char *row = s->store_cat < s->ncat && r < s->cat[s->store_cat].n ? s->cat[s->store_cat].row[r].label : "Storage";
	if (sel != 1 || !gm) {
		snprintf(head, nh, "%s", set_del_label[0]);
		const int l = snprintf(note, nn, "Back to %s, nothing deleted.", row);
		if (gm && nest_failed(&s->nest, gm->dir) && l > 0 && (size_t)l < nn)
			snprintf(note + l, nn - (size_t)l, " " SET_NO_DELETE, s->nest.why);
		else if (gm && nest_waits(&s->nest, gm->dir) && l > 0 && (size_t)l < nn)
			snprintf(note + l, nn - (size_t)l, " " SET_NEST_WAITS);
		return;
	}
	snprintf(head, nh, "Delete %s", gm->name);
	char sz[24];
	if (gm->state == SET_SIZE_DONE) {
		set_gb_short(gm->size, sz, sizeof sz);
		snprintf(note, nn, "%s freed on %s. Its saves stay; this cannot be undone.", sz, set_store_word(s, r));
	} else
		snprintf(note, nn, "Deleted from %s. Its saves stay; this cannot be undone.", set_store_word(s, r));
}

/* The next row of a list from i in direction d (+1, -1) that is not off, or i (home.html nextOn). */
static inline unsigned set_next_on(const bool *off, unsigned n, unsigned i, int d)
{
	for (int k = (int)i + d; k >= 0 && k < (int)n; k += d)
		if (!off[k])
			return (unsigned)k;
	return i;
}

/* s into out (n bytes), cut to fit (a fact longer than its field is cut, as the row cuts it anyway). */
static inline void set_copy(char *out, size_t n, const char *s)
{
	size_t k = strlen(s);
	k = k < n - 1 ? k : n - 1;
	memcpy(out, s, k);
	out[k] = 0;
}

/* The type of the file system that holds path (an absolute path, links resolved) in a /proc/mounts text: the line
 * whose mount point is the longest one path starts with, at a '/' (proc(5); the last such line when two mount the
 * same point, as the newer mount hides the older). A mount point with a space (octal 040 in the text) is not matched. */
static inline void set_mount_type(const char *text, const char *path, char *out, size_t n)
{
	size_t best = 0;
	out[0] = 0;
	for (const char *l = text; l && *l;) {
		const char *e = strchr(l, '\n');
		char line[512], src[256], mp[256], type[32];
		const size_t k = e ? (size_t)(e - l) : strlen(l);
		snprintf(line, sizeof line, "%.*s", (int)(k < sizeof line ? k : sizeof line - 1), l);
		l = e ? e + 1 : NULL;
		if (sscanf(line, "%255s %255s %31s", src, mp, type) != 3)
			continue;
		const size_t m = strlen(mp);
		const bool under = !strcmp(mp, "/") || (!strncmp(path, mp, m) && (path[m] == '/' || !path[m]));
		if (under && m >= best) {
			best = m;
			snprintf(out, n, "%.15s", type);   /* out: 16 bytes in sys_facts */
		}
	}
}

/* The console's storage: statvfs(3) of the titles' folder and its file system's type; read again while the
 * launcher runs, as titles come and go. */
static inline void sys_facts_read_console(struct sys_facts *f, const char *dir)
{
	struct statvfs vs;
	if (!statvfs(dir ? dir : "/", &vs)) {
		f->disk_free = (unsigned long long)vs.f_bavail * vs.f_frsize;
		f->disk_total = (unsigned long long)vs.f_blocks * vs.f_frsize;
	}
	static char text[16384];
	char real[PATH_MAX];
	size_t k = 0;
	FILE *p = fopen("/proc/mounts", "r");
	if (p) {
		k = fread(text, 1, sizeof text - 1, p);
		fclose(p);
	}
	text[k] = 0;
	if (realpath(dir ? dir : "/", real))
		set_mount_type(text, real, f->disk_fs, sizeof f->disk_fs);
}

/* The board's facts that need no device: the processor, the memory, the system, the disk of dir (NULL: "/"). */
static inline void sys_facts_read_os(struct sys_facts *f, const char *dir)
{
	FILE *p = fopen("/proc/cpuinfo", "r");
	char line[256];
	if (p) {
		while (fgets(line, sizeof line, p))
			if (!strncmp(line, "model name", 10) && strchr(line, ':')) {
				const char *v = strchr(line, ':') + 1;
				while (*v == ' ' || *v == '\t')
					v++;
				set_copy(f->cpu, sizeof f->cpu, v);
				f->cpu[strcspn(f->cpu, "\n")] = 0;
				break;
			}
		fclose(p);
	}
	const long n = sysconf(_SC_NPROCESSORS_ONLN);
	f->threads = n > 0 ? (unsigned)n : 0;
	struct sysinfo si;
	if (!sysinfo(&si))
		f->ram = (unsigned long long)si.totalram * si.mem_unit;
	struct utsname u;
	if (!uname(&u))
		set_copy(f->kernel, sizeof f->kernel, u.release);
	if ((p = fopen("/etc/os-release", "r"))) {
		while (fgets(line, sizeof line, p))
			if (!strncmp(line, "PRETTY_NAME=", 12)) {
				char *v = line + 12;
				v[strcspn(v, "\n")] = 0;
				if (*v == '"') {
					v++;
					if (*v && v[strlen(v) - 1] == '"')
						v[strlen(v) - 1] = 0;
				}
				set_copy(f->os, sizeof f->os, v);
				break;
			}
		fclose(p);
	}
	sys_facts_read_console(f, dir);
}

/* The USB drives and the internal SSD mounted now, and their room: launcher/drive_space.h. */

#endif /* ARIEL_LAUNCHER_SETTINGS_H */
