// SPDX-License-Identifier: MIT
/*
 * ArielOS - os/init/sound-out.c on fake control devices, offline (os/build.sh selftest, check 18).
 *
 * The fake card 0 has the board's controls (2026-11-24): two "IEC958 Playback Switch" (index 0
 * and 1, booleans, read 0 as the board's were) among other elements of the HDMI codec, with the
 * same name on another interface and a longer name that starts the same. Each case prints PASS or
 * FAIL; the exit is the number of failures.
 *
 *   sound-out-test DIR    (DIR: an empty scratch folder; the test makes the fake nodes in it)
 */
#define SOUND_OUT_NO_MAIN
#include "../init/sound-out.c"

#include <sys/stat.h>

struct elem {
	int card;
	int iface;
	const char *name;
	unsigned index;
	int type;
	unsigned count;
	long value[2];
};

static struct elem g_elems[16];
static int g_nelems;
static int g_drop_writes;    /* control: the device takes the write but keeps its value */
static int g_open_cards[8];
static int g_writes;

static void reset(void)
{
	static const struct elem board[] = {
		{ 0, SNDRV_CTL_ELEM_IFACE_PCM, "ELD", 0, SNDRV_CTL_ELEM_TYPE_BYTES, 1, { 0, 0 } },
		{ 0, SNDRV_CTL_ELEM_IFACE_MIXER, "IEC958 Playback Con Mask", 0, SNDRV_CTL_ELEM_TYPE_IEC958, 1, { 0, 0 } },
		{ 0, SNDRV_CTL_ELEM_IFACE_MIXER, "IEC958 Playback Default", 0, SNDRV_CTL_ELEM_TYPE_IEC958, 1, { 0, 0 } },
		{ 0, SNDRV_CTL_ELEM_IFACE_MIXER, "IEC958 Playback Switch", 0, SNDRV_CTL_ELEM_TYPE_BOOLEAN, 1, { 0, 0 } },
		{ 0, SNDRV_CTL_ELEM_IFACE_MIXER, "IEC958 Playback Switch", 1, SNDRV_CTL_ELEM_TYPE_BOOLEAN, 1, { 0, 0 } },
		{ 0, SNDRV_CTL_ELEM_IFACE_CARD, "IEC958 Playback Switch", 0, SNDRV_CTL_ELEM_TYPE_BOOLEAN, 1, { 0, 0 } },
		{ 0, SNDRV_CTL_ELEM_IFACE_MIXER, "IEC958 Playback Switch Extra", 0, SNDRV_CTL_ELEM_TYPE_BOOLEAN, 1, { 0, 0 } },
		{ 0, SNDRV_CTL_ELEM_IFACE_CARD, "HDMI/DP,pcm=3 Jack", 0, SNDRV_CTL_ELEM_TYPE_BOOLEAN, 1, { 1, 0 } },
	};
	g_nelems = (int)(sizeof(board) / sizeof(board[0]));
	memcpy(g_elems, board, sizeof(board));
	g_drop_writes = 0;
	g_writes = 0;
	memset(g_open_cards, 0, sizeof(g_open_cards));
}

/* fd = 100 + card */
static int fake_open(const char *path)
{
	const char *s = strrchr(path, 'C');
	int card = s ? atoi(s + 1) : -1;
	if (card < 0 || card > 7) { errno = ENOENT; return -1; }
	g_open_cards[card]++;
	return 100 + card;
}

static void fake_close(int fd) { (void)fd; }

static struct elem *find(int card, const struct snd_ctl_elem_id *id)
{
	for (int i = 0; i < g_nelems; i++)
		if (g_elems[i].card == card && g_elems[i].iface == (int)id->iface && g_elems[i].index == id->index &&
		    strcmp(g_elems[i].name, (const char *)id->name) == 0)
			return &g_elems[i];
	return NULL;
}

static int fake_ioctl(int fd, unsigned long req, void *arg)
{
	int card = fd - 100;
	if (req == SNDRV_CTL_IOCTL_ELEM_LIST) {
		struct snd_ctl_elem_list *l = arg;
		unsigned n = 0;
		l->used = 0;
		for (int i = 0; i < g_nelems; i++) {
			if (g_elems[i].card != card) continue;
			if (n >= l->offset && l->used < l->space) {
				struct snd_ctl_elem_id *id = &l->pids[l->used++];
				memset(id, 0, sizeof(*id));
				id->numid = (unsigned)i + 1;
				id->iface = g_elems[i].iface;
				id->index = g_elems[i].index;
				snprintf((char *)id->name, sizeof(id->name), "%s", g_elems[i].name);
			}
			n++;
		}
		l->count = n;
		return 0;
	}
	struct snd_ctl_elem_id *id = arg;   /* the id leads info and value */
	struct elem *e = find(card, id);
	if (!e) return -ENOENT;
	if (req == SNDRV_CTL_IOCTL_ELEM_INFO) {
		struct snd_ctl_elem_info *in = arg;
		in->type = e->type;
		in->count = e->count;
		return 0;
	}
	struct snd_ctl_elem_value *v = arg;
	if (req == SNDRV_CTL_IOCTL_ELEM_WRITE) {
		g_writes++;
		if (strcmp(e->name, SWITCH_NAME) != 0 || e->iface != SNDRV_CTL_ELEM_IFACE_MIXER)
			e->value[0] = -99;   /* a write the program must never make: caught below */
		else if (!g_drop_writes)
			for (unsigned c = 0; c < e->count; c++) e->value[c] = v->value.integer.value[c];
		return 0;
	}
	if (req == SNDRV_CTL_IOCTL_ELEM_READ) {
		for (unsigned c = 0; c < e->count; c++) v->value.integer.value[c] = e->value[c];
		return 0;
	}
	return -EINVAL;
}

