#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Project Ariel - the check of an ariel-run --perf-csv file (sdk/PROPOSAL-frame-telemetry.md step 2;
# the columns: system/libs/frame_ring.h ARIEL_FRAME_CSV_HEADER).
#
#   system/perf_csv_check.sh [--gpu] FILE
#
# --gpu (a run with the system's GPU stamps, sdk/PROPOSAL-gpu-frame-time.md step 3): at least one row
# must carry a GPU time; prints the GPU time p50 / max over those rows, and how many exceed the time
# since the previous row with a vblank count (informational, not a failure: a flip held back to a
# later vblank shortens the next interval while the GPU's busy time does not move).
#
# Checks: the header is the one frame_ring.h writes; the frame numbers follow each other with no
# gap (the drain lost nothing); flip_ns never goes back between rows with a vblank count (those timed
# by the flip event or the vblank grid; the modeset and a buffer shown again carry the CPU's time
# after the flip, a later instant); every row has 13 columns; gpu_ns and gpu_extra_ns both set or both
# empty (sdk/PROPOSAL-gpu-frame-time.md). Prints the rows, the pictures on the screen and on the vblank
# clock, the vblanks held (1, 2, 3, 4+, unknown) and the rows with a GPU time.
# Exit 0 when every check holds, 1 otherwise.
set -u
wantgpu=0
if [ "${1:-}" = --gpu ]; then wantgpu=1; shift; fi
f=${1:?usage: perf_csv_check.sh [--gpu] FILE}
[ -r "$f" ] || { echo "[perf-csv] $f: cannot read"; exit 1; }
want='frame,cpu_begin_ns,cpu_submit_ns,gpu_begin_ns,gpu_end_ns,flip_ns,vblank_seq,vblanks_held,flags,index,flip_arg,gpu_ns,gpu_extra_ns'
awk -F, -v want="$want" -v file="$f" -v wantgpu="$wantgpu" '
NR == 1 { if ($0 != want) { print "[perf-csv] bad header: " $0; bad++ } next }
{
	rows++
	if (NF != 13) { if (badnf++ < 3) print "[perf-csv] row " NR ": " NF " columns"; bad++ }
	if (($12 == "") != ($13 == "")) { if (halfgpu++ < 3) print "[perf-csv] row " NR ": one GPU column of two"; bad++ }
	if ($12 != "") {
		g[++gpu] = $12 + 0
		gx[gpu] = $13 + 0
		if ($7 != "" && counted && $12 + 0 > $6 - lastflip) over++
	}
	if (rows > 1 && $1 != last + 1) { if (gaps++ < 3) print "[perf-csv] frame " last " then " $1; bad++ }
	if ($7 != "") {
		if (counted && $6 + 0 < lastflip) { if (back++ < 3) print "[perf-csv] flip_ns goes back at frame " $1; bad++ }
		counted = 1; lastflip = $6 + 0
	}
	last = $1
	fl = $9 + 0
	if (int(fl / 2) % 2) clock++
	else if (fl % 2 && int(fl / 4) % 2) same++
	else if (fl % 2) screen++
	if ($8 == "") unknown++
	else if ($8 >= 4) h4++
	else h[$8]++
}
END {
	printf "[perf-csv] %s: %d row(s): %d on the screen, %d on the vblank clock, %d of the buffer already shown; " \
	       "vblanks held 1: %d, 2: %d, 3: %d, 4+: %d, not known %d; %d with a GPU time; %d frame gap(s)\n", file,
	       rows, screen, clock, same, h[1] + 0, h[2] + 0, h[3] + 0, h4 + 0, unknown + 0, gpu + 0, gaps + 0
	if (rows == 0) { print "[perf-csv] no rows"; bad++ }
	if (wantgpu) {
		if (gpu == 0) { print "[perf-csv] --gpu: no row with a GPU time"; bad++ }
		else {
			# insertion sorts (gpu <= a few thousand rows); the percentile rule of frame_ring.h
			for (i = 2; i <= gpu; i++) { x = g[i]; for (j = i - 1; j >= 1 && g[j] > x; j--) g[j + 1] = g[j]; g[j + 1] = x }
			for (i = 2; i <= gpu; i++) { x = gx[i]; for (j = i - 1; j >= 1 && gx[j] > x; j--) gx[j + 1] = gx[j]; gx[j + 1] = x }
			printf "[perf-csv] GPU time per frame over %d row(s): p50 %.3f ms, max %.3f ms; extra p50 %.1f us; %d " \
			       "above the time since the previous counted row\n", gpu, g[int(0.5 * (gpu - 1) + 0.5) + 1] / 1e6,
			       g[gpu] / 1e6, gx[int(0.5 * (gpu - 1) + 0.5) + 1] / 1e3, over + 0
		}
	}
	exit bad ? 1 : 0
}' "$f"
