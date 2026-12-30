/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Package Installer's sample states: the list, the queue and the location set by hand, with invented packages, for the
 * launcher's --dump-pkg STATE and for shell/pkg_draw_test. Never in a running launcher. The states have the numbers of the screens the
 * author approved on 2026-12-29 (pks_samples). Its pictures are drawn here too: no file. No allocation.
 */
#ifndef ARIEL_LAUNCHER_PKG_SAMPLE_H
#define ARIEL_LAUNCHER_PKG_SAMPLE_H

#include "home.h"

#define PSM_SIDE 256u                   /* a sample picture's side */
struct pkg_sample {
	struct pkg_view v;
	struct pkg_row r[PKG_ROWS];
	struct pkg_queue q;
	struct slow_io io;
	struct copy_run run;
	struct pkg_loc_view l;
	struct pks_in in;
	uint8_t px[PSM_SIDE * PSM_SIDE * 4];    /* the last picture asked for */
};
static const char *const pks_samples[] = {
	"p01", "p02", "p03", "p04", "p05", "p06", "p06b", "p07", "p07b", "p08", "p08b", "p09", "p10", "p10b", "p11", "p12", "p12b", "p13", "p13b", "p14", "p14b",
	"p15", "p15b", "p15c", "p16", "p17", "p17b", "p18", "p19b", "p19c", "p19d", "p19e", "p21", "p21b", "p22", "p24", "p25", "p26", "p27", "p28",
	/* no approved frame: Options over its row; every drive at once; a file's name of 255 characters, its deletion; the choices scrolled;
	 * the location's page with nothing wrong, and with a job in the queue; a deletion that waits, and one that runs; a location that is read
	 * only; the focus on the Queue's entry; and on Debug Settings' row */
	"z1", "z2", "z3", "z4", "z5", "z6", "z7", "z8", "z9", "z10", "z11", "z12" };
#define PKS_NSAMPLES (sizeof pks_samples / sizeof pks_samples[0])

/* ctx: the sample. Two colours and one of four figures, by the picture's number */
static inline const uint8_t *psm_icon(const void *ctx, int icon)
{
	struct pkg_sample *const m = (struct pkg_sample *)(uintptr_t)ctx;
	static const uint8_t back[][3] = { { 0xf0, 0xa0, 0x48 }, { 0x3c, 0x2c, 0x68 }, { 0x24, 0x58, 0x88 }, { 0x58, 0x1c, 0x1c }, { 0xe4, 0xd0, 0xa0 },
		{ 0x2c, 0x2c, 0x58 }, { 0xb8, 0xd8, 0xa8 }, { 0x1c, 0x60, 0x68 }, { 0x40, 0x78, 0x30 }, { 0x70, 0x38, 0x78 } },
	                     fore[][3] = { { 0xff, 0xe0, 0xa0 }, { 0xc8, 0xa8, 0xf0 }, { 0x90, 0xd0, 0xf0 }, { 0xff, 0x80, 0x40 }, { 0xc8, 0x58, 0x38 },
		{ 0x88, 0x80, 0xd0 }, { 0x28, 0x60, 0x38 }, { 0x80, 0xe0, 0xd8 }, { 0xb8, 0xe0, 0x78 }, { 0xf0, 0x90, 0xd8 } };
	if (icon < 0)
		return NULL;
	const unsigned b = (unsigned)icon % 10, f = (unsigned)(icon * 7 + 3) % 10, k = (unsigned)icon % 4;
	for (int py = 0; py < (int)PSM_SIDE; py++)
		for (int px = 0; px < (int)PSM_SIDE; px++) {
			const double x = px / 4.0, y = py / 4.0, cx = x - 32, cy = y - 30;
			const bool in = k == 0 ? cx * cx + cy * cy < 256 : k == 1 ? y > 14 && y < 46 && fabs(cx) * 2 < y - 14 : k == 2 ? fabs(cx) < 14 && fabs(cy) < 14
			                : cx * cx + cy * cy < 400 && cx * cx + cy * cy > 150;
			const uint8_t *const c = in ? fore[f] : back[b];
			uint8_t *const p = m->px + ((size_t)py * PSM_SIDE + (size_t)px) * 4;
			for (unsigned i = 0; i < 3; i++)
				p[i] = (uint8_t)(!in && y > 48 ? c[i] * 3 / 5 : c[i]);
			p[3] = 255;
		}
	return m->px;
}

