// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4: telemetry.h and frame_csv.h on the CPU (sdk/PROPOSAL-telemetry.md,
 * step 1). No GPU, no real sysfs: a fake device directory in a temporary folder.
 *
 *   tele_test
 *
 * Telemetry: the values written by hand come back (edge 51000 m°C, PPT 63000000 µW,
 * temperature_gfx 5125, temperature_soc 4850, throttle_status 0x00010005); controls: a missing
 * power1_average is reported at open and reads TELE_MISSING ("NA" in the CSV), never 0; a
 * gpu_metrics with content revision 1 is refused.
 * Cutoff: a limit below the current temperature trips within 0.2 s (control); one above does not
 * trip in 0.5 s; the edge raised to the limit during the run trips; a cutoff without the edge
 * sensor is refused.
 * CSV and percentiles: values by hand; control: p99 of 101 samples with one outlier is the
 * common value and the max is the outlier; with two outliers the p99 is the outlier.
 *
 * Exit codes: 0 all checks pass, 1 a check failed, 2 setup (temporary folder).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "frame_csv.h"
#include "telemetry.h"

static int fails;

#define CHECK(cond, ...)                                                        \
	do {                                                                    \
		if (cond)                                                       \
			printf("ok    " __VA_ARGS__);                           \
		else {                                                          \
			printf("FAIL  " __VA_ARGS__);                           \
			fails++;                                                \
		}                                                               \
		printf("\n");                                                   \
	} while (0)

static char dev[256], hw[300];

