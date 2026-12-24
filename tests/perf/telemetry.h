/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 4 harness: telemetry beside a run, and the thermal cutoff
 * (sdk/PROPOSAL-telemetry.md, options 3 and 4A). Not SDK API: a PS5 title reads no sensors; the
 * system does. Header-only, pthreads.
 *
 * Sources, per sample (docs/BOARD-FACTS/machine-and-clock.md, "GPU clock": these read on the board; the clock does
 * not, so there is NO clock column):
 *   hwmon of the GPU (<device>/hwmon/hwmon*): temp1_input (edge, m°C), power1_average (PPT, µW)
 *     (Linux Documentation/hwmon/sysfs-interface.rst; amdgpu_pm.c);
 *   <device>/gpu_metrics as struct gpu_metrics_v2_2 (Linux drivers/gpu/drm/amd/include/
 *     kgd_pp_interface.h; filled by cyan_skillfish_ppt.c cyan_skillfish_get_gpu_metrics()):
 *     header size 128, format_revision 2, content_revision 2 at offsets 0 / 2 / 3, or the file is
 *     refused; temperature_gfx u16 @4 and temperature_soc u16 @6 (centi-°C), throttle_status u32
 *     @108. The offsets are tools/gpu_metrics.py's struct format, which reads the same header.
 *
 * A source that is missing or unreadable is reported once at tele_open() and every sample holds
 * TELE_MISSING for it (written "NA" in the CSV): never read as 0.
 *
 * The cutoff (4A): when the edge temperature reaches the limit (85 °C for workloads), the sampling
 * thread sets 'tripped' and records when; the workload polls tele_tripped() each frame and exits
 * with code 7. Without the edge sensor the cutoff cannot work, so tele_start() refuses a cutoff
 * when temp1_input is missing.
 */
#ifndef ARIEL_PHASE4_TELEMETRY_H
#define ARIEL_PHASE4_TELEMETRY_H

#include <glob.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TELE_MISSING            INT64_MIN
#define TELE_CUTOFF_C           85              /* option 4A */
#define TELE_EXIT_THERMAL       7               /* the workload's exit code when tripped */
#define TELE_GPU_METRICS_SIZE   128

struct tele_sample {
	uint64_t t_ns;                  /* CLOCK_MONOTONIC */
	int64_t temp_edge_mC;           /* hwmon temp1_input */
	int64_t temp_gfx_cC;            /* gpu_metrics temperature_gfx */
	int64_t temp_soc_cC;            /* gpu_metrics temperature_soc */
	int64_t ppt_uW;                 /* hwmon power1_average */
	int64_t throttle;               /* gpu_metrics throttle_status */
};

struct tele {
	char temp_path[512], power_path[512], metrics_path[512];
	bool has_temp, has_power, has_metrics;
	/* sampling thread */
	pthread_t thread;
	bool running;
	atomic_bool stop;
	atomic_bool tripped;
	_Atomic uint64_t trip_ns;
	int64_t cutoff_mC;              /* 0 = no cutoff */
	unsigned period_ms;
	struct tele_sample *rows;
	unsigned max_rows;
	atomic_uint nrows;
};

static inline uint64_t tele_now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* A sysfs integer; TELE_MISSING if the file is missing or does not hold one. */
static inline int64_t tele_read_int(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return TELE_MISSING;
	long long v;
	int ok = fscanf(f, "%lld", &v) == 1;
	fclose(f);
	return ok ? (int64_t)v : TELE_MISSING;
}

static inline bool tele_metrics_header_ok(const uint8_t *b, size_t n)
{
	return n >= TELE_GPU_METRICS_SIZE && (b[0] | b[1] << 8) == TELE_GPU_METRICS_SIZE && b[2] == 2 && b[3] == 2;
}