static inline unsigned long long psm_gb(double v) { return (unsigned long long)(v * 1e9 + 0.5); }
static inline struct pkg_row *psm_add(struct pkg_sample *m, const char *file, const char *name, double gb, enum pkg_state st, enum pkg_reason why)
{
	struct pkg_row *const r = &m->r[m->v.nrow];
	memset(r, 0, sizeof *r);
	pks_put(r->file, sizeof r->file, "%s", file);
	pks_put(r->name, sizeof r->name, "%s", name);
	pks_put(r->version, sizeof r->version, "1.00");
	r->size = psm_gb(gb);
	r->platform = PKG_P_PS5;
	r->kind = PKG_K_BASE;
	r->state = st;
	r->reason = why;
	r->icon = name[0] ? (int)m->v.nrow : -1;
	r->was = (struct pkg_was){ 7, m->v.nrow + 1, { r->size, 1, 0 } };
	m->v.nrow++;
	return r;
}
static inline void psm_drive(struct pkg_sample *m, int k, const char *type)
{
	m->io.s[k].mounted = true;
	m->io.s[k].gen = 1;
	pks_put(m->io.s[k].type, sizeof m->io.s[k].type, "%s", type);
}
static inline void psm_source(struct pkg_sample *m, int k, unsigned n)
{
	m->v.count[m->v.nsource] = (struct pkg_count){ true, false, n };
	m->v.at[m->v.nsource++] = (unsigned char)k;
}
static inline void psm_place(struct pkg_place *p, const char *target, const char *fs, double gb, enum pkg_place_can can)
{
	memset(p, 0, sizeof *p);
	pks_put(p->target, sizeof p->target, "%s", target);
	pks_put(p->name, sizeof p->name, "%s", target);
	pks_put(p->fs, sizeof p->fs, "%s", fs);
	p->free = psm_gb(gb);
	p->can = can;
	p->id = strcmp(target, "console") ? 11 : 0;
}
static inline void psm_job(struct pkg_sample *m, int source, const struct pkg_row *r, enum pkg_job_state st, double done)
{
	struct pkg_queue_job *const j = &m->q.job[m->q.n++];
	memset(j, 0, sizeof *j);
	j->state = st;
	j->source = (unsigned char)source;
	memcpy(j->file, r->file, sizeof j->file);
	pks_put(j->name, sizeof j->name, "%s", r->name);
	j->total = r->size;
	j->done = psm_gb(done);
	memcpy(j->target, m->l.now.target, sizeof j->target);
	j->target_id = m->l.now.id;
	j->was = r->was;
	if (st != PKG_JOB_QUEUED) {
		m->q.runs = true;
		m->run.at = COPY_RUNNING;
	}
}
static inline void psm_failed(struct pkg_sample *m, const struct pkg_row *r, enum pkg_reason why, int io, bool maybe)
{
	struct pkg_failed *const f = &m->q.failed[m->q.nfailed++];
	memset(f, 0, sizeof *f);
	memcpy(f->file, r->file, sizeof f->file);
	f->was = r->was;
	f->last = (struct pkg_last){ .reason = (unsigned char)why, .maybe = maybe, .io = io };
}
/* the eleven packages of USB drive 1 */
static inline void psm_list(struct pkg_sample *m)
{
	psm_add(m, "amber-coast.pkg", "Amber Coast", 6.9, PKG_ST_READY, 0);
	psm_add(m, "amber-night.pkg", "Amber Night Pack", .0016, PKG_ST_REFUSED, PKG_R_ADDON)->kind = PKG_K_ADDON;
	psm_add(m, "blue-harbor.pkg", "Blue Harbor", 104, PKG_ST_READY, 0);
	struct pkg_row *r = psm_add(m, "cinder.pkg", "Cinder", 21.6, PKG_ST_READY, 0);
	r->platform = PKG_P_PS4;
	pks_put(r->version, sizeof r->version, "1.02");
	psm_add(m, "drift-lines.pkg", "Drift Lines", 48.2, PKG_ST_INSTALLED, 0);
	psm_add(m, "echo-vale.pkg", "Echo Vale", 31, PKG_ST_REFUSED, PKG_R_STORE)->locked = true;
	r = psm_add(m, "fern.pkg", "Fern", 12.4, PKG_ST_REFUSED, PKG_R_ENCRYPTED);
	r->locked = true;
	r->platform = PKG_P_PS4;
	r->kind = PKG_K_UNKNOWN;
	r = psm_add(m, "glass-tide-104.pkg", "Glass Tide 1.04", 2.2, PKG_ST_REFUSED, PKG_R_UPDATE);
	r->kind = PKG_K_UPDATE;
	pks_put(r->version, sizeof r->version, "1.04");
	r = psm_add(m, "harvest.exfat", "", 35.7, PKG_ST_READY, 0);
	r->platform = PKG_P_UNKNOWN;
	r->kind = PKG_K_IMAGE;
	r = psm_add(m, "old-backup.pkg", "", 3.1, PKG_ST_REFUSED, PKG_R_DAMAGED);
	r->platform = PKG_P_UNKNOWN;
	r->kind = PKG_K_UNKNOWN;
	r->version[0] = 0;
	psm_add(m, "zephyr.pkg", "Zephyr", 8.8, PKG_ST_READY, 0);
}
static inline void psm_many(struct pkg_sample *m, unsigned n)
{
	static const char *const a[] = { "Abbey Line", "Acorn Run", "Alder", "Arc Meadow", "Ash Lake", "Basalt", "Birch Signal", "Bright Hollow", "Cairn",
		"Clay Rivers", "Cold Orchard", "Copper Kite", "Dale", "Delta Nine", "Elm Street Racers", "Ember Fold", "Far Quarry", "Flint", "Gale",
		"Granite Sky", "Hazel", "Iron Reed", "Juniper", "Kelp Garden", "Low Orbit", "Marrow Keep", "North Pier", "Old Rook", "Paper Lantern",
		"Quiet Hours", "Rust and Rain", "Slow Comet", "",
		"The Long and Winding Chronicle of the Lighthouse Keepers of Saint Orla: The Complete Anniversary Edition, All 9 Chapters", "tide-lighthouse.pkg",
		"Tin Forest", "Topaz", "Umber", "Undertow", "Valley of Kites", "Velvet Mile", "Vesper", "Violet Hour", "Wander", "Warm Static", "West Sluice",
		"White Heron", "Wick", "Wild Thyme", "Willow Gate", "Winter Post", "Wren", "Yarrow", "Yellow Line", "Yew", "Zenith Bay", "Zinc", "Zodiac Mill",
		"zz-disk.exfat", "Zuider" };
	static const double gb[] = { 6.9, 48.2, 12.4, 31, 74.5, 3.8, 22.1 };
	for (unsigned i = 0; i < n; i++) {
		char f[32];
		pks_put(f, sizeof f, i == 32 ? "tc-backup.exfat" : "sample-%03u.pkg", i);
		struct pkg_row *const r = psm_add(m, f, a[i < 60 ? i : 40 + i % 20], gb[i % 7], i % 9 == 3 ? PKG_ST_INSTALLED : PKG_ST_READY, 0);
		if (i == 32)
			r->platform = PKG_P_UNKNOWN, r->kind = PKG_K_IMAGE;
	}
}

