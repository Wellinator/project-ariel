/* SPDX-License-Identifier: MIT */
/*
 * Phase 7, sdk/PROPOSAL-audio.md step 2 (the board, no screen, no sudo): a tone through the
 * SDK's audio out port, with objective numbers next to the author's ear.
 *
 *   tone [--hz F] [--pattern lr|both] [--seconds S] [--len N] [--format s16|float|float-mono]
 *        [--volume V] [--stall-ms MS] [--max-underruns K|any] [--min-underruns K]
 *
 *   --pattern lr    2 s on the left only, 2 s on the right only, then S s on both
 *   --pattern both  S s on both
 *   --stall-ms MS   the underrun control: once, halfway through the both phase, the program
 *                   stops feeding the port for MS ms
 *   --volume V      the port volume 0..32768 for both channels (0: the silence control)
 *
 * Amplitude 0.25 of full scale (-12 dBFS). Measured over the both phase, after the first
 * buffer's worth of blocks (the stream starts when the buffer is full):
 *   rate      the device's consumption: hw_ptr from /proc/asound/card<C>/pcm<D>p/sub0/status
 *             at the start and end of the window, against CLOCK_MONOTONIC read around each
 *             reading. Judged: |rate - 48000| / 48000 <= 0.1 %. Derivation: each hw_ptr
 *             reading is taken as off by at most one period (len frames), so the window's
 *             error is 2 * len / (48000 * S): 0.018 % for len 256 and S 60; the remaining
 *             0.08 % is margin for the DP audio clock's offset (not known; a crystal's is
 *             around 0.01 %). A wrong rate (44100: -8.1 %) or a stream consuming nothing
 *             (0 Hz) is far outside. Judged only when no underrun happened: the PREPARE
 *             after an underrun sets hw_ptr back to 0, so that window reads low.
 *   interval  the mean and largest time between two output() returns; the mean should be
 *             len / 48000 (5.333 ms for 256). Recorded, not judged.
 *   underruns the port state's counter (judged with --max-underruns / --min-underruns).
 * Exit 0 = the judged numbers right; 1 = setup error; 3 = a judged number wrong.
 */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "ariel/audio.h"