/* The first amdgpu card with gpu_metrics: "/sys/class/drm/cardN/device". 0 on success. */
static inline int tele_find_device(char *out, size_t n)
{
	glob_t g;
	int rc = -1;
	if (glob("/sys/class/drm/card[0-9]*/device/vendor", 0, NULL, &g))
		return -1;
	for (size_t i = 0; i < g.gl_pathc && rc; i++) {
		/* vendor is hex text ("0x1002"), read as a string */
		FILE *f = fopen(g.gl_pathv[i], "r");
		char v[16] = "";
		if (f) {
			if (!fgets(v, sizeof v, f))
				v[0] = 0;
			fclose(f);
		}
		if (strncmp(v, "0x1002", 6))
			continue;
		char dir[512];
		snprintf(dir, sizeof dir, "%.*s", (int)(strlen(g.gl_pathv[i]) - strlen("/vendor")), g.gl_pathv[i]);
		char m[600];
		snprintf(m, sizeof m, "%s/gpu_metrics", dir);
		FILE *mf = fopen(m, "rb");
		if (!mf)
			continue;
		fclose(mf);
		snprintf(out, n, "%s", dir);
		rc = 0;
	}
	globfree(&g);
	return rc;
}

/* Resolves the sources under 'devdir' (a card's device directory, or a fake one in a test).
 * Prints one [tele] line per missing or refused source. Returns the number of sources present. */
static inline int tele_open(struct tele *t, const char *devdir)
{
	memset(t, 0, sizeof *t);
	char pat[600];
	snprintf(pat, sizeof pat, "%.500s/hwmon/hwmon*", devdir);
	glob_t g;
	const char *hw = NULL;
	if (!glob(pat, 0, NULL, &g) && g.gl_pathc)
		hw = g.gl_pathv[0];
	if (hw) {
		snprintf(t->temp_path, sizeof t->temp_path, "%.480s/temp1_input", hw);
		snprintf(t->power_path, sizeof t->power_path, "%.480s/power1_average", hw);
	}
	t->has_temp = hw && tele_read_int(t->temp_path) != TELE_MISSING;
	t->has_power = hw && tele_read_int(t->power_path) != TELE_MISSING;
	if (hw)
		globfree(&g);
	snprintf(t->metrics_path, sizeof t->metrics_path, "%.480s/gpu_metrics", devdir);
	uint8_t b[TELE_GPU_METRICS_SIZE];
	FILE *f = fopen(t->metrics_path, "rb");
	size_t n = f ? fread(b, 1, sizeof b, f) : 0;
	if (f)
		fclose(f);
	t->has_metrics = tele_metrics_header_ok(b, n);
	if (!hw)
		printf("[tele] missing: no hwmon directory under %s (edge temperature, PPT)\n", devdir);
	else {
		if (!t->has_temp)
			printf("[tele] missing: %s (edge temperature)\n", t->temp_path);
		if (!t->has_power)
			printf("[tele] missing: %s (PPT)\n", t->power_path);
	}
	if (!f)
		printf("[tele] missing: %s\n", t->metrics_path);
	else if (!t->has_metrics)
		printf("[tele] refused: %s is not gpu_metrics v2.2 (%zu bytes, header %u/%u/%u)\n", t->metrics_path, n,
		       n >= 2 ? (unsigned)(b[0] | b[1] << 8) : 0u, n >= 3 ? b[2] : 0u, n >= 4 ? b[3] : 0u);
	/* Observed on the board (20261106-095027-phase4-tele, docs/BOARD-FACTS/machine-and-clock.md "GPU clock"):
	 * power1_average read within about 1 ms after a gpu_metrics read returns 0 (8 of 8 in the
	 * order temp, gpu_metrics, power; never with 5 ms or more between them). The probe above
	 * reads gpu_metrics, so the first sample waits; the thread's own samples are 100 ms apart. */
	struct timespec settle = { 0, 20000000L };
	nanosleep(&settle, NULL);
	return t->has_temp + t->has_power + t->has_metrics;
}

static inline void tele_read(const struct tele *t, struct tele_sample *s)
{
	s->t_ns = tele_now_ns();
	s->temp_edge_mC = t->has_temp ? tele_read_int(t->temp_path) : TELE_MISSING;
	s->ppt_uW = t->has_power ? tele_read_int(t->power_path) : TELE_MISSING;
	s->temp_gfx_cC = s->temp_soc_cC = s->throttle = TELE_MISSING;
	if (!t->has_metrics)
		return;
	uint8_t b[TELE_GPU_METRICS_SIZE];
	FILE *f = fopen(t->metrics_path, "rb");
	size_t n = f ? fread(b, 1, sizeof b, f) : 0;
	if (f)
		fclose(f);
	if (!tele_metrics_header_ok(b, n))
		return;
	s->temp_gfx_cC = b[4] | b[5] << 8;
	s->temp_soc_cC = b[6] | b[7] << 8;
	s->throttle = (int64_t)((uint32_t)b[108] | (uint32_t)b[109] << 8 | (uint32_t)b[110] << 16 |
				(uint32_t)b[111] << 24);
}