static void put(const char *dir, const char *name, const char *text)
{
	char p[600];
	snprintf(p, sizeof p, "%s/%s", dir, name);
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static void put_metrics(unsigned crev, unsigned t_gfx, unsigned t_soc, uint32_t throttle)
{
	uint8_t b[TELE_GPU_METRICS_SIZE];
	memset(b, 0xff, sizeof b);
	b[0] = TELE_GPU_METRICS_SIZE; b[1] = 0; b[2] = 2; b[3] = (uint8_t)crev;
	b[4] = t_gfx & 0xff; b[5] = t_gfx >> 8;
	b[6] = t_soc & 0xff; b[7] = t_soc >> 8;
	b[108] = throttle & 0xff; b[109] = (throttle >> 8) & 0xff;
	b[110] = (throttle >> 16) & 0xff; b[111] = throttle >> 24;
	char p[600];
	snprintf(p, sizeof p, "%s/gpu_metrics", dev);
	FILE *f = fopen(p, "wb");
	if (f) {
		fwrite(b, 1, sizeof b, f);
		fclose(f);
	}
}

static int file_has(const char *path, const char *needle)
{
	static char buf[65536];
	FILE *f = fopen(path, "r");
	if (!f)
		return 0;
	size_t n = fread(buf, 1, sizeof buf - 1, f);
	fclose(f);
	buf[n] = 0;
	return strstr(buf, needle) != NULL;
}

static void sleep_ms(unsigned ms)
{
	struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
	nanosleep(&ts, NULL);
}

int main(void)
{
	snprintf(dev, sizeof dev, "/tmp/ariel-tele-XXXXXX");
	if (!mkdtemp(dev))
		return 2;
	snprintf(hw, sizeof hw, "%s/hwmon", dev);
	mkdir(hw, 0755);
	snprintf(hw, sizeof hw, "%s/hwmon/hwmon3", dev);
	mkdir(hw, 0755);
	put(hw, "temp1_input", "51000\n");
	put(hw, "power1_average", "63000000\n");
	put_metrics(2, 5125, 4850, 0x00010005u);
	printf("[fake] %s\n", dev);

	/* --- values by hand --- */
	struct tele t;
	int n = tele_open(&t, dev);
	CHECK(n == 3 && t.has_temp && t.has_power && t.has_metrics, "all 3 sources found (%d)", n);
	struct tele_sample s;
	tele_read(&t, &s);
	CHECK(s.temp_edge_mC == 51000 && s.ppt_uW == 63000000, "hwmon: edge %lld m°C, PPT %lld µW",
	      (long long)s.temp_edge_mC, (long long)s.ppt_uW);
	CHECK(s.temp_gfx_cC == 5125 && s.temp_soc_cC == 4850 && s.throttle == 0x00010005,
	      "gpu_metrics v2.2: gfx %lld, soc %lld centi-°C, throttle 0x%08llx", (long long)s.temp_gfx_cC,
	      (long long)s.temp_soc_cC, (unsigned long long)s.throttle);

	/* --- control: a missing file is reported, read as missing, written NA --- */
	char p[600];
	snprintf(p, sizeof p, "%s/power1_average", hw);
	unlink(p);
	n = tele_open(&t, dev);
	tele_read(&t, &s);
	CHECK(n == 2 && !t.has_power && s.ppt_uW == TELE_MISSING && s.temp_edge_mC == 51000,
	      "control: power1_average removed: reported, PPT missing (not 0), edge still read");
	CHECK(tele_start(&t, 20, 0, 64) == 0, "sampling without the PPT file starts");
	sleep_ms(100);
	tele_stop(&t);
	char csv[600];
	snprintf(csv, sizeof csv, "%s/tele.csv", dev);
	CHECK(tele_write_csv(&t, csv) == 0 && file_has(csv, ",51000,5125,4850,NA,65541\n") && !file_has(csv, ",0,"),
	      "CSV: %u rows, the missing PPT written NA, never 0", atomic_load(&t.nrows));
	tele_free(&t);
	put(hw, "power1_average", "63000000\n");

	/* --- control: gpu_metrics with another revision is refused --- */
	put_metrics(1, 5125, 4850, 0);
	n = tele_open(&t, dev);
	tele_read(&t, &s);
	CHECK(n == 2 && !t.has_metrics && s.temp_gfx_cC == TELE_MISSING && s.throttle == TELE_MISSING,
	      "control: gpu_metrics content revision 1 refused, its fields missing");
	put_metrics(2, 5125, 4850, 0);

	/* --- the cutoff --- */
	tele_open(&t, dev);
	uint64_t t0 = tele_now_ns();
	CHECK(tele_start(&t, 100, 45, 64) == 0, "start at 10 Hz with a 45 C cutoff (edge at 51 C)");
	while (!tele_tripped(&t) && tele_now_ns() - t0 < 1000000000ull)
		sleep_ms(5);
	uint64_t dt = tele_tripped(&t) ? atomic_load(&t.trip_ns) - t0 : 0;
	CHECK(tele_tripped(&t) && dt <= 200000000ull, "control: limit below the temperature trips after %.1f ms (<= 200)",
	      dt / 1e6);
	tele_free(&t);

	tele_open(&t, dev);
	tele_start(&t, 100, TELE_CUTOFF_C, 64);
	sleep_ms(500);
	CHECK(!tele_tripped(&t), "85 C cutoff, edge at 51 C: no trip in 0.5 s (%u samples)", atomic_load(&t.nrows));
	t0 = tele_now_ns();     /* before the write: the sampler may trip between the write and a later t0 */
	put(hw, "temp1_input", "85000\n");
	while (!tele_tripped(&t) && tele_now_ns() - t0 < 1000000000ull)
		sleep_ms(5);
	dt = tele_tripped(&t) ? atomic_load(&t.trip_ns) - t0 : 0;
	CHECK(tele_tripped(&t) && dt <= 200000000ull, "the edge raised to 85.000 C during the run trips after %.1f ms",
	      dt / 1e6);
	int64_t mx = tele_max_edge_mC(&t);
	CHECK(mx == 85000, "edge max over the samples %lld m°C", (long long)mx);
	tele_free(&t);
	put(hw, "temp1_input", "51000\n");

	snprintf(p, sizeof p, "%s/temp1_input", hw);
	unlink(p);
	tele_open(&t, dev);
	CHECK(tele_start(&t, 100, TELE_CUTOFF_C, 64) == -1, "a cutoff without the edge sensor is refused");
	tele_free(&t);
	put(hw, "temp1_input", "51000\n");

	/* --- percentiles and the CSV --- */
	uint64_t v[101];
	for (unsigned i = 0; i < 101; i++)
		v[i] = 101 - i;                 /* 101..1, unsorted */
	struct frame_stat st = frame_stat_of(v, 101);
	CHECK(st.p50 == 51 && st.p99 == 100 && st.max == 101, "1..101: p50 %llu (51), p99 %llu (100), max %llu (101)",
	      (unsigned long long)st.p50, (unsigned long long)st.p99, (unsigned long long)st.max);
	for (unsigned i = 0; i < 101; i++)
		v[i] = i == 37 ? 50000 : 1000;
	st = frame_stat_of(v, 101);
	CHECK(st.p99 == 1000 && st.max == 50000, "control: one outlier in 101: p99 %llu (1000), max %llu (50000)",
	      (unsigned long long)st.p99, (unsigned long long)st.max);
	for (unsigned i = 0; i < 101; i++)
		v[i] = i == 37 || i == 80 ? 50000 : 1000;
	st = frame_stat_of(v, 101);
	CHECK(st.p99 == 50000, "two outliers in 101: p99 %llu (50000: index round(0.99 x 100) = 99)",
	      (unsigned long long)st.p99);

	struct frame_row r[4] = {
		{ 0, 1000000, 1100000, 5000000, 5400000, 16000000 },
		{ 1, 17000000, 17300000, 21000000, 21500000, 32700000 },
		{ 2, 33000000, 33200000, 37000000, 37450000, 49300000 },
		{ 3, 50000000, 50150000, 54000000, 54420000, 66000000 },
	};
	struct frame_summary fs;
	frame_summarize(r, 4, &fs);
	/* flip deltas 16.7 / 16.6 / 16.7 ms -> sorted 16.6, 16.7, 16.7: p50 index 1 = 16.7, max 16.7;
	 * gpu 400 / 500 / 450 / 420 us -> 400 420 450 500: p50 index round(1.5) = 2 = 450;
	 * cpu 100 / 300 / 200 / 150 us -> 100 150 200 300: p50 = 200, p99 index round(2.97) = 3 = 300 */
	CHECK(fs.flips && fs.frame.p50 == 16700000 && fs.frame.max == 16700000 && fs.frame.n == 3,
	      "frame time flip to flip: p50 %.1f max %.1f us (16700.0)", fs.frame.p50 / 1e3, fs.frame.max / 1e3);
	CHECK(fs.gpu.p50 == 450000 && fs.gpu.max == 500000, "gpu time: p50 %.1f max %.1f us (450.0 / 500.0)",
	      fs.gpu.p50 / 1e3, fs.gpu.max / 1e3);
	CHECK(fs.cpu.p50 == 200000 && fs.cpu.p99 == 300000, "cpu time: p50 %.1f p99 %.1f us (200.0 / 300.0)",
	      fs.cpu.p50 / 1e3, fs.cpu.p99 / 1e3);
	r[2].flip_ns = 0;
	frame_summarize(r, 4, &fs);
	CHECK(!fs.flips && fs.frame.p50 == 16000000 && fs.frame.max == 17000000,
	      "a frame without a flip: frame time from cpu begin (p50 %.1f max %.1f us)", fs.frame.p50 / 1e3,
	      fs.frame.max / 1e3);
	snprintf(csv, sizeof csv, "%s/frames.csv", dev);
	CHECK(frame_csv_write(csv, r, 4) == 0 &&
	      file_has(csv, "frame,cpu_begin_ns,cpu_submit_ns,gpu_begin_ns,gpu_end_ns,flip_ns\n0,1000000,1100000,") &&
	      file_has(csv, "\n2,33000000,33200000,37000000,37450000,\n3,"),
	      "frames CSV: header, rows, an empty flip_ns when there was no flip");
	frame_print_summary("tele_test", &fs, "fake", 51000);

	char cmd[300];
	snprintf(cmd, sizeof cmd, "rm -rf '%s'", dev);
	if (system(cmd))
		printf("[warn] could not remove %s\n", dev);
	printf("[end] %d failure(s), exit code %d\n", fails, fails ? 1 : 0);
	return fails ? 1 : 0;
}
