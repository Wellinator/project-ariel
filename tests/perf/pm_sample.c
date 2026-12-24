// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track, S6: raw reads of the firmware's metrics table through pm_metrics,
 * with the hwmon and gpu_metrics reads that check it (research/bc250-power-telemetry-reading.md
 * sections 3, 8, 9 and 10).
 *
 *   pm_sample --once --out FILE [--sysfs-root DIR]
 *   pm_sample --pairs N --gap-ms G --out FILE [--sysfs-root DIR]
 *   pm_sample --window [--mid-read freq|query [--debugfs-root DIR]] --out FILE [--sysfs-root DIR]
 *   pm_sample --load P --reps N --gap-ms G --blob FILE [--groups 4096|8192] [--iters 32768|65536|131072]
 *             [--counters [--count-brackets]] --out FILE [--sysfs-root DIR]
 *   pm_sample --load P --reps N --gap-ms G --blob FILE [--groups G] [--iters N]
 *             [--counters [--count-brackets] [--se N --gl2c M]] (--check-only [--dump] [--inject KIND] |
 *             --expect-refusal)
 *   pm_sample --soak P --seconds S [--until-above T] --blob FILE [--groups G] --out FILE [--sysfs-root DIR]
 *   pm_sample --soak P --seconds S [--until-above T] --blob FILE [--groups G] (--check-only | --expect-refusal)
 *   pm_sample --wait-temp below T --cap S --out FILE [--sysfs-root DIR]
 *   pm_sample --record S --out FILE [--sysfs-root DIR]
 *
 * Modes: --once (run 0c, section 3), --pairs and --window (run 10, sections 8 and 10), --load
 * (run 11, section 9 and research/bc250-power-telemetry-reading/amendment-2.md B1, B3, B5);
 * --soak, --wait-temp, --record (S7, research/bc250-power-characterization.md sections 4.4, 5.1
 * and 6: the heat curve of run 0c and the temperature states of runs 1-3).
 *
 * The temperature cutoff (S7, the characterization's 5.1 and 11): every pm_metrics read of every
 * mode whose 260 bytes arrived has its Current.GfxTemperature checked (u16, centi-C, at byte 86 of
 * the file: the 16-byte header, then SmuMetricsTable_t Current, GfxTemperature at 70 in it;
 * tools/pm_metrics_read.py HALF_FIELDS and offset_of(), smu11_driver_if_cyan_skillfish.h lines
 * 39-77). At or above 85 C (telemetry.h TELE_CUTOFF_C, whose cutoff reads hwmon temp1_input, which
 * amdgpu fills from Current.GfxTemperature: the same reading, the characterization's section 1) the
 * read is still recorded (with --once the file still written) and the program stops as any failed
 * read does, exit 9 (7 is taken).
 *
 * --soak P --seconds S [--until-above T] --blob FILE (P as --load's, S 1..600; T in C with at most
 * two decimals, 1..84.99): the load dispatch of --load (below, B1: 4096 workgroups, iters 65536,
 * seed 0x1234 + n for dispatch n; no brackets, no pairs) back to back: each submitted when the
 * previous one's fence is seen, the fence polled every 1 ms. pm_metrics read k at start + k s
 * (k = 0, 1, ...), between polls; after read S, or (--until-above) after the first read whose
 * Current.GfxTemperature is at or above T (the hot state's "at or above", section 4.4), no further
 * read and no further dispatch: the dispatch in flight is waited for and checked, and the program
 * ends. Every dispatch is checked as --load's (records, c0 < c1, guards: exit 3 / 5) but nothing of
 * it is kept (the records are not written to FILE); the reads are kept, kind 0, seq k, arg the
 * dispatches completed before the read. --until-above T and read S reached below T: exit 8.
 * --check-only / --expect-refusal as --load's. The blob's interface is checked as --load's.
 *
 * --wait-temp below T --cap S (T as --until-above's, S 1..3600): GPU idle (no device opened);
 * pm_metrics read k at start + k s, k = 0..S, until the first read whose Current.GfxTemperature
 * is at or below T (the cold state's "at or below", section 4.4): exit 0 after it. Read S below
 * that and still above T: exit 8. Kind 0, seq k, arg 0.
 *
 * --record S (S 1..3600): GPU idle (no device opened); pm_metrics read k at start + k s, k = 0..S
 * (S + 1 reads). Kind 0, seq k, arg 0.
 *
 * In these three modes read k is taken at or after start + k s (clock_nanosleep to an absolute
 * CLOCK_MONOTONIC time; with --soak up to about 1 ms late, the fence poll's step), never before.
 *
 * The files (sysfs /sys, or --sysfs-root DIR for the offline fakes), STAR a glob:
 *   <sysfs>/class/drm/cardSTAR/device/pm_metrics      (only on a kernel with
 *       os/br2-external/patches/linux/0001-drm-amd-pm-cyan_skillfish-add-get_pm_metrics.patch)
 *   <sysfs>/class/drm/cardSTAR/device/gpu_metrics
 *   <sysfs>/class/drm/cardSTAR/device/hwmon/hwmonSTAR/{power1_input,in0_input,in1_input}
 * Each file a mode reads is resolved before any read: every match resolved with realpath(); the
 * program refuses to run (exit 4) unless exactly one distinct real path remains, and the three
 * hwmon files must lie in one directory. Every pm_metrics or gpu_metrics read makes the driver
 * fetch the table from the firmware (a fetch refreshes the 1 ms cache that the hwmon reads use:
 * tools/pm_metrics_read.py docstring; pm/swsmu/smu_cmn.c lines 1036-1048; section 1). Nothing is
 * written to sysfs or debugfs.
 *
 * --once: a CLOCK_MONOTONIC stamp t0, open O_RDONLY, one pread() at offset 0 into a 4097-byte
 * buffer (one byte more than a page, so a longer file shows as more than 260 bytes), close, a
 * second stamp t1. The bytes read are written to FILE as they are (also when their count is
 * wrong: the raw evidence); printed: the byte count, t0 and t1 (ns) and t1 - t0 in us.
 *
 * A read in --pairs and --window: t0 (CLOCK_MONOTONIC), open O_RDONLY, pread at 0 into a 4096-byte
 * buffer (pm_metrics and gpu_metrics one pread; the hwmon text files pread again at the offset
 * reached until one returns 0), close, t1. Checked at once: a pm_metrics read must be exactly 260
 * bytes, a hwmon file exactly one decimal integer as %d prints it and a newline (else exit 6, that
 * read still recorded); gpu_metrics is not checked (any length).
 *
 * --pairs N --gap-ms G (N 1..1000, G 0..1000; run 10: 200 and 50): N sequences, each, in this
 * order, the identity sequence pm_metrics, power1_input, in0_input, in1_input (section 8,
 * "Identities": the hwmon reads follow the fetch at once) and the wrap sequence gpu_metrics,
 * power1_input (section 8, "The wrap"); then a sleep of G ms (sleep_ms(), clksw_common.h) from the
 * last read's t1, except after the last sequence.
 *
 * --window (section 8, "The window", pm-window-idle): pm_metrics only, 113 reads; the gap before
 * read k >= 1 (read k-1's t1 to read k's t0) cycles 0, 2, 5, 10, 20, 50, 100 ms in that order
 * (read 1's gap 0, read 2's 2, ...), read 0 has none: 16 gaps per group (the design says "cycled
 * 16 times (112 reads)": 16 cycles of 7 gaps need 113 reads; amendment 1,
 * research/bc250-power-telemetry-reading/amendment-1.md).
 *
 * --window --mid-read freq|query (pm-window-freq / pm-window-query): 17 pm_metrics reads, 16 gaps
 * of 50 ms; in every gap, 25 ms after the previous pm_metrics read's t1, one read of
 * <debugfs>/dri/STAR/amdgpu_smu_gfxclk_freq or _query (debugfs /sys/kernel/debug, or
 * --debugfs-root DIR for the offline fakes) exactly as smuclk_test: find_file() and read_one() of
 * smuclk_common.h (one real path, one open / read to EOF / close = one firmware send, never seeking
 * back, the strict parse), stamped with CLOCK_MONOTONIC. Then the rest of the gap is slept
 * (clock_nanosleep to the previous t1 + 50 ms); a mid read that took longer than 25 ms is followed
 * by a 25 ms sleep instead, said on stdout (as is a gap with no time left).
 *
 * --load P --reps N --gap-ms G --blob FILE (P 1000, 1250, 1500, 1750 or 2000, or S7's offset points
 * 1003, 1504, 1995, the characterization's 5.1 and 8.2; N 1..100, G 0..1000;
 * run 11: --reps 20 --gap-ms 10; FILE tests/perf/alu_aco_clock.asb), amendment 2 B1 and B3:
 *   the kernel: one of the clocked kernels in S3b's interface (alu.comp -DARIEL_CLOCK,
 *     research/bc250-power-clock-under-load.md "The kernel"; S7's lds.comp -DARIEL_CLOCK and
 *     mem.comp, the characterization's 5.1), its 32-byte block { u64 dst; u32 iters; u32 seed;
 *     float a; u32 pad; u64 rec; } as the 8 dwords in s0..s7, each workgroup's wave writing one
 *     64-byte record at rec + wg * 64: { 0xC1C70A1C, wg, iters, 0, m0 lo, m0 hi, r0 lo, r0 hi,
 *     m1 lo, m1 hi, r1 lo, r1 hi, 0, 0, 0, 0 } (m = s_memtime, r = s_memrealtime, before (0) and
 *     after (1) the loop). The blob is checked on the CPU before anything else: its interface
 *     (alu_test.c interface_ok() in clock mode, copied: v2, wave64, 64x1x1, TGID_X only, the
 *     32-byte block in s0..s7), then that it is one of the known kernels of clk_kernels[] (its name
 *     and its code's CRC-32 both: alu_aco_clock and lds_aco_clock write 256 bytes a workgroup at
 *     dst, mem_aco_clock its 32 KiB slice); else exit 1. --check-only / --expect-refusal: those
 *     checks (and with --check-only the IBs, below), the device and sysfs never opened
 *     (--expect-refusal: exit 0 only if the blob is refused, 3 if it is accepted), as alu_test's.
 *   --groups 4096|8192 (default 4096; the characterization's 4.2.1, branch B's two grids, also
 *     taken by --soak): the load dispatch's workgroups; the records and the kind-7 content double
 *     at 8192.
 *   --iters 65536|131072 (--load only, default 65536; --soak keeps 65536): the load dispatch's
 *     iters. 131072 is K-c's "twice the bytes on one grid" (the characterization's 8.1, run 0b's
 *     pc-mem-1x / pc-mem-2x): mem.comp moves 512 bytes per wave and round, so its bytes double with
 *     iters while its footprint does not (round j visits chunk j mod MEM_CHUNKS of the same slice);
 *     no kernel's destination changes with iters (clk_kernels.h). Only with --groups 4096: the
 *     memory kernel's 0.41-0.80 s at 1000 MHz (the kernels' estimate at 65536) becomes about
 *     0.8-1.6 s, against the 5 s fence limit; 8192 x 131072 would be 1.6-3.2 s and is refused. The
 *     brackets stay at iters 1; every record must echo the dispatch's iters; any other value exit 1.
 *     32768 (research/bc250-power-characterization/amendment-3.md section 7, the K-c' third point of
 *     the memory kernel's in-IB REQ difference), --groups 4096 only as well. Safe by the same
 *     argument: half the default's work (about 0.2-0.4 s a dispatch at 1000 MHz by the kernels'
 *     estimate, far inside the 5 s fence limit), the destination and its sizing unchanged (no
 *     kernel's footprint depends on iters), the IB the default's but for COMPUTE_USER_DATA_2.
 *   the destination: groups x the kernel's bytes per workgroup (1 MiB at 4096 for the ALU and LDS
 *     kernels, 128 MiB at 4096 and 256 MiB at 8192 for the memory kernel) and a 64 KiB guard, in a
 *     VRAM heap of its own; if it cannot be created, exit 10 (no fallback to GTT: that is the
 *     author's choice). The brackets keep their own 256-byte destination (iters 1 touches one
 *     dword per thread, or the first 256 bytes of the slice, in every known kernel).
 *   each repetition k (0..N-1), one at a time, each frame submitted after the previous one's fence:
 *     a bracket, the load dispatch with its pairs, a bracket.
 *   a bracket (B3): one IB (CP DMA: its 64-thread destination and a 64 KiB guard marked, its own
 *     64-byte record zeroed and a 64 KiB guard after it marked; the kernel, 1 workgroup, iters 1;
 *     CS_PARTIAL_FLUSH); t_a (CLOCK_MONOTONIC) just before the submit, the fence waited for, t_b.
 *   the load dispatch (B1): one IB as alu_test --clock's repetition (the destination and a 64 KiB
 *     guard marked, the records zeroed and a 64 KiB guard after them marked; a RELEASE_MEM
 *     timestamp c0 after an L2 write-back; the kernel, groups workgroups, iters (65536 or --iters), seed
 *     0x1234 + k, a = 0.7182818; CS_PARTIAL_FLUSH; the timestamp c1); t0 after
 *     the submit returned. From then until its fence is seen signalled (ariel_ring_frame_done(),
 *     sdk/include/ariel/ring.h, non-blocking): --pairs' sequence of six reads, unchanged, then G ms
 *     slept in 1 ms steps, repeated; the fence checked after every sequence and every 1 ms of the
 *     sleep; t1 when it is seen. More than 5 s from t0 without it: exit 2.
 *   checked after each dispatch and bracket, as alu_test --clock: every record written (magic
 *     0xC1C70A1C), its workgroup, iters echoed, the pads zero, m1 > m0, r1 > r0 (exit 3); the load
 *     dispatch's c0 < c1, both written (exit 3); every guard dword still 0x6A6A6A6A (exit 5). The
 *     ALU results are not compared with the CPU reference (amendment 2 B1).
 *   P is the clock point the plan's set-* case put the GPU at: recorded (the dispatch record's
 *     seq), never written; nothing is written to sysfs (pm_judge.py checks the point, B4).
 *
 * --counters (--load only; the characterization's 4.2.1, branch B, and 8.1): the perf counters are
 * counted inside each load dispatch's own IB, with pc_sample's register sequence (pc_regs.h, its
 * sources there): after c0, pc_emit_begin() (CP_PERFMON_CNTL DISABLE_AND_RESET, SQ_PERFCOUNTER_CTRL
 * 0x7f, RLC_PERFMON_CLK_CNTL 1, GRBM_GFX_INDEX broadcast, the selects, PERFCOUNTER_START,
 * START_COUNTING); then the kernel, CS_PARTIAL_FLUSH and c1; then pc_emit_sample() (cp_s,
 * PERFCOUNTER_SAMPLE, START_COUNTING | SAMPLE_ENABLE, per SE and GL2C instance GRBM_GFX_INDEX and
 * the 64-bit copies, GRBM_GFX_INDEX back to broadcast, cp_e) into a slot filled with 0x6A6A6A6A
 * 6A6A6A6A before the submit, and pc_emit_end() (DISABLE_AND_RESET, RLC_PERFMON_CLK_CNTL 0,
 * broadcast): every load IB leaves the counters reset. The brackets are other IBs and are not
 * counted. The SE and GL2C instance counts are the kernel's device info (num_shader_engines,
 * num_tcc_blocks), printed; outside 1..8 / 1..64 exit 1. After the last repetition, and on every
 * exit once a counter IB was submitted (a failed check, a fence not seen, SIGINT or SIGTERM, which
 * stop the run before the next repetition, exit 13), an end IB of pc_emit_end()'s packets alone is
 * submitted and waited for (exit 11 if it is not done). Not written: COMPUTE_PERFCOUNT_ENABLE (the
 * design's section 14 leaves whether SQ counts compute waves without it to run 0b's K-b; radeonsi,
 * whose GFX10 sequence the design takes, never writes it; RADV's radv_emit_windowed_counters() does,
 * on a path RADV does not run on GFX10). The departures from radeonsi are pc_regs.h's; one more here:
 * radeonsi waits for idle after PERFCOUNTER_SAMPLE, this IB does not, as the dispatch's waves have
 * already ended (CS_PARTIAL_FLUSH before c1).
 *   checked per dispatch, after its kind-7 check: every counter copy written (none still the
 *     marker: data check 7.2's marker per copy) and cp_s < cp_e (exit 3).
 *   --count-brackets (with --counters only; research/bc250-power-characterization/amendment-3.md D1,
 *     the control of K-b'): each bracket's IB holds the load IB's three spans around its own dispatch:
 *     pc_emit_begin() after the fills and before the dispatch, pc_emit_sample() into the bracket's own
 *     counter slot and pc_emit_end() after its CS_PARTIAL_FLUSH (a bracket has no RELEASE_MEM
 *     timestamps). No register, event or packet the load IB's spans do not already write (pc_regs.h,
 *     its sources there); the IB passes load_ib_check() as the load IB does (it ends with the end
 *     span). The bracket's waves then run inside a counting window of their own instead of while the
 *     counters are at DISABLE_AND_RESET between two load IBs. Observed in run 0b
 *     (captures/20261130-163223-perf-char, the amendment's F1): per load dispatch the in-IB INSTS_VALU
 *     held G x V(iters) plus one bracket wave's V(1) per SE. With this option the prediction is
 *     G x V(iters) exactly in every load dispatch and V(1) in each bracket's window. Recorded: after
 *     each bracket's kind-8 record a kind-9 record (seq the bracket's which, 0 or 1; arg the
 *     repetition; t0, t1 the bracket's; groups 1), checked as the load's (exit 3).
 *   with --check-only and --se N --gl2c M the load IB with its spans and the end IB are built on
 *     fixed fake addresses and checked (no device); --dump prints their words (tests/perf/
 *     pm_words_test.py); --inject cc|perfcount|ucfg|event|nobcast|endcntl puts that defect in
 *     first and the check must refuse it (exit 12). Without --counters --check-only builds and
 *     checks the plain load IB the same way.
 *
 * The safety check, every IB pm_sample submits (load_ib_check(), exit 12 before any submit if it
 * refuses): no CONTEXT_CONTROL; no SET_SH_REG of COMPUTE_PERFCOUNT_ENABLE; outside the counter
 * spans no SET_UCONFIG_REG, no perf-counter EVENT_WRITE and no COPY_DATA from a counter (so an IB
 * without --counters holds none of them); each span passes pc_sample's pc_ib_check() for its kind;
 * with spans the IB ends with the end span.
 *
 * Stop rule: the first read that fails (an open or a read, a wrong size or content, a mid read's
 * exit 1 / 6 / 7), or with --load the first dispatch or bracket that fails a check or its fence,
 * is the last: nothing further is read or dispatched (a load dispatch in flight when a read fails
 * is waited for and recorded, not checked). FILE is opened after the file checks, before the
 * first read (and before the device is opened), and written with one fwrite at the end, the
 * records so far included. Printed: the files, a summary (records per kind, t0 of the first read
 * to t1 of the last; with --load one line per repetition), not every read.
 *
 * The PMS1 file (--pairs, --window, --load), little-endian, read on the PC with Python struct:
 *   header, 16 bytes: u32 magic 0x31534D50 (the bytes "PMS1"), u32 version 1, u32 mode (2 pairs,
 *     3 window, 4 window with mid-read, 5 pairs under load, 6 soak, 7 wait-temp, 8 record; modes
 *     6-8 hold kind-0 records only), u32 n_records;
 *   n_records records, each a 32-byte head u32 kind, u32 len, u32 seq, u32 arg, u64 t0_ns,
 *     u64 t1_ns (CLOCK_MONOTONIC), then len bytes (the file's content as read), then zero bytes up
 *     to the next multiple of 8;
 *   kind: 0 pm_metrics, 1 gpu_metrics, 2 power1_input, 3 in0_input, 4 in1_input, 5 debugfs freq,
 *     6 debugfs query, 7 the load dispatch, 8 a bracket;
 *   seq: the sequence index (pairs; in mode 5 counting across repetitions), the pm_metrics read's
 *     index (window; a mid read has the index of the pm_metrics read after it); kind 7: P; kind 8:
 *     0 the bracket before the dispatch, 1 the one after;
 *   arg: the gap in ms before the read (window pm_metrics reads: 0 for read 0; 25 for a mid read),
 *     0 in pairs; in mode 5 the repetition (every kind);
 *   mode 5 (pairs under load, amendment 2 B5): in each repetition, in this order, a bracket record,
 *     the pair records (kinds 0, 2, 3, 4, 1, 2 as --pairs), the dispatch record, a bracket record;
 *     kind 7: t0 the stamp after its submit returned, t1 the stamp when its fence was seen; its
 *     content u64 c0, u64 c1 (the RELEASE_MEM timestamps around the dispatch, raw GPU counter
 *     values as alu_test's) then the 4096 records of 64 bytes as the GPU left them (262160 bytes);
 *     kind 8: t0 = t_a, t1 = t_b; its content its one 64-byte record.
 *   version 2 (--counters, --groups 8192 or --iters 131072; else version 1, unchanged, so a reader
 *     of version 1, which takes iters 65536 and 4096 records, refuses these files): the dispatch's
 *     iters is not in a header (the 16-byte header and the 32-byte heads have no free field): it is
 *     in every record of kind 7, dword 2 (the kernel's echo, checked equal before the file is
 *     written); kind 7's content is u64 c0, u64 c1 and groups records (16 + 64 groups
 *     bytes); with --counters a kind-9 record follows each kind 7 (seq P, arg the repetition, t0 and
 *     t1 the dispatch's), its content: u32 n_se, u32 n_gl2c, u32 n_values V, u32 groups; V
 *     descriptors of 16 bytes as pc_sample's PCS1 (u32 block 0 GRBM / 1 SQ / 2 GL2C, u32 select,
 *     u32 grbm_gfx_index, u32 lo_reg; pc_values() order); u64 cp_s, u64 cp_e; V u64 values (as the
 *     GPU wrote them: one dispatch's counts, the counters reset by the begin span). With
 *     --count-brackets a kind-9 record also follows each kind 8 (seq 0 or 1, the bracket's which;
 *     groups 1; the counts of the bracket's own window).
 * A read whose open or read failed has no content and no record; a load dispatch whose fence was
 * not seen has no record.
 *
 * The table is not parsed here: tools/pm_metrics_read.py's parse() reads the bytes on the PC (and
 * tests/perf/pm_judge.py the PMS1 file). Only its size is checked: structure_size 260 = the 16-byte
 * struct amdgpu_pmmetrics_header + the 244-byte SmuMetrics_t (tools/pm_metrics_read.py docstring:
 * include/kgd_pp_interface.h lines 1596-1602; pm/swsmu/inc/pmfw_if/
 * smu11_driver_if_cyan_skillfish.h lines 39-77). No GPU device is opened, except by --load and
 * --soak (render node, libariel: sdk/include/ariel/device.h; never by --check-only).
 *
 * Exit codes: 0 ok; 1 setup / usage (a refused argument or mode, a refused blob, the device or a
 * heap not set up, an open or a read failed, FILE not written); 2 a fence not seen within 5 s
 * (--load: likely a GPU hang); 3 a record missing or wrong, or c0 / c1 not in order (--load; and
 * --expect-refusal on an accepted blob); 4 a file check refused (no file, or more than one real
 * path, or the hwmon files in two directories); 5 a guard dword changed (--load: an out-of-bounds
 * write); 6 not exactly 260 bytes of pm_metrics, a malformed hwmon or debugfs content (the record
 * is still written); 7 a mid read parsed but its ret is not 0; 8 the temperature state not reached
 * by the last read (--wait-temp below T at the cap S; --soak --until-above T at read S); 9 a
 * pm_metrics read's Current.GfxTemperature at or above 85 C (the cutoff; the record is still
 * written); 10 the destination not allocated in VRAM; 11 --counters: the end IB not submitted or its
 * fence not seen (the counters may be left counting: tell the author); 12 an IB refused by
 * load_ib_check() (never seen unless the code is wrong; every --inject); 13 --counters: stopped by
 * SIGINT / SIGTERM (the end IB still sent, the file still written).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <glob.h>
#include <inttypes.h>
#include <libgen.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"

#include "alu_ref.h"            /* struct alu_args, ALU_WG */
#include "clk_kernels.h"        /* clk_kernels[], clk_kernel_find() */
#include "pc_regs.h"            /* the counter sequence, pc_ib_check() (--counters) */
#include "clksw_common.h"       /* sleep_ms(), parse_u32(), u64_at() */
#include "smuclk_common.h"      /* find_file(), read_one(), parse_int_exact(), kinds[] */
#include "telemetry.h"          /* TELE_CUTOFF_C */

#define SYSFS_ROOT     "/sys"
#define PM_SIZE        260u     /* 16 + 244: tools/pm_metrics_read.py STRUCTURE_SIZE */
/* Current.GfxTemperature, u16 centi-C: HEADER_SIZE 16 + offset_of('GfxTemperature') 70
 * (tools/pm_metrics_read.py; 6 u16 + 6 u32 + 6 u16 + 2 u16 + 2 u16 + 6 u16 + 1 u16 before it) */
#define PM_GFX_TEMP    (16u + 70u)
#define CUTOFF_CC      ((unsigned)TELE_CUTOFF_C * 100u)
#define EXIT_STATE     8        /* the temperature state not reached by the last read */
#define EXIT_HOT       9        /* the 85 C cutoff (7 is taken) */
#define EXIT_VRAM      10       /* the destination buffer not allocated in VRAM (no GTT fallback) */
#define EXIT_PC_END    11       /* --counters: the end IB not submitted or its fence not seen */
#define EXIT_IB        12       /* an IB refused by load_ib_check() before its submit */
#define EXIT_SIGNAL    13       /* --counters: stopped by SIGINT / SIGTERM */
#define SOAK_S_MAX     600u     /* the characterization's 4.4 / section 6: soak up to 600 s */
#define TEMP_S_MAX     3600u
#define SECOND_NS      1000000000ull
#define READ_BYTES     4097u    /* --once */
#define SYS_BYTES      4096u    /* --pairs, --window */

#define PMS1_MAGIC     0x31534D50u      /* the bytes 'P','M','S','1' read as a little-endian u32 */
#define PMS1_VERSION   1u
#define PMS1_VERSION_2 2u       /* --counters, --groups 8192 or --iters 131072 (section on the file) */
#define PMS1_HDR       16u
#define PMS1_HEAD      32u
#define MODE_PAIRS     2u
#define MODE_WINDOW    3u
#define MODE_WIN_MID   4u
#define MODE_LOAD      5u
#define MODE_SOAK      6u
#define MODE_WAIT      7u
#define MODE_RECORD    8u

#define PAIRS_MAX      1000u
#define GAP_MS_MAX     1000u
#define WIN_READS      113u
#define MID_READS      17u
#define MID_GAP_MS     50u
#define MID_AT_MS      25u

/* --load (amendment 2 B1); the values alu_test.c uses in clock mode */
#define LOAD_GROUPS    4096u            /* the default grid (B1) */
#define LOAD_GROUPS_2  8192u            /* --groups 8192: branch B's second grid (characterization 4.2.1) */
#define LOAD_ITERS     65536u           /* section 4's "full" row; the default of --iters */
#define LOAD_ITERS_2   131072u          /* --iters 131072: K-c's twice the bytes on one grid (8.1) */
#define LOAD_ITERS_H   32768u           /* --iters 32768: the K-c' third point (amendment 3, section 7) */
#define LOAD_REPS_MAX  100u
#define MARK           0x6A6A6A6Au      /* alu_test.c MARK */
#define GUARD_BYTES    (64u << 10)      /* alu_test.c GUARD_BYTES */
#define TIMEOUT_NS     5000000000ull    /* alu_test.c TIMEOUT_NS */
#define ALU_A          0.7182818f       /* alu_test.c ALU_A */
#define SEED0          0x1234u          /* alu_test.c SEED0 */
#define CLK_MAGIC      0xC1C70A1Cu      /* alu.comp -DARIEL_CLOCK: dword 0 of every record */
#define CLK_REC_DW     16u
#define CLK_REC_BYTES  64u
#define LOAD_REC_MAX   (LOAD_GROUPS_2 * CLK_REC_BYTES)
#define BR_DST_BYTES   (ALU_WG * 4u)    /* a bracket: 1 workgroup, iters 1 (every known kernel: 256 bytes) */
#define LOAD_CONTENT_MAX (16u + LOAD_REC_MAX)   /* u64 c0, u64 c1, the records */
#define MARK64         0x6A6A6A6A6A6A6A6Aull    /* pc_sample.c MARK64: a counter copy not written */
#define PC_VALUES_MAX  (2u + 8u * PC_SE_MAX + 4u * PC_GL2C_MAX)
#define PC_DESC_BYTES  16u              /* pc_sample.c PCS1_DESC: block, select, gfx_index, lo_reg */
/* COMPUTE_PERFCOUNT_ENABLE (SH register 0xB82C: mesa amdgfxregs.h R_00B82C;
 * research/bc250-perfcounters-gfx1013.md section 2): never written (load_ib_check() refuses it) */
#define R_COMPUTE_PERFCOUNT_ENABLE 0xB82Cu
#define PC_EV_PERFCOUNTER_STOP 0x18u    /* navi10_enum.h; only named to refuse it outside a span */

enum { K_PM, K_GPU, K_POWER1, K_IN0, K_IN1, K_FREQ, K_QUERY, K_LOAD, K_BRACKET, K_PC, K_N };
static const char *const kind_name[K_N] = {
	"pm_metrics", "gpu_metrics", "power1_input", "in0_input", "in1_input", "debugfs freq", "debugfs query",
	"load dispatch", "bracket", "in-IB counters",
};

/* The clocked kernels --load and --soak dispatch, each with the bytes one workgroup writes at dst:
 * clk_kernels[] of clk_kernels.h (shared with alu_test --clock). A blob in the interface that is not
 * in it is refused: its destination size is not known. */
static const unsigned seq_kinds[] = { K_PM, K_POWER1, K_IN0, K_IN1, K_GPU, K_POWER1 };

/* alu.comp -DARIEL_CLOCK's argument block (alu_test.c struct alu_clock_args) */
struct alu_clock_args {
	struct alu_args base;
	uint32_t pad;
	uint64_t rec;
} __attribute__((packed));
_Static_assert(sizeof(struct alu_clock_args) == 32, "alu clock argument block");
static const unsigned win_gaps[] = { 0, 2, 5, 10, 20, 50, 100 };

static uint64_t now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/*
 * The one real path of <root>/class/drm/cardSTAR/device/<rel>. name: the file's name in the
 * messages, hint: why there may be none. 0 ok, 4 refused (reported).
 */
static int find_sysfs(const char *root, const char *rel, const char *name, const char *hint, char *out, size_t n)
{
	char pat[PATH_MAX];
	if ((size_t)snprintf(pat, sizeof pat, "%s/class/drm/card*/device/%s", root, rel) >= sizeof pat) {
		fprintf(stderr, "[error] refused: the sysfs root is too long\n");
		return 4;
	}
	glob_t g;
	int gr = glob(pat, 0, NULL, &g);
	if (gr == GLOB_NOMATCH || (gr == 0 && !g.gl_pathc)) {
		fprintf(stderr, "[error] refused: no %s %s\n", pat, hint);
		if (gr == 0)
			globfree(&g);
		return 4;
	}
	if (gr) {
		fprintf(stderr, "[error] refused: glob %s failed (%d)\n", pat, gr);
		return 4;
	}
	char first[PATH_MAX] = "";
	unsigned distinct = 0;
	int rc = 0;
	for (size_t i = 0; i < g.gl_pathc; i++) {
		char rp[PATH_MAX];
		if (!realpath(g.gl_pathv[i], rp)) {
			fprintf(stderr, "[error] refused: realpath %s: %s\n", g.gl_pathv[i], strerror(errno));
			rc = 4;
			break;
		}
		printf("[file] %s -> %s\n", g.gl_pathv[i], rp);
		if (!distinct) {
			snprintf(first, sizeof first, "%s", rp);
			distinct = 1;
		} else if (strcmp(first, rp)) {
			fprintf(stderr, "[error] refused: more than one %s (%s, %s): which device is it?\n", name, first, rp);
			rc = 4;
			break;
		}
	}
	globfree(&g);
	if (rc)
		return rc;
	snprintf(out, n, "%s", first);
	return 0;
}

/* The clock points --load and --soak take: S3's five, and S7's P + k (1003, 1504, 1995). */
static bool clock_point_ok(uint32_t p)
{
	static const uint32_t pts[] = { 1000, 1250, 1500, 1750, 2000, 1003, 1504, 1995 };
	for (unsigned i = 0; i < sizeof pts / sizeof pts[0]; i++)
		if (p == pts[i])
			return true;
	return false;
}

/* A temperature in C, digits with at most two decimals ("63", "63.5", "63.25"), as centi-C in
 * 100..CUTOFF_CC - 1 (at or above the cutoff the cutoff stops first). */
static bool parse_temp(const char *s, unsigned *cc)
{
	unsigned v = 0, n = 0, dec = 0;
	bool dot = false;
	for (; *s; s++) {
		if (*s == '.' && !dot && n) {
			dot = true;
			continue;
		}
		if (*s < '0' || *s > '9' || (!dot && n >= 3) || (dot && dec >= 2))
			return false;
		v = v * 10 + (unsigned)(*s - '0');
		if (dot)
			dec++;
		else
			n++;
	}
	if (!n || (dot && !dec))
		return false;
	for (; dec < 2; dec++)
		v *= 10;
	if (v < 100 || v >= CUTOFF_CC)
		return false;
	*cc = v;
	return true;
}

static unsigned gfx_temp(const uint8_t *pm)
{
	return (unsigned)pm[PM_GFX_TEMP] | (unsigned)pm[PM_GFX_TEMP + 1] << 8;
}

/* --once: one pread, the raw bytes to out_path (S7: then the cutoff, the file written first). */
static int run_once(const char *path, const char *out_path)
{
	printf("[cfg] %s: one pread at offset 0 of up to %u bytes, the raw bytes to %s\n", path, READ_BYTES, out_path);

	static uint8_t buf[READ_BYTES];
	const uint64_t t0 = now_ns();
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "[error] open %s: %s\n", path, strerror(errno));
		printf("[end] exit code 1\n");
		return 1;
	}
	ssize_t r = pread(fd, buf, sizeof buf, 0);
	int e = errno;
	close(fd);
	const uint64_t t1 = now_ns();
	if (r < 0) {
		fprintf(stderr, "[error] pread %s: %s\n", path, strerror(e));
		printf("[end] exit code 1\n");
		return 1;
	}
	FILE *f = fopen(out_path, "wb");
	if (!f || (r && fwrite(buf, 1, (size_t)r, f) != (size_t)r) || fclose(f)) {
		perror(out_path);
		printf("[end] exit code 1\n");
		return 1;
	}
	printf("[read] %zd bytes to %s; t0 %" PRIu64 " t1 %" PRIu64 " (CLOCK_MONOTONIC ns), t1 - t0 %.2f us\n",
	       r, out_path, t0, t1, (t1 - t0) / 1e3);
	if ((size_t)r != PM_SIZE) {
		fprintf(stderr, "[ERROR] %zd bytes, not %u (16-byte header + 244-byte SmuMetrics_t)\n", r, PM_SIZE);
		printf("[end] exit code 6\n");
		return 6;
	}
	const unsigned t = gfx_temp(buf);
	if (t >= CUTOFF_CC) {
		fprintf(stderr, "[ERROR] Current.GfxTemperature %u.%02u C, at or above the %d C cutoff\n", t / 100, t % 100,
			TELE_CUTOFF_C);
		printf("[end] exit code %d\n", EXIT_HOT);
		return EXIT_HOT;
	}
	printf("[ok] %u bytes (parse them with tools/pm_metrics_read.py %s)\n[end] exit code 0\n", PM_SIZE, out_path);
	return 0;
}

/* The PMS1 bytes, built in memory and written once at the end. */
static uint8_t *ob;
static size_t olen, ocap;
static uint32_t nrec, count[K_N];
static uint64_t first_t0, last_t1;

static void put_u32(uint8_t *p, uint32_t v)
{
	for (unsigned i = 0; i < 4; i++)
		p[i] = (uint8_t)(v >> (8 * i));
}

static void put_u64(uint8_t *p, uint64_t v)
{
	for (unsigned i = 0; i < 8; i++)
		p[i] = (uint8_t)(v >> (8 * i));
}

/* Room for n more bytes (zeroed). NULL: out of memory (reported). */
static uint8_t *ob_grow(size_t n)
{
	if (olen + n > ocap) {
		size_t c = ocap ? ocap : 65536;
		while (c < olen + n)
			c *= 2;
		uint8_t *p = realloc(ob, c);
		if (!p) {
			fprintf(stderr, "[error] out of memory for the PMS1 file (%zu bytes)\n", c);
			return NULL;
		}
		ob = p;
		ocap = c;
	}
	uint8_t *p = ob + olen;
	memset(p, 0, n);
	olen += n;
	return p;
}

/* One record: the head, the content, zeros to a multiple of 8. 0 ok, 1 out of memory. */
static int add_rec(unsigned kind, uint32_t seq, uint32_t arg, uint64_t t0, uint64_t t1, const void *c, size_t len)
{
	uint8_t *p = ob_grow(PMS1_HEAD + ((len + 7) & ~(size_t)7));
	if (!p)
		return 1;
	put_u32(p + 0, kind);
	put_u32(p + 4, (uint32_t)len);
	put_u32(p + 8, seq);
	put_u32(p + 12, arg);
	put_u64(p + 16, t0);
	put_u64(p + 24, t1);
	if (len)
		memcpy(p + PMS1_HEAD, c, len);
	if (!nrec)
		first_t0 = t0;
	last_t1 = t1;
	nrec++;
	count[kind]++;
	return 0;
}

static const char *paths[K_N];   /* the resolved file per kind (NULL: not read in this mode) */
static unsigned last_temp;      /* the last pm_metrics read's Current.GfxTemperature, centi-C */

/*
 * One sysfs read of kind (pm_metrics, gpu_metrics or a hwmon file), recorded, then checked.
 * *t1_out: its t1. 0 ok, 1 the open or the read failed (no record) or out of memory, 6 a wrong
 * size or content (recorded), 9 a pm_metrics read at or above the cutoff (recorded). Every
 * failure is reported on stderr. A pm_metrics read of 260 bytes sets last_temp.
 */
static int sample(unsigned kind, uint32_t seq, uint32_t arg, uint64_t *t1_out)
{
	static uint8_t buf[SYS_BYTES];
	const char *path = paths[kind];
	const bool text = kind != K_PM && kind != K_GPU;
	size_t n = 0;
	bool err = false;
	int e = 0;
	const uint64_t t0 = now_ns();
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "[error] open %s: %s\n", path, strerror(errno));
		return 1;
	}
	for (;;) {
		ssize_t r = pread(fd, buf + n, sizeof buf - n, (off_t)n);
		if (r < 0 && errno == EINTR)
			continue;
		if (r < 0) {
			err = true;
			e = errno;
			break;
		}
		n += (size_t)r;
		if (!text || !r || n == sizeof buf)
			break;
	}
	close(fd);
	const uint64_t t1 = now_ns();
	if (err) {
		fprintf(stderr, "[error] pread %s: %s (after %zu bytes)\n", path, strerror(e), n);
		return 1;
	}
	if (add_rec(kind, seq, arg, t0, t1, buf, n))
		return 1;
	if (t1_out)
		*t1_out = t1;
	if (kind == K_PM && n != PM_SIZE) {
		fprintf(stderr, "[ERROR] pm_metrics: %zu bytes, not %u (16-byte header + 244-byte SmuMetrics_t)\n", n, PM_SIZE);
		return 6;
	}
	if (kind == K_PM) {
		last_temp = gfx_temp(buf);
		if (last_temp >= CUTOFF_CC) {
			fprintf(stderr, "[ERROR] pm_metrics: Current.GfxTemperature %u.%02u C, at or above the %d C cutoff\n",
				last_temp / 100, last_temp % 100, TELE_CUTOFF_C);
			return EXIT_HOT;
		}
	}
	int v;
	if (text && (n < 2 || buf[n - 1] != '\n' || memchr(buf, '\n', n - 1) ||
		     !parse_int_exact((const char *)buf, n - 1, &v))) {
		fprintf(stderr, "[ERROR] %s: the content (%zu bytes) is not one decimal integer and a newline\n",
			kind_name[kind], n);
		return 6;
	}
	return 0;
}

