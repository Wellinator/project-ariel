/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - DESIGN.md's tokens and the Home's anchors as the launcher's constants
 * (shell/README.md, "The system UI in the launcher", step 2).
 *
 * The themes: DESIGN.md's front matter, role for role ("The Theme Is Roles Rule": ground, deep,
 * ink, dim, glass, glass-strong, line, empty, focus). ui_layout_test parses DESIGN.md and checks
 * every value here against its token.
 *
 * The anchors are the prototype's (shell/design/home.html), in the 1920 x 1080 design grid and in
 * its terms: the top of a text's line box, as CSS places it. ui_baseline() turns that top into the
 * pen's baseline by the rule Chromium applies (observed, not documented: see below), so a text the
 * launcher draws sits on the prototype's baseline. shell/design/measure/home-1920.txt holds the
 * prototype's measured baselines and advances; ui_layout_test checks both.
 */
#ifndef ARIEL_LAUNCHER_LAYOUT_H
#define ARIEL_LAUNCHER_LAYOUT_H

#include <stdint.h>
#include "ui.h"

/* A colour token: 0xRRGGBB and its alpha in hundredths (100: opaque). */
struct ui_tok { uint32_t rgb; unsigned a100; };

struct ui_theme {
	const char *name;
	struct ui_tok ground, deep, ink, dim, glass, glass_strong, line, empty;
	struct ui_tok focus;    /* Art-led: no token (picked from each title's art), a100 0 */
	bool has_focus;
};

enum ui_theme_id { UI_AURORA, UI_MONO, UI_ART, UI_NTHEMES };

/* DESIGN.md, Colors (the front matter's values) */
static const struct ui_theme ui_themes[UI_NTHEMES] = {
	[UI_AURORA] = { "Aurora",
		.ground = { 0x07141C, 100 }, .deep = { 0x020A10, 100 }, .ink = { 0xEAF7F5, 100 },
		.dim = { 0x93B7BA, 100 }, .glass = { 0x0A2430, 50 }, .glass_strong = { 0x0A2430, 74 },
		.line = { 0xA0FFEB, 12 }, .empty = { 0x0F2430, 100 }, .focus = { 0x5EE1C9, 100 }, .has_focus = true },
	[UI_MONO] = { "Mono",
		.ground = { 0x101113, 100 }, .deep = { 0x070708, 100 }, .ink = { 0xF5F5F6, 100 },
		.dim = { 0xA6A7AD, 100 }, .glass = { 0x202125, 55 }, .glass_strong = { 0x202125, 78 },
		.line = { 0xFFFFFF, 10 }, .empty = { 0x1C1D21, 100 }, .focus = { 0xFFFFFF, 100 }, .has_focus = true },
	[UI_ART] = { "Art-led",
		.ground = { 0x0C0F14, 100 }, .deep = { 0x05080D, 100 }, .ink = { 0xF3F5F8, 100 },
		.dim = { 0xA9B2C0, 100 }, .glass = { 0x141922, 52 }, .glass_strong = { 0x141922, 74 },
		.line = { 0xFFFFFF, 10 }, .empty = { 0x1A1F28, 100 }, .has_focus = false },
};

/* DESIGN.md, Layout: the design grid and the Home's anchors (line-box tops, design px). */
#define UI_GRID_W        1920
#define UI_GRID_H        1080

/* The design grid on a w x h screen (DESIGN.md "Layout"): the 1920 x 1080 grid fitted to the screen and centred, as
 * the prototype's stage (shell/design/home.html: k = min(innerWidth / 1920, innerHeight / 1080)). Its height in screen
 * lines, the scale's base for every S(v) = v * he / 1080: he = min(h, floor(w * 1080 / 1920)), so on 16:9 and wider
 * he = h (the grid as tall as the screen, centred across: bands left and right), on a narrower screen (16:10, 5:4)
 * the grid as wide as the screen (floor(1920 he / 1080) <= w) and centred down: bands top and bottom, ui_grid_oy each
 * (the bottom one 1 line taller when h - he is odd). The full-screen layers (the backdrop, the scrims, the shafts, the
 * dust) still fill w x h. Idempotent: ui_grid_h(w, ui_grid_h(w, h)) == ui_grid_h(w, h), so a function given the
 * grid's height in place of the screen's places the same. */
