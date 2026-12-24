// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track, S6: reads of the firmware's gfxclk answer through the reading
 * patch's debugfs files (research/bc250-power-telemetry-reading.md sections 2, 3, 4 and 9;
 * the sampler mode: research/bc250-power-telemetry-reading/amendment-3.md).
 *
 *   smuclk_test --file freq|query --once [--out FILE] [--debugfs-root DIR]
 *   smuclk_test --file freq|query --idle --out FILE [--burst N] [--spaced N] [--gap-ms G]
 *               [--debugfs-root DIR]
 *   add --debugfs-root DIR --no-device to either for the offline fakes only
 *   smuclk_test --sampler (--file freq|query [--gap-us G] | --no-reads) --blob FILE --from A
 *               (--to B | --no-write [--stall-at S --stall-loops E]) [--groups G] [--samples N]
 *               [--loops L] [--after-ms F] [--settle-ms T] [--reps R] --out PREFIX
 *               [--od-file PATH] [--debugfs-root DIR]
 *   smuclk_test --sampler --blob FILE --no-dispatch [--groups G] [--samples N] [--reps R]  (control)
 *   smuclk_test --sampler --blob FILE (--check-only | --expect-refusal)   (no device, CPU only)
 *   smuclk_test --load P (--file freq|query | --no-reads) --blob FILE [--reps R] --out PREFIX
 *               [--od-file PATH] [--debugfs-root DIR]
 *   smuclk_test --load P --blob FILE (--check-only | --expect-refusal)   (no device, CPU only)
 *
 * Built: --once (run 0), --idle (run 1), section 3; --sampler (sections 4 and 9, amendment 3);
 * --load (part 7, section 9 and amendment 7 G8). One file per invocation (section 9, "the one
 * file it reads"): the plan runs freq, then query.
 *
 * The files: os/br2-external/patches/linux/0002-drm-amd-pm-cyan_skillfish-debugfs-gfxclk-messages.patch
 * creates, read only (0444), in the DRM device's debugfs directory (drm primary minor's
 * debugfs_root, the PCI-named /sys/kernel/debug/dri/<PCI name>/; dri/0 and dri/128 are symlinks
 * to it, dri/client-N/ are per-client directories: drm_debugfs.c lines 356-377, 401-407,
 * 433-443):
 *   amdgpu_smu_gfxclk_freq    sends GetGfxclkFrequency (0x37) and prints "GetGfxFrequency 0x%08x ret %d\n"
 *   amdgpu_smu_gfxclk_query   sends QueryGfxclk (0x0F) and prints "QueryGfxclk 0x%08x ret %d\n"
 * (the patch's cyan_skillfish_msg_show(): seq_printf(m, "%s 0x%08x ret %d\n", name, value, ret),
 * argument 0). What the firmware answers is not documented: this program prints the raw word and
 * judges nothing about it.
 *
 * The file check (section 2): every match of <root>/dri/STAR/amdgpu_smu_gfxclk_<name> (glob; root
 * /sys/kernel/debug, or --debugfs-root DIR for the offline fakes) is resolved with realpath(); the
 * program refuses to run (exit 4) unless exactly one distinct real path remains.
 *
 * One read = one send: the files use single_open(), whose show function runs on the first read at
 * position 0, and again on a read or lseek back to 0 on the same fd (include/linux/seq_file.h
 * lines 207-219; fs/seq_file.c lines 557-560, 171-298). So the file is opened O_RDONLY once, read
 * in a loop until read() returns 0 (never seeking back), and closed. The file check and the read
 * (find_file(), read_one(), the strict parse) are in smuclk_common.h, shared with pm_sample.c's
 * --mid-read; here read_one() stamps with tsc().
 *
 * --once: the render node opened as clksw_test.c does (ariel_device_open, for the TSC only; no
 * GPU work); ta = AMDGPU_INFO_TIMESTAMP (tsc(), clksw_common.h: GOLDEN_TSC, 100 MHz by
 * gfx_v10_0.c's comment), open / read to the end / close, tb. Printed: the raw line, the parsed
 * value and ret, ta, tb and tb - ta in us (ticks / 100).
 *
 * --idle (run 1, section 3: the cost of a read with the GPU idle; no dispatch): the device opened
 * as --once, then --burst N reads back to back (default 256, 1..4096), then --spaced N reads
 * (default 64, 0..4096), each after a sleep of --gap-ms G (default 20, 1..1000) from the end of
 * the previous read (its tb) to the start of the next (its ta); the first spaced read too waits G
 * after the burst's last. Each read is --once's (same function). Printed: a summary only, the
 * count and tb - ta min / median / max in us for the burst and the spaced part separately (the
 * median of an even count is the mean of the two middle values), the first value and how many
 * distinct values. Values out of range, --out missing, or a count option without --idle: exit 1.
 *
 * --sampler (amendment 3 B1-B4): each repetition runs S4's steps 1-8 as clksw_test.c's top comment
 * states them, with S4's constants and parts (clksw_sampler.h: the marker, the brackets, the
 * polls, the checks), S4's options, defaults, ranges and refusals (a clock outside 1000-2000 or
 * not a plain integer, any voltage option, any positional argument), and the reads of the one
 * file inside steps 5-6, one S4 poll after every read; outside the read windows the polls are
 * S4's, one every 1 ms.
 *   --no-write (steady): one window from right after the submit until the fence (end 3) or 8192
 *     reads (end 2); then S4's 1 ms polls until the fence.
 *   --to B (switch): window 1 from right after the submit until the time is past t_sub + F (end
 *     1), 4096 reads (end 2; S4's 1 ms polls then run until t_sub + F) or the fence (end 3: S4's
 *     "the sampler ended before t_sub + F", no write, the records wrong). The write "c" is S4's
 *     code at S4's place (the first poll with t_p1 >= t_sub + F; t0, t1); window 2 starts right
 *     after t1 and ends past t1 + 100 ms (end 1), at 4096 reads (end 2) or at the fence (end 3).
 *     Then S4's 1 ms polls until the fence. (A poll with t_p1 exactly t_sub + F is not "past",
 *     but S4's write is due at it: window 1 is then closed with end 1 before the write.)
 *   One window step: [the fence check, after the repetition's first poll] the read, one S4 poll,
 *     [--gap-us G: the CPU spins G us (S4's pause loop on CLOCK_MONOTONIC) from the end of that
 *     poll, then a fresh tsc()], the time check (that tsc(), or with no gap the poll's t_p1,
 *     against the window's end in TSC ticks, 100 MHz; "past" is strictly greater), S4's write
 *     check. --gap-us 0..10000 (default 0), --sampler only.
 *   The stop rule (B2): after the first failed read (the stamp, the open, the read, malformed
 *     content, ret != 0) no further read and no clock write take place (and no OD_VDDC read back);
 *     S4's 1 ms polls continue until the fence, the 8 brackets after it run, the repetition's
 *     file is written with the records so far (the window marked end 4), and the program ends
 *     with the read's exit code (1, 6 or 7) without further repetitions.
 *   --no-reads: the same repetition with no read (file 2, n_reads 0, window word bit 16).
 *   --no-dispatch, --check-only, --expect-refusal: S4's controls, unchanged (no write, no read, no
 *     file; or the blob's interface only, no device).
 *   With reads on, the file check runs before the device is opened. --no-device is refused with
 *   --sampler (the sampler needs the GPU). Printed per repetition: S4's [rep k] line, then the
 *   reads (per window), the window ends and tb - ta min / median / max in us.
 *
 * --load P (amendment 7 G8; P the clock, a plain integer in 1000-2000; --reps 1..100, default 5;
 * the blob S3b's alu_aco_clock.asb, alu.comp -DARIEL_CLOCK, its interface checked on the CPU as
 * pm_sample --load's before anything is opened). Each repetition k:
 *   1. S4's writer sets P: "vc 0 P 1000", then "c" (od_write_pair(), od_write(), clksw_common.h;
 *      the clock file as --sampler's, or --od-file), then 500 ms settle (S4's sampler at its start);
 *   2. 8 brackets: amendment 2 B3's (pm_sample.c bracket(): one IB, CP DMA marks the workgroup's
 *      destination and a 64 KiB guard, zeroes its own 64-byte record and marks a 64 KiB guard after
 *      it; the kernel, 1 workgroup, iters 1; CS_PARTIAL_FLUSH), stamped as S4's: t_a = tsc() just
 *      before the submit, the fence waited for, t_b = tsc(); stored as S4's struct bracket
 *      { t_a, r_e, m_e, t_b } (clksw_sampler.h) with r_e = the record's r0, m_e its m0;
 *   3. the load dispatch (pm_sample.c load_dispatch()): one IB, its destination (4096 x 64 threads)
 *      and a 64 KiB guard marked, the 4096 records zeroed and a 64 KiB guard after them marked; a
 *      RELEASE_MEM timestamp c0 after an L2 write-back; the kernel, 4096 workgroups, iters 65536,
 *      seed 0x1234 + k, a = 0.7182818; CS_PARTIAL_FLUSH; the timestamp c1; t_sub = tsc() right
 *      after the submit;
 *   4. the reads (--file): read_one() back to back, one window: after each read the cap (8192
 *      reads, end 2), then the fence (ariel_ring_frame_done(), end 3); --no-reads: none;
 *   5. the fence waited for (5 s; else exit 2, no file), t_f = tsc();
 *   6. the guards (a changed dword: exit 5, no file); 8 brackets after;
 *   7. the checks: each of the 4096 records as alu_test --clock's (magic 0xC1C70A1C, its workgroup,
 *      iters echoed, the pads zero, m1 > m0, r1 > r0), c0 and c1 written and c0 < c1, each
 *      bracket's record (workgroup 0, iters 1, r0 and m0 not zero); a failure marks the records
 *      wrong (the file still written, exit 3 at the end);
 *   8. the file PREFIX-r<k>.bin, SMC1 mode 4 (smc1_compose_load(), smc1_compose.h).
 *   The stop rule (amendment 3 B2): after the first failed read no further read; the dispatch is
 *   waited for, the brackets after it run, the file written (end 4), and the program ends with the
 *   read's code (1, 6 or 7) without further repetitions. Not built: an OD_VDDC read-back (G8 lists
 *   none, and mode 4 has no field for it).
 *
 * Stop rule (--once, --idle): the first read that fails (the stamp, the open or the read,
 * malformed content, ret != 0) is the last: no further read is sent (a refused message can leave
 * the SMU marked hung, smu_cmn.c), and the program exits with that read's code. The records so far
 * are still written. --out FILE is opened before the first read and written with one fwrite at the
 * end; any failure to write it: exit 1.
 *
 * The raw file (--out; --sampler: PREFIX-r<k>.bin per repetition, k from 0, as S4's),
 * little-endian, read on the PC with Python struct:
 *   header, 32 bytes: u32 magic 0x31434D53 (the bytes "SMC1"), u32 version 1, u32 mode (1 once,
 *     2 idle, 3 sampler, 4 load), u32 file (0 freq, 1 query, 2 none: --no-reads), u32 n_reads
 *     (the records that follow), u32 csw_bytes (the length of the S4 CSW1 part, mode 4 the load
 *     part, between the header and the records; 0 for modes 1 and 2), then modes 1 / 2: u32 burst (0 for --once), u32 gap_ms (0 for
 *     --once); mode 3: u32 gap_us, u32 the window word (bits 0-7 window 1's end, bits 8-15 window
 *     2's, 0 for no window 2 or not run; bit 16 --no-reads; the other bits 0; ends: 0 not run,
 *     1 past its end time, 2 the read cap, 3 the fence, 4 a read failed);
 *   then csw_bytes bytes: mode 3, byte for byte the file clksw_test writes for the same repetition
 *     (its 80-byte header, the 4 stamps, the 16 brackets, the polls, the waves);
 *   then n_reads records, 32 bytes each: u64 ta, u64 tb, u32 file, u32 v, i32 ret, u32 pad (0),
 *     in read order (mode 3: window 1's when tb <= the CSW1 part's t0, else window 2's; steady:
 *     all window 1's). ta / tb are the TSC around the read (open .. close). A malformed read is
 *     recorded with v 0 and ret INT32_MIN, as the last record; a read whose stamp, open or read
 *     failed is not recorded (it has no content). Mode 3's file is composed by
 *     smc1_compose_sampler() (smc1_compose.h; its round trip: smc1_selftest.c).
 *   mode 4 (--load): the header as mode 3's with word 6 = P (MHz) and word 7 the window word
 *     (bits 0-7 the one window's end, bit 16 --no-reads); then the load part (magic "ALD1",
 *     groups, iters, brackets, t_sub, t_f, c0, c1; the 16 brackets; the 4096 records as the GPU
 *     wrote them); then the reads as mode 3's. Layout: smc1_compose.h.
 *
 * The parse is strict: the whole content must be exactly one line in the format of the file read,
 * "<name> 0x<8 lowercase hex digits> ret <decimal int>\n", with <name> GetGfxFrequency for freq
 * and QueryGfxclk for query (the other file's format is malformed); nothing before or after it.
 *
 * --no-device: for the offline fakes only (make check). The device is not opened, ta and tb are
 * printed as 0. Accepted only together with --debugfs-root, and not with --sampler or --load.
 *
 * Exit codes (--load: as --sampler's): 0 ok; 1 setup / usage (a refused argument or mode, the
 * device, a stamp, the open or the read of the file failed, --out could not be written; --sampler: S4's setup, interface,
 * clock-write and read-back failures); 2 --sampler: a fence timeout (S4's: no file for that
 * repetition); 3 --sampler: records missing or wrong (S4's: the file is still written; or the
 * no-dispatch control missed it, or --expect-refusal saw the blob accepted); 4 the file check
 * refused (no match, or more than one real path); 5 --sampler: a guard changed (S4's: no file);
 * 6 the content is malformed; 7 the line parsed but ret is not 0.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <glob.h>
#include <inttypes.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include "ariel/device.h"

#include "alu_ref.h"            /* struct alu_args, ALU_WG (--load) */
#include "clksw_common.h"
#include "clksw_sampler.h"
#include "smuclk_common.h"
#include "smc1_compose.h"

#define MODE_ONCE     1u
#define MODE_IDLE     2u
#define COUNT_MAX     4096u
#define BURST_DEF     256u
#define SPACED_DEF    64u
#define GAP_MS_DEF    20u
#define GAP_MS_MAX    1000u
/* --sampler (amendment 3 B1, B3) */
#define CAP_STEADY    8192u         /* one window's reads, --no-write */
#define CAP_SWITCH    4096u         /* each window's reads, --to B */
#define W2_MS         100u          /* window 2 ends past t1 + 100 ms */
#define GAP_US_MAX    10000u

/* read_one()'s stamps (smuclk_common.h): the GPU's TSC, tsc() of clksw_common.h. */
static int stamp_tsc(void *ctx, uint64_t *t)
{
	return tsc(ctx, t);
}

static struct rec recs[2 * COUNT_MAX];
_Static_assert(CAP_STEADY <= 2 * COUNT_MAX && 2 * CAP_SWITCH <= 2 * COUNT_MAX, "the sampler's reads fit recs[]");

/* The SMC1 file: header, no CSW1 part, n records; one fwrite, then fclose. 0 ok, 1 failed (reported). */
static int write_smc1(FILE *f, const char *name, uint32_t mode, uint32_t file, uint32_t n,
		      uint32_t burst, uint32_t gap_ms)
{
	static unsigned char out[SMC1_HDR + 2 * COUNT_MAX * SMC1_REC];
	memset(out, 0, sizeof out);
	put_u32(out + 0, SMC1_MAGIC);
	put_u32(out + 4, SMC1_VERSION);
	put_u32(out + 8, mode);
	put_u32(out + 12, file);
	put_u32(out + 16, n);
	put_u32(out + 20, 0);   /* csw_bytes */
	put_u32(out + 24, burst);
	put_u32(out + 28, gap_ms);
	for (uint32_t i = 0; i < n; i++) {
		unsigned char *p = out + SMC1_HDR + (size_t)i * SMC1_REC;
		put_u64(p + 0, recs[i].ta);
		put_u64(p + 8, recs[i].tb);
		put_u32(p + 16, file);
		put_u32(p + 20, recs[i].v);
		put_u32(p + 24, (uint32_t)recs[i].ret);
		put_u32(p + 28, 0);
	}
	size_t len = SMC1_HDR + (size_t)n * SMC1_REC;
	bool bad = fwrite(out, 1, len, f) != len;
	if (fclose(f))
		bad = true;
	if (bad) {
		fprintf(stderr, "[error] writing %s failed\n", name);
		return 1;
	}
	printf("[out] %s: %u records, %zu bytes\n", name, n, len);
	return 0;
}

static int cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}

/* tb - ta of recs[from .. from + n): count, min / median / max in us. */
static void print_part(const char *what, uint32_t from, uint32_t n, const char *extra)
{
	static uint64_t dt[COUNT_MAX];
	if (!n) {
		printf("[idle] %s: 0 reads%s\n", what, extra);
		return;
	}
	for (uint32_t i = 0; i < n; i++)
		dt[i] = recs[from + i].tb - recs[from + i].ta;
	qsort(dt, n, sizeof dt[0], cmp_u64);
	double med = n % 2 ? (double)dt[n / 2] : ((double)dt[n / 2 - 1] + (double)dt[n / 2]) / 2.0;
	printf("[idle] %s: %u reads%s, tb - ta min %.2f median %.2f max %.2f us\n", what, n, extra,
	       dt[0] / 100.0, med / 100.0, dt[n - 1] / 100.0);
}

static void usage(const char *p)
{
	printf("usage: %s --file freq|query --once [--out FILE] [--debugfs-root DIR]\n"
	       "       %s --file freq|query --idle --out FILE [--burst N] [--spaced N] [--gap-ms G] [--debugfs-root DIR]\n"
	       "       add --debugfs-root DIR --no-device for the offline fakes only\n"
	       "       %s --sampler (--file freq|query [--gap-us G] | --no-reads) --blob FILE --from MHZ\n"
	       "          (--to MHZ | --no-write [--stall-at S --stall-loops E]) [--groups G] [--samples N] [--loops L]\n"
	       "          [--after-ms F] [--settle-ms T] [--reps R] --out PREFIX [--od-file PATH] [--debugfs-root DIR]\n"
	       "       %s --sampler --blob FILE --no-dispatch [--groups G] [--samples N] [--reps R]\n"
	       "       %s --sampler --blob FILE (--check-only | --expect-refusal)\n"
	       "       %s --load MHZ (--file freq|query | --no-reads) --blob FILE [--reps R] --out PREFIX [--od-file PATH]\n"
	       "          [--debugfs-root DIR]\n"
	       "       %s --load MHZ --blob FILE (--check-only | --expect-refusal)\n"
	       "--burst 1..%u (default %u), --spaced 0..%u (default %u), --gap-ms 1..%u (default %u), --gap-us 0..%u (default 0)\n"
	       "--load's --reps 1..%u (default 5)\n"
	       "MHZ: an integer in %u-%u; the voltage is always %u mV (no option sets it)\n", p, p, p, p, p, p, p,
	       COUNT_MAX, BURST_DEF, COUNT_MAX, SPACED_DEF, GAP_MS_MAX, GAP_MS_DEF, GAP_US_MAX, MAX_REPS, MHZ_MIN, MHZ_MAX,
	       VOLT_MV);
}

#define REFUSE(...) do { fprintf(stderr, "[error] refused: " __VA_ARGS__); fputc('\n', stderr); \
			 printf("[end] exit code 1\n"); return 1; } while (0)

/* --sampler's arguments, all checked by main() */
struct samp {
	const char *blob_path, *prefix, *od_file, *root;
	const struct file_kind *k;      /* NULL: --no-reads (or a control) */
	uint32_t file_id;
	unsigned from, to;
	uint32_t groups, n, loops, after_ms, settle_ms, reps, stall_at, stall_loops, gap_us;
	bool no_write, stall, no_dispatch, check_only, expect_refusal;
};

/* One S4 poll (clksw_test.c's loop body): t_p0, wave 0's newest written sample k (scanned forward
 * from the last poll's k while the next slot no longer holds the marker in all four dwords), t_p1;
 * recorded while fewer than MAX_POLLS. 0 ok, -1 a stamp failed (reported). */
static int s4_poll(struct ariel_device *d, const volatile uint32_t *w0, uint32_t n, int64_t *kk,
		   struct poll *polls, unsigned *npolls, unsigned *seen, struct poll *out)
{
	struct poll p;
	if (tsc(d, &p.t_p0))
		return -1;
	while (*kk + 1 < (int64_t)n) {
		const volatile uint32_t *x = w0 + 4 * (size_t)(*kk + 1);
		if (x[0] == SW_MARK && x[1] == SW_MARK && x[2] == SW_MARK && x[3] == SW_MARK)
			break;
		(*kk)++;
	}
	p.k = *kk;
	if (tsc(d, &p.t_p1))
		return -1;
	if (*npolls < MAX_POLLS)
		polls[(*npolls)++] = p;
	*seen += p.k >= 0;
	*out = p;
	return 0;
}

/* S4's write "c" (clksw_test.c step 5): t0, write, t1 on a fresh O_WRONLY fd. 0 ok, -1 failed
 * (reported; the ring drained after a failed open or write, as S4's). */
static int s4_write_c(struct ariel_device *d, struct ariel_ring *ring, const char *od_path, uint64_t *t0, uint64_t *t1)
{
	int fd = open(od_path, O_WRONLY | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "[error] open %s: %s; nothing written\n", od_path, strerror(errno));
		ariel_ring_drain(ring, TIMEOUT_NS);
		return -1;
	}
	if (tsc(d, t0)) {
		close(fd);
		return -1;
	}
	ssize_t wr = write(fd, "c\n", 2);
	int e = errno;
	if (tsc(d, t1)) {
		close(fd);
		return -1;
	}
	close(fd);
	if (wr != 2) {
		fprintf(stderr, "[error] write 'c' to %s failed (%s); nothing else written\n", od_path,
			wr < 0 ? strerror(e) : "short write");
		ariel_ring_drain(ring, TIMEOUT_NS);
		return -1;
	}
	return 0;
}

/* tb - ta of r[0..n): min / median / max in TSC ticks (the median of an even count: the mean of
 * the two middle values). */
static void spans(const struct rec *r, uint32_t n, double *mn, double *md, double *mx)
{
	static uint64_t dt[2 * COUNT_MAX];
	*mn = *md = *mx = 0;
	if (!n)
		return;
	for (uint32_t i = 0; i < n; i++)
		dt[i] = r[i].tb - r[i].ta;
	qsort(dt, n, sizeof dt[0], cmp_u64);
	*mn = (double)dt[0];
	*mx = (double)dt[n - 1];
	*md = n % 2 ? (double)dt[n / 2] : ((double)dt[n / 2 - 1] + (double)dt[n / 2]) / 2.0;
}

static int run_sampler(const struct samp *s)
{
	/* --- the blob: parsed and checked before the device is opened (S4's) --- */
	static uint32_t blob[16384];
	FILE *bf = fopen(s->blob_path, "rb");
	if (!bf) {
		perror(s->blob_path);
		return 1;
	}
	size_t bsz = fread(blob, 1, sizeof blob, bf);
	fclose(bf);
	struct ariel_shader_blob pb;
	char err[256] = "";
	if (ariel_shader_blob_parse(blob, bsz, &pb, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused: %s\n", s->blob_path, err);
		return 1;
	}
	bool iface = interface_ok(&pb, err, sizeof err);
	if (s->expect_refusal) {
		if (iface) {
			fprintf(stderr, "[ERROR] control: the interface check accepted %s\n", s->blob_path);
			return 3;
		}
		printf("[ok] control: interface check refused %s (%s); nothing dispatched\n", s->blob_path, err);
		return 0;
	}
	if (!iface) {
		fprintf(stderr, "[error] %s is not clksw.s's interface: %s; NOT dispatching\n", s->blob_path, err);
		return 1;
	}
	if (s->check_only) {
		printf("[ok] %s: clksw.s's interface ('%s', 24-byte block in s0..s5, 64x1x1, CU mode)\n",
		       s->blob_path, pb.name);
		return 0;
	}

	/* --- the debugfs file check, before the device is opened (reads on) --- */
	const bool reads = s->k && !s->no_dispatch;
	char rpath[PATH_MAX] = "";
	if (reads) {
		int fr = find_file(s->root, s->k->base, rpath, sizeof rpath);
		if (fr) {
			printf("[end] exit code %d\n", fr);
			return fr;
		}
	}

	int rc = 1, read_rc = 0;
	bool bad_any = false, stopped = false;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	const uint32_t groups = s->groups, n = s->n;
	const uint64_t wave_bytes = SW_HDR_BYTES + (uint64_t)SW_SAMPLE_BYTES * n;
	const uint64_t bytes = wave_bytes * groups;
	const uint64_t f_ticks = (uint64_t)s->after_ms * TSC_TICKS_PER_MS;
	const uint64_t w2_ticks = (uint64_t)W2_MS * TSC_TICKS_PER_MS;
	const uint32_t cap = s->no_write ? CAP_STEADY : CAP_SWITCH;
	uint32_t *copy = malloc(bytes);
	struct poll *polls = calloc(MAX_POLLS, sizeof *polls);
	char od_path[96] = "";
	if (!copy || !polls || ariel_device_open(&d, NULL, true)) {
		printf("[end] exit code 1\n");
		return 1;
	}
	ariel_device_print(&d);
	const struct stamp_src st = { stamp_tsc, &d, "TSC", 100.0 };
	if (!s->no_dispatch) {
		if (s->od_file) {
			snprintf(od_path, sizeof od_path, "%s", s->od_file);
		} else {
			struct stat sb;
			if (fstat(d.fd, &sb) || !S_ISCHR(sb.st_mode)) {
				fprintf(stderr, "[error] fstat of %s: not a character device\n", d.node);
				goto out;
			}
			snprintf(od_path, sizeof od_path, "/sys/dev/char/%u:%u/device/pp_od_clk_voltage",
				 major(sb.st_rdev), minor(sb.st_rdev));
		}
		printf("[cfg] clock file %s\n", od_path);
	}
	printf("[cfg] %s: %u workgroups x 1 wave, N %u, L %u, %s, A %u B %u MHz at %u mV, F %u ms, settle %u ms, "
	       "%u repetitions%s%s\n", s->blob_path, groups, n, s->loops,
	       s->stall ? "stall control" : "no stall", s->from, s->to, VOLT_MV, s->after_ms, s->settle_ms, s->reps,
	       s->no_write ? "  NO WRITE (control)" : "", s->no_dispatch ? "  NO DISPATCH (control)" : "");
	if (s->stall)
		printf("[cfg] stall: the loop after sample %u runs %u + %u iterations\n", s->stall_at, s->loops, s->stall_loops);
	if (reads)
		printf("[cfg] reads: --file %s, %s, one S4 poll after each, gap %u us; %s\n", s->k->opt, rpath, s->gap_us,
		       s->no_write ? "steady: one window to the fence, at most 8192 reads" :
				     "switch: window 1 to t_sub + F, window 2 from t1 to t1 + 100 ms, at most 4096 reads each");
	else if (!s->no_dispatch)
		printf("[cfg] reads: none (--no-reads: the control, S4's sampler and write alone)\n");

	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, bytes + GUARD_BYTES + (4 << 20), true))
		goto out;
	struct ariel_cs cs;
	if (ariel_cs_load_blob(&cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused by the loader: %s\n", s->blob_path, err);
		goto out;
	}
	struct ariel_alloc out_mem;
	struct ctx cx = { .d = &d, .ring = &ring, .cs = &cs, .no_dispatch = s->no_dispatch };
	if (!ariel_heap_alloc(&readback, bytes + GUARD_BYTES, 1 << 16, &out_mem) ||
	    !ariel_heap_alloc(&readback, SW_HDR_BYTES + SW_SAMPLE_BYTES + GUARD_BYTES, 256, &cx.br))
		goto out;
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;

	uint64_t nd_written = 0, nd_all = 0, nd_seen = 0, nd_nopoll = 0;
	unsigned k;
	for (k = 0; k < s->reps && !stopped; k++) {
		uint32_t vddc1 = 0, vddc2 = 0;
		uint64_t t_sub = 0, t0 = 0, t1 = 0, t_fence = 0;
		struct bracket br[2 * BRACKETS_SIDE];
		bool rep_bad = false;
		unsigned npolls = 0, seen = 0;
		uint32_t nrec = 0;

		/* 1. the start point A */
		if (!s->no_dispatch) {
			if (od_write_pair(od_path, s->from) || od_write(od_path, "c\n"))
				goto out;
			sleep_ms(s->settle_ms);
			if (od_read_vddc(od_path, &vddc1))
				goto out;
		}
		/* 2. the epoch brackets before */
		for (unsigned i = 0; i < BRACKETS_SIDE; i++) {
			bool ok, sn;
			int r = bracket(&cx, &br[i], &ok, &sn);
			if (r) {
				rc = r > 0 ? r : 1;
				goto out;
			}
			rep_bad |= !ok;
			nd_written += sn;
			nd_all++;
		}
		/* 3. B stored */
		if (!s->no_dispatch && od_write_pair(od_path, s->to))
			goto out;
		/* 4. the sampler */
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		/* The marker, written by the CPU before the submit (clksw_test.c's step 4, its reasons
		 * there; the no-dispatch control writes the complement first). */
		{
			volatile uint32_t *a = (volatile uint32_t *)out_mem.cpu;
			const size_t dw = (bytes + GUARD_BYTES) / 4;
			if (s->no_dispatch)
				for (size_t i = 0; i < dw; i++)
					a[i] = ~SW_MARK;
			for (size_t i = 0; i < dw; i++)
				a[i] = SW_MARK;
			__atomic_thread_fence(__ATOMIC_SEQ_CST);
			__builtin_ia32_sfence();
		}
		if (!s->no_dispatch) {
			struct sw_args a = { .out = out_mem.va, .n = n, .loops = s->loops, .stall_at = s->stall_at,
					     .stall_loops = s->stall_loops };
			if (!ariel_frame_dispatch(&fr, &cs, &a, sizeof a, groups, 1, 1))
				goto out;
		}
		ariel_cmd_cs_partial_flush(&fr.cb);
		if (tsc(&d, &t_sub) || ariel_ring_submit(&ring, &fr))
			goto out;
		/* 5, 6. polls, the reads in their windows (amendment 3 B1), the write at t_sub + F, polls
		 * until the fence. The fence is not checked before the first poll (S4's fix of 2026-11-27), nor
		 * before window 1's first read, which comes right after the submit. */
		const volatile uint32_t *w0 = (const volatile uint32_t *)((const uint8_t *)out_mem.cpu + SW_HDR_BYTES);
		const uint64_t start = ariel_now_ns();
		int64_t kk = -1;
		bool wrote = false, write_due = !s->no_dispatch && !s->no_write;
		unsigned win = reads ? 1 : 0;                   /* the window running: 0 none */
		uint32_t end[3] = { 0, 0, 0 }, nwin[3] = { 0, 0, 0 };
		uint64_t until = s->no_write ? 0 : t_sub + f_ticks;   /* its end time in TSC ticks; 0: none (steady) */
		for (;;) {
			uint64_t now = ariel_now_ns();
			if (npolls && ariel_ring_frame_done(&ring, &fr)) {
				if (tsc(&d, &t_fence))
					goto out;
				if (win) {
					end[win] = SMC1_END_FENCE;
					win = 0;
				}
				break;
			}
			if (now - start > TIMEOUT_NS) {
				fprintf(stderr, "[ERROR] repetition %u: the sampler's fence did not signal in %.0f ms (GPU hang?)\n",
					k, TIMEOUT_NS / 1e6);
				rc = 2;
				goto out;
			}
			bool did_read = false;
			if (win) {
				struct rec r;
				int rr = read_one(rpath, s->k, &st, false, &r, NULL, NULL);
				did_read = true;
				if (rr != 1) {
					recs[nrec++] = r;
					nwin[win]++;
				}
				if (rr) {
					/* B2: the first failed read is the last; no clock write after it */
					fprintf(stderr, "[error] repetition %u: read %u (window %u) failed (exit %d): stopped, no "
						"further read and no clock write; polls until the fence\n", k, nrec + (rr == 1), win, rr);
					end[win] = SMC1_END_FAILED;
					win = 0;
					write_due = false;
					stopped = true;
					read_rc = rr;
				} else if (nwin[win] == cap) {
					end[win] = SMC1_END_CAP;
					win = 0;
				}
			}
			struct poll p;
			if (s4_poll(&d, w0, n, &kk, polls, &npolls, &seen, &p))
				goto out;
			if (win && did_read) {
				uint64_t t = p.t_p1;
				if (s->gap_us) {
					uint64_t g0 = ariel_now_ns();
					while (ariel_now_ns() - g0 < (uint64_t)s->gap_us * 1000ull)
						__builtin_ia32_pause();
					if (tsc(&d, &t))
						goto out;
				}
				if (until && t > until) {
					end[win] = SMC1_END_PAST;
					win = 0;
				}
			}
			if (write_due && p.t_p1 >= t_sub + f_ticks) {
				write_due = false;
				if (win == 1) {         /* t_p1 == t_sub + F: not past, but S4's write is due */
					end[1] = SMC1_END_PAST;
					win = 0;
				}
				if (s4_write_c(&d, &ring, od_path, &t0, &t1))
					goto out;
				wrote = true;
				if (reads) {
					win = 2;
					until = t1 + w2_ticks;
				}
			}
			if (win)       /* a window running: its next step at once (window 2: right after t1) */
				continue;
			while (ariel_now_ns() - now < POLL_NS)
				__builtin_ia32_pause();
		}
		if (write_due) {
			fprintf(stderr, "[ERROR] repetition %u: the sampler ended before t_sub + F: no write took place\n", k);
			rep_bad = true;
		}
		if (wrote && !stopped && od_read_vddc(od_path, &vddc2))
			goto out;
		/* the sampler's data, its guard */
		memcpy(copy, out_mem.cpu, bytes);
		const volatile uint32_t *g = (const volatile uint32_t *)((const uint8_t *)out_mem.cpu + bytes);
		for (unsigned i = 0; i < GUARD_BYTES / 4; i++)
			if (g[i] != SW_MARK) {
				fprintf(stderr, "[ERROR] repetition %u: guard dword %u changed: out-of-bounds write\n", k, i);
				rc = 5;
				goto out;
			}
		/* 7. the epoch brackets after */
		for (unsigned i = BRACKETS_SIDE; i < 2 * BRACKETS_SIDE; i++) {
			bool ok, sn;
			int r = bracket(&cx, &br[i], &ok, &sn);
			if (r) {
				rc = r > 0 ? r : 1;
				goto out;
			}
			rep_bad |= !ok;
			nd_written += sn;
			nd_all++;
		}
		/* 8. the checks */
		for (unsigned wv = 0; wv < groups; wv++) {
			uint64_t written = 0;
			uint32_t at;
			const uint32_t *w = copy + wv * (wave_bytes / 4);
			const char *why = check_wave(w, wv, n, s->loops, s->stall_at, s->stall_loops, &written, &at);
			nd_written += written;
			nd_all += 1 + n;
			if (why) {
				rep_bad = true;
				if (!s->no_dispatch)
					fprintf(stderr, "[ERROR] repetition %u wave %u: %s (sample %u)\n", k, wv, why, at);
			}
		}
		if (s->no_dispatch) {
			printf("[rep %u] no dispatch: %u polls, %u saw a sample\n", k, npolls, seen);
			nd_seen += seen;
			nd_nopoll += npolls == 0;
			continue;
		}
		bad_any |= rep_bad;
		/* the raw file: SMC1 mode 3, its CSW1 part S4's file byte for byte (amendment 3 B3) */
		uint32_t hdr[FILE_HDR_DW] = {
			FILE_MAGIC, FILE_VERSION, s->from, s->to, (s->no_write ? FLAG_NO_WRITE : 0) | (s->stall ? FLAG_STALL : 0),
			n, s->loops, groups, s->stall_at, s->stall_loops, s->after_ms, s->settle_ms, 2 * BRACKETS_SIDE, npolls,
			vddc1, vddc2, SW_MARK, 0, 0, 0,
		};
		uint64_t ts[4] = { t_sub, wrote ? t0 : 0, wrote ? t1 : 0, t_fence };
		const struct smc1_piece pc[5] = {
			{ hdr, sizeof hdr }, { ts, sizeof ts }, { br, sizeof br },
			{ polls, (size_t)npolls * sizeof *polls }, { copy, bytes },
		};
		const uint32_t word = smc1_window_word(end[1], end[2], !reads);
		size_t flen = 0;
		unsigned char *fb = smc1_compose_sampler(reads ? s->file_id : SMC1_FILE_NONE, s->gap_us, word, pc, 5,
							 recs, nrec, &flen);
		char path[4096];
		snprintf(path, sizeof path, "%s-r%u.bin", s->prefix, k);
		FILE *f = fb ? fopen(path, "wb") : NULL;
		bool fbad = !f || fwrite(fb, 1, flen, f) != flen;
		if (f && fclose(f))
			fbad = true;
		free(fb);
		if (fbad) {
			perror(path);
			goto out;
		}
		/* printed, not judged */
		const uint32_t *s0 = copy + SW_HDR_DW;
		uint32_t q4 = n / 4;
		double qa = 0, qb = 0;
		if (q4 >= 1 && !rep_bad) {
			qa = (double)(u64_at(s0, 4 * q4) - u64_at(s0, 0)) / (double)(u64_at(s0, 4 * q4 + 2) - u64_at(s0, 2));
			qb = (double)(u64_at(s0, 4 * (n - 1)) - u64_at(s0, 4 * (n - 1 - q4))) /
			     (double)(u64_at(s0, 4 * (n - 1) + 2) - u64_at(s0, 4 * (n - 1 - q4) + 2));
		}
		printf("[rep %u] %s: OD_VDDC %u / %u mV; polls %u (%u saw a sample); write t1 - t0 %.2f us, "
		       "at t_sub + %.2f ms; fence at t_sub + %.2f ms; wave 0 dm/dr first quarter %.4f, last %.4f; "
		       "HW_ID1 0x%08x 0x%08x%s\n", k, path, vddc1, vddc2, npolls, seen,
		       wrote ? (t1 - t0) / 100.0 : 0.0, wrote ? (t0 - t_sub) / 1e5 : 0.0, (t_fence - t_sub) / 1e5, qa, qb,
		       copy[1], groups > 1 ? copy[wave_bytes / 4 + 1] : 0, rep_bad ? "  RECORDS WRONG" : "");
		double mn, md, mx;
		spans(recs, nrec, &mn, &md, &mx);
		printf("[rep %u] reads %u (window 1 %u, window 2 %u), window ends %u / %u (0 not run, 1 time, 2 cap, "
		       "3 fence, 4 failed); tb - ta min %.2f median %.2f max %.2f us; %zu bytes%s\n", k, nrec, nwin[1], nwin[2],
		       end[1], end[2], mn / 100.0, md / 100.0, mx / 100.0, flen, reads ? "" : "  NO READS (control)");
	}

	if (s->no_dispatch) {
		printf("[info] control (no dispatch): %" PRIu64 " of %" PRIu64 " records seen written%s\n", nd_written, nd_all,
		       nd_written ? ": WARNING, the check missed it" : ": the check detects unwritten records");
		printf("[info] control (no dispatch): %" PRIu64 " polls saw a sample%s\n", nd_seen,
		       nd_seen ? ": WARNING, the polls read data this dispatch did not write" :
				 ": the marker was in place before the first poll");
		if (nd_nopoll)
			printf("[info] control (no dispatch): %" PRIu64 " repetitions made no poll: WARNING, the poll check saw nothing\n", nd_nopoll);
		rc = nd_written || nd_seen || nd_nopoll ? 3 : 0;
		goto out;
	}
	if (stopped) {
		fprintf(stderr, "[error] stopped after repetition %u of %u: a read failed (exit %d); no further repetition\n",
			k - 1, s->reps, read_rc);
		rc = read_rc;
		goto out;
	}
	if (!bad_any)
		printf("[ok] all records correct in %u repetitions (brackets, headers, every sample written, m and r "
		       "increasing), guards intact; every read ret 0\n", s->reps);
	rc = bad_any ? 3 : 0;

out:
	free(copy);
	free(polls);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}

/* ---- --load (amendment 7 G8): pm_sample.c --load's kernel and dispatch, S4's brackets' record ---- */

/* pm_sample.c's --load values (alu_test.c's in clock mode); the guard is alu_test's 64 KiB, not the
 * sampler's 4 KiB GUARD_BYTES */
#define LD_GROUPS     SMC1_LOAD_GROUPS  /* 4096: pm_sample.c LOAD_GROUPS */
#define LD_ITERS      SMC1_LOAD_ITERS   /* 65536: pm_sample.c LOAD_ITERS, section 4's "full" row */
#define LD_MARK       0x6A6A6A6Au       /* alu_test.c MARK */
#define LD_GUARD      (64u << 10)       /* alu_test.c GUARD_BYTES */
#define LD_ALU_A      0.7182818f        /* alu_test.c ALU_A */
#define LD_SEED0      0x1234u           /* alu_test.c SEED0 */
#define LD_CLK_MAGIC  0xC1C70A1Cu       /* alu.comp -DARIEL_CLOCK: dword 0 of every record */
#define LD_REC_DW     16u
#define LD_REC_BYTES  SMC1_LOAD_REC
#define LD_RECS_BYTES (LD_GROUPS * LD_REC_BYTES)
#define LD_DST_BYTES  (LD_GROUPS * ALU_WG * 4u)
#define LD_BR_DST     (ALU_WG * 4u)
#define LD_CAP        8192u             /* G8: the one window's reads (end 2) */
#define LD_SETTLE_MS  500u              /* G8: as S4's sampler at its start (clksw_test.c --settle-ms default) */
_Static_assert(LD_CAP <= 2 * COUNT_MAX, "--load's reads fit recs[]");
_Static_assert(sizeof(struct bracket) == SMC1_BRACKET && 2 * BRACKETS_SIDE == SMC1_LOAD_BRACKETS, "G8's brackets");

/* alu.comp -DARIEL_CLOCK's argument block (alu_test.c / pm_sample.c struct alu_clock_args) */
struct alu_clock_args {
	struct alu_args base;
	uint32_t pad;
	uint64_t rec;
} __attribute__((packed));
_Static_assert(sizeof(struct alu_clock_args) == 32, "alu clock argument block");

/* --load's arguments, all checked by main() */
struct ldargs {
	const char *blob_path, *prefix, *od_file, *root;
	const struct file_kind *k;      /* NULL: --no-reads */
	uint32_t file_id, reps;
	unsigned mhz;
	bool check_only, expect_refusal;
};

/* The blob must be the clocked ALU kernel: pm_sample.c interface_ok() (alu_test.c's in clock mode),
 * copied; checked on the parsed blob before the device is opened. */
static bool ld_interface_ok(const struct ariel_shader_blob *pb, char *why, size_t n)
{
	const struct ariel_cs_desc *d = &pb->desc;
	bool kernarg = false;
	for (unsigned i = 0; i < d->abi.num_user; i++)
		kernarg |= d->abi.user[i].kind == ARIEL_CS_USER_KERNARG_PTR;
	bool sgpr_args = false;
	if (!kernarg && d->abi.num_user) {
		/* the 8 dwords of the block, in order, in s0..s7 */
		struct alu_clock_args a = { .base = { .dst = 0x0000123456789ac0ull, .iters = 77, .seed = 0x5EED, .a = LD_ALU_A },
					    .pad = 0xA5A5A5A5u, .rec = 0x0000fedcba987640ull };
		uint32_t u[ARIEL_CS_MAX_USER_SGPRS], want[8];
		memcpy(want, &a, sizeof want);
		sgpr_args = ariel_cs_abi_user(&d->abi, &a, sizeof a, 0, u) == 8 && !memcmp(u, want, sizeof want);
	}
	const char *bad = pb->version != ARIEL_ASB_VERSION_2 ? "not a v2 blob" :
			  d->wave32 ? "wave32" :
			  d->abi.arg_bytes != sizeof(struct alu_clock_args) ?
				"argument block is not 32 bytes (the -DARIEL_CLOCK build)" :
			  kernarg || !sgpr_args ? "arguments not the 8 dwords in s0..s7" :
			  d->block[0] != ALU_WG || d->block[1] != 1 || d->block[2] != 1 ? "workgroup is not 64x1x1" :
			  !d->tgid_x || d->tgid_y || d->tgid_z ? "workgroup ids other than TGID_X only" :
			  d->tidig_comp_cnt ? "local ids beyond x" : NULL;
	if (bad)
		snprintf(why, n, "%s", bad);
	return !bad;
}

/* One record as alu_test --clock checks it (pm_sample.c record_bad()): NULL when right, else why. */
static const char *ld_record_bad(const uint32_t *r, uint32_t wg, uint32_t iters)
{
	return r[0] != LD_CLK_MAGIC ? "not written (magic)" :
	       r[1] != wg ? "wrong workgroup" :
	       r[2] != iters ? "iters not echoed" :
	       r[3] || r[12] || r[13] || r[14] || r[15] ? "pad not zero" :
	       u64_at(r, 8) <= u64_at(r, 4) ? "m1 <= m0" :
	       u64_at(r, 10) <= u64_at(r, 6) ? "r1 <= r0" : NULL;
}

/* The guard dwords after p that are no longer LD_MARK (pm_sample.c guard_changed()). */
static uint64_t ld_guard_changed(const void *p)
{
	const volatile uint32_t *g = p;
	uint64_t n = 0;
	for (uint64_t w = 0; w < LD_GUARD / 4; w++)
		n += g[w] != LD_MARK;
	return n;
}

struct ld {
	struct ariel_device *d;
	struct ariel_ring ring;
	struct ariel_cs cs;
	struct ariel_alloc dst, bdst, rec, brec, ts;
};

/* A RELEASE_MEM timestamp after an L2 write-back (pm_sample.c ts_flushed()). */
static void ld_ts_flushed(struct ariel_cmdbuf *cb, uint64_t addr)
{
	ariel_cmd_release_mem(cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB,
			      RELEASE_MEM_DATA_GPU_CLOCK, addr, 0);
}

/*
 * One bracket (G8: amendment 2 B3's, pm_sample.c bracket(), stamped as S4's): one IB (CP DMA: the
 * one workgroup's destination and its guard marked, its own 64-byte record zeroed and a guard after
 * it marked; the kernel, 1 workgroup, iters 1; CS_PARTIAL_FLUSH); t_a = tsc() just before the
 * submit, the fence waited for, t_b = tsc(); r_e = the record's r0, m_e its m0. 0 ok, 1 setup or a
 * stamp, 2 fence, 5 guard; *ok false when the record is wrong (S4's: the file still written).
 */
static int ld_bracket(struct ld *L, unsigned rep, unsigned which, struct bracket *b, bool *ok)
{
	struct ariel_frame fr;
	if (ariel_ring_begin(&L->ring, &fr, TIMEOUT_NS))
		return 2;
	if (!ariel_cmd_fill(&fr.cb, L->bdst.va, LD_BR_DST + LD_GUARD, LD_MARK, true) ||
	    !ariel_cmd_fill(&fr.cb, L->brec.va, LD_REC_BYTES, 0, true) ||
	    !ariel_cmd_fill(&fr.cb, L->brec.va + LD_REC_BYTES, LD_GUARD, LD_MARK, true))
		return 1;
	struct alu_clock_args a = { .base = { .dst = L->bdst.va, .iters = 1, .seed = LD_SEED0, .a = LD_ALU_A },
				    .pad = 0, .rec = L->brec.va };
	if (!ariel_frame_dispatch(&fr, &L->cs, &a, sizeof a, 1, 1, 1))
		return 1;
	ariel_cmd_cs_partial_flush(&fr.cb);
	if (tsc(L->d, &b->t_a) || ariel_ring_submit(&L->ring, &fr))
		return 1;
	if (ariel_ring_wait_frame(&L->ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] repetition %u bracket %u: the fence did not signal in 5 s\n", rep, which);
		return 2;
	}
	if (tsc(L->d, &b->t_b))
		return 1;
	uint32_t r[LD_REC_DW];
	memcpy(r, L->brec.cpu, sizeof r);
	uint64_t g = ld_guard_changed((const uint8_t *)L->brec.cpu + LD_REC_BYTES) +
		     ld_guard_changed((const uint8_t *)L->bdst.cpu + LD_BR_DST);
	if (g) {
		fprintf(stderr, "[ERROR] repetition %u bracket %u: %" PRIu64 " guard dwords changed: out-of-bounds write\n",
			rep, which, g);
		return 5;
	}
	b->m_e = u64_at(r, 4);
	b->r_e = u64_at(r, 6);
	const char *why = ld_record_bad(r, 0, 1);
	*ok = !why && b->r_e && b->m_e;
	if (!*ok)
		fprintf(stderr, "[ERROR] repetition %u bracket %u: its record %s (dwords 0x%08x 0x%08x 0x%08x 0x%08x)\n",
			rep, which, why ? why : "has r0 or m0 zero", r[0], r[1], r[2], r[3]);
	return 0;
}

static int run_load(const struct ldargs *s)
{
	/* --- the blob: parsed and checked before the device is opened --- */
	static uint32_t blob[16384];
	FILE *bf = fopen(s->blob_path, "rb");
	if (!bf) {
		perror(s->blob_path);
		printf("[end] exit code 1\n");
		return 1;
	}
	size_t bsz = fread(blob, 1, sizeof blob, bf);
	fclose(bf);
	struct ariel_shader_blob pb;
	char err[256] = "";
	if (ariel_shader_blob_parse(blob, bsz, &pb, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused: %s\n", s->blob_path, err);
		printf("[end] exit code 1\n");
		return 1;
	}
	bool iface = ld_interface_ok(&pb, err, sizeof err);
	if (s->expect_refusal) {
		if (iface) {
			fprintf(stderr, "[ERROR] control: the interface check accepted %s\n", s->blob_path);
			printf("[end] exit code 3\n");
			return 3;
		}
		printf("[ok] control: interface check refused %s (%s); nothing dispatched\n", s->blob_path, err);
		printf("[end] exit code 0\n");
		return 0;
	}
	if (!iface) {
		fprintf(stderr, "[error] %s is not the clocked ALU kernel: %s; NOT dispatching\n", s->blob_path, err);
		printf("[end] exit code 1\n");
		return 1;
	}
	if (s->check_only) {
		printf("[ok] %s: the clocked ALU kernel's interface ('%s', 32-byte block in s0..s7, 64x1x1)\n",
		       s->blob_path, pb.name);
		printf("[end] exit code 0\n");
		return 0;
	}

	/* --- the debugfs file check, before the device is opened (reads on) --- */
	const bool reads = s->k != NULL;
	char rpath[PATH_MAX] = "";
	if (reads) {
		int fr = find_file(s->root, s->k->base, rpath, sizeof rpath);
		if (fr) {
			printf("[end] exit code %d\n", fr);
			return fr;
		}
	}

	int rc = 1, read_rc = 0;
	bool bad_any = false, stopped = false;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ld L = { .d = &d };
	static uint8_t ldrec[LD_RECS_BYTES];
	char od_path[96] = "";
	if (ariel_device_open(&d, NULL, true)) {
		printf("[end] exit code 1\n");
		return 1;
	}
	ariel_device_print(&d);
	const struct stamp_src st = { stamp_tsc, &d, "TSC", 100.0 };
	if (s->od_file) {
		snprintf(od_path, sizeof od_path, "%s", s->od_file);
	} else {
		struct stat sb;
		if (fstat(d.fd, &sb) || !S_ISCHR(sb.st_mode)) {
			fprintf(stderr, "[error] fstat of %s: not a character device\n", d.node);
			goto out;
		}
		snprintf(od_path, sizeof od_path, "/sys/dev/char/%u:%u/device/pp_od_clk_voltage",
			 major(sb.st_rdev), minor(sb.st_rdev));
	}
	printf("[cfg] clock file %s\n", od_path);
	printf("[cfg] %s: P %u MHz at %u mV (S4's writer, settle %u ms), %u repetitions; each: 8 brackets (1 workgroup, "
	       "iters 1), the load (%u workgroups, iters %u, seed 0x%x + k), 8 brackets\n", s->blob_path, s->mhz, VOLT_MV,
	       LD_SETTLE_MS, s->reps, LD_GROUPS, LD_ITERS, LD_SEED0);
	if (reads)
		printf("[cfg] reads: --file %s, %s, back to back from the submit until the fence or %u reads\n", s->k->opt,
		       rpath, LD_CAP);
	else
		printf("[cfg] reads: none (--no-reads: the control, the load alone)\n");

	/* the heaps and buffers (pm_sample.c load_setup()) */
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM,
			      LD_DST_BYTES + LD_GUARD + (1u << 16) + LD_BR_DST + LD_GUARD + (2u << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2u << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK,
			      (uint64_t)s->reps * 16 + LD_RECS_BYTES + LD_GUARD + (1u << 16) + LD_REC_BYTES + LD_GUARD +
			      (1u << 16) + (2u << 20), true))
		goto out;
	if (ariel_cs_load_blob(&L.cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused by the loader: %s\n", s->blob_path, err);
		goto out;
	}
	if (!ariel_heap_alloc(&vram, LD_DST_BYTES + LD_GUARD, 1u << 16, &L.dst) ||
	    !ariel_heap_alloc(&vram, LD_BR_DST + LD_GUARD, 1u << 16, &L.bdst) ||
	    !ariel_heap_alloc(&readback, LD_RECS_BYTES + LD_GUARD, 1u << 16, &L.rec) ||
	    !ariel_heap_alloc(&readback, LD_REC_BYTES + LD_GUARD, 1u << 16, &L.brec) ||
	    !ariel_heap_alloc(&readback, (uint64_t)s->reps * 16, 256, &L.ts))
		goto out;
	memset(L.ts.cpu, 0, L.ts.size);
	if (ariel_ring_init(&L.ring, &d, &upload, &readback, 1, 64u << 10, NULL))
		goto out;

	unsigned k;
	for (k = 0; k < s->reps && !stopped; k++) {
		struct bracket br[2 * BRACKETS_SIDE];
		bool rep_bad = false;
		uint32_t nrec = 0, end = SMC1_END_NONE;
		uint64_t t_sub = 0, t_f = 0;

		/* 1. P set by S4's writer ("vc 0 P 1000", "c"), the settle */
		if (od_write_pair(od_path, s->mhz) || od_write(od_path, "c\n"))
			goto out;
		sleep_ms(LD_SETTLE_MS);
		/* 2. 8 brackets before */
		for (unsigned i = 0; i < BRACKETS_SIDE; i++) {
			bool ok;
			int r = ld_bracket(&L, k, i, &br[i], &ok);
			if (r) {
				rc = r;
				goto out;
			}
			rep_bad |= !ok;
		}
		/* 3. the load dispatch (pm_sample.c load_dispatch()): c0, the kernel, c1 */
		struct ariel_frame fr;
		if (ariel_ring_begin(&L.ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		const uint64_t tsva = L.ts.va + (uint64_t)k * 16;
		if (!ariel_cmd_fill(&fr.cb, L.dst.va, LD_DST_BYTES + LD_GUARD, LD_MARK, true) ||
		    !ariel_cmd_fill(&fr.cb, L.rec.va, LD_RECS_BYTES, 0, true) ||
		    !ariel_cmd_fill(&fr.cb, L.rec.va + LD_RECS_BYTES, LD_GUARD, LD_MARK, true))
			goto out;
		ld_ts_flushed(&fr.cb, tsva);
		struct alu_clock_args a = { .base = { .dst = L.dst.va, .iters = LD_ITERS, .seed = LD_SEED0 + k, .a = LD_ALU_A },
					    .pad = 0, .rec = L.rec.va };
		if (!ariel_frame_dispatch(&fr, &L.cs, &a, sizeof a, LD_GROUPS, 1, 1))
			goto out;
		ariel_cmd_cs_partial_flush(&fr.cb);
		ld_ts_flushed(&fr.cb, tsva + 8);
		if (ariel_ring_submit(&L.ring, &fr) || tsc(&d, &t_sub))
			goto out;
		/* 4. the reads, back to back: one window until the cap (end 2) or the fence (end 3), the
		 * fence checked after each read (the cap first, as --sampler's); the stop rule B2 */
		while (reads) {
			struct rec r;
			int rr = read_one(rpath, s->k, &st, false, &r, NULL, NULL);
			if (rr != 1)
				recs[nrec++] = r;
			if (rr) {
				fprintf(stderr, "[error] repetition %u: read %u failed (exit %d): stopped, no further read; the "
					"dispatch waited for\n", k, nrec + (rr == 1), rr);
				end = SMC1_END_FAILED;
				stopped = true;
				read_rc = rr;
				break;
			}
			if (nrec == LD_CAP) {
				end = SMC1_END_CAP;
				break;
			}
			if (ariel_ring_frame_done(&L.ring, &fr)) {
				end = SMC1_END_FENCE;
				break;
			}
		}
		/* 5. the fence waited for (5 s), t_f */
		if (ariel_ring_wait_frame(&L.ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] repetition %u: the load dispatch's fence did not signal in 5 s (GPU hang?)\n", k);
			rc = 2;
			goto out;
		}
		if (tsc(&d, &t_f))
			goto out;
		const volatile uint64_t *c = (const volatile uint64_t *)((const uint8_t *)L.ts.cpu + (uint64_t)k * 16);
		const uint64_t c0 = c[0], c1 = c[1];
		memcpy(ldrec, L.rec.cpu, sizeof ldrec);
		uint64_t g = ld_guard_changed((const uint8_t *)L.rec.cpu + LD_RECS_BYTES) +
			     ld_guard_changed((const uint8_t *)L.dst.cpu + LD_DST_BYTES);
		if (g) {
			fprintf(stderr, "[ERROR] repetition %u: %" PRIu64 " guard dwords changed: out-of-bounds write\n", k, g);
			rc = 5;
			goto out;
		}
		/* 6. 8 brackets after */
		for (unsigned i = BRACKETS_SIDE; i < 2 * BRACKETS_SIDE; i++) {
			bool ok;
			int r = ld_bracket(&L, k, i, &br[i], &ok);
			if (r) {
				rc = r;
				goto out;
			}
			rep_bad |= !ok;
		}
		/* 7. the checks: S3b's records, c0 < c1 */
		if (!c0 || !c1 || c0 >= c1) {
			fprintf(stderr, "[ERROR] repetition %u: timestamps c0 %" PRIu64 " c1 %" PRIu64 " not written or not in order\n",
				k, c0, c1);
			rep_bad = true;
		}
		uint32_t nbad = 0, first = 0;
		const char *fwhy = NULL;
		for (uint32_t wg = 0; wg < LD_GROUPS; wg++) {
			uint32_t r[LD_REC_DW];
			memcpy(r, ldrec + (size_t)wg * LD_REC_BYTES, sizeof r);
			const char *why = ld_record_bad(r, wg, LD_ITERS);
			if (why && !nbad++)
				first = wg, fwhy = why;
		}
		if (nbad) {
			fprintf(stderr, "[ERROR] repetition %u: %u of %u records wrong; first record %u: %s\n", k, nbad, LD_GROUPS,
				first, fwhy);
			rep_bad = true;
		}
		bad_any |= rep_bad;
		/* 8. the file: SMC1 mode 4 */
		const struct smc1_load ld = { t_sub, t_f, c0, c1, br, ldrec };
		size_t flen = 0;
		unsigned char *fb = smc1_compose_load(reads ? s->file_id : SMC1_FILE_NONE, s->mhz,
						      smc1_window_word(end, SMC1_END_NONE, !reads), &ld, recs, nrec, &flen);
		char path[4096];
		snprintf(path, sizeof path, "%s-r%u.bin", s->prefix, k);
		FILE *f = fb ? fopen(path, "wb") : NULL;
		bool fbad = !f || fwrite(fb, 1, flen, f) != flen;
		if (f && fclose(f))
			fbad = true;
		free(fb);
		if (fbad) {
			perror(path);
			goto out;
		}
		/* printed, not judged */
		double mn, md, mx;
		spans(recs, nrec, &mn, &md, &mx);
		printf("[rep %u] %s: c1 - c0 %.3f ms, submit to fence waited %.3f ms; brackets %.2f / %.2f us wide (first "
		       "before / last after); reads %u, end %u (0 not run, 2 cap, 3 fence, 4 failed); tb - ta min %.2f median "
		       "%.2f max %.2f us; %zu bytes%s%s\n", k, path,
		       c1 > c0 ? ariel_gpu_ticks_to_ns(&d, c1 - c0) / 1e6 : 0.0, (t_f - t_sub) / 1e5,
		       (br[0].t_b - br[0].t_a) / 100.0, (br[2 * BRACKETS_SIDE - 1].t_b - br[2 * BRACKETS_SIDE - 1].t_a) / 100.0,
		       nrec, end, mn / 100.0, md / 100.0, mx / 100.0, flen, reads ? "" : "  NO READS (control)",
		       rep_bad ? "  RECORDS WRONG" : "");
	}
	if (stopped) {
		fprintf(stderr, "[error] stopped after repetition %u of %u: a read failed (exit %d); no further repetition\n",
			k - 1, s->reps, read_rc);
		rc = read_rc;
		goto out;
	}
	if (!bad_any)
		printf("[ok] all records correct in %u repetitions (brackets, the %u load records, c0 < c1), guards intact%s\n",
		       s->reps, LD_GROUPS, reads ? "; every read ret 0" : "");
	rc = bad_any ? 3 : 0;

out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}

enum {
	O_BLOB = 256, O_FROM, O_TO, O_GROUPS, O_SAMPLES, O_LOOPS, O_STALL_AT, O_STALL_LOOPS, O_AFTER_MS,
	O_SETTLE_MS, O_REPS, O_OD_FILE, O_NO_WRITE, O_NO_DISPATCH, O_CHECK_ONLY, O_EXPECT_REFUSAL,
	O_NO_READS, O_GAP_US, O_VOLT, O_SAMPLER,
};

int main(int argc, char **argv)
{
	const char *file_opt = NULL, *root = NULL, *out_name = NULL;
	bool once = false, idle = false, sampler = false, no_device = false, counts_given = false;
	uint32_t burst = BURST_DEF, spaced = SPACED_DEF, gap_ms = GAP_MS_DEF;
	/* --sampler's: S4's defaults (clksw_test.c) */
	struct samp s = { .groups = 2, .n = 131072, .loops = 400, .after_ms = 100, .settle_ms = 500, .reps = 5,
			  .stall_at = STALL_NONE, .stall_loops = 0, .gap_us = 0 };
	bool have_from = false, have_to = false, have_sa = false, have_sl = false, s4_opt = false;
	bool no_reads = false, gap_given = false;
	/* --load: P; samp_only marks an option that is --sampler's alone (S4's sampler parameters) */
	bool load = false, samp_only = false;
	unsigned load_mhz = 0;
	static const struct option lo[] = {
		{ "file", required_argument, 0, 'f' },
		{ "once", no_argument, 0, 'o' },
		{ "idle", no_argument, 0, 'i' },
		{ "out", required_argument, 0, 'w' },
		{ "burst", required_argument, 0, 'b' },
		{ "spaced", required_argument, 0, 's' },
		{ "gap-ms", required_argument, 0, 'g' },
		{ "debugfs-root", required_argument, 0, 'r' },
		{ "no-device", no_argument, 0, 'n' },
		{ "sampler", no_argument, 0, O_SAMPLER },
		{ "load", required_argument, 0, 'X' },
		{ "gap-us", required_argument, 0, O_GAP_US },
		{ "no-reads", no_argument, 0, O_NO_READS },
		/* S4's (clksw_test.c), --sampler only */
		{ "blob", required_argument, 0, O_BLOB },
		{ "from", required_argument, 0, O_FROM },
		{ "to", required_argument, 0, O_TO },
		{ "groups", required_argument, 0, O_GROUPS },
		{ "samples", required_argument, 0, O_SAMPLES },
		{ "loops", required_argument, 0, O_LOOPS },
		{ "stall-at", required_argument, 0, O_STALL_AT },
		{ "stall-loops", required_argument, 0, O_STALL_LOOPS },
		{ "after-ms", required_argument, 0, O_AFTER_MS },
		{ "settle-ms", required_argument, 0, O_SETTLE_MS },
		{ "reps", required_argument, 0, O_REPS },
		{ "od-file", required_argument, 0, O_OD_FILE },
		{ "no-write", no_argument, 0, O_NO_WRITE },
		{ "no-dispatch", no_argument, 0, O_NO_DISPATCH },
		{ "check-only", no_argument, 0, O_CHECK_ONLY },
		{ "expect-refusal", no_argument, 0, O_EXPECT_REFUSAL },
		/* a voltage, in any spelling: always refused (the voltage is the constant VOLT_MV) */
		{ "voltage", optional_argument, 0, O_VOLT },
		{ "volt", optional_argument, 0, O_VOLT },
		{ "vddc", optional_argument, 0, O_VOLT },
		{ "mv", optional_argument, 0, O_VOLT },
		{ 0, 0, 0, 0 },
	};
	int c, li = -1;
	opterr = 0;
	while ((c = getopt_long(argc, argv, "", lo, &li)) != -1) {
		switch (c) {
		case 'f': file_opt = optarg; break;
		case 'o': once = true; break;
		case 'i': idle = true; break;
		case 'w': out_name = optarg; break;
		case 'b':
			if (!parse_u32(optarg, &burst) || burst < 1 || burst > COUNT_MAX)
				REFUSE("--burst '%s': a decimal count in 1..%u", optarg, COUNT_MAX);
			counts_given = true;
			break;
		case 's':
			if (!parse_u32(optarg, &spaced) || spaced > COUNT_MAX)
				REFUSE("--spaced '%s': a decimal count in 0..%u", optarg, COUNT_MAX);
			counts_given = true;
			break;
		case 'g':
			if (!parse_u32(optarg, &gap_ms) || gap_ms < 1 || gap_ms > GAP_MS_MAX)
				REFUSE("--gap-ms '%s': a decimal count in 1..%u", optarg, GAP_MS_MAX);
			counts_given = true;
			break;
		case 'r': root = optarg; break;
		case 'n': no_device = true; break;
		case 'X':
			if (!parse_mhz(optarg, &load_mhz))
				REFUSE("--load '%s' is not an integer clock in %u-%u MHz; nothing written", optarg, MHZ_MIN, MHZ_MAX);
			load = true;
			break;
		case O_SAMPLER: sampler = true; break;
		case O_NO_READS: no_reads = true; break;
		case O_GAP_US:
			if (!parse_u32(optarg, &s.gap_us) || s.gap_us > GAP_US_MAX)
				REFUSE("--gap-us '%s': a decimal count in 0..%u", optarg, GAP_US_MAX);
			gap_given = samp_only = true;
			break;
		case O_FROM:
			if (!parse_mhz(optarg, &s.from))
				REFUSE("--from '%s' is not an integer clock in %u-%u MHz; nothing written", optarg, MHZ_MIN, MHZ_MAX);
			have_from = s4_opt = samp_only = true;
			break;
		case O_TO:
			if (!parse_mhz(optarg, &s.to))
				REFUSE("--to '%s' is not an integer clock in %u-%u MHz; nothing written", optarg, MHZ_MIN, MHZ_MAX);
			have_to = s4_opt = samp_only = true;
			break;
		case O_VOLT:
			REFUSE("a voltage argument; the voltage is always %u mV and no option sets it; nothing written", VOLT_MV);
		case O_GROUPS: case O_SAMPLES: case O_LOOPS: case O_STALL_AT: case O_STALL_LOOPS: case O_AFTER_MS:
		case O_SETTLE_MS: case O_REPS: {
			uint32_t v;
			if (!parse_u32(optarg, &v))
				REFUSE("'%s' is not a plain integer; nothing written", optarg);
			switch (c) {
			case O_GROUPS: s.groups = v; break;
			case O_SAMPLES: s.n = v; break;
			case O_LOOPS: s.loops = v; break;
			case O_STALL_AT: s.stall_at = v; have_sa = true; break;
			case O_STALL_LOOPS: s.stall_loops = v; have_sl = true; break;
			case O_AFTER_MS: s.after_ms = v; break;
			case O_SETTLE_MS: s.settle_ms = v; break;
			default: s.reps = v; break;
			}
			s4_opt = true;
			samp_only |= c != O_REPS;
			break;
		}
		case O_BLOB: s.blob_path = optarg; s4_opt = true; break;
		case O_OD_FILE: s.od_file = optarg; s4_opt = true; break;
		case O_NO_WRITE: s.no_write = s4_opt = samp_only = true; break;
		case O_NO_DISPATCH: s.no_dispatch = s4_opt = samp_only = true; break;
		case O_CHECK_ONLY: s.check_only = s4_opt = true; break;
		case O_EXPECT_REFUSAL: s.expect_refusal = s4_opt = true; break;
		default:
			usage(argv[0]);
			REFUSE("unknown or incomplete argument '%s'", argv[optind - 1]);
		}
	}
	if (optind < argc)
		REFUSE("positional argument '%s' (a voltage is never an argument)", argv[optind]);
	const struct file_kind *k = NULL;
	uint32_t file_id = 0;
	for (unsigned i = 0; file_opt && i < sizeof kinds / sizeof kinds[0]; i++)
		if (!strcmp(file_opt, kinds[i].opt)) {
			k = &kinds[i];
			file_id = i;    /* 0 freq, 1 query: the SMC1 file field */
		}
	if (file_opt && !k)
		REFUSE("--file '%s': freq or query", file_opt);
	if (once + idle + sampler + load != 1)
		REFUSE("exactly one mode is required: --once, --idle, --sampler or --load");
	if (!sampler && !load && (s4_opt || gap_given || no_reads))
		REFUSE("--gap-us, --no-reads, --blob and S4's options are --sampler's (--no-reads, --blob, --reps, "
		       "--od-file, --check-only and --expect-refusal also --load's)");
	if (load && samp_only)
		REFUSE("--from, --to, --groups, --samples, --loops, --stall-at, --stall-loops, --after-ms, --settle-ms, "
		       "--no-write, --no-dispatch and --gap-us are --sampler's, not --load's");
	if (counts_given && !idle)
		REFUSE("--burst, --spaced and --gap-ms are --idle's");
	if (no_device && (sampler || load || !root))
		REFUSE("--no-device is for the offline fakes of --once and --idle only: it needs --debugfs-root, and "
		       "--sampler and --load always open the device");
	if (!root)
		root = DEBUGFS_ROOT;

	if (load) {
		/* --- every argument checked before anything is opened or written --- */
		struct ldargs la = { .blob_path = s.blob_path, .prefix = out_name, .od_file = s.od_file, .root = root,
				     .k = no_reads ? NULL : k, .file_id = file_id, .reps = s.reps, .mhz = load_mhz,
				     .check_only = s.check_only, .expect_refusal = s.expect_refusal };
		if (la.check_only || la.expect_refusal) {
			if (!la.blob_path || (la.check_only && la.expect_refusal))
				REFUSE("--check-only / --expect-refusal need --blob, not together");
		} else {
			if (!la.blob_path || !out_name)
				REFUSE("--load needs --blob and --out");
			if (!k == !no_reads)
				REFUSE("exactly one of --file freq|query and --no-reads");
		}
		if (!la.reps || la.reps > MAX_REPS)
			REFUSE("--reps 1..%u", MAX_REPS);
		return run_load(&la);
	}

	if (sampler) {
		/* --- the modes and the parameters, all before anything is opened or written (S4's) --- */
		s.stall = have_sa || have_sl;
		if (s.check_only || s.expect_refusal) {
			if (!s.blob_path || (s.check_only && s.expect_refusal))
				REFUSE("--check-only / --expect-refusal need --blob, not together");
		} else if (s.no_dispatch) {
			if (!s.blob_path || have_from || have_to || s.no_write || s.stall || out_name || k || no_reads || gap_given)
				REFUSE("--no-dispatch writes no clock, reads nothing and writes no file: no --from, --to, --no-write, "
				       "stall, --out, --file, --no-reads or --gap-us");
		} else {
			if (!s.blob_path || !have_from || !out_name)
				REFUSE("--blob, --from and --out are required");
			if (s.no_write == have_to)
				REFUSE("exactly one of --to and --no-write (with --no-write B = A)");
			if (s.stall && (!s.no_write || !have_sa || !have_sl || s.stall_at == STALL_NONE))
				REFUSE("the stall control is --no-write with both --stall-at and --stall-loops");
			if (!k == !no_reads)
				REFUSE("exactly one of --file freq|query and --no-reads");
			if (no_reads && gap_given)
				REFUSE("--gap-us is the gap after a read: not with --no-reads");
		}
		if (!s.groups || s.groups > MAX_GROUPS || !s.n || s.n > MAX_SAMPLES || s.loops > MAX_LOOPS ||
		    s.stall_loops > MAX_STALL_LOOPS || !s.reps || s.reps > MAX_REPS || !s.after_ms || s.after_ms > 2000 ||
		    s.settle_ms > 5000 || (s.stall && (uint64_t)s.stall_at + 1 >= s.n))
			REFUSE("--groups 1..%u, --samples 1..%u, --loops 0..%u, --stall-loops 0..%u, --reps 1..%u, "
			       "--after-ms 1..2000, --settle-ms 0..5000, --stall-at S with S + 1 < N",
			       MAX_GROUPS, MAX_SAMPLES, MAX_LOOPS, MAX_STALL_LOOPS, MAX_REPS);
		const uint64_t est = ((uint64_t)s.n * (s.loops + 8) + s.stall_loops) * CYC_PER_ITER;
		if (est > MAX_EST_CYCLES)
			REFUSE("the dispatch would take about %.2f s at %u MHz (S3's %llu cycles per iteration); at most %.1f s",
			       est / (MHZ_MIN * 1e6), MHZ_MIN, CYC_PER_ITER, MAX_EST_CYCLES / (MHZ_MIN * 1e6));
		if (s.no_write)
			s.to = s.from;
		s.prefix = out_name;
		s.root = root;
		s.k = no_reads ? NULL : k;
		s.file_id = file_id;
		return run_sampler(&s);
	}

	if (!k)
		REFUSE("--file freq or --file query is required");
	if (idle && !out_name)
		REFUSE("--idle needs --out FILE (the raw SMC1 file)");

	char path[PATH_MAX];
	int rc = find_file(root, k->base, path, sizeof path);
	if (rc) {
		printf("[end] exit code %d\n", rc);
		return rc;
	}
	if (once)
		printf("[cfg] --file %s: %s, one open / read to the end / close (one send)%s\n", k->opt, path,
		       no_device ? "  NO DEVICE (offline fake: stamps 0)" : "");
	else
		printf("[cfg] --file %s: %s, --idle: %u reads back to back, then %u reads %u ms apart, "
		       "each one open / read to the end / close (one send), GPU idle%s\n", k->opt, path,
		       burst, spaced, gap_ms, no_device ? "  NO DEVICE (offline fake: stamps 0)" : "");

	FILE *out = NULL;
	if (out_name && !(out = fopen(out_name, "wb"))) {
		fprintf(stderr, "[error] open %s for writing: %s\n", out_name, strerror(errno));
		printf("[end] exit code 1\n");
		return 1;
	}

	struct ariel_device d;
	bool have_dev = false;
	if (!no_device) {
		if (ariel_device_open(&d, NULL, true)) {
			if (out)
				fclose(out);
			printf("[end] exit code 1\n");
			return 1;
		}
		have_dev = true;
		ariel_device_print(&d);
	}
	const struct stamp_src st = { have_dev ? stamp_tsc : NULL, have_dev ? &d : NULL, "TSC", 100.0 };

	uint32_t nrec = 0;
	if (once) {
		struct rec r;
		rc = read_one(path, k, &st, true, &r, NULL, NULL);
		if (rc != 1)
			recs[nrec++] = r;
		if (!rc)
			printf("[ok] one read of %s: value 0x%08x, ret 0\n", k->base, r.v);
	} else {
		uint32_t total = burst + spaced, nb = 0;
		rc = 0;
		for (uint32_t i = 0; i < total; i++) {
			if (i >= burst)
				sleep_ms(gap_ms);   /* from the previous read's tb to this read's ta */
			struct rec r;
			rc = read_one(path, k, &st, false, &r, NULL, NULL);
			if (rc != 1)
				recs[nrec++] = r;
			if (rc) {
				fprintf(stderr, "[error] read %u of %u failed (exit %d): stopped, no further read\n",
					i + 1, total, rc);
				break;
			}
		}
		nb = nrec < burst ? nrec : burst;
		print_part("burst", 0, nb, "");
		char extra[48];
		snprintf(extra, sizeof extra, " (%u ms apart)", gap_ms);
		print_part("spaced", nb, nrec - nb, extra);
		if (nrec) {
			static uint32_t vs[2 * COUNT_MAX];
			for (uint32_t i = 0; i < nrec; i++)
				vs[i] = recs[i].v;
			qsort(vs, nrec, sizeof vs[0], cmp_u32);
			uint32_t distinct = 1;
			for (uint32_t i = 1; i < nrec; i++)
				distinct += vs[i] != vs[i - 1];
			printf("[idle] values: first 0x%08x (%u), %u distinct in %u records\n", recs[0].v, recs[0].v,
			       distinct, nrec);
		}
		if (!rc)
			printf("[ok] %u reads of %s, ret 0 at every read\n", nrec, k->base);
	}

	if (have_dev)
		ariel_device_close(&d);
	if (out && write_smc1(out, out_name, once ? MODE_ONCE : MODE_IDLE, file_id, nrec,
			      once ? 0 : burst, once ? 0 : gap_ms))
		rc = 1;
	printf("[end] exit code %d\n", rc);
	return rc;
}
