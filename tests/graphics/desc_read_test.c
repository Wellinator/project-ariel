// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 2, D4: a compute shader reads a buffer, a texture and a sampler
 * through a resource table, on the board (tests/graphics/README/steps-1-3.md, "Step 2").
 *
 *   desc_read_test [--size WxH] [--reps N] [--control no-dispatch | other-table | short-buffer]
 *   desc_read_test --check-only [--blob FILE]       (CPU only: the blob's interface)
 *
 * The PS5 model (option A, sdk/PROPOSAL-descriptors.md): the game builds the descriptors on the
 * CPU (desc.h), writes them into a table in its own memory at the offsets the blob's layout
 * gives (ariel_table_put_*), and passes the table's address in the argument block; the shader
 * reaches it through one user SGPR (TABLE32) and the address32_hi compiled into its code.
 *
 * Shader: desc_read.asb (tests/graphics/desc_read.comp, compiled by tools/shaderc, code equal to RADV's):
 * thread i samples texel (i % W, i / W) at its center, LOD 0, through a nearest sampler, and
 * stores packUnorm4x8 of the result to out[i]. With RGBA8 UNORM data that round trip is exact
 * (byte b -> b / 255 -> round(b / 255 * 255) = b), so out[i] must equal the texel's 32 bits.
 *
 * Memory: the table in a va32 VRAM heap; texture and output in an ordinary VRAM heap. The
 * texture uses the descriptor's row pitch (width aligned to 64 texels on GFX10, desc.h [M-LIN]);
 * the padding past each row holds PAD, so a wrong pitch shows up as wrong texels. The output is
 * followed by a 64 KiB guard. Both are CPU-mapped VRAM, read back directly after the fence.
 *
 * Controls (each must be seen by the checks):
 *   no-dispatch   the output keeps the CP fill: every texel wrong
 *   other-table   the argument block points at a second, valid table whose texture holds the
 *                 complement of the first: every texel wrong. A deliberately garbage pointer is
 *                 not used: what the hardware does with a random descriptor is not documented,
 *                 and a fault would only tell us it faulted.
 *   short-buffer  the buffer descriptor's NUM_RECORDS is half the output's bytes. The test
 *                 OBSERVES what happens to the stores past it ([info] counts: stores kept /
 *                 output still holding the fill); it passes if the first half is right, the
 *                 second half differs from the full run, and the guard holds.
 *
 * Exit codes: 0 ok (or control seen), 1 setup / interface, 2 fence timeout (hang),
 * 3 texels wrong (or a control missed), 5 guard corrupted.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/desc.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"
#include "texel.h"

#define BLOB_DEFAULT    "tests/graphics/desc_read.asb"
#define MARK            0x6A6A6A6Au     /* CP fill of the output and its guard */
#define PAD             0xDEADBEEFu     /* texture row padding */
#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      5000000000ull
#define WG              64u

struct read_args {               /* desc_read.json: table32 @0, width @8, height @12 */
	uint64_t table;
	uint32_t width, height;
};

enum control { CTL_NONE, CTL_NO_DISPATCH, CTL_OTHER_TABLE, CTL_SHORT_BUFFER };

/* the pattern (texel.h) */
static uint32_t texel(uint32_t u, uint32_t v)
{
	return texel_pattern(u, v, 0);
}

/* The blob is the shader this program drives: v4 compute, 64x1x1, TGID_X, the argument block
 * above, and the table layout {b0 buffer, b1 image, b2 sampler} (one element each). */
static const char *interface_bad(const struct ariel_shader_blob *pb)
{
	const struct ariel_cs_desc *d = &pb->desc;
	const struct ariel_resources *r = &d->abi.res;
	if (pb->version != ARIEL_ASB_VERSION_4 || pb->hdr->stage != ARIEL_ASB_STAGE_COMPUTE)
		return "not a v4 compute blob";
	if (d->wave32 || d->block[0] != WG || d->block[1] != 1 || d->block[2] != 1)
		return "not wave64 with a 64x1x1 workgroup";
	if (!d->tgid_x || d->tgid_y || d->tgid_z || d->tidig_comp_cnt)
		return "workgroup ids other than TGID_X only";
	if (d->abi.arg_bytes != sizeof(struct read_args) || d->abi.num_user != 3 ||
	    d->abi.user[0].kind != ARIEL_CS_USER_TABLE32 || d->abi.user[0].arg_offset != 0 ||
	    d->abi.user[1].kind != ARIEL_CS_USER_U32 || d->abi.user[1].arg_offset != 8 ||
	    d->abi.user[2].kind != ARIEL_CS_USER_U32 || d->abi.user[2].arg_offset != 12)
		return "argument block is not { u64 table; u32 width, height; }";
	static const struct { unsigned binding, kind; } want[3] = {
		{ 0, ARIEL_RES_BUFFER }, { 1, ARIEL_RES_IMAGE }, { 2, ARIEL_RES_SAMPLER },
	};
	if (r->num != 3)
		return "resource table does not have 3 bindings";
	for (unsigned k = 0; k < 3; k++) {
		bool found = false;
		for (unsigned i = 0; i < r->num; i++)
			found |= r->b[i].binding == want[k].binding && r->b[i].kind == want[k].kind && r->b[i].count == 1;
		if (!found)
			return "resource table is not {b0 buffer, b1 image, b2 sampler}";
	}
	return NULL;
}

/* Builds one table at 'tab': output buffer (bytes), image, nearest sampler. */
static bool put_table(void *tab, const struct ariel_resources *r, uint64_t out_va, uint64_t out_bytes,
		      const struct ariel_image_desc *img, const struct ariel_sampler_desc *smp)
{
	struct ariel_buffer_desc buf;
	memset(tab, 0, r->table_bytes);
	return !ariel_desc_buffer(&buf, out_va, out_bytes) && !ariel_table_put_buffer(tab, r, 0, 0, &buf) &&
	       !ariel_table_put_image(tab, r, 1, 0, img) && !ariel_table_put_sampler(tab, r, 2, 0, smp);
}

int main(int argc, char **argv)
{
	unsigned w = 256, h = 256, reps = 2;
	enum control ctl = CTL_NONE;
	static const struct option lo[] = {
		{ "size", required_argument, 0, 's' },
		{ "reps", required_argument, 0, 'r' },
		{ "control", required_argument, 0, 'c' },
		{ "check-only", no_argument, 0, 'K' },
		{ "blob", required_argument, 0, 'b' },
		{ 0, 0, 0, 0 },
	};
	int c;
	bool bad_args = false, check_only = false;
	const char *blob_path = BLOB_DEFAULT;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's': bad_args |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'r': reps = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'c':
			ctl = !strcmp(optarg, "no-dispatch") ? CTL_NO_DISPATCH :
			      !strcmp(optarg, "other-table") ? CTL_OTHER_TABLE :
			      !strcmp(optarg, "short-buffer") ? CTL_SHORT_BUFFER : (bad_args = true, CTL_NONE);
			break;
		case 'K': check_only = true; break;
		case 'b': blob_path = optarg; break;
		default: bad_args = true; break;
		}
	}
	if (bad_args || optind != argc || !w || !h || w > 4096 || h > 4096 || !reps || reps > 100 ||
	    (ctl == CTL_SHORT_BUFFER && (uint64_t)w * h < 2 * WG)) {
		printf("usage: %s [--size WxH (1..4096)] [--reps 1..100] "
		       "[--control no-dispatch | other-table | short-buffer (>= 128 texels)] [--check-only] [--blob FILE]\n", argv[0]);
		return 1;
	}

	/* --- the blob, checked before the device is opened --- */
	static uint32_t blob[4096];
	FILE *bf = fopen(blob_path, "rb");
	if (!bf) {
		perror(blob_path);
		return 1;
	}
	size_t bsz = fread(blob, 1, sizeof blob, bf);
	fclose(bf);
	struct ariel_shader_blob pb;
	char err[256] = "";
	if (ariel_shader_blob_parse(blob, bsz, &pb, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused: %s\n", blob_path, err);
		return 1;
	}
	const char *why = interface_bad(&pb);
	if (why) {
		fprintf(stderr, "[error] %s is not desc_read's interface: %s; NOT dispatching\n", blob_path, why);
		return 1;
	}
	if (check_only) {
		printf("[ok] %s: desc_read's interface (v4, table32 + width + height, b0 buffer / b1 image / "
		       "b2 sampler, address32_hi 0x%08x)\n", blob_path, pb.desc.abi.res.address32_hi);
		return 0;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, tables = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint32_t *ref = NULL;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	const uint64_t n = (uint64_t)w * h, out_bytes = n * 4;
	static const char *const ctl_name[] = { "", "  NO DISPATCH (control)", "  OTHER TABLE (control)",
						"  SHORT BUFFER DESCRIPTOR (control)" };

	struct ariel_image_desc img[2];
	struct ariel_image_info ii = { .va = 0, .width = w, .height = h, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	ii.va = 1u << 16;               /* placeholder to learn the pitch; the real VA is set below */
	if (ariel_desc_image(&img[0], &ii, err, sizeof err)) {
		fprintf(stderr, "[error] image descriptor: %s\n", err);
		goto out;
	}
	const uint64_t tex_bytes = img[0].size_bytes;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM,
			      2 * tex_bytes + out_bytes + GUARD_BYTES + (4u << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 2u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2u << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2u << 20, true))
		goto out;
	struct ariel_cs cs;
	if (ariel_cs_load_blob(&cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused by the loader: %s\n", blob_path, err);
		goto out;
	}
	const struct ariel_resources *r = &cs.abi.res;
	printf("[cfg] texture %ux%u RGBA8 linear, pitch %u B, %u workgroups x %u threads, %u repetitions%s\n", w, h,
	       img[0].pitch_bytes, (unsigned)((n + WG - 1) / WG), WG, reps, ctl_name[ctl]);
	unsigned off[3] = { 0 };
	for (unsigned i = 0; i < r->num; i++)
		if (r->b[i].binding < 3)
			off[r->b[i].binding] = r->b[i].offset;
	printf("[blob] %s: '%s', %u bytes of code, table %u B (b0 buffer @%u, b1 image @%u, b2 sampler @%u), "
	       "address32_hi 0x%08x\n", blob_path, pb.name, cs.code_bytes, r->table_bytes, off[0], off[1], off[2],
	       r->address32_hi);

	struct ariel_alloc tex[2], dst, tab[2];
	for (unsigned t = 0; t < 2; t++)
		if (!ariel_heap_alloc(&vram, tex_bytes, 1u << 16, &tex[t]) ||
		    !ariel_heap_alloc(&tables, r->table_bytes, 256, &tab[t]))
			goto out;
	if (!ariel_heap_alloc(&vram, out_bytes + GUARD_BYTES, 1u << 16, &dst))
		goto out;

	/* textures: [0] the pattern, [1] its complement (other-table); padding = PAD */
	for (unsigned t = 0; t < 2; t++) {
		ii.va = tex[t].va;
		if (ariel_desc_image(&img[t], &ii, err, sizeof err)) {
			fprintf(stderr, "[error] image descriptor: %s\n", err);
			goto out;
		}
		volatile uint32_t *p = tex[t].cpu;
		const uint32_t row = img[t].pitch_bytes / 4;
		for (uint32_t y = 0; y < h; y++)
			for (uint32_t x = 0; x < row; x++)
				p[(uint64_t)y * row + x] = x < w ? (t ? ~texel(x, y) : texel(x, y)) : PAD;
	}
	struct ariel_sampler_desc smp;
	struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST,
					 .mip = ARIEL_FILTER_NEAREST, .u = ARIEL_ADDRESS_CLAMP_EDGE,
					 .v = ARIEL_ADDRESS_CLAMP_EDGE, .w = ARIEL_ADDRESS_CLAMP_EDGE,
					 .min_lod = 0.0f, .max_lod = 0.0f };
	if (ariel_desc_sampler(&smp, &si, err, sizeof err)) {
		fprintf(stderr, "[error] sampler descriptor: %s\n", err);
		goto out;
	}
	/* table 0: the real one (short-buffer: NUM_RECORDS = half the output); table 1: the complement */
	const uint64_t rec_bytes = ctl == CTL_SHORT_BUFFER ? (out_bytes / 2 + 3) & ~3ull : out_bytes;
	if (!put_table(tab[0].cpu, r, dst.va, rec_bytes, &img[0], &smp) ||
	    !put_table(tab[1].cpu, r, dst.va, out_bytes, &img[1], &smp)) {
		fprintf(stderr, "[error] table writes refused\n");
		goto out;
	}
	/* The textures and tables went through write-combined CPU mappings of VRAM: drain the WC
	 * buffers before the GPU can read them (x86: a full fence orders WC stores). */
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	printf("[table] t0 @0x%016" PRIx64 " (buffer NUM_RECORDS %" PRIu64 " B), t1 @0x%016" PRIx64
	       "; texture 0 @0x%" PRIx64 ", output @0x%" PRIx64 "\n", tab[0].va, rec_bytes, tab[1].va, tex[0].va, dst.va);

	ref = malloc(out_bytes);
	if (!ref || ariel_ring_init(&ring, &d, &upload, &readback, 1, 64u << 10, NULL))
		goto out;
	for (uint64_t i = 0; i < n; i++)
		ref[i] = texel((uint32_t)(i % w), (uint32_t)(i / w));

	const volatile uint32_t *outp = dst.cpu;
	const uint64_t half = rec_bytes / 4;    /* stores below this index are inside NUM_RECORDS */
	unsigned bad_reps = 0, guard_bad = 0;
	uint64_t worst = 0, kept_past = 0, fill_past = 0, bad_inside = 0;
	for (unsigned k = 0; k < reps; k++) {
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		ariel_cmd_fill(&fr.cb, dst.va, out_bytes + GUARD_BYTES, MARK, true);
		if (ctl != CTL_NO_DISPATCH) {
			struct read_args a = { .table = ctl == CTL_OTHER_TABLE ? tab[1].va : tab[0].va,
					       .width = w, .height = h };
			if (!ariel_frame_dispatch(&fr, &cs, &a, sizeof a, (unsigned)((n + WG - 1) / WG), 1, 1)) {
				fprintf(stderr, "[error] dispatch refused (table address outside the window?)\n");
				goto out;
			}
		}
		ariel_cmd_cs_partial_flush(&fr.cb);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		uint64_t bad = 0, first = 0;
		for (uint64_t i = 0; i < n; i++)
			if (outp[i] != ref[i] && !bad++)
				first = i;
		if (bad > worst)
			worst = bad;
		if (bad && !bad_reps++)
			fprintf(ctl ? stdout : stderr, "%s repetition %u: %" PRIu64 " of %" PRIu64 " texels wrong; first "
				"(%" PRIu64 ", %" PRIu64 ") = 0x%08x, expected 0x%08x\n", ctl ? "[info]" : "[ERROR]", k, bad,
				n, first % w, first / w, outp[first], ref[first]);
		if (ctl == CTL_SHORT_BUFFER) {
			for (uint64_t i = 0; i < n; i++) {
				if (i < half)
					bad_inside += outp[i] != ref[i];
				else {
					kept_past += outp[i] == ref[i];
					fill_past += outp[i] == MARK;
				}
			}
		}
		uint64_t gbad = 0;
		for (uint64_t g = 0; g < GUARD_BYTES / 4; g++)
			gbad += outp[n + g] != MARK;
		if (gbad && !guard_bad++)
			fprintf(stderr, "[ERROR] repetition %u: %" PRIu64 " guard dwords changed: out-of-bounds write\n", k,
				gbad);
	}

	if (guard_bad) {
		rc = 5;
		goto out;
	}
	if (ctl == CTL_SHORT_BUFFER) {
		uint64_t past = (n - half) * reps;
		printf("[info] NUM_RECORDS %" PRIu64 " B: stores inside wrong %" PRIu64 " of %" PRIu64 "; stores past it: "
		       "%" PRIu64 " of %" PRIu64 " landed, %" PRIu64 " still hold the fill (all repetitions)\n", rec_bytes,
		       bad_inside, half * reps, kept_past, past, fill_past);
		bool seen = !bad_inside && kept_past < past;
		printf("[info] control (short buffer descriptor): %s\n",
		       seen ? "inside right, the stores past it differ from the full run: the check sees it"
			    : "WARNING, wrong inside NUM_RECORDS or nothing changed past it");
		rc = seen ? 0 : 3;
		goto out;
	}
	if (ctl) {
		bool seen = bad_reps == reps && worst == n;
		printf("[info] control (%s): %u of %u repetitions wrong (worst %" PRIu64 " of %" PRIu64 " texels)%s\n",
		       ctl == CTL_NO_DISPATCH ? "no dispatch" : "other table", bad_reps, reps, worst, n,
		       seen ? ": the check sees it" : ": WARNING, the check missed it");
		rc = seen ? 0 : 3;
		goto out;
	}
	if (!bad_reps)
		printf("[ok] %" PRIu64 " texels read through the table bit-exact in all %u repetitions, guard intact\n", n,
		       reps);
	rc = bad_reps ? 3 : 0;

out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(ref);
	printf("[end] exit code %d\n", rc);
	return rc;
}