enum {                                 /* ui_layout_test's controls */
	UI_GRID_CTL_BY_H = 1u << 0,    /* the old grid, scaled by the height alone */
	UI_GRID_CTL_BY_W = 1u << 1,    /* the grid scaled by the width alone (too tall on screens wider than 16:9) */
};
static unsigned ui_grid_ctl;
static inline unsigned ui_grid_h(unsigned w, unsigned h)
{
	if (ui_grid_ctl & UI_GRID_CTL_BY_H)
		return h;
	const unsigned fit = (unsigned)((unsigned long)w * UI_GRID_H / UI_GRID_W);
	if (ui_grid_ctl & UI_GRID_CTL_BY_W)
		return fit;
	return fit < h ? fit : h;
}
static inline int ui_grid_ox(unsigned w, unsigned h)
{
	const int gw = (int)((long)UI_GRID_W * (long)ui_grid_h(w, h) / UI_GRID_H);
	return (int)w > gw ? ((int)w - gw) / 2 : 0;
}
static inline int ui_grid_oy(unsigned w, unsigned h)
{
	return (int)(h - ui_grid_h(w, h)) / 2;
}

#define UI_EDGE          96     /* spacing.edge: the left and right margins */
#define UI_GUTTER        24     /* spacing.gutter: between cards */
#define UI_HOME_LABEL_Y  276    /* "Your titles" (Body), the row's label */
#define UI_HOME_ROW_Y    336    /* the row */
#define UI_HOME_NAME_Y   752    /* the focused title's name (Headline) */
#define UI_HOME_META_GAP 8      /* the facts line (Label) under the name's line box */
#define UI_HINT_Y        964    /* the hint row, every screen */
#define UI_PAD_PROMPT    48     /* components.pad-prompt: a hint's tallest item with the pad */

/* The top bar (DESIGN.md "Navigation"; home.html .tabs, .tab, .status): the tabs' glass pill and the status
 * pill, border boxes in design px. ui_layout_test checks the rules are the prototype's and the boxes its
 * measured ones (shell/design/measure/home-1920.txt "box"). */
#define UI_BAR_X         360    /* .tabs: left */
#define UI_BAR_Y         48     /* .tabs: top */
#define UI_BAR_PAD       6      /* .tabs: padding */
#define UI_TAB_GAP       8      /* .tabs: gap */
#define UI_TAB_PAD_X     28     /* .tab: padding 6px 28px */
#define UI_TAB_PAD_Y     6
#define UI_STATUS_Y      50     /* .status: top; right 96 (UI_EDGE) */
#define UI_STATUS_PAD_X  24     /* .status: padding 6px 24px */
#define UI_STATUS_PAD_Y  6
/* The power button (home.html .pwr: right 96px, top 50px, 48 x 48, a circle; its 24 px icon centred) in the corner, the
 * status pill UI_PWR_GAP to its left (#status: right 152px); its menu under it (.smenu.umenu: right 96px, top 124px,
 * width 600px with its padding 8px and border 1px; .it: padding 8px 20px, Body; .uq: padding 8px 20px 12px, Label). */
#define UI_PWR_D         48
#define UI_PWR_GAP       8
#define UI_PWR_ICON      24
#define UI_PMENU_Y       124
#define UI_PMENU_W       600
#define UI_PMENU_PAD     8
#define UI_PMENU_BORDER  1
#define UI_PMENU_IT_PAD_X 20
#define UI_PMENU_IT_PAD_Y 8
#define UI_PMENU_Q_PAD_T 8
#define UI_PMENU_Q_PAD_B 12
#define UI_PMENU_Q_LINES 3       /* the question's Label lines at most (the last one cut) */
/* The notification bell (sdk/PROPOSAL-notifications.md 6A, step 5; the author, 2026-12-23: "a bell notification button
 * next to the power button, with a counter, that expands the notifications when pressed"). All of it Ariel's (no
 * source gives the console's look): the button is the power button's twin (UI_PWR_D circle, its 24 px icon centred,
 * launcher/icons.h ICON_BELL) UI_PWR_GAP left of it, the status pill UI_PWR_GAP left of the bell; its counter a
 * UI_BADGE_H pill (Label digits, their ink centred both ways, UI_BADGE_PAD_X beside the ink, at least a circle) whose
 * right edge is the bell's and whose bottom is the icon's top (UI_BADGE_DY above the bell's top), so it sits on the
 * disc's rim and never covers the icon (the author, 2026-12-23: the counter over the bell "doesn't fit"); the panel (the list) hangs under the bell as the power menu hangs under its
 * button: UI_NLP_W wide, its right edge the bell's, its top UI_PMENU_Y, the menu's border, padding and items. Shown
 * only where the launcher has a notification store (launcher/home.h bar_pos_bell). */