/* m and the pages' part of st made the state `name`; st->set is Settings' model, with loc_row. The storages' own rows (p17) are the
 * caller's. false: no such state */
static inline bool pkg_sample_set(struct pkg_sample *m, const char *name, struct state *st)
{
	unsigned at = 0;
	while (at < PKS_NSAMPLES && strcmp(pks_samples[at], name))
		at++;
	if (at == PKS_NSAMPLES)
		return false;
#define IS(n) (!strcmp(name, n))
	memset(m, 0, sizeof *m);
	m->in = (struct pks_in){ &m->v, &m->q, &m->io, &m->run, &m->l };
	m->q.prog = m->q.root = "";
	pks_title = IS("p10b");
	m->v.row = m->r;
	m->v.known = true;
	m->l.known = !IS("p17b");
	m->l.games = -1;
	m->l.n = 5;
	m->l.at = 1;
	psm_place(&m->l.choice[0], "console", "ext4", 303, PKG_PLACE_YES);
	psm_place(&m->l.choice[1], "ext1", "ext4", 180.4, PKG_PLACE_YES);
	psm_place(&m->l.choice[2], "usb0", "exFAT", 612, PKG_PLACE_YES);
	psm_place(&m->l.choice[3], "usb2", "exFAT", 0, PKG_PLACE_NOT_ANSWERING);
	psm_place(&m->l.choice[4], "usb3", "exFAT", 9, PKG_PLACE_READ_ONLY);
	m->l.now = m->l.choice[1];
	psm_drive(m, 0, "exfat");
	psm_drive(m, SLOW_SSD, "ext4");
	const bool gone = IS("p08") || IS("p08b") || IS("p18") || IS("z5");
	if (gone) {
		psm_place(&m->l.now, "", "", 0, PKG_PLACE_MISSING);
		m->l.now.id = 0;
		m->l.at = -1;
	}
	if (IS("p17b")) {
		psm_place(&m->l.now, "", "", 0, PKG_PLACE_MISSING);
		m->l.now.id = 0;
		m->l.at = -1;
	}
	if (IS("z10"))
		m->l.now = m->l.choice[m->l.at = 4];
	if (IS("p07"))
		m->l.now.free = psm_gb(120.8);
	if (IS("p07b"))
		m->l.now.free = psm_gb(28.4);
	if (IS("z5")) {
		m->l.n = 9;
		for (unsigned i = 5; i < 9; i++) {
			char t[8];
			pks_put(t, sizeof t, "usb%u", i - 1);
			psm_place(&m->l.choice[i], t, "exFAT", 100 + i, PKG_PLACE_YES);
		}
	}

	st->pkg = &m->in;
	st->sec = SEC_SETTINGS;
	st->zone = ZONE_CONTENT;
	st->srows = !IS("p01");
	st->srow = 0;
	st->scat = st->set->dbg_cat;
	st->pkg_game = !IS("p01") && !IS("z12");
	st->pkg_now = 10 * PKS_SETTLE_NS;
	st->sloc = true;
	st->pks.open = st->pkl.open = false;
	if (IS("p17") || IS("p17b") || IS("p18") || IS("z5") || IS("z6")) {
		st->scat = st->set->store_cat;
		st->pkg_game = false;
		if (IS("p18") || IS("z5")) {
			const unsigned to = IS("p18") ? 1 : 9;  /* the internal SSD; the last one, under those that fit */
			pkl_open(&st->pkl, &m->l);
			while (st->pkl.sel != to && pkl_nav(&st->pkl, &m->l, st->pkg_now, 0, st->pkl.sel < to ? 1 : -1, false, false) == PKS_EV_MOVED)
				;
		}
		if (IS("z6"))
			pkl_open(&st->pkl, &m->l);
		return true;
	}

	/* the sources and their rows */
	const bool many = IS("p11") || IS("p26"), two = IS("p24") || IS("p28");
	unsigned row = 0;
	int src = 0;
	if (IS("p09") || IS("p19e")) {
		if (IS("p19e")) {
			psm_add(m, "lantern-row.pkg", "Lantern Row", 12.9, PKG_ST_READY, 0);
			psm_add(m, "paper-lantern.pkg", "Paper Lantern", 9.4, PKG_ST_INSTALLED, 0);
		}
		src = PKG_CONSOLE;
	} else if (many) {
		psm_many(m, IS("p11") ? 60 : PKG_ROWS);
		m->v.more = IS("p26");
		row = IS("p11") ? 34 : 33;
	} else if (IS("z3") || IS("z4")) {
		char f[256];
		memset(f, 'w', sizeof f);
		memcpy(f + 251, ".pkg", 5);
		psm_add(m, f, "", 6.9, PKG_ST_READY, 0);
		psm_list(m);
	} else if (!IS("p21")) {
		if (IS("p24"))
			psm_add(m, "acorn-run.pkg", "Acorn Run", 3.8, PKG_ST_READY, 0);
		psm_list(m);
		if (IS("p10"))
			for (unsigned i = 0; i < m->v.nrow; i++)
				m->r[i].state = PKG_ST_READING, m->r[i].name[0] = 0, m->r[i].icon = -1, m->v.reading++;
	}
	if (IS("p28")) {
		src = 1;
		m->r[1] = m->r[2];
		m->r[2] = m->r[3];
		m->r[3] = m->r[8];
		m->r[4] = m->r[10];
		m->v.nrow = 5;
	}
	if (src != PKG_CONSOLE)
		psm_source(m, 0, IS("p28") ? 11 : m->v.nrow);
	if (two) {
		psm_source(m, 1, IS("p28") ? 5 : 0);
		psm_drive(m, 1, IS("p28") ? "ntfs3" : "vfat");
		m->v.source = IS("p28");
	}
	if (IS("z2"))
		for (int k = 1; k < 8; k++) {
			psm_source(m, k, (unsigned)k);
			psm_drive(m, k, "exfat");
		}
	psm_source(m, PKG_CONSOLE, IS("p09") ? 0 : 2);
	if (IS("p24")) {
		psm_place(&m->l.now, "usb1", "FAT", 412, PKG_PLACE_YES);
		row = 1;
	}
	if (IS("p26"))
		m->v.count[0].more = true;
	if (IS("p21") || IS("p21b"))
		m->v.unread = true, m->v.count[0].known = false;
	if (IS("p25"))
		atomic_store(&m->io.set.silent, 1u);

	/* the queue */
	const bool idle = many || two || IS("p07b") || gone || IS("p09") || IS("p10") || IS("p10b") || IS("p19c") || IS("p19d") || IS("p19e") || IS("p21") || IS("p21b") ||
	                  IS("p22") || IS("p25") || IS("p27") || IS("z3") || IS("z4") || IS("p01") || IS("p02") || IS("z8") || IS("z9") || IS("z10") || IS("z12");
	if (!idle) {
		const bool q = IS("p12") || IS("p12b") || IS("p13") || IS("p13b");
		if (!IS("p19b"))
			psm_job(m, 0, &m->r[0], IS("p12b") ? PKG_JOB_PAUSED : IS("p13") ? PKG_JOB_FINISHING : IS("p13b") ? PKG_JOB_CHECKING : PKG_JOB_INSTALLING, 2.3);
		if (q) {
			struct pkg_row l = m->r[0];
			pks_put(l.file, sizeof l.file, "lantern-row.pkg");
			pks_put(l.name, sizeof l.name, "Lantern Row");
			l.size = psm_gb(12.9);
			psm_job(m, 0, &m->r[3], PKG_JOB_QUEUED, 0);
			psm_job(m, 0, &m->r[8], PKG_JOB_QUEUED, 0);
			psm_job(m, PKG_CONSOLE, &l, PKG_JOB_QUEUED, 0);
		} else {
			psm_job(m, 0, &m->r[2], IS("p19b") ? PKG_JOB_CHECKING : PKG_JOB_QUEUED, 0);
		}
	}
	if (IS("z8") || IS("z9")) {
		psm_job(m, 0, &m->r[4], IS("z8") ? PKG_JOB_QUEUED : PKG_JOB_DELETING, 0);
		m->q.job[0].remove = true;
		m->q.job[0].target[0] = 0;
		m->q.job[0].target_id = 0;
	}
	if (IS("p19c"))
		psm_failed(m, &m->r[2], PKG_R_DAMAGED, 0, false);
	if (IS("p19d"))
		psm_failed(m, &m->r[2], PKG_R_IO, 5, false);
	if (IS("p22"))
		psm_failed(m, &m->r[0], PKG_R_IO, 5, true);

	/* the page */
	if (IS("p01") || IS("p02") || IS("z12"))
		return true;
	struct pks_ui *const u = &st->pks;
	const uint64_t now = st->pkg_now;
	pks_open(u, &m->in);
	if (IS("p10b"))
		m->v.nrow = 0, m->v.known = false;
	if (IS("p09") || IS("p10") || IS("p10b") || IS("p19e") || IS("p21"))
		return true;
	if (IS("p12") || IS("p12b") || IS("p13") || IS("p13b") || IS("z2") || IS("z11"))
		while (u->key != PKS_QUEUE)
			pks_nav(u, &m->in, now, 0, 1, false, false, false);
	if (IS("z11"))
		return true;
	row = IS("p03") || IS("p06") || IS("p07") || IS("p21b") ? 3 : IS("z1") ? 10 : IS("p04") ? 5 : IS("p06b") || IS("p07b") || IS("p14b") || IS("p15c") || IS("z7") || IS("p19c") || IS("p19d") ? 2
	    : IS("p15") || IS("p16") || IS("z8") || IS("z9") ? 4 : IS("p28") ? 1 : row;
	pks_nav(u, &m->in, now, 1, 0, false, false, false);
	while (pks_sel(u) < row && pks_nav(u, &m->in, now, 0, 1, false, false, false) == PKS_EV_MOVED)
		;
	if (IS("p06") || IS("p14") || IS("p14b"))
		pks_nav(u, &m->in, now, 0, 0, false, true, false);
	if (!strncmp(name, "p15", 3) || IS("p28") || IS("p16") || IS("p08b") || IS("z1") || IS("z4") || IS("z7"))
		pks_nav(u, &m->in, now, 0, 0, false, false, true);
	if (IS("p08b") || IS("z7"))
		pks_nav(u, &m->in, now, 0, 0, false, true, false);
	if (IS("p08b")) {
		while (u->place.sel > 1 && pks_nav(u, &m->in, now, 0, -1, false, false, false) == PKS_EV_MOVED)
			;
		while (u->place.sel < 1 && pks_nav(u, &m->in, now, 0, 1, false, false, false) == PKS_EV_MOVED)
			;
	}
	if (IS("z7"))
		pks_nav(u, &m->in, now, 0, 1, false, false, false);
	if (IS("p16") || IS("z4")) {            /* a file is deleted while nothing runs: the job shown is there after the question opened */
		const bool runs = m->q.runs;
		const enum copy_at was = m->run.at;
		m->q.runs = false;
		m->run.at = COPY_IDLE;
		pks_nav(u, &m->in, now, 0, 1, false, false, false);
		pks_nav(u, &m->in, now, 0, 0, false, true, false);
		m->q.runs = runs;
		m->run.at = was;
	}
	if (IS("p27"))
		u->act = PKS_ADD, u->refused = PKG_R_BUSY;
	return true;
#undef IS
}

