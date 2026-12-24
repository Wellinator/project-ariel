// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4: telemetry on the board, and the cutoff's control
 * (sdk/PROPOSAL-telemetry.md, steps 1-2). No GPU work of its own, no sudo, no screen.
 *
 *   tele_run [--seconds S] [--cutoff C] [--max-trip-ms MS] [--csv PATH] [--device DIR]
 *
 * Samples tests/perf/telemetry.h at 10 Hz for S seconds (default 2) on the first amdgpu card with
 * gpu_metrics (or DIR), writes the telemetry CSV (default: none) and prints the min / max of
 * each column. --cutoff C (default 0 = none): stops as a workload would when the edge reaches
 * C °C, exit 7. --max-trip-ms MS: the control (a cutoff below the current temperature): the
 * trip must come within MS of the start, else exit 1.
 *
 * Exit codes: 0 ran without a trip, 1 setup / a source missing / the trip too late,
 * 7 thermal cutoff (TELE_EXIT_THERMAL).
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include "telemetry.h"

static void range(struct tele *t, const char *name, size_t off)
{
	unsigned n = atomic_load(&t->nrows);
	long long mn = 0, mx = 0;
	unsigned k = 0;
	for (unsigned i = 0; i < n; i++) {
		int64_t v = *(const int64_t *)((const uint8_t *)&t->rows[i] + off);
		if (v == TELE_MISSING)
			continue;
		if (!k++ || v < mn)
			mn = v;
		if (k == 1 || v > mx)
			mx = v;
	}
	if (k)
		printf("[tele] %-14s min %lld max %lld (%u of %u samples)\n", name, mn, mx, k, n);
	else
		printf("[tele] %-14s NA (missing in all %u samples)\n", name, n);
}

int main(int argc, char **argv)
{
	double seconds = 2.0;
	int cutoff = 0;
	unsigned max_trip_ms = 0;
	const char *csv = NULL, *device = NULL;
	static const struct option lo[] = {
		{ "seconds", required_argument, 0, 's' }, { "cutoff", required_argument, 0, 'c' },
		{ "max-trip-ms", required_argument, 0, 'm' }, { "csv", required_argument, 0, 'o' },
		{ "device", required_argument, 0, 'd' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's': seconds = strtod(optarg, NULL); break;
		case 'c': cutoff = atoi(optarg); break;
		case 'm': max_trip_ms = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'o': csv = optarg; break;
		case 'd': device = optarg; break;
		default:
			printf("usage: %s [--seconds S] [--cutoff C] [--max-trip-ms MS] [--csv PATH] [--device DIR]\n",
			       argv[0]);
			return 1;
		}
	}
	if (seconds <= 0 || seconds > 3600 || cutoff < 0 || (max_trip_ms && !cutoff)) {
		fprintf(stderr, "[error] --seconds 0..3600; --max-trip-ms needs --cutoff\n");
		return 1;
	}
	char dir[512];
	if (device)
		snprintf(dir, sizeof dir, "%s", device);
	else if (tele_find_device(dir, sizeof dir)) {
		fprintf(stderr, "[error] no amdgpu card with gpu_metrics under /sys/class/drm\n");
		return 1;
	}
	struct tele t;
	int n = tele_open(&t, dir);
	printf("[tele] %s: %d of 3 sources (edge %s, PPT %s, gpu_metrics v2.2 %s)\n", dir, n, t.has_temp ? "yes" : "NO",
	       t.has_power ? "yes" : "NO", t.has_metrics ? "yes" : "NO");
	if (n != 3)
		return 1;
	unsigned max_rows = (unsigned)(seconds * 10) + 16;
	uint64_t t0 = tele_now_ns();
	if (tele_start(&t, 100, cutoff, max_rows))
		return 1;
	printf("[tele] sampling at 10 Hz for %.1f s, cutoff %s%d%s\n", seconds, cutoff ? "" : "none (", cutoff,
	       cutoff ? " C" : ")");
	while (!tele_tripped(&t) && tele_now_ns() - t0 < (uint64_t)(seconds * 1e9)) {
		struct timespec ts = { 0, 5000000L };
		nanosleep(&ts, NULL);
	}
	tele_stop(&t);
	int rc = 0;
	if (tele_tripped(&t)) {
		double ms = (atomic_load(&t.trip_ns) - t0) / 1e6;
		printf("[tele] cutoff: the edge reached %d C after %.1f ms; a workload stops here (exit %d)\n", cutoff, ms,
		       TELE_EXIT_THERMAL);
		rc = TELE_EXIT_THERMAL;
		if (max_trip_ms && ms > max_trip_ms) {
			printf("[ERROR] the trip came after %.1f ms, more than %u ms\n", ms, max_trip_ms);
			rc = 1;
		}
	} else if (max_trip_ms) {
		printf("[ERROR] control: no trip with a %d C cutoff\n", cutoff);
		rc = 1;
	}
	range(&t, "temp_edge_mC", offsetof(struct tele_sample, temp_edge_mC));
	range(&t, "temp_gfx_cC", offsetof(struct tele_sample, temp_gfx_cC));
	range(&t, "temp_soc_cC", offsetof(struct tele_sample, temp_soc_cC));
	range(&t, "ppt_uW", offsetof(struct tele_sample, ppt_uW));
	range(&t, "throttle", offsetof(struct tele_sample, throttle));
	/* A PPT of 0 is the read-after-gpu_metrics artifact (telemetry.h, tele_open()), not a power:
	 * the board idles at about 50 W. Counted, and a failure unless the run already ends in a trip. */
	unsigned zero = 0, nr = atomic_load(&t.nrows);
	for (unsigned i = 0; i < nr; i++)
		zero += t.rows[i].ppt_uW == 0;
	printf("[%s] ppt_uW read 0 in %u of %u samples\n", zero ? "ERROR" : "ok", zero, nr);
	if (zero && !rc)
		rc = 1;
	if (csv && tele_write_csv(&t, csv))
		perror(csv);
	tele_free(&t);
	printf("[end] exit code %d\n", rc);
	return rc;
}