static const struct sound_out_ops fake = { fake_open, fake_ioctl, fake_close };
static int g_fails;

static void check(int ok, const char *what, const char *out, int rc)
{
	printf("%s sound-out: %s (rc %d, '%s')\n", ok ? "PASS" : "FAIL", what, rc, out);
	if (!ok) g_fails++;
}

static void touch(const char *dir, const char *name)
{
	char p[512];
	snprintf(p, sizeof(p), "%s/%s", dir, name);
	FILE *f = fopen(p, "w");
	if (f) fclose(f);
}

int main(int argc, char **argv)
{
	if (argc != 2) { fprintf(stderr, "usage: sound-out-test DIR\n"); return 2; }
	char dev[512], none[512], out[600];
	snprintf(dev, sizeof(dev), "%s/snd", argv[1]);
	snprintf(none, sizeof(none), "%s/none", argv[1]);
	mkdir(dev, 0755);
	mkdir(none, 0755);
	touch(dev, "controlC0");
	touch(dev, "pcmC0D3p");
	touch(dev, "pcmC0D7p");
	touch(dev, "timer");
	touch(none, "timer");    /* QEMU's /dev/snd: no card */
	touch(none, "seq");

	/* 1. The board's card: both switches on, nothing else written. */
	reset();
	int rc = sound_out(&fake, dev, out, sizeof(out));
	int others = 1;
	for (int i = 0; i < g_nelems; i++)
		if (!(g_elems[i].iface == SNDRV_CTL_ELEM_IFACE_MIXER && strcmp(g_elems[i].name, SWITCH_NAME) == 0))
			others &= g_elems[i].value[0] != -99;
	check(rc == 0 && g_elems[3].value[0] == 1 && g_elems[4].value[0] == 1 && g_writes == 2 && others &&
	      strcmp(out, "on: card0 IEC958 Playback Switch 0,1") == 0 && g_open_cards[0] == 1,
	      "the board's card 0: switches 0 and 1 on, 2 writes, no other control written", out, rc);

	/* 2. Run again (a second boot stage, the value already on): the same line. */
	rc = sound_out(&fake, dev, out, sizeof(out));
	check(rc == 0 && strcmp(out, "on: card0 IEC958 Playback Switch 0,1") == 0, "a second run on switches already on", out, rc);

	/* 3. Control: the device keeps 0 after the write: the read-back must fail it. */
	reset();
	g_drop_writes = 1;
	rc = sound_out(&fake, dev, out, sizeof(out));
	check(rc == 1 && strstr(out, "card0: IEC958 Playback Switch 0: still 0 after the write") != NULL,
	      "control: a write the device did not take is a failure", out, rc);

	/* 4. Control: no sound card (QEMU): skipped, nothing opened. */
	reset();
	rc = sound_out(&fake, none, out, sizeof(out));
	check(rc == 2 && strncmp(out, "skipped: no sound card", 22) == 0 && g_open_cards[0] == 0,
	      "control: no controlC* (QEMU) is skipped", out, rc);

	/* 5. Control: a card with no IEC958 Playback Switch (e.g. a USB card alone): skipped. */
	reset();
	for (int i = 0; i < g_nelems; i++)
		if (strcmp(g_elems[i].name, SWITCH_NAME) == 0 && g_elems[i].iface == SNDRV_CTL_ELEM_IFACE_MIXER)
			g_elems[i].name = "PCM Playback Volume";
	rc = sound_out(&fake, dev, out, sizeof(out));
	check(rc == 2 && strncmp(out, "skipped: no IEC958 Playback Switch", 34) == 0 && g_writes == 0,
	      "control: a card without the switch is skipped, nothing written", out, rc);

	/* 6. Control: the switch is not a boolean: refused before any write. */
	reset();
	g_elems[3].type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	rc = sound_out(&fake, dev, out, sizeof(out));
	check(rc == 1 && strstr(out, "a boolean expected") != NULL && g_writes == 0,
	      "control: a switch that is not a boolean is refused unwritten", out, rc);

	/* 7. Control: DEVDIR is not a folder (opendir ENOTDIR): a failure, not "no sound card". */
	char notdir[600];
	snprintf(notdir, sizeof(notdir), "%s/timer", dev);
	reset();
	rc = sound_out(&fake, notdir, out, sizeof(out));
	check(rc == 1 && strncmp(out, "opendir ", 8) == 0, "control: an unreadable DEVDIR is a failure", out, rc);

	printf("sound-out-test: %d failure(s)\n", g_fails);
	return g_fails;
}
