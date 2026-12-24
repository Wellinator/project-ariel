// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAudioIn's AsyncOpen (libs/audio_in.c, research/clean-room/misc.md 3.4):
 * title E's libfmod.prx opens its record driver with it. Checks: 48000 Hz, then 128 frames, then
 * Open's rules and one of Open's 8 ports (handles 0x30000000 + index), and a control that runs
 * the same checks on defective stand-ins.
 * The rest of libSceAudioIn is checked in test_audio_out.c.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
uint64_t ariel_process_start_us(void) { return 0; }
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

int sceAudioInOpen(int user, uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param);
int sceAudioInAsyncOpen(int user, uint32_t type, uint32_t index, uint32_t len, uint32_t freq, uint32_t param);
int sceAudioInInput(int handle, void *dest);
int sceAudioInGetSilentState(int handle);
int sceAudioInClose(int handle);

#define E_SIZE  ((int)0x80260102u)
#define E_FREQ  ((int)0x80260103u)
#define E_TYPE  ((int)0x80260104u)
#define E_PARAM ((int)0x80260106u)
#define E_FULL  ((int)0x80260107u)
#define E_NOTOPEN ((int)0x80260109u)
#define PORT0   0x30000000
#define USER    0x10000000

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %lld (%#llx), want %lld\n", what, got, (unsigned long long)got, want);
	g_bad++;
	return 0;
}

/* a port handle: 0x30000000 + index 0..7 */
static int is_port(int r) { return r >= PORT0 && r < PORT0 + 8; }

typedef int (*open_fn)(int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);

/* 1 when a refused open answered r instead of want; a port opened by mistake is closed again */
static int refused(int r, int want)
{
	if (is_port(r))
		sceAudioInClose(r);
	return r != want;
}

/* the faults of one AsyncOpen; every port it opens is closed again. 0 for a correct one */
static int async_faults(open_fn fn)
{
	int faults = 0;
	faults += refused(fn(USER, 0, 0, 128, 16000, 2), E_FREQ);     /* 16 kHz: Open takes it, AsyncOpen not */
	faults += refused(fn(USER, 0, 0, 256, 48000, 2), E_SIZE);     /* 256 frames: the same */
	faults += refused(fn(USER, 0, 0, 256, 16000, 2), E_FREQ);     /* the frequency first */
	faults += refused(fn(USER, 2, 0, 256, 48000, 2), E_SIZE);     /* its own two checks before Open's */
	faults += refused(fn(USER, 6, 0, 128, 48000, 2), E_TYPE);
	faults += refused(fn(USER, 0, 1, 128, 48000, 2), E_PARAM);
	faults += refused(fn(USER, 0, 0, 128, 48000, 3), E_PARAM);
	/* FMOD's own call (libfmod.prx: type 0 or 1, index 0, 128, 48000, format 2) */
	int h[9], n = 0;
	for (uint32_t type = 0; type < 2; type++) {
		int p = fn(USER, type, 0, 128, 48000, 2);
		faults += !is_port(p);
		if (is_port(p))
			h[n++] = p;
	}
	if (n) {
		static int16_t in[128 * 2 + 8];
		memset(in, 0x55, sizeof in);
		faults += sceAudioInGetSilentState(h[0]) != 1;               /* no device */
		faults += sceAudioInInput(h[0], in) != 128;                  /* 128 frames ... */
		faults += in[0] != 0 || in[255] != 0 || in[256] != 0x5555;   /* ... of S16 stereo silence */
	}
	/* AsyncOpen's ports are Open's ports: eight in all */
	while (n < 9) {
		int p = n % 2 ? sceAudioInOpen(USER, 0, 0, 256, 48000, 1) : fn(USER, 1, 0, 128, 48000, 0x12);
		if (!is_port(p))
			break;
		h[n++] = p;
	}
	faults += n != 8;
	faults += refused(fn(USER, 0, 0, 128, 48000, 2), E_FULL);
	for (int i = 0; i < n; i++)
		faults += sceAudioInClose(h[i]) != 0;
	return faults;
}

/* defective stand-ins: AsyncOpen as plain Open (16 kHz and 256 frames taken); the length checked
 * before the frequency; a port of its own beside Open's eight */
static int async_as_open(int u, uint32_t t, uint32_t i, uint32_t l, uint32_t f, uint32_t p)
{
	return sceAudioInOpen(u, t, i, l, f, p);
}
static int async_len_first(int u, uint32_t t, uint32_t i, uint32_t l, uint32_t f, uint32_t p)
{
	if (l != 128)
		return E_SIZE;
	return sceAudioInAsyncOpen(u, t, i, l, f, p);
}
static int async_own_ports(int u, uint32_t t, uint32_t i, uint32_t l, uint32_t f, uint32_t p)
{
	int r = sceAudioInAsyncOpen(u, t, i, l, f, p);
	return r == E_FULL ? PORT0 + 8 : r;
}

int main(void)
{
	expect("AsyncOpen: no fault", async_faults(sceAudioInAsyncOpen), 0);
	int closed = 1;
	for (int i = 0; i < 8; i++)
		closed &= sceAudioInGetSilentState(PORT0 + i) == E_NOTOPEN;
	expect("AsyncOpen: every port closed again", closed, 1);
	/* control: the same checks run on three defective implementations must see them */
	int f1 = async_faults(async_as_open), f2 = async_faults(async_len_first), f3 = async_faults(async_own_ports);
	int control_ok = f1 && f2 && f3;
	printf("[audioin] control (must fail): as Open %d, length first %d, own ports %d fault(s): %s\n", f1, f2, f3,
	       control_ok ? "seen" : "NOT SEEN");
	printf("[audioin] %d checks (the first a rolled-up count of every AsyncOpen sub-check), %d bad; "
	       "control %s\n", g_checks, g_bad, control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok;
}