static int stamp_mono(void *ctx, uint64_t *t)
{
	(void)ctx;
	*t = now_ns();
	return 0;
}

static const struct stamp_src mono = { stamp_mono, NULL, "CLOCK_MONOTONIC ns", 1000.0 };

/* One mid read (smuclk_common.h read_one()), recorded unless it has no content. 0 / 1 / 6 / 7. */
static int mid_read(const struct file_kind *k, unsigned kind, uint32_t seq, struct rec *r)
{
	const char *c = NULL;
	size_t n = 0;
	int rc = read_one(paths[kind], k, &mono, false, r, &c, &n);
	if (rc != 1 && add_rec(kind, seq, MID_AT_MS, r->ta, r->tb, c, n))
		return 1;
	return rc;
}

static void sleep_until_ns(uint64_t t)
{
	struct timespec ts = { .tv_sec = (time_t)(t / 1000000000ull), .tv_nsec = (long)(t % 1000000000ull) };
	while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR)
		;
}

static void stopped(const char *what, uint32_t i, int rc)
{
	fprintf(stderr, "[error] %s %u failed (exit %d): stopped, no further read\n", what, i, rc);
}

/* ---- --load (amendment 2 B1, B3) ---- */

/* The blob must be in S3b's clocked interface: alu_test.c interface_ok() in clock mode, copied
 * (checked on the parsed blob, no device needed, before the device is opened). */
