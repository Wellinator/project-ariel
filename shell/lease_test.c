/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 7: what a title's lease holds, on the CPU
 * (sdk/PROPOSAL-home-menu-over-title.md, step 2; shell/launcher/lease.h).
 *
 * No DRM device here: the kernel's side is a model of linux drivers/gpu/drm/drm_lease.c
 * (validate_lease(): a CRTC and a connector, and with universal planes a plane too, else EINVAL;
 * fill_object_idr(): the named objects, plus the CRTC's primary and cursor planes only for a lessor
 * without universal planes), master read 2026-11-17. The device is a model of amdgpu_dm's planes
 * (amdgpu_dm.c initialize_plane(): primary i masked 1 << i, made in reverse order, then one overlay
 * masked 0xff; amdgpu_dm_crtc.c: each CRTC's cursor made with 0, set to the CRTC's mask by
 * drm_crtc.c __drm_crtc_init_with_planes()). The object ids are made up; the board's are read at
 * run time and printed in the launcher's "[title] ... lease" line.
 *
 * Checks: for every CRTC, lease_pick()'s list is accepted with universal planes, holds the CRTC's
 * primary and cursor and not the overlay, and is the set the old lease ({CRTC, connector} without
 * the cap) held. lease_pick()'s rule on odd devices: no cursor, a shared primary beside an exact
 * one, two exact primaries, no primary.
 * Controls, each must be seen failing its check: (a) a list of every plane that can show on the
 * CRTC: the overlay leased; (b) the old list {CRTC, connector} with the cap: refused.
 *
 * Exit: 0 every check and every control as expected, 1 otherwise.
 */
#include "launcher/lease.h"

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

/* a control: its check must fail */
static void control(bool check, const char *what)
{
	printf("%s control: %s\n", !check ? "[ok]   " : "[FAIL] ", what);
	fails += check;
}

/* ---- the model device ---- */

enum kind { K_CRTC, K_CONN, K_PLANE };
struct obj { uint32_t id; enum kind kind; };

#define NCRTC 4
struct dev {
	struct obj objs[64];
	unsigned nobjs;
	struct lease_plane planes[LEASE_MAX_PLANES];
	unsigned nplanes;
	uint32_t crtc[NCRTC], primary[NCRTC], cursor[NCRTC], overlay, conn;
	unsigned ncrtc;
};

static uint32_t add(struct dev *d, enum kind k)
{
	const uint32_t id = 40 + d->nobjs * 3;
	d->objs[d->nobjs++] = (struct obj){ id, k };
	return id;
}

static uint32_t add_plane(struct dev *d, uint32_t mask, uint64_t type)
{
	const uint32_t id = add(d, K_PLANE);
	d->planes[d->nplanes++] = (struct lease_plane){ id, mask, type };
	return id;
}

/* amdgpu_dm's order: primaries N-1..0, the overlay, then per CRTC its cursor and the CRTC */
static void amdgpu_model(struct dev *d, unsigned n, bool cursors)
{
	memset(d, 0, sizeof *d);
	d->ncrtc = n;
	for (int i = (int)n - 1; i >= 0; i--)
		d->primary[i] = add_plane(d, 1u << i, DRM_PLANE_TYPE_PRIMARY);
	d->overlay = add_plane(d, 0xff, DRM_PLANE_TYPE_OVERLAY);
	for (unsigned i = 0; i < n; i++) {
		if (cursors)
			d->cursor[i] = add_plane(d, 1u << i, DRM_PLANE_TYPE_CURSOR);
		d->crtc[i] = add(d, K_CRTC);
	}
	d->conn = add(d, K_CONN);
}

static const struct obj *find(const struct dev *d, uint32_t id)
{
	for (unsigned i = 0; i < d->nobjs; i++)
		if (d->objs[i].id == id)
			return &d->objs[i];
	return NULL;
}

/* the kernel's leased set (drm_lease.c validate_lease() + fill_object_idr()): its size, or -EINVAL /
 * -ENOENT */
static int kernel_lease(const struct dev *d, bool universal, const uint32_t *ids, int n, uint32_t *set)
{
	bool crtc = false, conn = false, plane = false;
	for (int o = 0; o < n; o++) {
		const struct obj *ob = find(d, ids[o]);
		if (!ob)
			return -ENOENT;
		crtc |= ob->kind == K_CRTC;
		conn |= ob->kind == K_CONN;
		plane |= universal && ob->kind == K_PLANE;
	}
	if (!crtc || !conn || (universal && !plane))
		return -EINVAL;
	int k = 0;
	for (int o = 0; o < n; o++) {
		set[k++] = ids[o];
		if (find(d, ids[o])->kind == K_CRTC && !universal)
			for (unsigned i = 0; i < d->ncrtc; i++)
				if (d->crtc[i] == ids[o]) {
					set[k++] = d->primary[i];
					if (d->cursor[i])
						set[k++] = d->cursor[i];
				}
	}
	return k;
}

static bool in(const uint32_t *set, int n, uint32_t id)
{
	for (int i = 0; i < n; i++)
		if (set[i] == id)
			return true;
	return false;
}