static double now_s(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static char status_path[96];

/* hw_ptr of the port's device, and the time it was read (the middle of two clock reads). */
static bool read_hw_ptr(unsigned long long *hw, double *t)
{
	double t0 = now_s();
	FILE *fp = fopen(status_path, "r");
	if (!fp)
		return false;
	char line[128];
	bool ok = false;
	while (fgets(line, sizeof(line), fp))
		if (sscanf(line, "hw_ptr : %llu", hw) == 1 || sscanf(line, "hw_ptr      : %llu", hw) == 1) {
			ok = true;
			break;
		}
	fclose(fp);
	*t = (t0 + now_s()) / 2;
	return ok;
}

int main(int argc, char **argv)
{
	double hz = 440.0, seconds = 60.0;
	const char *pattern = "lr", *fmt_name = "s16";
	uint32_t len = 256;
	int32_t volume = ARIEL_AUDIO_OUT_VOLUME_UNITY;
	int stall_ms = 0;
	long max_underruns = 0, min_underruns = 0;

	for (int i = 1; i < argc; i++) {
		const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!v) { fprintf(stderr, "tone: %s needs a value\n", a); return 1; }
		if (!strcmp(a, "--hz")) hz = atof(v);
		else if (!strcmp(a, "--pattern")) pattern = v;
		else if (!strcmp(a, "--seconds")) seconds = atof(v);
		else if (!strcmp(a, "--len")) len = (uint32_t)strtoul(v, NULL, 10);
		else if (!strcmp(a, "--format")) fmt_name = v;
		else if (!strcmp(a, "--volume")) volume = (int32_t)strtol(v, NULL, 10);
		else if (!strcmp(a, "--stall-ms")) stall_ms = atoi(v);
		else if (!strcmp(a, "--max-underruns")) max_underruns = strcmp(v, "any") ? atol(v) : -1;
		else if (!strcmp(a, "--min-underruns")) min_underruns = atol(v);
		else { fprintf(stderr, "tone: unknown option %s\n", a); return 1; }
		i++;
	}
	bool lr = !strcmp(pattern, "lr");
	if (!lr && strcmp(pattern, "both")) { fprintf(stderr, "tone: --pattern lr|both\n"); return 1; }

	uint32_t format;
	if (!strcmp(fmt_name, "s16")) format = ARIEL_AUDIO_OUT_FORMAT_S16_STEREO;
	else if (!strcmp(fmt_name, "float")) format = ARIEL_AUDIO_OUT_FORMAT_FLOAT_STEREO;
	else if (!strcmp(fmt_name, "float-mono")) format = ARIEL_AUDIO_OUT_FORMAT_FLOAT_MONO;
	else { fprintf(stderr, "tone: --format s16|float|float-mono\n"); return 1; }
	if (lr && format == ARIEL_AUDIO_OUT_FORMAT_FLOAT_MONO) {
		fprintf(stderr, "tone: a mono port has no left / right: use --pattern both\n");
		return 1;
	}

	const char *dev = getenv("ARIEL_AUDIO_DEVICE");
	unsigned card = 0, devno = 3;
	if (dev && sscanf(dev, "%u,%u", &card, &devno) != 2) { fprintf(stderr, "tone: ARIEL_AUDIO_DEVICE?\n"); return 1; }
	snprintf(status_path, sizeof(status_path), "/proc/asound/card%u/pcm%up/sub0/status", card, devno);

	ariel_audio_out_init();
	int32_t h = ariel_audio_out_open(ARIEL_AUDIO_OUT_TYPE_MAIN, 0, len, ARIEL_AUDIO_RATE, format);
	if (h < 0) {
		fprintf(stderr, "tone: ariel_audio_out_open: 0x%08x\n", (unsigned)h);
		return 1;
	}
	const int32_t vol[2] = { volume, volume };
	if (ariel_audio_out_set_volume(h, 3u, vol) != 0) {
		fprintf(stderr, "tone: volume %d refused\n", volume);
		ariel_audio_out_close(h);
		return 1;
	}
	struct ariel_audio_out_port_state st;
	ariel_audio_out_get_port_state(h, &st);
	uint32_t periods = st.periods;
	printf("tone: %.1f Hz, %s, len %u, %u periods (latency up to %.1f ms), format %s, volume %d\n",
	       hz, pattern, len, periods, 1000.0 * len * periods / ARIEL_AUDIO_RATE, fmt_name, volume);

	unsigned ch = ariel_audio_out_format_channels(format);
	void *blk = malloc((size_t)len * ariel_audio_out_format_bytes(format));
	double phase = 0.0, step = 2.0 * M_PI * hz / ARIEL_AUDIO_RATE;
	uint64_t side_blocks = lr ? (uint64_t)(2.0 * ARIEL_AUDIO_RATE / len) : 0;
	uint64_t both_blocks = (uint64_t)(seconds * ARIEL_AUDIO_RATE / len);
	uint64_t total = 2 * side_blocks + both_blocks;
	uint64_t warm = 2 * side_blocks + periods + 1;      /* the window starts after this block */
	uint64_t stall_at = 2 * side_blocks + both_blocks / 2;

	double t_prev = 0, sum_iv = 0, max_iv = 0, t_win0 = 0, t_win1 = 0;
	unsigned long long hw0 = 0, hw1 = 0;
	uint64_t n_iv = 0;
	bool have0 = false, have1 = false;

	for (uint64_t b = 0; b < total; b++) {
		/* which side is on: 0 left only, 1 right only, 2 both */
		int side = b < side_blocks ? 0 : b < 2 * side_blocks ? 1 : 2;
		for (uint32_t i = 0; i < len; i++) {
			float s = (float)(0.25 * sin(phase));
			phase += step;
			if (phase > 2.0 * M_PI)
				phase -= 2.0 * M_PI;
			float l = side != 1 ? s : 0.0f, r = side != 0 ? s : 0.0f;
			if (format == ARIEL_AUDIO_OUT_FORMAT_S16_STEREO) {
				int16_t *p = blk;
				p[2 * i] = (int16_t)lrintf(l * 32767.0f);
				p[2 * i + 1] = (int16_t)lrintf(r * 32767.0f);
			} else if (ch == 2) {
				float *p = blk;
				p[2 * i] = l;
				p[2 * i + 1] = r;
			} else {
				((float *)blk)[i] = s;
			}
		}
		if (stall_ms > 0 && b == stall_at) {
			printf("tone: stall %d ms at %.2f s\n", stall_ms, (double)b * len / ARIEL_AUDIO_RATE);
			usleep((useconds_t)stall_ms * 1000);
		}
		int32_t r = ariel_audio_out_output(h, blk);
		double t = now_s();
		if (r != (int32_t)len) {
			fprintf(stderr, "tone: output returned 0x%08x at block %llu\n", (unsigned)r, (unsigned long long)b);
			ariel_audio_out_close(h);
			return 1;
		}
		if (b == warm)
			have0 = read_hw_ptr(&hw0, &t_win0);
		if (b > warm && b != stall_at) {
			double iv = t - t_prev;
			sum_iv += iv;
			n_iv++;
			if (iv > max_iv)
				max_iv = iv;
		}
		if (b + 1 == total)
			have1 = read_hw_ptr(&hw1, &t_win1);
		t_prev = t;
	}

	ariel_audio_out_get_port_state(h, &st);
	ariel_audio_out_close(h);
	free(blk);

	int rc = 0;
	if (!have0 || !have1 || t_win1 <= t_win0) {
		printf("tone: could not read %s\n", status_path);
		rc = 3;
	} else {
		double rate = (double)(hw1 - hw0) / (t_win1 - t_win0);
		double err = (rate - ARIEL_AUDIO_RATE) / ARIEL_AUDIO_RATE * 100.0;
		bool ok = fabs(err) <= 0.1;
		/* An underrun stops the device until the buffer is full again (start_threshold),
		 * and the PREPARE that clears it sets hw_ptr back to 0 on a stopped stream
		 * (pcm_lib.c snd_pcm_lib_ioctl_reset(), called from snd_pcm_do_reset()), so the
		 * window then counts only the frames after the underrun and reads low (about
		 * -50 % for a stall halfway). The rate is judged only without an underrun. */
		bool judged = st.underruns == 0;
		printf("tone: rate %.2f Hz over %.2f s (%+.4f %%, tolerance 0.1 %%) %s\n", rate,
		       t_win1 - t_win0, err, !judged ? "not judged (underruns in the window)" : ok ? "ok" : "WRONG");
		if (judged && !ok)
			rc = 3;
	}
	if (n_iv)
		printf("tone: output interval mean %.3f ms (expected %.3f), largest %.3f ms, %llu intervals\n",
		       1000.0 * sum_iv / n_iv, 1000.0 * len / ARIEL_AUDIO_RATE, 1000.0 * max_iv,
		       (unsigned long long)n_iv);
	bool u_ok = (max_underruns < 0 || (long)st.underruns <= max_underruns) &&
	            (long)st.underruns >= min_underruns;
	char maxs[24] = "any";
	if (max_underruns >= 0)
		snprintf(maxs, sizeof(maxs), "%ld", max_underruns);
	printf("tone: underruns %u (allowed %ld..%s) %s; frames %llu\n", st.underruns, min_underruns,
	       maxs, u_ok ? "ok" : "WRONG", (unsigned long long)st.frames);
	if (!u_ok)
		rc = 3;
	return rc;
}