static void *tele_thread(void *arg)
{
	struct tele *t = arg;
	while (!atomic_load(&t->stop)) {
		struct tele_sample s;
		tele_read(t, &s);
		unsigned i = atomic_load(&t->nrows);
		if (i < t->max_rows) {
			t->rows[i] = s;
			atomic_store(&t->nrows, i + 1);
		}
		if (t->cutoff_mC && s.temp_edge_mC != TELE_MISSING && s.temp_edge_mC >= t->cutoff_mC &&
		    !atomic_load(&t->tripped)) {
			atomic_store(&t->trip_ns, s.t_ns);
			atomic_store(&t->tripped, true);
		}
		struct timespec ts = { 0, (long)t->period_ms * 1000000L };
		nanosleep(&ts, NULL);
	}
	return NULL;
}

/* Starts sampling every period_ms (100 = 10 Hz), keeping up to max_rows samples. cutoff_c = 0:
 * no cutoff. Returns 0, or -1 (a cutoff without the edge sensor, or no memory / thread). */
static inline int tele_start(struct tele *t, unsigned period_ms, int cutoff_c, unsigned max_rows)
{
	if (cutoff_c && !t->has_temp) {
		printf("[tele] refused: a %d C cutoff without the edge temperature\n", cutoff_c);
		return -1;
	}
	t->rows = calloc(max_rows ? max_rows : 1, sizeof *t->rows);
	if (!t->rows)
		return -1;
	t->max_rows = max_rows;
	t->period_ms = period_ms ? period_ms : 100;
	t->cutoff_mC = (int64_t)cutoff_c * 1000;
	atomic_store(&t->stop, false);
	atomic_store(&t->tripped, false);
	atomic_store(&t->nrows, 0);
	if (pthread_create(&t->thread, NULL, tele_thread, t))
		return -1;
	t->running = true;
	return 0;
}

static inline bool tele_tripped(struct tele *t)
{
	return atomic_load(&t->tripped);
}

static inline void tele_stop(struct tele *t)
{
	if (!t->running)
		return;
	atomic_store(&t->stop, true);
	pthread_join(t->thread, NULL);
	t->running = false;
}

static inline void tele_free(struct tele *t)
{
	tele_stop(t);
	free(t->rows);
	t->rows = NULL;
}

static inline void tele_csv_field(FILE *f, int64_t v, const char *sep)
{
	if (v == TELE_MISSING)
		fprintf(f, "NA%s", sep);
	else
		fprintf(f, "%lld%s", (long long)v, sep);
}

/* The telemetry CSV (option 4): t_ns,temp_edge_mC,temp_gfx_cC,temp_soc_cC,ppt_uW,throttle. */
static inline int tele_write_csv(struct tele *t, const char *path)
{
	FILE *f = fopen(path, "w");
	if (!f)
		return -1;
	fprintf(f, "t_ns,temp_edge_mC,temp_gfx_cC,temp_soc_cC,ppt_uW,throttle\n");
	unsigned n = atomic_load(&t->nrows);
	for (unsigned i = 0; i < n; i++) {
		const struct tele_sample *s = &t->rows[i];
		fprintf(f, "%llu,", (unsigned long long)s->t_ns);
		tele_csv_field(f, s->temp_edge_mC, ",");
		tele_csv_field(f, s->temp_gfx_cC, ",");
		tele_csv_field(f, s->temp_soc_cC, ",");
		tele_csv_field(f, s->ppt_uW, ",");
		tele_csv_field(f, s->throttle, "\n");
	}
	return fclose(f);
}

/* The maximum edge temperature over the samples, TELE_MISSING if none read. */
static inline int64_t tele_max_edge_mC(struct tele *t)
{
	int64_t m = TELE_MISSING;
	unsigned n = atomic_load(&t->nrows);
	for (unsigned i = 0; i < n; i++)
		if (t->rows[i].temp_edge_mC != TELE_MISSING && (m == TELE_MISSING || t->rows[i].temp_edge_mC > m))
			m = t->rows[i].temp_edge_mC;
	return m;
}

#endif /* ARIEL_PHASE4_TELEMETRY_H */