#define UI_BELL_X        (UI_GRID_W - UI_EDGE - UI_PWR_D - UI_PWR_GAP - UI_PWR_D)
#define UI_BADGE_H       28      /* a Label digit's 22 px ink box (fontc's, its edge pixels with it) and 3 px each side */
#define UI_BADGE_PAD_X   7       /* (UI_BADGE_H - a digit's 14 px ink) / 2: "9+" keeps a single digit's ends */
#define UI_BADGE_DY      (UI_BADGE_H - (UI_PWR_D - UI_PWR_ICON) / 2)   /* 16: the counter's bottom on the icon's top */
#define UI_NLP_W         720

/* Floor division (the half-leading may be negative). */
static inline int ui_floor_half(int v) { return v >= 0 ? v / 2 : -((1 - v) / 2); }

/* Settings' columns (home.html .srail, .srows, .sprev; launcher/home.h settings_scene and the Home menu over a
 * title, launcher/home_menu_draw.h, both draw with these). */
#define SET_RAIL_X       96      /* .srail: left 96px, top 176px, width 380px, a column, gap 8px */
#define SET_RAIL_Y       176
#define SET_RAIL_W       380
#define SET_GAP          8       /* .srail, .srows: gap 8px (hairline) */
#define SET_CAT_PAD_X    28      /* .scat: padding 14px 28px, Body (t32): 68 tall */
#define SET_CAT_PAD_Y    14
#define SET_ROWS_X       520     /* .srows: left 510px, top 166px, padding 10px: the rows from (520, 176) */
#define SET_ROWS_Y       176
#define SET_ROW_W        720     /* .srows: width 740px less its padding; DESIGN.md settings-row width 720px */
#define SET_ROW_PAD_X    28      /* .srow: padding 16px 28px, Body: 72 tall; the value right-aligned, gap 24px */
#define SET_ROW_PAD_Y    16
#define SET_ROW_VGAP     24
#define SET_RING_OFF     6       /* .srow.focused: outline 4px, outline-offset 6px: the ring 10 px outside the row */
#define SET_UNFOCUSED    70      /* .srows.unfocused .srow: color-mix(glass 70%, transparent), in % */
#define SET_PREV_X       1288    /* .sprev: left 1288px, top 176px, 536 x 640 (border-box), padding 32px, border 1px */
#define SET_PREV_Y       176
#define SET_PREV_W       536
#define SET_PREV_H       640
#define SET_PREV_PAD     32
#define SET_PREV_BORDER  1
#define SET_NOTE_GAP     8       /* .sprev .note: margin-top 8px, Label (t28), dim */
#define SET_NOTE_LINES   8
#define SET_SRC_BOT      28      /* .sprev .src: bottom 28px of the padding box, a row, gap 12px, Label dim */
#define SET_SRC_GAP      12

/* The baseline of a line whose box top is y: CSS's half-leading model, the leading
 * line - (ascent + descent) split with its floor above the text (ascent and descent as the table
 * rounds them, tools/fontc). Observed in Edge 157 on all four of the Home's texts
 * (shell/design/measure/home-1920.txt): 276 -> 308 (Body, leading -3), 752 -> 798 (Headline,
 * -9), 816 -> 845 (Label, -2), 970 -> 999 (Label). */
static inline int ui_baseline(const struct ui_font *f, unsigned style, int top)
{
	const int asc = f->size[style]->ascent, desc = -f->size[style]->descent;
	return top + asc + ui_floor_half((int)ui_styles[style].line - (asc + desc));
}

/* The top of a line centred in an item h tall whose top is y (a flex row's align-items: center). */
static inline int ui_centre_top(unsigned style, int y, int h)
{
	return y + ui_floor_half(h - (int)ui_styles[style].line);
}

#endif /* ARIEL_LAUNCHER_LAYOUT_H */
