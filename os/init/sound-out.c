// SPDX-License-Identifier: MIT
/*
 * ArielOS - sound-out: the system turns the screen's digital audio output on, once per boot.
 *
 * The board's one sound device is the GPU's HDMI/DP audio function (codec "ATI R6xx HDMI",
 * docs/BOARD-FACTS/sound-titles-image.md). Its converters only send samples to the screen while
 * the converter's DIGEN bit (Digital Converter Control 1, AC_DIG1_ENABLE) is set. In Linux 6.18
 * that bit is the ALSA control "IEC958 Playback Switch": snd_hda_create_dig_out_ctls() starts it
 * at the value read from the hardware (sound/hda/common/codec.c, AC_VERB_GET_DIGI_CONVERT_1), a
 * PCM open only writes that value back (snd_hda_spdif_ctls_assign(), from hdmi.c's PCM open), and
 * only a write of the control sets it (snd_hda_spdif_out_switch_put()). On Bazzite PipeWire's ALSA
 * profile sets it; on ArielOS nothing did: read on the board 2026-11-24 (0.4-dev), both switches
 * 0 and the converter "Digital:" without "Enabled" while the launcher's port ran, and "Enabled"
 * after the switch was written (docs/BOARD-FACTS/sound-titles-image.md).
 *
 * As on the PS5, the system owns the output and the title never configures it (the PS5's system
 * "owns the device", docs/PS5-ALIGNMENT.md, the audio port row, Kyty, level 3): this program,
 * run by the bring-up before the launcher, writes every "IEC958 Playback Switch" (iface MIXER) of
 * every card in DEVDIR (default /dev/snd) to on, through the control interface of
 * include/uapi/sound/asound.h (SNDRV_CTL_IOCTL_ELEM_LIST / _INFO / _WRITE / _READ), and reads
 * each one back. The kernel keeps the value for the rest of the boot.
 *
 *   sound-out [DEVDIR]
 * Prints one line. Exit 0: every switch found is on ("on: ..."); 2: nothing to do ("skipped:
 * no sound card" or "skipped: no IEC958 Playback Switch"); 1: a failure ("card0: ...").
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <sound/asound.h>

#define SWITCH_NAME "IEC958 Playback Switch"
#define MAX_CARDS 32
#define MAX_ELEMS 512

/* The device calls, replaced by os/image/sound-out-test.c's fake control devices. */
struct sound_out_ops {
	int (*open)(const char *path);
	int (*ioctl)(int fd, unsigned long req, void *arg);   /* 0 or -errno */
	void (*close)(int fd);
};

/* One card: every IEC958 Playback Switch on. Returns the number turned on (>= 0), or -1 with
 * the reason in err. */
static int card_on(const struct sound_out_ops *ops, int fd, unsigned card, char *err, size_t errlen,
		   char *names, size_t nameslen)
{
	static struct snd_ctl_elem_id ids[MAX_ELEMS];
	struct snd_ctl_elem_list list;
	int r, n = 0;

	memset(&list, 0, sizeof(list));
	if ((r = ops->ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list)) < 0) {
		snprintf(err, errlen, "card%u: ELEM_LIST: %s", card, strerror(-r));
		return -1;
	}
	if (list.count > MAX_ELEMS) {
		snprintf(err, errlen, "card%u: %u controls, more than %d", card, list.count, MAX_ELEMS);
		return -1;
	}
	list.space = list.count;
	list.pids = ids;
	if ((r = ops->ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list)) < 0) {
		snprintf(err, errlen, "card%u: ELEM_LIST: %s", card, strerror(-r));
		return -1;
	}
	for (unsigned i = 0; i < list.used; i++) {
		if (ids[i].iface != SNDRV_CTL_ELEM_IFACE_MIXER ||
		    strncmp((const char *)ids[i].name, SWITCH_NAME, sizeof(ids[i].name)) != 0)
			continue;
		struct snd_ctl_elem_info info;
		memset(&info, 0, sizeof(info));
		info.id = ids[i];
		if ((r = ops->ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info)) < 0) {
			snprintf(err, errlen, "card%u: %s %u: ELEM_INFO: %s", card, SWITCH_NAME, ids[i].index, strerror(-r));
			return -1;
		}
		if (info.type != SNDRV_CTL_ELEM_TYPE_BOOLEAN || info.count < 1 || info.count > 128) {
			snprintf(err, errlen, "card%u: %s %u: type %d, count %u (a boolean expected)", card,
				 SWITCH_NAME, ids[i].index, info.type, info.count);
			return -1;
		}
		struct snd_ctl_elem_value v;
		memset(&v, 0, sizeof(v));
		v.id = ids[i];
		for (unsigned c = 0; c < info.count; c++)
			v.value.integer.value[c] = 1;
		if ((r = ops->ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &v)) < 0) {
			snprintf(err, errlen, "card%u: %s %u: ELEM_WRITE: %s", card, SWITCH_NAME, ids[i].index, strerror(-r));
			return -1;
		}
		memset(&v, 0, sizeof(v));
		v.id = ids[i];
		if ((r = ops->ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v)) < 0) {
			snprintf(err, errlen, "card%u: %s %u: ELEM_READ: %s", card, SWITCH_NAME, ids[i].index, strerror(-r));
			return -1;
		}
		for (unsigned c = 0; c < info.count; c++)
			if (v.value.integer.value[c] != 1) {
				snprintf(err, errlen, "card%u: %s %u: still %ld after the write", card, SWITCH_NAME,
					 ids[i].index, v.value.integer.value[c]);
				return -1;
			}
		size_t used = strlen(names);
		snprintf(names + used, nameslen - used, "%s%u", n ? "," : "", ids[i].index);
		n++;
	}
	return n;
}