/* The approved frames' notifications, each by the launcher's own words (pks_note_end, pks_note_drive). *id: the installed game's */
static const char *const pks_note_names[] = { "p19", "p19b", "p19c", "p19d", "p19e", "p22b", "p23", "p23b", "del" };
#define PKS_NNOTES (sizeof pks_note_names / sizeof pks_note_names[0])
static inline bool pkg_sample_note(const char *name, struct pks_note *o, const char **id)
{
	static const struct { enum pkg_job_state st; enum pkg_reason why; const char *n; bool maybe, remove; } of[] = {
		{ PKG_JOB_DONE, PKG_R_NONE, "Amber Coast", false, false }, { PKG_JOB_CANCELLED, PKG_R_NONE, "Amber Coast", false, false },
		{ PKG_JOB_FAILED, PKG_R_DAMAGED, "Blue Harbor", false, false }, { PKG_JOB_FAILED, PKG_R_IO, "Blue Harbor", false, false },
		{ PKG_JOB_FAILED, PKG_R_SOURCE, "Amber Coast", false, false }, { PKG_JOB_FAILED, PKG_R_IO, "Amber Coast", true, false } };
	unsigned i = 0;
	while (i < PKS_NNOTES && strcmp(name, pks_note_names[i]))
		i++;
	*id = "PPSA00101";
	const struct pkg_count c = { true, false, 11 };
	if (i == 6 || i == 7)
		return pks_note_drive(0, i == 7 ? 3 : 0, &c, o);
	if (i == PKS_NNOTES)
		return false;
	static struct pkg_queue_job j;
	memset(&j, 0, sizeof j);
	const bool del = i == 8;
	j.state = del ? PKG_JOB_DONE : of[i].st;
	j.reason = (unsigned char)(del ? PKG_R_NONE : of[i].why);
	j.io = 5;
	j.maybe = !del && of[i].maybe;
	j.remove = del;
	pks_put(j.target, sizeof j.target, "%s", del ? "" : "ext1");
	pks_put(j.file, sizeof j.file, "%s", del ? "drift-lines.pkg" : i == 2 || i == 3 ? "blue-harbor.pkg" : "amber-coast.pkg");
	pks_put(j.name, sizeof j.name, "%s", del ? "Drift Lines" : of[i].n);
	return pks_note_end(&j, o);
}

#endif /* ARIEL_LAUNCHER_PKG_SAMPLE_H */