static bool interface_ok(const struct ariel_shader_blob *pb, char *why, size_t n)
{
	const struct ariel_cs_desc *d = &pb->desc;
	bool kernarg = false;
	for (unsigned i = 0; i < d->abi.num_user; i++)
		kernarg |= d->abi.user[i].kind == ARIEL_CS_USER_KERNARG_PTR;
	bool sgpr_args = false;
	if (!kernarg && d->abi.num_user) {
		/* the 8 dwords of the block, in order, in s0..s7 */
		struct alu_clock_args a = { .base = { .dst = 0x0000123456789ac0ull, .iters = 77, .seed = 0x5EED, .a = ALU_A },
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

/* The row of clk_kernels[] the blob is (its name and its code's CRC-32 both), NULL if none (why set). */
static const struct clk_kernel *known_kernel(const struct ariel_shader_blob *pb, char *why, size_t n)
{
	const uint32_t crc = pb->hdr->code_crc32;
	const struct clk_kernel *k = clk_kernel_find(pb->name, crc);
	if (k)
		return k;
	snprintf(why, n, "'%s' with code CRC-32 0x%08x is not one of the known clocked kernels (alu_aco_clock, "
		 "lds_aco_clock, mem_aco_clock, each with its pinned code): its destination size is not known", pb->name, crc);
	return NULL;
}

/* One record as alu_test --clock checks it: NULL when right, else why. */
static const char *record_bad(const uint32_t *r, uint32_t wg, uint32_t iters)
{
	return r[0] != CLK_MAGIC ? "not written (magic)" :
	       r[1] != wg ? "wrong workgroup" :
	       r[2] != iters ? "iters not echoed" :
	       r[3] || r[12] || r[13] || r[14] || r[15] ? "pad not zero" :
	       u64_at(r, 8) <= u64_at(r, 4) ? "m1 <= m0" :
	       u64_at(r, 10) <= u64_at(r, 6) ? "r1 <= r0" : NULL;
}

/* The guard dwords after p that are no longer MARK. */
static uint64_t guard_changed(const void *p)
{
	const volatile uint32_t *g = p;
	uint64_t n = 0;
	for (uint64_t w = 0; w < GUARD_BYTES / 4; w++)
		n += g[w] != MARK;
	return n;
}

struct load {
	struct ariel_device d;
	bool dev_open;
	struct ariel_heap vram, dsth, upload, readback;
	struct ariel_ring ring;
	struct ariel_cs cs;
	struct ariel_alloc dst, bdst, rec, brec, ts, pcres, bpcres;   /* bpcres: --count-brackets' slot */
	const struct clk_kernel *k;
	uint32_t groups, iters;                 /* iters: the load dispatch's (--iters; --soak LOAD_ITERS) */
	uint64_t dst_bytes, rec_bytes;          /* groups x the kernel's bytes per workgroup; groups x 64 */
	bool counters;                          /* --counters: the in-IB counting of branch B */
	bool count_br;                          /* --count-brackets: each bracket in a counting window */
	bool pc_armed;                          /* a counter IB was submitted: the end IB is owed */
	struct pc_cfg pc;
	uint32_t n_values;
};

static bool ts_flushed(struct ariel_cmdbuf *cb, uint64_t addr)
{
	return ariel_cmd_release_mem(cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB,
				     RELEASE_MEM_DATA_GPU_CLOCK, addr, 0);
}

/* ---- the IBs' safety check (--counters: the design's 4.2.1 and section 11) ---- */

/* The counter spans of an IB (dword offsets into the checked buffer), in IB order. */
struct ib_spans {
	unsigned n;
	struct { unsigned a, b; enum pc_ib_kind kind; } s[3];
};

/*
 * Every IB pm_sample submits passes this before the submit (exit 12 if not; never seen unless the
 * code is wrong). ib[0..n) is the IB as recorded (with the ring's ACQUIRE_MEM at its start, before
 * the ring's fence and padding, which ariel_ring_submit() appends). Refused:
 *   - a packet that is not type 3, or runs past the end, or crosses the edge of a counter span;
 *   - CONTEXT_CONTROL anywhere (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md);
 *   - a SET_SH_REG run that covers COMPUTE_PERFCOUNT_ENABLE (0xB82C), anywhere;
 *   - outside the spans: any SET_UCONFIG_REG, an EVENT_WRITE PERFCOUNTER_START / _STOP / _SAMPLE, a
 *     COPY_DATA from a perf-counter register (so an IB without counters holds none of them);
 *   - each span not passing pc_ib_check() for its kind (pc_sample's check: only the counter
 *     registers and events, GRBM_GFX_INDEX left at broadcast, the end at DISABLE_AND_RESET);
 *   - with spans: the last span not an end span, or anything after it (the counters are left at
 *     DISABLE_AND_RESET and GRBM_GFX_INDEX at broadcast by the IB's own last packets).
 */
static bool load_ib_check(const uint32_t *ib, unsigned n, const struct ib_spans *sp, char *why, size_t wn)
{
	for (unsigned i = 0; i < n;) {
		const uint32_t h = ib[i];
		if (h >> 30 != 3u) {
			snprintf(why, wn, "dword %u: not a type-3 packet (0x%08x)", i, h);
			return false;
		}
		const uint32_t op = (h >> 8) & 0xFFu, cnt = (h >> 16) & 0x3FFFu;
		const unsigned len = h == PM4_NOP_PAD ? 1 : 2 + cnt;
		if (i + len > n) {
			snprintf(why, wn, "dword %u: packet 0x%02x runs past the IB end", i, op);
			return false;
		}
		bool in = false;
		for (unsigned k = 0; k < sp->n; k++) {
			if (i >= sp->s[k].a && i < sp->s[k].b) {
				in = true;
				if (i + len > sp->s[k].b) {
					snprintf(why, wn, "dword %u: packet 0x%02x crosses the end of counter span %u", i, op, k);
					return false;
				}
			} else if (i < sp->s[k].a && i + len > sp->s[k].a) {
				snprintf(why, wn, "dword %u: packet 0x%02x crosses the start of counter span %u", i, op, k);
				return false;
			}
		}
		const uint32_t *b = ib + i + 1;
		if (op == PC_OP_CONTEXT_CONTROL) {
			snprintf(why, wn, "dword %u: CONTEXT_CONTROL", i);
			return false;
		}
		if (op == PM4_OP_SET_SH_REG && cnt >= 1) {      /* body: the offset, then cnt registers */
			const uint32_t r0 = ARIEL_SH_REG_BASE + ((b[0] & 0xFFFFu) << 2), rl = r0 + 4u * (cnt - 1);
			if (R_COMPUTE_PERFCOUNT_ENABLE >= r0 && R_COMPUTE_PERFCOUNT_ENABLE <= rl) {
				snprintf(why, wn, "dword %u: SET_SH_REG of COMPUTE_PERFCOUNT_ENABLE (0x%05x .. 0x%05x)", i, r0,
					 rl);
				return false;
			}
		}
		if (!in && op == PC_OP_SET_UCONFIG_REG) {
			snprintf(why, wn, "dword %u: SET_UCONFIG_REG of 0x%05x outside a counter span", i,
				 PC_UCONFIG_BASE + ((b[0] & 0xFFFFu) << 2));
			return false;
		}
		if (!in && op == PC_OP_EVENT_WRITE &&
		    ((b[0] & 0x3Fu) == PC_EV_PERFCOUNTER_START || (b[0] & 0x3Fu) == PC_EV_PERFCOUNTER_STOP ||
		     (b[0] & 0x3Fu) == PC_EV_PERFCOUNTER_SAMPLE)) {
			snprintf(why, wn, "dword %u: a perf-counter EVENT_WRITE (0x%02x) outside a counter span", i, b[0] & 0x3Fu);
			return false;
		}
		if (!in && op == PC_OP_COPY_DATA && cnt >= 1 && (b[0] & 0xFu) == PC_CD_SRC_PERF) {
			snprintf(why, wn, "dword %u: a COPY_DATA from a perf-counter register outside a counter span", i);
			return false;
		}
		i += len;
	}
	for (unsigned k = 0; k < sp->n; k++) {
		char w2[160];
		if (sp->s[k].a >= sp->s[k].b || sp->s[k].b > n || (k && sp->s[k].a < sp->s[k - 1].b)) {
			snprintf(why, wn, "counter span %u [%u, %u) not inside the IB or not in order", k, sp->s[k].a, sp->s[k].b);
			return false;
		}
		if (!pc_ib_check(ib + sp->s[k].a, sp->s[k].b - sp->s[k].a, sp->s[k].kind, w2, sizeof w2)) {
			snprintf(why, wn, "counter span %u: %s", k, w2);
			return false;
		}
	}
	if (sp->n && (sp->s[sp->n - 1].kind != PC_IB_END || sp->s[sp->n - 1].b != n)) {
		snprintf(why, wn, "the IB's last packets are not the end span (DISABLE_AND_RESET, broadcast)");
		return false;
	}
	return true;
}

/* The load dispatch's IB (B1), with branch B's counters when pc is not NULL. */
struct load_ib {
	const struct ariel_cs *cs;
	uint64_t dst, rec, ts, pcres;           /* pcres: the counters' slot (cp_s, cp_e, the values) */
	uint64_t dst_bytes, rec_bytes;
	uint32_t groups, iters, seed;
	const struct pc_cfg *pc;
};

/*
 * Records the load dispatch into cb: the destination and its guard marked, the records zeroed and
 * their guard marked, c0 at ts after an L2 write-back, [the begin span], the kernel (groups
 * workgroups), CS_PARTIAL_FLUSH, c1 at ts + 8, [the sample span to pcres, the end span]. The spans
 * (the design's 4.2.1, branch B): pc_emit_begin() (DISABLE_AND_RESET, SQ_PERFCOUNTER_CTRL, the perfmon
 * clock gating inhibited, broadcast, the selects, PERFCOUNTER_START, START_COUNTING),
 * pc_emit_sample() (cp_s, PERFCOUNTER_SAMPLE, START_COUNTING | SAMPLE_ENABLE, per SE and instance the
 * copies, broadcast, cp_e), pc_emit_end() (DISABLE_AND_RESET, the gating allowed again, broadcast).
 * sp: the spans' offsets in cb. false: it did not fit.
 */
static bool load_build(struct ariel_cmdbuf *cb, const struct load_ib *p, struct ib_spans *sp)
{
	memset(sp, 0, sizeof *sp);
	bool ok = ariel_cmd_fill(cb, p->dst, p->dst_bytes + GUARD_BYTES, MARK, true);
	ok &= ariel_cmd_fill(cb, p->rec, p->rec_bytes, 0, true);
	ok &= ariel_cmd_fill(cb, p->rec + p->rec_bytes, GUARD_BYTES, MARK, true);
	ok &= ts_flushed(cb, p->ts);
	if (p->pc) {
		sp->s[0].a = cb->cdw;
		ok &= pc_emit_begin(cb, p->pc);
		sp->s[0].b = cb->cdw, sp->s[0].kind = PC_IB_BEGIN;
	}
	struct alu_clock_args a = { .base = { .dst = p->dst, .iters = p->iters, .seed = p->seed, .a = ALU_A },
				    .pad = 0, .rec = p->rec };
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	/* S3b's interface has no kernarg (interface_ok()): ariel_frame_dispatch() is exactly this */
	ok &= ariel_cs_abi_user(&p->cs->abi, &a, sizeof a, 0, user) == (int)p->cs->user_sgprs;
	ok = ok && ariel_cmd_dispatch(cb, p->cs, user, p->groups, 1, 1);
	ok &= ariel_cmd_cs_partial_flush(cb);
	ok &= ts_flushed(cb, p->ts + 8);
	if (p->pc) {
		sp->s[1].a = cb->cdw;
		ok &= pc_emit_sample(cb, p->pc, p->pcres, p->pcres + 16);
		sp->s[1].b = cb->cdw, sp->s[1].kind = PC_IB_SAMPLE;
		sp->s[2].a = cb->cdw;
		ok &= pc_emit_end(cb);
		sp->s[2].b = cb->cdw, sp->s[2].kind = PC_IB_END;
		sp->n = 3;
	}
	return ok && !cb->overflow;
}

/*
 * A bracket's IB (B3): its destination and guard marked, its record zeroed and its guard marked, the
 * kernel (1 workgroup, iters 1, seed SEED0), CS_PARTIAL_FLUSH. With pc (--count-brackets, the control
 * of amendment 3's K-b') the load IB's three spans around it: pc_emit_begin() before the dispatch,
 * pc_emit_sample() to pcres and pc_emit_end() after the flush. The dispatch as load_build()'s (S3b's
 * interface has no kernarg: ariel_frame_dispatch() is exactly ariel_cs_abi_user() and
 * ariel_cmd_dispatch()). sp: the spans' offsets in cb. false: it did not fit.
 */
static bool bracket_build(struct ariel_cmdbuf *cb, const struct ariel_cs *cs, uint64_t bdst, uint64_t brec,
			  const struct pc_cfg *pc, uint64_t pcres, struct ib_spans *sp)
{
	memset(sp, 0, sizeof *sp);
	bool ok = ariel_cmd_fill(cb, bdst, BR_DST_BYTES + GUARD_BYTES, MARK, true);
	ok &= ariel_cmd_fill(cb, brec, CLK_REC_BYTES, 0, true);
	ok &= ariel_cmd_fill(cb, brec + CLK_REC_BYTES, GUARD_BYTES, MARK, true);
	if (pc) {
		sp->s[0].a = cb->cdw;
		ok &= pc_emit_begin(cb, pc);
		sp->s[0].b = cb->cdw, sp->s[0].kind = PC_IB_BEGIN;
	}
	struct alu_clock_args a = { .base = { .dst = bdst, .iters = 1, .seed = SEED0, .a = ALU_A },
				    .pad = 0, .rec = brec };
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	ok &= ariel_cs_abi_user(&cs->abi, &a, sizeof a, 0, user) == (int)cs->user_sgprs;
	ok = ok && ariel_cmd_dispatch(cb, cs, user, 1, 1, 1);
	ok &= ariel_cmd_cs_partial_flush(cb);
	if (pc) {
		sp->s[1].a = cb->cdw;
		ok &= pc_emit_sample(cb, pc, pcres, pcres + 16);
		sp->s[1].b = cb->cdw, sp->s[1].kind = PC_IB_SAMPLE;
		sp->s[2].a = cb->cdw;
		ok &= pc_emit_end(cb);
		sp->s[2].b = cb->cdw, sp->s[2].kind = PC_IB_END;
		sp->n = 3;
	}
	return ok && !cb->overflow;
}

/* The checker on a recorded IB; 0 ok, EXIT_IB refused (reported). */
static int ib_checked(const struct ariel_cmdbuf *cb, const struct ib_spans *sp, const char *name)
{
	char why[200];
	if (!load_ib_check(cb->buf, cb->cdw, sp, why, sizeof why)) {
		fprintf(stderr, "[ERROR] the %s IB refused by load_ib_check(): %s; not submitted\n", name, why);
		return EXIT_IB;
	}
	return 0;
}

/* The device, the heaps, the loaded blob, the buffers, a one-frame ring (alu_test.c's setup). 0 ok,
 * 1, EXIT_VRAM (the destination's own VRAM heap). */
static int load_setup(struct load *L, const void *blob, size_t bsz, uint32_t reps)
{
	char err[256] = "";
	if (ariel_device_open(&L->d, NULL, true))
		return 1;
	L->dev_open = true;
	ariel_device_print(&L->d);
	if (L->counters) {
		L->pc = (struct pc_cfg){ .n_se = L->d.info.num_shader_engines, .n_gl2c = L->d.info.num_tcc_blocks,
					 .all = true, .clk_inhibit = true };
		printf("[pc] device info: num_shader_engines %u, num_tcc_blocks %u (GL2C instances)\n", L->pc.n_se,
		       L->pc.n_gl2c);
		if (!pc_cfg_ok(&L->pc)) {
			fprintf(stderr, "[error] the counts are outside 1..%u SEs / 1..%u GL2C instances: refused\n",
				PC_SE_MAX, PC_GL2C_MAX);
			return 1;
		}
		L->n_values = pc_values(&L->pc, NULL);
	}
	/* the destination alone in its own VRAM heap: its failure is named, never moved to GTT */
	if (ariel_heap_create(&L->d, &L->dsth, "dst", ARIEL_HEAP_VRAM, L->dst_bytes + GUARD_BYTES + (1u << 16), true) ||
	    !ariel_heap_alloc(&L->dsth, L->dst_bytes + GUARD_BYTES, 1u << 16, &L->dst)) {
		fprintf(stderr, "[ERROR] the destination buffer (%" PRIu64 " bytes + the %u-byte guard, %s at %u "
			"workgroups) not allocated in VRAM: not moved to GTT (that choice is the author's); nothing "
			"dispatched\n", L->dst_bytes, GUARD_BYTES, L->k->name, L->groups);
		return EXIT_VRAM;
	}
	const uint64_t pcres_bytes = L->counters ? (16u + 8ull * L->n_values + 255) & ~255ull : 0;
	if (ariel_heap_create(&L->d, &L->vram, "vram", ARIEL_HEAP_VRAM, BR_DST_BYTES + GUARD_BYTES + (2u << 20), true) ||
	    ariel_heap_create(&L->d, &L->upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2u << 20, true) ||
	    ariel_heap_create(&L->d, &L->readback, "readback", ARIEL_HEAP_GTT_READBACK,
			      (uint64_t)reps * 16 + L->rec_bytes + GUARD_BYTES + (1u << 16) + CLK_REC_BYTES + GUARD_BYTES +
			      (1u << 16) + 2 * pcres_bytes + (2u << 20), true))
		return 1;
	if (ariel_cs_load_blob(&L->cs, &L->d, &L->vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob refused by the loader: %s\n", err);
		return 1;
	}
	if (!ariel_heap_alloc(&L->vram, BR_DST_BYTES + GUARD_BYTES, 1u << 16, &L->bdst) ||
	    !ariel_heap_alloc(&L->readback, L->rec_bytes + GUARD_BYTES, 1u << 16, &L->rec) ||
	    !ariel_heap_alloc(&L->readback, CLK_REC_BYTES + GUARD_BYTES, 1u << 16, &L->brec) ||
	    !ariel_heap_alloc(&L->readback, (uint64_t)reps * 16, 256, &L->ts) ||
	    (L->counters && !ariel_heap_alloc(&L->readback, pcres_bytes, 256, &L->pcres)) ||
	    (L->count_br && !ariel_heap_alloc(&L->readback, pcres_bytes, 256, &L->bpcres)))
		return 1;
	memset(L->ts.cpu, 0, L->ts.size);
	if (ariel_ring_init(&L->ring, &L->d, &L->upload, &L->readback, 1, 64u << 10, NULL))
		return 1;
	printf("[blob] loaded: %u bytes of code, rsrc1=0x%08x rsrc2=0x%08x; GPU counter %u kHz\n", L->cs.code_bytes, L->cs.rsrc1, L->cs.rsrc2, L->d.info.gpu_counter_freq);
	printf("[dst] %s: %" PRIu64 " bytes in VRAM (%u workgroups x %u bytes) + a %u-byte guard\n", L->k->name,
	       L->dst_bytes, L->groups, L->k->dst_wg_bytes, GUARD_BYTES);
	return 0;
}

static void load_teardown(struct load *L)
{
	ariel_heap_destroy(&L->readback);
	ariel_heap_destroy(&L->upload);
	ariel_heap_destroy(&L->vram);
	ariel_heap_destroy(&L->dsth);
	if (L->dev_open)
		ariel_device_close(&L->d);
}

/*
 * A bracket (B3): t_a just before the submit of a one-workgroup dispatch (iters 1, its own records
 * region), its fence waited for, t_b; recorded as kind 8 (seq which, arg rep), then checked.
 * 0 ok, 1 setup, 2 fence, 3 record, 5 guard, 12 the IB refused.
 */
static int pc_record_slot(struct load *L, const struct ariel_alloc *slot, uint32_t seq, uint32_t rep,
			  uint32_t groups, uint64_t t0, uint64_t t1, const char *what);

static int bracket(struct load *L, uint32_t rep, uint32_t which, uint64_t *ta_out, uint64_t *tb_out)
{
	struct ariel_frame fr;
	if (ariel_ring_begin(&L->ring, &fr, TIMEOUT_NS))
		return 2;
	struct ib_spans sp;
	if (!bracket_build(&fr.cb, &L->cs, L->bdst.va, L->brec.va, L->count_br ? &L->pc : NULL,
			   L->count_br ? L->bpcres.va : 0, &sp))
		return 1;
	int crc = ib_checked(&fr.cb, &sp, "bracket");
	if (crc)
		return crc;
	if (L->count_br) {
		volatile uint64_t *v = L->bpcres.cpu;
		for (uint32_t i = 0; i < 2 + L->n_values; i++)
			v[i] = MARK64;
		L->pc_armed = true;             /* from here the end IB is owed */
	}
	const uint64_t ta = now_ns();
	if (ariel_ring_submit(&L->ring, &fr))
		return 1;
	if (ariel_ring_wait_frame(&L->ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] repetition %u bracket %u: the fence did not signal in 5 s\n", rep, which);
		return 2;
	}
	const uint64_t tb = now_ns();
	uint32_t r[CLK_REC_DW];
	memcpy(r, L->brec.cpu, sizeof r);
	if (add_rec(K_BRACKET, which, rep, ta, tb, r, sizeof r))
		return 1;
	*ta_out = ta, *tb_out = tb;
	if (L->count_br) {
		char what[48];
		snprintf(what, sizeof what, "repetition %u bracket %u", rep, which);
		int prc = pc_record_slot(L, &L->bpcres, which, rep, 1, ta, tb, what);
		if (prc)
			return prc;
	}
	uint64_t g = guard_changed((const uint8_t *)L->brec.cpu + CLK_REC_BYTES) +
		     guard_changed((const uint8_t *)L->bdst.cpu + BR_DST_BYTES);
	if (g) {
		fprintf(stderr, "[ERROR] repetition %u bracket %u: %" PRIu64 " guard dwords changed: out-of-bounds write\n",
			rep, which, g);
		return 5;
	}
	const char *why = record_bad(r, 0, 1);
	if (why) {
		fprintf(stderr, "[ERROR] repetition %u bracket %u: its record %s (dwords 0x%08x 0x%08x 0x%08x 0x%08x)\n",
			rep, which, why, r[0], r[1], r[2], r[3]);
		return 3;
	}
	return 0;
}

static uint32_t load_seq;               /* the pair sequences, counted across repetitions */
static volatile sig_atomic_t stop_sig;  /* --counters: SIGINT / SIGTERM seen */

static void on_signal(int s)
{
	(void)s;
	stop_sig = 1;
}

/* G ms in 1 ms steps, the fence checked after each; true when it was seen (*t1: the stamp). */
static bool gap_watch(struct load *L, const struct ariel_frame *fr, uint32_t gap_ms, uint64_t *t1)
{
	for (uint32_t g = 0; g < gap_ms; g++) {
		sleep_ms(1);
		if (ariel_ring_frame_done(&L->ring, fr)) {
			*t1 = now_ns();
			return true;
		}
	}
	return false;
}

/*
 * The load dispatch's IB (B1, load_build()), checked by load_ib_check() and submitted; with
 * --counters the counter slot is filled with MARK64 first. 0 ok, 1 setup, 2 no frame free in 5 s,
 * 12 the IB refused.
 */
static int load_submit(struct load *L, struct ariel_frame *fr, uint64_t t, uint32_t seed)
{
	if (ariel_ring_begin(&L->ring, fr, TIMEOUT_NS))
		return 2;
	const struct load_ib p = { .cs = &L->cs, .dst = L->dst.va, .rec = L->rec.va, .ts = t,
				   .pcres = L->counters ? L->pcres.va : 0, .dst_bytes = L->dst_bytes,
				   .rec_bytes = L->rec_bytes, .groups = L->groups, .iters = L->iters, .seed = seed,
				   .pc = L->counters ? &L->pc : NULL };
	struct ib_spans sp;
	if (!load_build(&fr->cb, &p, &sp))
		return 1;
	int crc = ib_checked(&fr->cb, &sp, "load");
	if (crc)
		return crc;
	if (L->counters) {
		volatile uint64_t *v = L->pcres.cpu;
		for (uint32_t i = 0; i < 2 + L->n_values; i++)
			v[i] = MARK64;
		L->pc_armed = true;             /* from here the end IB is owed */
	}
	if (ariel_ring_submit(&L->ring, fr))
		return 1;
	return 0;
}

/*
 * --counters: the end IB (pc_emit_end(): DISABLE_AND_RESET, the perfmon clock gating allowed again,
 * broadcast) in its own frame, checked, its fence waited for. Sent after the last repetition and on
 * every exit after a counter IB was submitted (a failure, a fence not seen, SIGINT / SIGTERM); each
 * load IB already ends with the same packets, so this one is the second guard. 0 ok, EXIT_PC_END.
 */
static int send_end(struct load *L)
{
	struct ariel_frame fr;
	int rc = ariel_ring_begin(&L->ring, &fr, TIMEOUT_NS) ? 2 : 0;
	if (!rc) {
		struct ib_spans sp = { .n = 1 };
		sp.s[0].a = fr.cb.cdw;
		rc = pc_emit_end(&fr.cb) && !fr.cb.overflow ? 0 : 1;
		sp.s[0].b = fr.cb.cdw, sp.s[0].kind = PC_IB_END;
		if (!rc)
			rc = ib_checked(&fr.cb, &sp, "end");
		if (!rc)
			rc = ariel_ring_submit(&L->ring, &fr) ? 1 : 0;
		if (!rc)
			rc = ariel_ring_wait_frame(&L->ring, &fr, TIMEOUT_NS) ? 2 : 0;
	}
	if (!rc) {
		printf("[pc] end IB done: CP_PERFMON_CNTL DISABLE_AND_RESET, RLC_PERFMON_CLK_CNTL 0, GRBM_GFX_INDEX broadcast\n");
		L->pc_armed = false;
		return 0;
	}
	fprintf(stderr, "[ERROR] the end IB %s: the counters may be left counting and GRBM_GFX_INDEX not at "
		"broadcast (unless the last load IB's own end packets ran); tell the author, read the kernel log\n",
		rc == 2 ? "fence not seen in 5 s" : "was not submitted");
	return EXIT_PC_END;
}

/*
 * A finished load dispatch checked as alu_test --clock: the guards (5), c0 < c1 both written (3),
 * every record of recs (groups x 64 bytes) right (3). what and n name it in the messages. 0 ok.
 */
static int load_verify(struct load *L, const char *what, uint32_t n, const uint8_t *recs, uint64_t c0, uint64_t c1)
{
	uint64_t g = guard_changed((const uint8_t *)L->rec.cpu + L->rec_bytes) +
		     guard_changed((const uint8_t *)L->dst.cpu + L->dst_bytes);
	if (g) {
		fprintf(stderr, "[ERROR] %s %u: %" PRIu64 " guard dwords changed: out-of-bounds write\n", what, n, g);
		return 5;
	}
	if (!c0 || !c1 || c0 >= c1) {
		fprintf(stderr, "[ERROR] %s %u: timestamps c0 %" PRIu64 " c1 %" PRIu64 " not written or not in order\n",
			what, n, c0, c1);
		return 3;
	}
	uint32_t bad = 0, first = 0;
	const char *fwhy = NULL;
	for (uint32_t wg = 0; wg < L->groups; wg++) {
		uint32_t r[CLK_REC_DW];
		memcpy(r, recs + (size_t)wg * CLK_REC_BYTES, sizeof r);
		const char *why = record_bad(r, wg, L->iters);
		if (why && !bad++)
			first = wg, fwhy = why;
	}
	if (bad) {
		fprintf(stderr, "[ERROR] %s %u: %u of %u records wrong; first record %u: %s\n", what, n, bad, L->groups,
			first, fwhy);
		return 3;
	}
	return 0;
}

/* The kind 9 header and descriptors (the same 16-byte descriptors as pc_sample's PCS1 file). */
static size_t pc_head(const struct load *L, uint8_t *p, uint32_t groups)
{
	static struct pc_desc d[PC_VALUES_MAX];
	pc_values(&L->pc, d);
	put_u32(p + 0, L->pc.n_se);
	put_u32(p + 4, L->pc.n_gl2c);
	put_u32(p + 8, L->n_values);
	put_u32(p + 12, groups);
	for (uint32_t i = 0; i < L->n_values; i++) {
		uint8_t *e = p + 16 + PC_DESC_BYTES * i;
		put_u32(e + 0, d[i].block);
		put_u32(e + 4, d[i].select);
		put_u32(e + 8, d[i].gfx_index);
		put_u32(e + 12, d[i].lo_reg);
	}
	return 16 + PC_DESC_BYTES * L->n_values;
}

/*
 * --counters: a counter slot recorded as kind 9 (seq: P for the load dispatch, the bracket's which
 * for a counted bracket; arg rep; its stamps the dispatch's or the bracket's; groups the dispatch's),
 * then checked: every copy written (none still MARK64: data check 7.2's marker per copy) and cp_s <
 * cp_e (3). Printed: GUI_ACTIVE, and WAVES and INSTS_VALU summed over the SEs.
 */
static int pc_record_slot(struct load *L, const struct ariel_alloc *slot, uint32_t seq, uint32_t rep,
			  uint32_t groups, uint64_t t0, uint64_t t1, const char *what)
{
	static uint8_t c[16 + PC_DESC_BYTES * PC_VALUES_MAX + 16 + 8 * PC_VALUES_MAX];
	size_t h = pc_head(L, c, groups);
	const volatile uint64_t *v = slot->cpu;
	uint32_t miss = 0, first = 0;
	for (uint32_t i = 0; i < 2 + L->n_values; i++) {
		const uint64_t x = v[i];
		put_u64(c + h + 8u * i, x);
		if (x == MARK64 && !miss++)
			first = i;
	}
	if (add_rec(K_PC, seq, rep, t0, t1, c, h + 16 + 8u * L->n_values))
		return 1;
	if (miss) {
		fprintf(stderr, "[ERROR] %s: %u of %u counter copies not written (first: %s %u)\n", what, miss,
			2 + L->n_values, first < 2 ? "timestamp" : "value", first < 2 ? first : first - 2);
		return 3;
	}
	const uint64_t cps = v[0], cpe = v[1];
	if (cps >= cpe) {
		fprintf(stderr, "[ERROR] %s: the counters' cp_s %" PRIu64 " not before cp_e %" PRIu64 "\n", what,
			cps, cpe);
		return 3;
	}
	uint64_t waves = 0, valu = 0;
	for (uint32_t se = 0; se < L->pc.n_se; se++)
		waves += v[2 + 2 + 8 * se + 1], valu += v[2 + 2 + 8 * se + 2];
	printf("[%s] in-IB counters: GUI_ACTIVE %" PRIu64 ", WAVES %" PRIu64 ", INSTS_VALU %" PRIu64
	       " (summed over %u SEs)\n", what, v[2 + 1], waves, valu, L->pc.n_se);
	return 0;
}

static int pc_record(struct load *L, uint32_t rep, uint32_t P, uint64_t t0, uint64_t t1)
{
	char what[32];
	snprintf(what, sizeof what, "rep %u", rep);
	return pc_record_slot(L, &L->pcres, P, rep, L->groups, t0, t1, what);
}

/*
 * The load dispatch of repetition rep (B1) with its pairs, recorded (the pairs as they are read,
 * then kind 7, then with --counters kind 9), then checked. 0 ok, 1 setup or a read failed, 2 fence,
 * 3 record or c0 / c1 or a counter copy, 5 guard, 6 a malformed read, 9 the cutoff, 12 the IB refused.
 */
static int load_dispatch(struct load *L, uint32_t rep, uint32_t P, uint32_t gap_ms)
{
	struct ariel_frame fr;
	int src = load_submit(L, &fr, L->ts.va + (uint64_t)rep * 16, SEED0 + rep);
	if (src)
		return src;
	const uint64_t t0 = now_ns();
	uint64_t t1 = 0;
	uint32_t nseq = 0;
	int rc = 0;
	bool done = false;
	while (!done && !rc) {
		for (unsigned j = 0; j < sizeof seq_kinds / sizeof seq_kinds[0]; j++)
			if ((rc = sample(seq_kinds[j], load_seq, rep, NULL))) {
				fprintf(stderr, "[error] the %s read of sequence %u (repetition %u) failed (exit %d): stopped, "
					"no further read\n", kind_name[seq_kinds[j]], load_seq, rep, rc);
				break;
			}
		if (rc)
			break;
		load_seq++, nseq++;
		if (ariel_ring_frame_done(&L->ring, &fr)) {
			t1 = now_ns();
			done = true;
		} else if (gap_watch(L, &fr, gap_ms, &t1)) {
			done = true;
		} else if (now_ns() - t0 > TIMEOUT_NS) {
			fprintf(stderr, "[ERROR] repetition %u: the load dispatch's fence not seen in 5 s (likely a GPU hang)\n", rep);
			return 2;
		}
	}
	if (!done) {    /* a read failed: the dispatch in flight is waited for and recorded */
		if (ariel_ring_wait_frame(&L->ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] repetition %u: the load dispatch's fence did not signal in 5 s\n", rep);
			return 2;
		}
		t1 = now_ns();
	}
	static uint8_t content[LOAD_CONTENT_MAX];
	const volatile uint64_t *c = (const volatile uint64_t *)((const uint8_t *)L->ts.cpu + (uint64_t)rep * 16);
	const uint64_t c0 = c[0], c1 = c[1];
	memcpy(content, &c0, 8);
	memcpy(content + 8, &c1, 8);
	memcpy(content + 16, L->rec.cpu, L->rec_bytes);
	if (add_rec(K_LOAD, P, rep, t0, t1, content, 16 + L->rec_bytes))
		return 1;
	printf("[rep %u] load dispatch: submit to fence seen %.3f ms, c1 - c0 %.3f ms, %u sequences\n", rep,
	       (t1 - t0) / 1e6, c1 > c0 ? ariel_gpu_ticks_to_ns(&L->d, c1 - c0) / 1e6 : 0.0, nseq);
	int prc = L->counters ? pc_record(L, rep, P, t0, t1) : 0;
	if (rc)
		return rc;
	if (prc)
		return prc;
	return load_verify(L, "repetition", rep, content + 16, c0, c1);
}

/* Every repetition: a bracket, the load dispatch with its pairs, a bracket. The first failure stops;
 * with --counters a signal stops before the next repetition (EXIT_SIGNAL). */
static int run_load(struct load *L, uint32_t P, uint32_t reps, uint32_t gap_ms)
{
	for (uint32_t k = 0; k < reps; k++) {
		if (stop_sig) {
			fprintf(stderr, "[error] stopped by a signal before repetition %u: nothing further dispatched\n", k);
			return EXIT_SIGNAL;
		}
		uint64_t ta0, tb0, ta1, tb1;
		int rc = bracket(L, k, 0, &ta0, &tb0);
		if (!rc)
			rc = load_dispatch(L, k, P, gap_ms);
		if (!rc)
			rc = bracket(L, k, 1, &ta1, &tb1);
		if (rc) {
			fprintf(stderr, "[error] repetition %u failed (exit %d): stopped, nothing further read or dispatched\n", k, rc);
			return rc;
		}
		printf("[rep %u] brackets %.1f us and %.1f us wide\n", k, (tb0 - ta0) / 1e3, (tb1 - ta1) / 1e3);
	}
	printf("[ok] %u repetitions: every record written and right, c0 < c1, every guard intact%s\n", reps,
	       L->counters ? ", every counter copy written" : "");
	return 0;
}

/*
 * --soak (S7, the characterization's 4.4 and 5.1): load dispatches back to back, pm_metrics read
 * k at start + k s between the 1 ms fence polls (kind 0, seq k, arg the dispatches completed);
 * after read secs, or the first read at or above above_cc (until), nothing further read or
 * dispatched: the dispatch in flight waited for and checked. Each dispatch checked, nothing of it
 * kept. 0 ok, 1, 2 fence, 3, 5, 6, 9; 8 until and read secs still below above_cc.
 */
static int run_soak(struct load *L, uint32_t secs, bool until, unsigned above_cc)
{
	volatile uint64_t *c = (volatile uint64_t *)L->ts.cpu;
	const uint64_t start = now_ns();
	uint32_t k = 0, n = 0;
	bool stop = false, reached = false;
	int rc = 0;
	while (!stop) {
		c[0] = 0, c[1] = 0;             /* the previous fence seen: the slot is idle */
		struct ariel_frame fr;
		int src = load_submit(L, &fr, L->ts.va, SEED0 + n);
		if (src) {
			fprintf(stderr, "[error] dispatch %u not submitted (exit %d): stopped\n", n, src);
			return src;
		}
		const uint64_t t0 = now_ns();
		for (;;) {
			if (!rc && !stop && now_ns() >= start + (uint64_t)k * SECOND_NS) {
				if ((rc = sample(K_PM, k, n, NULL))) {
					stopped("pm_metrics read", k, rc);
				} else if (until && last_temp >= above_cc) {
					printf("[ok] read %u: Current.GfxTemperature %u.%02u C, at or above %u.%02u C after %u "
					       "dispatches: stopping\n", k, last_temp / 100, last_temp % 100, above_cc / 100,
					       above_cc % 100, n);
					stop = reached = true;
				} else if (k >= secs) {
					stop = true;
				}
				k++;
			}
			if (ariel_ring_frame_done(&L->ring, &fr))
				break;
			if (now_ns() - t0 > TIMEOUT_NS) {
				fprintf(stderr, "[ERROR] dispatch %u: the fence not seen in 5 s (likely a GPU hang)\n", n);
				return 2;
			}
			sleep_ms(1);
		}
		if (rc) {               /* a read failed: the dispatch in flight waited for, not checked */
			fprintf(stderr, "[error] dispatch %u waited for, not checked: nothing further dispatched\n", n);
			return rc;
		}
		const uint64_t c0 = c[0], c1 = c[1];
		if ((rc = load_verify(L, "dispatch", n, L->rec.cpu, c0, c1))) {
			fprintf(stderr, "[error] dispatch %u failed (exit %d): stopped, nothing further read or dispatched\n",
				n, rc);
			return rc;
		}
		n++;
	}
	printf("[soak] %u dispatches in %.3f s, %u reads, the last at %u.%02u C\n", n, (now_ns() - start) / 1e9, k,
	       last_temp / 100, last_temp % 100);
	if (until && !reached) {
		fprintf(stderr, "[ERROR] read %u (%u s) still below %u.%02u C: the state not reached\n", k - 1, secs,
			above_cc / 100, above_cc % 100);
		return EXIT_STATE;
	}
	printf("[ok] every dispatch: every record written and right, c0 < c1, every guard intact\n");
	return 0;
}

/*
 * --record secs (wait false) and --wait-temp below below_cc --cap secs (wait true), GPU idle:
 * pm_metrics read k at start + k s, k = 0..secs (kind 0, seq k, arg 0); --wait-temp ends after the
 * first read at or below below_cc. 0 ok, 1, 6, 9; 8 the cap reached above below_cc.
 */
static int run_idle(uint32_t secs, bool wait, unsigned below_cc)
{
	const uint64_t start = now_ns();
	for (uint32_t k = 0; k <= secs; k++) {
		if (k)
			sleep_until_ns(start + (uint64_t)k * SECOND_NS);
		int rc = sample(K_PM, k, 0, NULL);
		if (rc) {
			stopped("pm_metrics read", k, rc);
			return rc;
		}
		if (wait && last_temp <= below_cc) {
			printf("[ok] read %u: Current.GfxTemperature %u.%02u C, at or below %u.%02u C\n", k, last_temp / 100,
			       last_temp % 100, below_cc / 100, below_cc % 100);
			return 0;
		}
	}
	if (wait) {
		fprintf(stderr, "[ERROR] the cap: read %u (%u s) at %u.%02u C, still above %u.%02u C: the state not "
			"reached\n", secs, secs, last_temp / 100, last_temp % 100, below_cc / 100, below_cc % 100);
		return EXIT_STATE;
	}
	printf("[ok] %u reads, the last at %u.%02u C\n", secs + 1, last_temp / 100, last_temp % 100);
	return 0;
}

/* --check-only: the fixed fake addresses the IBs are built on (never submitted) */
#define FAKE_DST       0x0000800100000000ull
#define FAKE_REC       0x0000800000200000ull
#define FAKE_TS        0x0000800000100000ull
#define FAKE_PCRES     0x0000800000110000ull
#define FAKE_CODE      0x0000800000400000ull
#define FAKE_BDST      0x0000800000500000ull
#define FAKE_BREC      0x0000800000600000ull
#define FAKE_BPCRES    0x0000800000120000ull

static void dump_ib(const char *name, const uint32_t *w, unsigned n)
{
	printf("ib %s %u", name, n);
	for (unsigned i = 0; i < n; i++)
		printf(" %08x", w[i]);
	printf("\n");
}

/* The span's first SET_UCONFIG_REG / EVENT_WRITE matching (reg or event, value); its dword index or -1. */
static int find_pkt(const uint32_t *w, unsigned a, unsigned b, uint32_t op, uint32_t first, bool last)
{
	int at = -1;
	for (unsigned i = a; i + 1 < b;) {
		const uint32_t h = w[i], len = h == PM4_NOP_PAD ? 1 : 2 + ((h >> 16) & 0x3FFFu);
		if (((h >> 8) & 0xFFu) == op && w[i + 1] == first) {
			at = (int)i;
			if (!last)
				break;
		}
		i += len;
	}
	return at;
}

/*
 * --check-only with --load / --soak: the load IB built on fake addresses with a stand-in for the
 * loaded kernel (the blob's user table, workgroup and RSRC words; no device), and with --counters
 * and --se / --gl2c the counter spans and the end IB; each checked by load_ib_check(). --inject puts
 * one defect in first (the check must refuse it: exit 12): cc CONTEXT_CONTROL appended, perfcount a
 * SET_SH_REG of COMPUTE_PERFCOUNT_ENABLE = 1 appended, ucfg a SET_UCONFIG_REG CP_PERFMON_CNTL =
 * START_COUNTING appended (outside a span); with the counters: event the begin span's
 * PERFCOUNTER_START made CS_PARTIAL_FLUSH, nobcast the sample span's last GRBM_GFX_INDEX write made a
 * NOP, endcntl the end span's CP_PERFMON_CNTL made START_COUNTING. --dump prints the words (no ring
 * prologue, fence or padding: those are ariel_ring_begin()'s and _submit()'s). The bracket's IB is
 * built and checked too (bracket_build(): with --count-brackets and the counters, its three spans)
 * and dumped as "bracket". 0 ok, 1, 12.
 */
static int ib_check_only(const struct ariel_shader_blob *pb, const struct clk_kernel *k, uint32_t groups,
			 uint32_t iters, bool counters, bool count_br, unsigned n_se, unsigned n_gl2c, bool dump,
			 const char *inj)
{
	static uint32_t lb[16384], eb[256], bb[1024];
	struct ariel_alloc al = { .va = 0x0000800000000000ull, .cpu = lb, .size = sizeof lb };
	struct ariel_alloc ae = { .va = 0x0000800000010000ull, .cpu = eb, .size = sizeof eb };
	struct ariel_alloc ab = { .va = 0x0000800000020000ull, .cpu = bb, .size = sizeof bb };
	struct ariel_cs cs;
	memset(&cs, 0, sizeof cs);
	cs.va = FAKE_CODE, cs.user_sgprs = pb->desc.user_sgprs, cs.abi = pb->desc.abi, cs.num_se = n_se ? n_se : 1;
	memcpy(cs.block, pb->desc.block, sizeof cs.block);
	cs.rsrc1 = pb->hdr->rsrc1, cs.rsrc2 = pb->hdr->rsrc2, cs.rsrc3 = pb->hdr->rsrc3;
	struct pc_cfg pc = { .n_se = n_se, .n_gl2c = n_gl2c, .all = true, .clk_inhibit = true };
	const bool pcs = counters && n_se;
	const uint64_t rec_bytes = (uint64_t)groups * CLK_REC_BYTES;
	const struct load_ib p = { .cs = &cs, .dst = FAKE_DST, .rec = FAKE_REC, .ts = FAKE_TS, .pcres = pcs ? FAKE_PCRES : 0,
				   .dst_bytes = (uint64_t)groups * k->dst_wg_bytes, .rec_bytes = rec_bytes,
				   .groups = groups, .iters = iters, .seed = SEED0, .pc = pcs ? &pc : NULL };
	struct ariel_cmdbuf lc, ec, bc;
	ariel_cmd_begin(&lc, &al);
	ariel_cmd_begin(&ec, &ae);
	ariel_cmd_begin(&bc, &ab);
	struct ib_spans sp, es = { .n = 1 }, bs;
	if (!load_build(&lc, &p, &sp)) {
		fprintf(stderr, "[error] the load IB did not fit its buffer\n");
		return 1;
	}
	const bool bcount = pcs && count_br;
	if (!bracket_build(&bc, &cs, FAKE_BDST, FAKE_BREC, bcount ? &pc : NULL, bcount ? FAKE_BPCRES : 0, &bs)) {
		fprintf(stderr, "[error] the bracket IB did not fit its buffer\n");
		return 1;
	}
	es.s[0].a = 0;
	if (pcs && !pc_emit_end(&ec)) {
		fprintf(stderr, "[error] the end IB did not fit its buffer\n");
		return 1;
	}
	es.s[0].b = ec.cdw, es.s[0].kind = PC_IB_END;
	if (inj) {
		const bool tail = !strcmp(inj, "cc") || !strcmp(inj, "perfcount") || !strcmp(inj, "ucfg");
		int at = -1;
		if (tail) {
			uint32_t *w = ariel_cmd_reserve(&lc, 3);
			if (!w)
				return 1;
			w[0] = !strcmp(inj, "cc") ? PM4_PKT3(PC_OP_CONTEXT_CONTROL, 1) :
			       !strcmp(inj, "perfcount") ? PM4_PKT3(PM4_OP_SET_SH_REG, 1) : PM4_PKT3(PC_OP_SET_UCONFIG_REG, 1);
			w[1] = !strcmp(inj, "cc") ? 0 : !strcmp(inj, "perfcount") ? (R_COMPUTE_PERFCOUNT_ENABLE - ARIEL_SH_REG_BASE) >> 2
										  : (PC_CP_PERFMON_CNTL - PC_UCONFIG_BASE) >> 2;
			w[2] = !strcmp(inj, "cc") ? 0 : 1;
			at = 0;
		} else if (pcs && !strcmp(inj, "event")) {
			if ((at = find_pkt(lb, sp.s[0].a, sp.s[0].b, PC_OP_EVENT_WRITE, PC_EV_PERFCOUNTER_START, false)) >= 0)
				lb[at + 1] = 7u | (4u << 8);            /* CS_PARTIAL_FLUSH, EVENT_INDEX 4 */
		} else if (pcs && !strcmp(inj, "nobcast")) {
			if ((at = find_pkt(lb, sp.s[1].a, sp.s[1].b, PC_OP_SET_UCONFIG_REG,
					   (PC_GRBM_GFX_INDEX - PC_UCONFIG_BASE) >> 2, true)) >= 0)
				lb[at] = PM4_PKT3(PC_OP_NOP, 1), lb[at + 1] = 0, lb[at + 2] = 0;
		} else if (pcs && !strcmp(inj, "endcntl")) {
			if ((at = find_pkt(lb, sp.s[2].a, sp.s[2].b, PC_OP_SET_UCONFIG_REG,
					   (PC_CP_PERFMON_CNTL - PC_UCONFIG_BASE) >> 2, false)) >= 0)
				lb[at + 2] = PC_PERFMON_START_COUNTING;
		}
		if (at < 0) {
			fprintf(stderr, "[error] --inject %s: not applied (cc, perfcount, ucfg; with the counters also event, "
				"nobcast, endcntl)\n", inj);
			return 1;
		}
	}
	int rc = ib_checked(&lc, &sp, "load");
	if (!rc && pcs)
		rc = ib_checked(&ec, &es, "end");
	if (!rc)
		rc = ib_checked(&bc, &bs, "bracket");
	if (inj) {
		if (rc == EXIT_IB)
			return EXIT_IB;
		fprintf(stderr, "[error] --inject %s: the defect was not refused\n", inj);
		return 1;
	}
	if (rc)
		return rc;
	printf("[ib] check-only: the load IB (%u workgroups, iters %u%s) %u dwords%s; every IB passed "
	       "load_ib_check(); nothing submitted\n", groups, iters, pcs ? ", with the counters" : "", lc.cdw,
	       pcs ? ", the end IB" : counters ? " (the counter spans not built: no --se / --gl2c)" : "");
	if (pcs)
		printf("[ib] the counter spans at dwords [%u, %u) begin, [%u, %u) sample, [%u, %u) end; %u SEs, %u GL2C, "
		       "%u values\n", sp.s[0].a, sp.s[0].b, sp.s[1].a, sp.s[1].b, sp.s[2].a, sp.s[2].b, n_se, n_gl2c,
		       pc_values(&pc, NULL));
	printf("[ib] the bracket IB (1 workgroup, iters 1) %u dwords%s\n", bc.cdw,
	       bcount ? ", with the counter spans (--count-brackets)" : "");
	if (dump) {
		dump_ib("load", lb, lc.cdw);
		if (pcs)
			dump_ib("end", eb, ec.cdw);
		dump_ib("bracket", bb, bc.cdw);
		printf("va dst 0x%016" PRIx64 " rec 0x%016" PRIx64 " ts 0x%016" PRIx64 " pcres 0x%016" PRIx64
		       " code 0x%016" PRIx64 " groups %u iters %u dst_bytes %" PRIu64 " rec_bytes %" PRIu64
		       " bdst 0x%016" PRIx64 " brec 0x%016" PRIx64 " bpcres 0x%016" PRIx64 "\n",
		       (uint64_t)FAKE_DST, (uint64_t)FAKE_REC, (uint64_t)FAKE_TS, pcs ? (uint64_t)FAKE_PCRES : 0,
		       (uint64_t)FAKE_CODE, groups, iters, p.dst_bytes, rec_bytes, (uint64_t)FAKE_BDST,
		       (uint64_t)FAKE_BREC, bcount ? (uint64_t)FAKE_BPCRES : 0);
	}
	return 0;
}

static void usage(const char *p)
{
	printf("usage: %s --once --out FILE [--sysfs-root DIR]\n"
	       "       %s --pairs N --gap-ms G --out FILE [--sysfs-root DIR]   (N 1..%u, G 0..%u)\n"
	       "       %s --window [--mid-read freq|query [--debugfs-root DIR]] --out FILE [--sysfs-root DIR]\n"
	       "       %s --load P --reps N --gap-ms G --blob FILE [--groups 4096|8192] [--iters 32768|65536|131072]\n"
	       "                [--counters [--count-brackets]] --out FILE [--sysfs-root DIR]\n"
	       "       %s --load P --reps N --gap-ms G --blob FILE [--groups G] [--iters N]\n"
	       "                [--counters [--count-brackets] [--se N --gl2c M]]\n"
	       "                (--check-only [--dump] [--inject KIND] | --expect-refusal)\n"
	       "                (P 1000|1250|1500|1750|2000 or 1003|1504|1995, N 1..%u, G 0..%u)\n"
	       "       %s --soak P --seconds S [--until-above T] --blob FILE [--groups G] --out FILE [--sysfs-root DIR]\n"
	       "       %s --soak P --seconds S [--until-above T] --blob FILE [--groups G] (--check-only | --expect-refusal)\n"
	       "                (P as --load's, S 1..%u, T in C 1..84.99)\n"
	       "       %s --wait-temp below T --cap S --out FILE [--sysfs-root DIR]   (S 1..%u)\n"
	       "       %s --record S --out FILE [--sysfs-root DIR]   (S 1..%u)\n",
	       p, p, PAIRS_MAX, GAP_MS_MAX, p, p, p, LOAD_REPS_MAX, GAP_MS_MAX, p, p, SOAK_S_MAX, p, TEMP_S_MAX, p,
	       TEMP_S_MAX);
}

#define REFUSE(...) do { fprintf(stderr, "[error] refused: " __VA_ARGS__); fputc('\n', stderr); \
			 printf("[end] exit code 1\n"); return 1; } while (0)
#define END(rc) do { printf("[end] exit code %d\n", rc); return rc; } while (0)

int main(int argc, char **argv)
{
	const char *out_path = NULL, *root = SYSFS_ROOT, *droot = NULL, *mid_opt = NULL, *blob_path = NULL;
	bool once = false, pairs = false, window = false, gap_given = false, load = false, reps_given = false;
	bool check_only = false, expect_refusal = false, soak = false, wait = false, record = false;
	bool secs_given = false, until = false, cap_given = false, counters = false, dump = false, count_br = false;
	uint32_t n_pairs = 0, gap_ms = 0, load_p = 0, reps = 0, secs = 0, cap = 0, rec_s = 0;
	uint32_t groups = LOAD_GROUPS, n_se = 0, n_gl2c = 0, iters = LOAD_ITERS;
	bool groups_given = false, iters_given = false;
	const char *inj = NULL;
	unsigned until_cc = 0, below_cc = 0;
	static const struct option lo[] = {
		{ "once", no_argument, 0, 'o' },
		{ "out", required_argument, 0, 'O' },
		{ "sysfs-root", required_argument, 0, 'r' },
		{ "pairs", required_argument, 0, 'p' },
		{ "gap-ms", required_argument, 0, 'g' },
		{ "window", no_argument, 0, 'w' },
		{ "mid-read", required_argument, 0, 'm' },
		{ "debugfs-root", required_argument, 0, 'd' },
		{ "load", required_argument, 0, 'X' },
		{ "reps", required_argument, 0, 'n' },
		{ "blob", required_argument, 0, 'b' },
		{ "check-only", no_argument, 0, 'K' },
		{ "expect-refusal", no_argument, 0, 'R' },
		{ "soak", required_argument, 0, 'S' },
		{ "seconds", required_argument, 0, 's' },
		{ "until-above", required_argument, 0, 'U' },
		{ "wait-temp", required_argument, 0, 'W' },
		{ "cap", required_argument, 0, 'C' },
		{ "record", required_argument, 0, 'Y' },
		{ "groups", required_argument, 0, 'G' },
		{ "iters", required_argument, 0, 'I' },
		{ "counters", no_argument, 0, 'P' },
		{ "count-brackets", no_argument, 0, 'B' },
		{ "se", required_argument, 0, 'E' },
		{ "gl2c", required_argument, 0, 'L' },
		{ "dump", no_argument, 0, 'D' },
		{ "inject", required_argument, 0, 'J' },
		{ 0, 0, 0, 0 },
	};
	int c, li = -1;
	opterr = 0;
	while ((c = getopt_long(argc, argv, "", lo, &li)) != -1) {
		switch (c) {
		case 'o': once = true; break;
		case 'O': out_path = optarg; break;
		case 'r': root = optarg; break;
		case 'p':
			if (!parse_u32(optarg, &n_pairs) || n_pairs < 1 || n_pairs > PAIRS_MAX)
				REFUSE("--pairs '%s': a decimal count in 1..%u", optarg, PAIRS_MAX);
			pairs = true;
			break;
		case 'g':
			if (!parse_u32(optarg, &gap_ms) || gap_ms > GAP_MS_MAX)
				REFUSE("--gap-ms '%s': a decimal count in 0..%u", optarg, GAP_MS_MAX);
			gap_given = true;
			break;
		case 'w': window = true; break;
		case 'm': mid_opt = optarg; break;
		case 'd': droot = optarg; break;
		case 'X':
			if (!parse_u32(optarg, &load_p) || !clock_point_ok(load_p))
				REFUSE("--load '%s': the clock point, 1000, 1250, 1500, 1750 or 2000, or 1003, 1504, 1995", optarg);
			load = true;
			break;
		case 'S':
			if (!parse_u32(optarg, &load_p) || !clock_point_ok(load_p))
				REFUSE("--soak '%s': the clock point, 1000, 1250, 1500, 1750 or 2000, or 1003, 1504, 1995", optarg);
			soak = true;
			break;
		case 's':
			if (!parse_u32(optarg, &secs) || secs < 1 || secs > SOAK_S_MAX)
				REFUSE("--seconds '%s': a decimal count in 1..%u", optarg, SOAK_S_MAX);
			secs_given = true;
			break;
		case 'U':
			if (!parse_temp(optarg, &until_cc))
				REFUSE("--until-above '%s': a temperature in C below the %d C cutoff, at most two decimals (1..84.99)", optarg,
				       TELE_CUTOFF_C);
			until = true;
			break;
		case 'W':
			/* "--wait-temp below T": the word, then T as the next argument */
			if (strcmp(optarg, "below"))
				REFUSE("--wait-temp '%s': only 'below T'", optarg);
			if (optind >= argc || !parse_temp(argv[optind], &below_cc))
				REFUSE("--wait-temp below '%s': a temperature in C below the %d C cutoff, at most two decimals (1..84.99)",
				       optind < argc ? argv[optind] : "", TELE_CUTOFF_C);
			optind++;
			wait = true;
			break;
		case 'C':
			if (!parse_u32(optarg, &cap) || cap < 1 || cap > TEMP_S_MAX)
				REFUSE("--cap '%s': a decimal count in 1..%u", optarg, TEMP_S_MAX);
			cap_given = true;
			break;
		case 'Y':
			if (!parse_u32(optarg, &rec_s) || rec_s < 1 || rec_s > TEMP_S_MAX)
				REFUSE("--record '%s': a decimal count in 1..%u", optarg, TEMP_S_MAX);
			record = true;
			break;
		case 'n':
			if (!parse_u32(optarg, &reps) || reps < 1 || reps > LOAD_REPS_MAX)
				REFUSE("--reps '%s': a decimal count in 1..%u", optarg, LOAD_REPS_MAX);
			reps_given = true;
			break;
		case 'b': blob_path = optarg; break;
		case 'G':
			if (!parse_u32(optarg, &groups) || (groups != LOAD_GROUPS && groups != LOAD_GROUPS_2))
				REFUSE("--groups '%s': %u or %u (the two grids of the characterization's 4.2.1)", optarg,
				       LOAD_GROUPS, LOAD_GROUPS_2);
			groups_given = true;
			break;
		case 'I':
			if (!parse_u32(optarg, &iters) ||
			    (iters != LOAD_ITERS && iters != LOAD_ITERS_2 && iters != LOAD_ITERS_H))
				REFUSE("--iters '%s': %u (the default), %u (K-c's twice the bytes on one grid, the "
				       "characterization's 8.1) or %u (the K-c' third point, amendment 3)", optarg, LOAD_ITERS,
				       LOAD_ITERS_2, LOAD_ITERS_H);
			iters_given = true;
			break;
		case 'P': counters = true; break;
		case 'B': count_br = true; break;
		case 'E':
			if (!parse_u32(optarg, &n_se) || n_se < 1 || n_se > PC_SE_MAX)
				REFUSE("--se '%s': a count in 1..%u", optarg, PC_SE_MAX);
			break;
		case 'L':
			if (!parse_u32(optarg, &n_gl2c) || n_gl2c < 1 || n_gl2c > PC_GL2C_MAX)
				REFUSE("--gl2c '%s': a count in 1..%u", optarg, PC_GL2C_MAX);
			break;
		case 'D': dump = true; break;
		case 'J': inj = optarg; break;
		case 'K': check_only = true; break;
		case 'R': expect_refusal = true; break;
		default:
			usage(argv[0]);
			REFUSE("unknown or incomplete argument '%s'", argv[optind - 1]);
		}
	}
	if (optind < argc)
		REFUSE("positional argument '%s'", argv[optind]);
	if (once + pairs + window + load + soak + wait + record != 1)
		REFUSE("exactly one mode is required: --once, --pairs N, --window, --load P, --soak P, --wait-temp below T "
		       "or --record S");
	const bool cpu_only = check_only || expect_refusal;
	const bool gpu = load || soak;
	if (check_only && expect_refusal)
		REFUSE("--check-only or --expect-refusal, not both");
	if (cpu_only && !gpu)
		REFUSE("--check-only and --expect-refusal are --load's and --soak's");
	if (cpu_only && out_path)
		REFUSE("--out with --check-only / --expect-refusal: nothing is read or written");
	if (!out_path && !cpu_only)
		REFUSE("--out FILE is required");
	if ((pairs || load) != gap_given)
		REFUSE("--gap-ms G goes with --pairs N or --load P, and each needs it");
	if (load != reps_given)
		REFUSE("--reps N goes with --load P, and --load needs it");
	if (gpu != !!blob_path)
		REFUSE("--blob FILE goes with --load P or --soak P, and each needs it");
	if (soak != secs_given)
		REFUSE("--seconds S goes with --soak P, and --soak needs it");
	if (until && !soak)
		REFUSE("--until-above T is --soak's");
	if (wait != cap_given)
		REFUSE("--cap S goes with --wait-temp below T, and --wait-temp needs it");
	if (groups_given && !gpu)
		REFUSE("--groups is --load's and --soak's");
	if (iters_given && !load)
		REFUSE("--iters is --load's (--soak keeps %u)", LOAD_ITERS);
	if (iters == LOAD_ITERS_2 && groups != LOAD_GROUPS)
		REFUSE("--iters %u is --groups %u's only (K-c doubles the bytes on one grid; the 5 s fence margin "
		       "is kept for the 4096-workgroup grid)", LOAD_ITERS_2, LOAD_GROUPS);
	if (iters == LOAD_ITERS_H && groups != LOAD_GROUPS)
		REFUSE("--iters %u is --groups %u's only (the K-c' three byte points on one grid)", LOAD_ITERS_H,
		       LOAD_GROUPS);
	if (counters && !load)
		REFUSE("--counters is --load's (the in-IB counting of branch B; never with --soak)");
	if (count_br && !counters)
		REFUSE("--count-brackets is --counters' (amendment 3 D1's control: the brackets counted in their own "
		       "window)");
	if (!!n_se != !!n_gl2c)
		REFUSE("--se and --gl2c: both or neither");
	if (n_se && !(check_only && counters))
		REFUSE("--se and --gl2c are --check-only --counters' (a real run reads the counts from the device)");
	if ((dump || inj) && !check_only)
		REFUSE("--dump and --inject are --check-only's");
	const struct file_kind *mk = NULL;
	unsigned mid_kind = 0;
	if (mid_opt) {
		if (!window)
			REFUSE("--mid-read is --window's");
		for (unsigned i = 0; i < sizeof kinds / sizeof kinds[0]; i++)
			if (!strcmp(mid_opt, kinds[i].opt)) {
				mk = &kinds[i];
				mid_kind = K_FREQ + i;  /* 5 freq, 6 query */
			}
		if (!mk)
			REFUSE("--mid-read '%s': freq or query", mid_opt);
	}
	if (droot && !mid_opt)
		REFUSE("--debugfs-root is --mid-read's");
	if (!droot)
		droot = DEBUGFS_ROOT;

	/* --load, --soak: the blob first, parsed and its interface checked on the CPU, before anything else */
	static uint32_t blob[16384];            /* 64 KiB, 4-byte aligned for the parser (alu_test.c) */
	size_t bsz = 0;
	const struct clk_kernel *kern = NULL;
	uint64_t dst_bytes = 0;
	if (gpu) {
		FILE *bf = fopen(blob_path, "rb");
		if (!bf) {
			fprintf(stderr, "[error] open %s: %s\n", blob_path, strerror(errno));
			END(1);
		}
		bsz = fread(blob, 1, sizeof blob, bf);
		fclose(bf);
		struct ariel_shader_blob pb;
		char err[256] = "";
		if (ariel_shader_blob_parse(blob, bsz, &pb, err, sizeof err)) {
			fprintf(stderr, "[error] blob %s refused: %s\n", blob_path, err);
			END(1);
		}
		const bool iface = interface_ok(&pb, err, sizeof err);
		kern = iface ? known_kernel(&pb, err, sizeof err) : NULL;
		if (expect_refusal) {   /* control: never opens the device, whatever the check says */
			if (kern) {
				fprintf(stderr, "[ERROR] control: the interface check accepted %s\n", blob_path);
				END(3);
			}
			printf("[ok] control: interface check refused %s (%s); nothing dispatched\n", blob_path, err);
			END(0);
		}
		if (!iface) {
			fprintf(stderr, "[error] refused: %s is not a clocked kernel's interface: %s; NOT dispatching\n",
				blob_path, err);
			END(1);
		}
		if (!kern) {
			fprintf(stderr, "[error] refused: %s: %s; NOT dispatching\n", blob_path, err);
			END(1);
		}
		dst_bytes = (uint64_t)groups * kern->dst_wg_bytes;
		printf("[dst] %s: %" PRIu64 " bytes (%u workgroups x %u bytes: %s) + a %u-byte guard, in VRAM\n",
		       kern->name, dst_bytes, groups, kern->dst_wg_bytes, kern->src, GUARD_BYTES);
		if (check_only) {
			int irc = ib_check_only(&pb, kern, groups, iters, counters, count_br, n_se, n_gl2c, dump, inj);
			if (irc)
				END(irc);
			printf("[ok] %s: a clocked kernel's interface ('%s', the 32-byte block in s0..s7), a known kernel; "
			       "the device not opened\n", blob_path, pb.name);
			END(0);
		}
		printf("[blob] %s: '%s', a clocked kernel's interface, a known kernel\n", blob_path, pb.name);
	}

	/* The file checks, before any read. */
	static char p_pm[PATH_MAX], p_gpu[PATH_MAX], p_hw[3][PATH_MAX], p_mid[PATH_MAX];
	int rc = find_sysfs(root, "pm_metrics", "pm_metrics", "(a kernel without patch 0001, or no amdgpu)", p_pm, sizeof p_pm);
	if (rc)
		END(rc);
	if (once)
		return run_once(p_pm, out_path);
	paths[K_PM] = p_pm;
	if (pairs || load) {
		static const char *const hw[3] = { "power1_input", "in0_input", "in1_input" };
		if ((rc = find_sysfs(root, "gpu_metrics", "gpu_metrics", "(no amdgpu)", p_gpu, sizeof p_gpu)))
			END(rc);
		paths[K_GPU] = p_gpu;
		for (unsigned i = 0; i < 3; i++) {
			char rel[64];
			snprintf(rel, sizeof rel, "hwmon/hwmon*/%s", hw[i]);
			if ((rc = find_sysfs(root, rel, hw[i], "(no amdgpu hwmon)", p_hw[i], sizeof p_hw[i])))
				END(rc);
			paths[K_POWER1 + i] = p_hw[i];
		}
		char d0[PATH_MAX], d1[PATH_MAX];
		for (unsigned i = 1; i < 3; i++) {
			snprintf(d0, sizeof d0, "%s", p_hw[0]);
			snprintf(d1, sizeof d1, "%s", p_hw[i]);
			if (strcmp(dirname(d0), dirname(d1))) {
				fprintf(stderr, "[error] refused: %s and %s are in two hwmon directories\n", p_hw[0], p_hw[i]);
				END(4);
			}
		}
	}
	if (mk) {
		if ((rc = find_file(droot, mk->base, p_mid, sizeof p_mid)))
			END(rc);
		paths[mid_kind] = p_mid;
	}

	FILE *out = fopen(out_path, "wb");
	if (!out) {
		fprintf(stderr, "[error] open %s for writing: %s\n", out_path, strerror(errno));
		END(1);
	}
	const uint32_t mode = load ? MODE_LOAD : soak ? MODE_SOAK : wait ? MODE_WAIT : record ? MODE_RECORD :
			      pairs ? MODE_PAIRS : mk ? MODE_WIN_MID : MODE_WINDOW;
	if (soak && until)
		printf("[cfg] --soak %u --seconds %u --until-above %u.%02u: load dispatches (%u workgroups, iters %u) back to "
		       "back, one pm_metrics read a second, until a read at or above %u.%02u C (read %u at the latest: "
		       "else exit %d); P recorded, not set here; the reads to %s\n", load_p, secs, until_cc / 100,
		       until_cc % 100, groups, LOAD_ITERS, until_cc / 100, until_cc % 100, secs, EXIT_STATE, out_path);
	else if (soak)
		printf("[cfg] --soak %u --seconds %u: load dispatches (%u workgroups, iters %u) back to back, one pm_metrics "
		       "read a second, reads 0..%u; P recorded, not set here; the reads to %s\n", load_p, secs, groups,
		       LOAD_ITERS, secs, out_path);
	else if (wait)
		printf("[cfg] --wait-temp below %u.%02u --cap %u: GPU idle, one pm_metrics read a second until one at or "
		       "below %u.%02u C (read %u at the latest: else exit %d); PMS1 to %s\n", below_cc / 100, below_cc % 100,
		       cap, below_cc / 100, below_cc % 100, cap, EXIT_STATE, out_path);
	else if (record)
		printf("[cfg] --record %u: GPU idle, one pm_metrics read a second, reads 0..%u; PMS1 to %s\n", rec_s, rec_s,
		       out_path);
	else if (load)
		printf("[cfg] --load %u --reps %u --gap-ms %u: per repetition a bracket (1 workgroup, iters 1), the "
		       "load dispatch (%u workgroups, iters %u) with --pairs' sequence and %u ms gaps until its fence, "
		       "a bracket; P recorded, not set here; PMS1 to %s\n", load_p, reps, gap_ms, groups, iters,
		       gap_ms, out_path);
	if (counters)
		printf("[cfg] --counters: in each load IB, after c0 the counters reset, selected and started, after "
		       "CS_PARTIAL_FLUSH and c1 sampled and copied, then left at DISABLE_AND_RESET (kind 9); an end IB "
		       "after the last repetition and on every exit%s\n", count_br ? "; --count-brackets: each "
		       "bracket's IB counts its own dispatch the same way (a kind 9 after each kind 8)" : "");
	else if (pairs)
		printf("[cfg] --pairs %u --gap-ms %u: per sequence pm_metrics, power1_input, in0_input, in1_input, "
		       "gpu_metrics, power1_input; PMS1 to %s\n", n_pairs, gap_ms, out_path);
	else if (mk)
		printf("[cfg] --window --mid-read %s: %u pm_metrics reads %u ms apart, one read of %s %u ms into "
		       "every gap; PMS1 to %s\n", mk->opt, MID_READS, MID_GAP_MS, mk->base, MID_AT_MS, out_path);
	else
		printf("[cfg] --window: %u pm_metrics reads, gaps 0, 2, 5, 10, 20, 50, 100 ms cycled; PMS1 to %s\n",
		       WIN_READS, out_path);

	if (!ob_grow(PMS1_HDR)) {
		fclose(out);
		END(1);
	}
	rc = 0;
	static struct load L;
	L.k = kern, L.groups = groups, L.iters = iters, L.dst_bytes = dst_bytes, L.rec_bytes = (uint64_t)groups * CLK_REC_BYTES;
	L.counters = counters;
	L.count_br = count_br;
	if (load) {
		if (counters) {         /* a signal ends the case through the end IB, as pc_sample's */
			struct sigaction sa;
			memset(&sa, 0, sizeof sa);
			sa.sa_handler = on_signal;
			sigaction(SIGINT, &sa, NULL);
			sigaction(SIGTERM, &sa, NULL);
		}
		rc = load_setup(&L, blob, bsz, reps);
		if (rc == 1)
			fprintf(stderr, "[error] the device, a heap, the blob's load or the ring not set up: nothing dispatched\n");
		else if (!rc)
			rc = run_load(&L, load_p, reps, gap_ms);
		if (L.pc_armed) {
			int e = send_end(&L);
			if (e && !rc)
				rc = e;
		}
		load_teardown(&L);
	} else if (soak) {
		rc = load_setup(&L, blob, bsz, 1);
		if (rc == 1)
			fprintf(stderr, "[error] the device, a heap, the blob's load or the ring not set up: nothing dispatched\n");
		else
			rc = run_soak(&L, secs, until, until_cc);
		load_teardown(&L);
	} else if (wait) {
		rc = run_idle(cap, true, below_cc);
	} else if (record) {
		rc = run_idle(rec_s, false, 0);
	} else if (pairs) {
		for (uint32_t i = 0; i < n_pairs && !rc; i++) {
			for (unsigned j = 0; j < sizeof seq_kinds / sizeof seq_kinds[0]; j++)
				if ((rc = sample(seq_kinds[j], i, 0, NULL))) {
					fprintf(stderr, "[error] the %s read of sequence %u failed (exit %d): stopped, no further read\n",
						kind_name[seq_kinds[j]], i, rc);
					break;
				}
			if (!rc && i + 1 < n_pairs)
				sleep_ms(gap_ms);   /* from the last read's t1 */
		}
	} else if (!mk) {
		for (uint32_t k = 0; k < WIN_READS; k++) {
			const unsigned g = k ? win_gaps[(k - 1) % (sizeof win_gaps / sizeof win_gaps[0])] : 0;
			if (k)
				sleep_ms(g);        /* from read k-1's t1 to read k's t0 */
			if ((rc = sample(K_PM, k, g, NULL))) {
				stopped("pm_metrics read", k, rc);
				break;
			}
		}
	} else {
		uint64_t prev_t1 = 0;
		for (uint32_t k = 0; k < MID_READS; k++) {
			if (k) {
				sleep_ms(MID_AT_MS);
				struct rec r;
				if ((rc = mid_read(mk, mid_kind, k, &r))) {
					stopped("mid read before pm_metrics read", k, rc);
					break;
				}
				const uint64_t took = r.tb - r.ta, end = prev_t1 + MID_GAP_MS * 1000000ull;
				if (took > MID_AT_MS * 1000000ull) {
					printf("[note] the mid read before pm_metrics read %u took %.3f ms (more than %u): "
					       "slept %u ms after it\n", k, took / 1e6, MID_AT_MS, MID_AT_MS);
					sleep_ms(MID_AT_MS);
				} else if (now_ns() >= end) {
					printf("[note] no time left of the gap before pm_metrics read %u after the mid read\n", k);
				} else {
					sleep_until_ns(end);
				}
			}
			if ((rc = sample(K_PM, k, k ? MID_GAP_MS : 0, &prev_t1))) {
				stopped("pm_metrics read", k, rc);
				break;
			}
		}
	}

	put_u32(ob + 0, PMS1_MAGIC);
	put_u32(ob + 4, counters || groups != LOAD_GROUPS || iters != LOAD_ITERS ? PMS1_VERSION_2 : PMS1_VERSION);
	put_u32(ob + 8, mode);
	put_u32(ob + 12, nrec);
	bool bad = fwrite(ob, 1, olen, out) != olen;
	if (fclose(out))
		bad = true;
	if (bad) {
		fprintf(stderr, "[error] writing %s failed\n", out_path);
		rc = 1;
	} else {
		printf("[out] %s: %u records, %zu bytes\n", out_path, nrec, olen);
	}
	printf("[sum]");
	for (unsigned i = 0; i < K_N; i++)
		if (count[i])
			printf(" %s %u,", kind_name[i], count[i]);
	printf(" %u records", nrec);
	if (nrec)
		printf(", first t0 to last t1 %.3f ms", (last_t1 - first_t0) / 1e6);
	printf("\n");
	free(ob);
	if (!rc)
		printf("[ok] every read checked%s\n", load ? ", every dispatch and bracket checked" :
		       soak ? ", every dispatch checked" : "");
	END(rc);
}