/* The whole run: one line in out, the exit code returned. */
static int sound_out(const struct sound_out_ops *ops, const char *devdir, char *out, size_t outlen)
{
	unsigned cards[MAX_CARDS];
	int ncards = 0;
	DIR *d = opendir(devdir);
	if (!d && errno != ENOENT) {   /* only a missing folder means no card */
		snprintf(out, outlen, "opendir %s: %s", devdir, strerror(errno));
		return 1;
	}
	if (d) {
		struct dirent *e;
		while ((e = readdir(d)) && ncards < MAX_CARDS) {
			unsigned c;
			char tail;
			if (sscanf(e->d_name, "controlC%u%c", &c, &tail) == 1)
				cards[ncards++] = c;
		}
		closedir(d);
	}
	if (!ncards) {
		snprintf(out, outlen, "skipped: no sound card (%s)", devdir);
		return 2;
	}
	for (int i = 1; i < ncards; i++)   /* card order, for a stable line */
		for (int j = i; j > 0 && cards[j - 1] > cards[j]; j--) {
			unsigned t = cards[j]; cards[j] = cards[j - 1]; cards[j - 1] = t;
		}
	char line[512] = "on:";
	int total = 0;
	for (int i = 0; i < ncards; i++) {
		char path[256], err[256] = "", names[128] = "";
		snprintf(path, sizeof(path), "%s/controlC%u", devdir, cards[i]);
		int fd = ops->open(path);
		if (fd < 0) {
			snprintf(out, outlen, "card%u: open %s: %s", cards[i], path, strerror(errno));
			return 1;
		}
		int n = card_on(ops, fd, cards[i], err, sizeof(err), names, sizeof(names));
		ops->close(fd);
		if (n < 0) {
			snprintf(out, outlen, "%s", err);
			return 1;
		}
		if (n) {
			size_t used = strlen(line);
			snprintf(line + used, sizeof(line) - used, " card%u %s %s", cards[i], SWITCH_NAME, names);
			total += n;
		}
	}
	if (!total) {
		snprintf(out, outlen, "skipped: no %s (%d card(s))", SWITCH_NAME, ncards);
		return 2;
	}
	snprintf(out, outlen, "%s", line);
	return 0;
}

#ifndef SOUND_OUT_NO_MAIN
static int sys_open(const char *path) { return open(path, O_RDWR | O_CLOEXEC); }
static int sys_ioctl(int fd, unsigned long req, void *arg) { return ioctl(fd, req, arg) < 0 ? -errno : 0; }
static void sys_close(int fd) { close(fd); }

int main(int argc, char **argv)
{
	static const struct sound_out_ops sys = { sys_open, sys_ioctl, sys_close };
	char out[600];
	int rc = sound_out(&sys, argc > 1 ? argv[1] : "/dev/snd", out, sizeof(out));
	puts(out);
	return rc;
}
#endif
