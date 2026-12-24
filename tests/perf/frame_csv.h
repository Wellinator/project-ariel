/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 4 harness: the per-frame CSV and its summary (sdk/PROPOSAL-telemetry.md,
 * option 4). Header-only, no SDK.
 *
 * One row per frame: frame, cpu_begin_ns, cpu_submit_ns (CLOCK_MONOTONIC), gpu_begin_ns,
 * gpu_end_ns (GPU timestamps converted with ariel_gpu_ticks_to_ns(): top and bottom of pipe),
 * flip_ns (when the flip applied; 0 = no flip in this workload, written empty).
 *
 * Summary: frame time (flip to flip, or cpu_begin to cpu_begin without flips), GPU time
 * (gpu_end - gpu_begin) and CPU time (cpu_submit - cpu_begin), each p50 / p99 / max.
 * Percentile: the sorted value at index round(p * (n - 1)), the rule tests/perf/alu_test.c pct()
 * already uses, so the numbers stay comparable.
 */
#ifndef ARIEL_PHASE4_FRAME_CSV_H
#define ARIEL_PHASE4_FRAME_CSV_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct frame_row {
	uint64_t frame, cpu_begin_ns, cpu_submit_ns, gpu_begin_ns, gpu_end_ns, flip_ns;
};

struct frame_stat {
	unsigned n;
	uint64_t p50, p99, max;
};

static int frame_cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

/* p50 / p99 / max of v[0..n) (sorted in place). n = 0 gives zeros. */
static inline struct frame_stat frame_stat_of(uint64_t *v, unsigned n)
{
	struct frame_stat s = { n, 0, 0, 0 };
	if (!n)
		return s;
	qsort(v, n, sizeof *v, frame_cmp_u64);
	s.p50 = v[(unsigned)(0.50 * (n - 1) + 0.5)];
	s.p99 = v[(unsigned)(0.99 * (n - 1) + 0.5)];
	s.max = v[n - 1];
	return s;
}

static inline int frame_csv_write(const char *path, const struct frame_row *r, unsigned n)
{
	FILE *f = fopen(path, "w");
	if (!f)
		return -1;
	fprintf(f, "frame,cpu_begin_ns,cpu_submit_ns,gpu_begin_ns,gpu_end_ns,flip_ns\n");
	for (unsigned i = 0; i < n; i++) {
		fprintf(f, "%llu,%llu,%llu,%llu,%llu,", (unsigned long long)r[i].frame,
			(unsigned long long)r[i].cpu_begin_ns, (unsigned long long)r[i].cpu_submit_ns,
			(unsigned long long)r[i].gpu_begin_ns, (unsigned long long)r[i].gpu_end_ns);
		if (r[i].flip_ns)
			fprintf(f, "%llu", (unsigned long long)r[i].flip_ns);
		fprintf(f, "\n");
	}
	return fclose(f);
}

struct frame_summary {
	struct frame_stat frame, gpu, cpu;
	int flips;                      /* 1: frame time is flip to flip */
};

/* 0 on success, -1 on no memory. Frame time needs two rows; a row whose later value is below
 * its earlier one (a wrapped or missing timestamp) is left out of that statistic. */
static inline int frame_summarize(const struct frame_row *r, unsigned n, struct frame_summary *out)
{
	memset(out, 0, sizeof *out);
	uint64_t *v = calloc(n ? n : 1, sizeof *v);
	if (!v)
		return -1;
	unsigned k = 0;
	out->flips = n > 0;
	for (unsigned i = 0; i < n; i++)
		out->flips &= r[i].flip_ns != 0;
	for (unsigned i = 1; i < n; i++) {
		uint64_t a = out->flips ? r[i - 1].flip_ns : r[i - 1].cpu_begin_ns;
		uint64_t b = out->flips ? r[i].flip_ns : r[i].cpu_begin_ns;
		if (b >= a)
			v[k++] = b - a;
	}
	out->frame = frame_stat_of(v, k);
	k = 0;
	for (unsigned i = 0; i < n; i++)
		if (r[i].gpu_end_ns >= r[i].gpu_begin_ns)
			v[k++] = r[i].gpu_end_ns - r[i].gpu_begin_ns;
	out->gpu = frame_stat_of(v, k);
	k = 0;
	for (unsigned i = 0; i < n; i++)
		if (r[i].cpu_submit_ns >= r[i].cpu_begin_ns)
			v[k++] = r[i].cpu_submit_ns - r[i].cpu_begin_ns;
	out->cpu = frame_stat_of(v, k);
	free(v);
	return 0;
}

/* The summary line (option 4): times in microseconds. 'clock' names the clock state, e.g.
 * "locked 1000 MHz, calibration 18181.4 us"; max_edge_mC < 0 = not read. */
static inline void frame_print_summary(const char *name, const struct frame_summary *s, const char *clock,
				       long long max_edge_mC)
{
	printf("[summary] %s: frame (%s) p50 %.1f p99 %.1f max %.1f us; gpu p50 %.1f p99 %.1f max %.1f us; "
	       "cpu p50 %.1f p99 %.1f max %.1f us; clock %s; edge max ", name, s->flips ? "flip to flip" : "cpu begin",
	       s->frame.p50 / 1e3, s->frame.p99 / 1e3, s->frame.max / 1e3, s->gpu.p50 / 1e3, s->gpu.p99 / 1e3,
	       s->gpu.max / 1e3, s->cpu.p50 / 1e3, s->cpu.p99 / 1e3, s->cpu.max / 1e3, clock);
	if (max_edge_mC < 0)
		printf("not read\n");
	else
		printf("%.1f C\n", max_edge_mC / 1e3);
}

#endif /* ARIEL_PHASE4_FRAME_CSV_H */