static bool same_set(const uint32_t *a, int na, const uint32_t *b, int nb)
{
	if (na != nb)
		return false;
	for (int i = 0; i < na; i++)
		if (!in(b, nb, a[i]))
			return false;
	return true;
}

int main(void)
{
	char what[320], why[128];
	struct dev d;
	uint32_t objs[LEASE_MAX_OBJS], set[16], old[16];

	/* 1. every CRTC of the amdgpu model */
	amdgpu_model(&d, NCRTC, true);
	for (unsigned c = 0; c < d.ncrtc; c++) {
		const int n = lease_pick(d.crtc[c], c, d.conn, d.planes, d.nplanes, objs, why, sizeof why);
		snprintf(what, sizeof what, "CRTC %u (index %u): 4 objects: crtc, connector, primary %u, cursor %u (got %d: %s)",
		         d.crtc[c], c, d.primary[c], d.cursor[c], n, n < 0 ? why : "");
		expect(n == 4 && objs[0] == d.crtc[c] && objs[1] == d.conn && objs[2] == d.primary[c] &&
		       objs[3] == d.cursor[c], what);
		const int ns = n < 0 ? n : kernel_lease(&d, true, objs, n, set);
		snprintf(what, sizeof what, "CRTC %u: the kernel takes the list with universal planes (%d)", d.crtc[c], ns);
		expect(ns == 4, what);
		snprintf(what, sizeof what, "CRTC %u: the overlay plane %u is not leased", d.crtc[c], d.overlay);
		expect(ns > 0 && !in(set, ns, d.overlay), what);
		const uint32_t legacy[2] = { d.crtc[c], d.conn };
		const int no = kernel_lease(&d, false, legacy, 2, old);
		snprintf(what, sizeof what, "CRTC %u: the same set as the old lease (no cap, crtc + connector: %d objects)",
		         d.crtc[c], no);
		expect(ns > 0 && same_set(set, ns, old, no), what);
	}

	/* 2. the rule on odd devices */
	amdgpu_model(&d, 2, false);
	int n = lease_pick(d.crtc[1], 1, d.conn, d.planes, d.nplanes, objs, why, sizeof why);
	expect(n == 3 && objs[2] == d.primary[1], "no cursor planes: crtc, connector, primary (3 objects)");
	n = n < 0 ? n : kernel_lease(&d, true, objs, n, set);
	expect(n == 3, "no cursor planes: the kernel takes the list");

	amdgpu_model(&d, 2, true);
	const uint32_t shared = add_plane(&d, 0x3, DRM_PLANE_TYPE_PRIMARY);
	n = lease_pick(d.crtc[0], 0, d.conn, d.planes, d.nplanes, objs, why, sizeof why);
	snprintf(what, sizeof what, "a primary for both CRTCs (%u) beside the exact one: the exact one (%u)", shared,
	         d.primary[0]);
	expect(n == 4 && objs[2] == d.primary[0], what);

	amdgpu_model(&d, 2, true);
	add_plane(&d, 0x1, DRM_PLANE_TYPE_PRIMARY);
	n = lease_pick(d.crtc[0], 0, d.conn, d.planes, d.nplanes, objs, why, sizeof why);
	snprintf(what, sizeof what, "two exact primaries: refused (%s)", n < 0 ? why : "taken");
	expect(n < 0, what);

	amdgpu_model(&d, 2, true);
	d.planes[0].type = d.planes[1].type = DRM_PLANE_TYPE_OVERLAY;
	n = lease_pick(d.crtc[0], 0, d.conn, d.planes, d.nplanes, objs, why, sizeof why);
	snprintf(what, sizeof what, "no primary plane: refused (%s)", n < 0 ? why : "taken");
	expect(n < 0, what);

	n = lease_pick(d.crtc[0], 32, d.conn, d.planes, d.nplanes, objs, why, sizeof why);
	expect(n < 0, "a CRTC index of 32: refused");

	/* 3. controls */
	amdgpu_model(&d, NCRTC, true);
	const unsigned c = 2;
	uint32_t naive[LEASE_MAX_PLANES + 2];
	int nn = 0;
	naive[nn++] = d.crtc[c];
	naive[nn++] = d.conn;
	for (unsigned i = 0; i < d.nplanes; i++)
		if (d.planes[i].possible_crtcs & (1u << c))
			naive[nn++] = d.planes[i].id;
	int ns = kernel_lease(&d, true, naive, nn, set);
	control(ns > 0 && !in(set, ns, d.overlay), "(a) every plane that can show on the CRTC: the overlay is leased");
	const uint32_t legacy[2] = { d.crtc[c], d.conn };
	ns = kernel_lease(&d, true, legacy, 2, set);
	snprintf(what, sizeof what, "(b) the old list {crtc, connector} with the cap: refused (%d)", ns);
	control(ns == 4, what);

	printf("%s\n", fails ? "lease_test: FAIL" : "lease_test: PASS");
	return fails ? 1 : 0;
}
