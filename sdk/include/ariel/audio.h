/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - audio out in the PS5's port model, on the kernel's ALSA PCM.
 *
 * The console model (libSceAudioOut, sdk/PROPOSAL-audio.md): a title opens an audio out port
 * with a block length, a rate and a sample format fixed at open, and hands it one block at a
 * time. The output call blocks until the port can take the next block, so it is the title's
 * audio clock. The title never sees a sound card, a period size or an underrun.
 *
 * Here:
 *   ariel_audio_out_init()            - once per process, before any open (sceAudioOutInit).
 *   ariel_audio_out_open()            - a port (handle > 0) or an ARIEL_AUDIO_OUT_ERROR_*.
 *   ariel_audio_out_output()          - one block of 'len' frames; returns 'len' when the
 *                                       device took it. A null pointer writes nothing and
 *                                       returns 'len' at once (Kyty's reading of a null block).
 *   ariel_audio_out_set_volume()      - per channel, chosen by the bits of 'flag'.
 *   ariel_audio_out_get_port_state()  - the PS5 layout's fields, then Ariel's counters.
 *   ariel_audio_out_close()           - plays out the queued blocks (DRAIN), then closes.
 *
 * Limits (Ariel's, stated because level 3 does not give the PS5's sets):
 *   type 0 and index 0 only; one port per process (decision 3A: a second open is "port full");
 *   freq 48000 only; len 16..524288 frames and a multiple of 16; formats S16 / float, mono or
 *   stereo (the 8-channel formats are refused: the board's sink takes 2 channels).
 *
 * The device (decisions 2A, 4, 5A; docs/BOARD-FACTS/sound-titles-image.md, "Sound devices"):
 *   ARIEL_AUDIO_DEVICE="C,D" names /dev/snd/pcmC<C>D<D>p; the system (the launcher) sets it.
 *   Without it the library takes ARIEL_AUDIO_DEVICE_DEFAULT and says so on stderr.
 *   The device runs S16_LE, 2 channels, 48000 Hz, interleaved RW, period = len, and
 *   ARIEL_AUDIO_PERIODS periods (default 4, 2..32: a system setting for the board's
 *   measurement, not part of the API). Every value is pinned in SNDRV_PCM_IOCTL_HW_PARAMS and
 *   checked in the reply; nothing is left for the kernel to choose.
 *   The file is opened with O_NONBLOCK so a device in use is ARIEL_AUDIO_OUT_ERROR_BUSY, not a
 *   wait (sound/core/pcm_native.c snd_pcm_open()). O_NONBLOCK is then cleared and PREPARE
 *   copies the file's flags into the substream (snd_pcm_prepare(), snd_pcm_pre_prepare()), so
 *   the writes block (sound/core/pcm_lib.c __snd_pcm_lib_xfer() reads substream->f_flags).
 *   The stream starts when the buffer is full (start_threshold = buffer size), and stops on an
 *   empty buffer (stop_threshold = buffer size): an underrun. The library then PREPAREs, writes
 *   the rest of the block and adds 1 to 'underruns' (decision 6).
 *
 * Conversion into the device's S16 frames, in one pass with the volume:
 *   volume v in 0..32768 per channel, 32768 = unity (Kyty's value at open): s * v / 32768,
 *   rounded to nearest (half up); float samples clamped to [-1, 1], then * 32767 rounded to
 *   nearest (1.0 -> 32767, -1.0 -> -32767); a mono port feeds both channels with its channel
 *   0 volume.
 */
#ifndef ARIEL_AUDIO_H
#define ARIEL_AUDIO_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/ioctl.h>      /* _IOR / _IOW used by asound.h's request numbers */
#include <sound/asound.h>

/* Port types. Kyty accepts 0, 1, 3 and 4 and gives no names (level 3); Ariel opens 0 only.
 * The name is Ariel's. */
#define ARIEL_AUDIO_OUT_TYPE_MAIN           0

/* The 'param' formats: the PS5's numbers (level 3, Kyty Audio.cpp AudioOutOpen()). */
#define ARIEL_AUDIO_OUT_FORMAT_S16_MONO     0
#define ARIEL_AUDIO_OUT_FORMAT_S16_STEREO   1
#define ARIEL_AUDIO_OUT_FORMAT_S16_8CH      2   /* refused: 2-channel sink */
#define ARIEL_AUDIO_OUT_FORMAT_FLOAT_MONO   3
#define ARIEL_AUDIO_OUT_FORMAT_FLOAT_STEREO 4
#define ARIEL_AUDIO_OUT_FORMAT_FLOAT_8CH    5   /* refused */
#define ARIEL_AUDIO_OUT_FORMAT_S16_8CH_STD  6   /* refused */
#define ARIEL_AUDIO_OUT_FORMAT_FLOAT_8CH_STD 7  /* refused */

/* Error codes: the PS5's values (level 3, Kyty include/Emulator/Libs/Errno.h). */
#define ARIEL_AUDIO_OUT_ERROR_NOT_OPENED          ((int32_t)0x80260001u)
#define ARIEL_AUDIO_OUT_ERROR_BUSY                ((int32_t)0x80260002u)
#define ARIEL_AUDIO_OUT_ERROR_INVALID_PORT        ((int32_t)0x80260003u)
#define ARIEL_AUDIO_OUT_ERROR_INVALID_POINTER     ((int32_t)0x80260004u)
#define ARIEL_AUDIO_OUT_ERROR_PORT_FULL           ((int32_t)0x80260005u)
#define ARIEL_AUDIO_OUT_ERROR_INVALID_SIZE        ((int32_t)0x80260006u)
#define ARIEL_AUDIO_OUT_ERROR_INVALID_FORMAT      ((int32_t)0x80260007u)
#define ARIEL_AUDIO_OUT_ERROR_INVALID_SAMPLE_FREQ ((int32_t)0x80260008u)
#define ARIEL_AUDIO_OUT_ERROR_INVALID_VOLUME      ((int32_t)0x80260009u)
#define ARIEL_AUDIO_OUT_ERROR_INVALID_PORT_TYPE   ((int32_t)0x8026000Au)

#define ARIEL_AUDIO_OUT_VOLUME_UNITY    32768
#define ARIEL_AUDIO_RATE                48000u
#define ARIEL_AUDIO_DEVICE_CHANNELS     2u
#define ARIEL_AUDIO_LEN_MIN             16u
#define ARIEL_AUDIO_LEN_MAX             524288u
#define ARIEL_AUDIO_LEN_STEP            16u
#define ARIEL_AUDIO_PERIODS_DEFAULT     4u
#define ARIEL_AUDIO_PERIODS_MIN         2u
#define ARIEL_AUDIO_PERIODS_MAX         32u
#define ARIEL_AUDIO_DEVICE_DEFAULT      "0,3"   /* the board's monitor on DP-1 */

struct ariel_audio_out_output_param {
	int32_t     handle;
	const void *ptr;
};

/* The PS5 layout's fields (level 3, Kyty AudioOutPortState), same types and order; then
 * Ariel's. Kyty's values for type 0: output 1, channel = the port's channels, volume 127. */
struct ariel_audio_out_port_state {
	uint16_t output;
	uint8_t  channel;
	uint8_t  reserved1[1];
	int16_t  volume;
	uint16_t reroute_counter;
	uint64_t flag;
	uint64_t reserved2[2];
	/* Ariel */
	uint32_t underruns;          /* device underruns hidden by the library */
	uint32_t periods;            /* the device buffer, in blocks */
	uint64_t frames;             /* frames the device took since open */
};

int32_t ariel_audio_out_init(void);
int32_t ariel_audio_out_open(int32_t type, int32_t index, uint32_t len, uint32_t freq,
                             uint32_t format);
int32_t ariel_audio_out_output(int32_t handle, const void *ptr);
int32_t ariel_audio_out_set_volume(int32_t handle, uint32_t flag, const int32_t *vol);
int32_t ariel_audio_out_get_port_state(int32_t handle, struct ariel_audio_out_port_state *state);
int32_t ariel_audio_out_close(int32_t handle);

/* ---- The pieces under the calls, public for tests and tools. ---- */

/* The system calls the library makes, replaceable by a fake device in tests. Each returns
 * >= 0 or -errno. */
struct ariel_audio_sys {
	int  (*open)(void *ctx, const char *path, int flags);
	int  (*ioctl)(void *ctx, int fd, unsigned long request, void *arg);
	int  (*set_blocking)(void *ctx, int fd);     /* clear O_NONBLOCK on the file */
	int  (*close)(void *ctx, int fd);
	void *ctx;
};
/* NULL restores the real system calls. Only while no port is open. */
void ariel_audio_set_sys(const struct ariel_audio_sys *sys);

/* Bytes per frame of a port format, its channel count; 0 for a refused format. */
unsigned ariel_audio_out_format_channels(uint32_t format);
unsigned ariel_audio_out_format_bytes(uint32_t format);

/* One block of 'len' frames in 'format' -> 'len' device frames (S16 interleaved L, R).
 * vol[0], vol[1]: the left / right (or mono) volumes, 0..32768. */
void ariel_audio_out_convert(uint32_t format, const void *src, uint32_t len,
                             const int32_t vol[2], int16_t *dst);

/* The HW_PARAMS request: every mask and interval free (as the kernel's "any"), then access,
 * format, channels, rate, period size and periods pinned to one value each. */
void ariel_audio_hw_params_request(struct snd_pcm_hw_params *p, uint32_t len, uint32_t periods);
/* Whether a reply (or a request) holds exactly those values; on false, 'what' names the
 * first parameter that differs. */
bool ariel_audio_hw_params_pinned(const struct snd_pcm_hw_params *p, uint32_t len,
                                  uint32_t periods, const char **what);

/* "C,D" -> /dev/snd/pcmC<C>D<D>p; false if the text is not two numbers. */
bool ariel_audio_device_path(const char *spec, char *path, unsigned size);

#endif /* ARIEL_AUDIO_H */
