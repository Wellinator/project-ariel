// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceVideoOut, the title's display port (sdk/PROPOSAL-agc-runtime.md option 4A:
 * over the SDK's display, the system keeping the mode; research/libSceVideoOut-spec.md).
 *
 * Sources: the port open, the output-mode answers and the buffer registration follow the clean-room
 * specification research/clean-room/av-videoout.md (2026-12-21: each answer with its source and
 * evidence rank, the measured error codes, the decisions of that day) and the facts of
 * research/libSceVideoOut-spec.md. Ariel's own choices are named where they are made: the handle
 * numbering (bus + 1), the 2160 resolution class, the DCC control fields a registration takes.
 *
 * What AnyPS5 answers by throwing (states no source measured) stops the run here with a message.
 */
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#include <xf86drm.h>
#include <xf86drmMode.h>

#include <amdgpu.h>
#include <drm_fourcc.h>
#include <ariel/device.h>
#include <ariel/display.h>
#include "fps_overlay.h"
#include "frame_ring.h"
#include "gpu_alloc_log.h"

#include "process.h"
#include "clock_seam.h"

/* the clock seam only (clock_seam.h): no raw time read, sleep, wait, wake or thread start or join below */
#pragma GCC poison usleep nanosleep clock_nanosleep clock_gettime pthread_cond_timedwait pthread_cond_wait pthread_cond_signal pthread_cond_broadcast pthread_create pthread_join __builtin_ia32_rdtsc

#define VO_ERROR_INVALID_VALUE  ((int)0x80290001u)
#define VO_ERROR_RESOURCE_BUSY  ((int)0x80290009u)
#define VO_ERROR_UNSUPPORTED_OPERATION ((int)0x8029001cu)
#define VO_BUS_MAIN             0
#define VO_BUS_OVERLAY          1
#define VO_BUS_SUB              2
#define VO_BUS_HMD2_MAIN        0x20
#define VO_NUM_MAX              4       /* handles 1..3 */
#define VO_OPEN_FIRST_WORD      16u
#define VO_PRIO_HIGHEST         256
#define VO_PRIO_LOWEST          767
#define VO_AFFINITY_ALL         0x1fffull
/* SceVideoOutOutputStatus values (AnyPS5 VideoOutDriver.hpp:100-104, Output.cpp:62-70). Measured on
 * a PS5 (AnyPS5 note :29): resolution 2 with the console on Automatic on a 4K display, 1 at 1080p;
 * nothing between was measured. Ariel's own choice (research/clean-room/av-videoout.md N1): an
 * output at least 3840 wide or 2160 high is the 2160 class, any other the 1080 class. */
#define VO_RESOLUTION_1080      1u
#define VO_RESOLUTION_2160      2u
#define VO_DYNAMIC_RANGE_SDR    1u
#define VO_REFRESH_59_94HZ      3ull

struct vo_open_param {          /* AnyPS5 VideoOutDriver.hpp:65-71; the title zeroes 24..88 too */
	uint32_t first_word;
	uint32_t set_priority;
	int32_t priority;
	uint32_t set_affinity;
	uint64_t affinity;
};
_Static_assert(__builtin_offsetof(struct vo_open_param, affinity) == 16, "affinity");

struct vo_flip_status {         /* SceVideoOutFlipStatus, 128 bytes (AnyPS5 SceTypes.hpp:2316-2329) */
	uint64_t count;
	uint64_t process_time;
	uint64_t reserved0;
	int64_t flip_arg;
	uint64_t reserved1;
	uint64_t process_time_counter;
	int32_t gc_queue_num;
	int32_t flip_pending_num;
	int32_t current_buffer;
	uint32_t reserved2;
	uint64_t submit_process_time_counter;
	uint64_t reserved3[7];
};
_Static_assert(sizeof(struct vo_flip_status) == 128, "SceVideoOutFlipStatus");

struct vo_port {
	int opened;
	int bus;
	int32_t priority;       /* the service thread's, recorded (Ariel has no service thread) */
	uint64_t affinity;
	int flip_master;        /* handle of the port this one is a flip slave of, 0 none */
	int flip_slaves;        /* ports whose flip master this one is */
	struct vo_flip_status flip;
	uint64_t grid0_ns;      /* the port's vblank grid starts at its open (CLOCK_MONOTONIC) */
};

struct vo_output_status {       /* AnyPS5 SceTypes.hpp:2377-2383 */
	uint32_t resolution;
	uint32_t dynamic_range;
	uint64_t refresh_rate;
	uint64_t flags;
	uint64_t reserved[3];
};
_Static_assert(sizeof(struct vo_output_status) == 48, "SceVideoOutOutputStatus");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct vo_port g_port[VO_NUM_MAX];
/* The output the system drives: the connected connector's preferred mode, read once without
 * taking the display (the primary node of the GPU Ariel uses; GETRESOURCES / GETCONNECTOR need no
 * DRM master). The same choice the SDK's display makes (sdk/src/display.c). 0 = not read. */
static unsigned g_out_w, g_out_h, g_out_hz;
static int g_out_read;

int ariel_videoout_is_open(int handle);

/* for the tests: the output mode, instead of the board's connector */
void ariel_videoout_set_output(unsigned w, unsigned h, unsigned hz)
{
	g_out_w = w, g_out_h = h, g_out_hz = hz, g_out_read = 1;
}

static void read_output(void)
{
	if (g_out_read)
		return;
	g_out_read = 1;
	drmDevicePtr dev = NULL;
	if (!g_ariel.dev || drmGetDevice2(g_ariel.dev->fd, 0, &dev) || !(dev->available_nodes & (1 << DRM_NODE_PRIMARY))) {
		if (dev)
			drmFreeDevice(&dev);
		return;
	}
	int fd = open(dev->nodes[DRM_NODE_PRIMARY], O_RDWR | O_CLOEXEC);
	if (fd < 0)
		printf("[videoout] the output: %s could not be opened (errno %d)\n", dev->nodes[DRM_NODE_PRIMARY], errno);
	drmFreeDevice(&dev);
	if (fd < 0)
		return;
	/* A connector can read connected with no modes for a moment (20261108-174908-system-kms: the
	 * board's own session had just stopped, the shared monitor between inputs): the probe is
	 * repeated for up to 5 s before the output counts as absent, and each connector is logged. */
	for (int attempt = 0; attempt < 50 && !g_out_w; attempt++) {
		if (attempt)
			clk_sleep_us(100000);
		drmModeRes *res = drmModeGetResources(fd);
		for (int i = 0; res && i < res->count_connectors && !g_out_w; i++) {
			drmModeConnector *c = drmModeGetConnector(fd, res->connectors[i]);
			if (!c)
				continue;
			if (c->connection == DRM_MODE_CONNECTED && c->count_modes) {
				int mi = 0;
				for (int m = 0; m < c->count_modes; m++)
					if (c->modes[m].type & DRM_MODE_TYPE_PREFERRED) { mi = m; break; }
				g_out_w = c->modes[mi].hdisplay;
				g_out_h = c->modes[mi].vdisplay;
				g_out_hz = c->modes[mi].vrefresh;
				if (attempt)
					printf("[videoout] the output: connector %u has modes after %d ms\n", c->connector_id,
					       attempt * 100);
			} else if (attempt == 0 || attempt == 49) {
				printf("[videoout] the output: connector %u %s, %d mode(s)%s\n", c->connector_id,
				       c->connection == DRM_MODE_CONNECTED ? "connected" : c->connection == DRM_MODE_DISCONNECTED
				       ? "disconnected" : "in an unknown state", c->count_modes, attempt ? " (after 5 s)" : "");
			}
			drmModeFreeConnector(c);
		}
		if (res)
			drmModeFreeResources(res);
		else if (attempt == 0)
			printf("[videoout] the output: drmModeGetResources failed (errno %d)\n", errno);
	}
	close(fd);
}

/* What an open's parameter holds that Ariel does not take: the reason, or NULL */
static const char *open_param_fault(const struct vo_open_param *p)
{
	if (p->first_word != VO_OPEN_FIRST_WORD)
		return "a parameter whose first word is not 16";
	if (p->set_priority > 1 || p->set_affinity > 1)
		return "a priority or affinity flag other than 0 or 1";
	if (p->set_priority && (p->priority < VO_PRIO_HIGHEST || p->priority > VO_PRIO_LOWEST))
		return "a priority outside 256..767";
	if (p->set_affinity && (!p->affinity || (p->affinity & ~VO_AFFINITY_ALL)))
		return "an affinity of no CPU or with CPUs past the 13th";
	return NULL;
}

/* sceVideoOutOpen(user, bus, index, param) (NID Up36PTk687E; research/clean-room/av-videoout.md
 * section 3). The PS VR2 bus (0x20) answers INVALID_VALUE before anything that could stop the run
 * (measured whatever the user and the parameter). Taken: user 255 or 0, bus main / overlay / sub,
 * index 0, and a null parameter or one with first word 16, flags 0 or 1, a priority in 256..767 and
 * a non-zero affinity inside 0x1fff when asked for (the affinity word counts only then). Anything
 * else: the console's answer is not known, the run stops. A bus already open answers
 * RESOURCE_BUSY. The handle is the bus plus one (Ariel's numbering; title A keeps the 1 it gets).
 * Ariel runs no VideoOut service thread: the priority and the affinity are only recorded. */
int sceVideoOutOpen(int user_id, int bus_type, int index, const void *param)
{
	ARIEL_CALL("%d, %d, %d, %p", user_id, bus_type, index, param);
	if (bus_type == VO_BUS_HMD2_MAIN)
		return VO_ERROR_INVALID_VALUE;

	const char *fault = NULL;
	struct vo_open_param p = { 0 };
	if (user_id != 0xff && user_id != 0)
		fault = "a user other than 255 (the system) or 0";
	else if (bus_type != VO_BUS_MAIN && bus_type != VO_BUS_OVERLAY && bus_type != VO_BUS_SUB)
		fault = "a bus other than main, overlay or sub";
	else if (index != 0)
		fault = "an index other than 0";
	else if (param) {
		memcpy(&p, param, sizeof p);
		fault = open_param_fault(&p);
	}
	if (fault) {
		char why[200];
		snprintf(why, sizeof why, "sceVideoOutOpen(user %d, bus %d, index %d): %s (the console's answer is not "
			 "known)\n", user_id, bus_type, index, fault);
		ariel_stop(why);
	}

	int handle = bus_type + 1;
	pthread_mutex_lock(&g_lock);
	struct vo_port *port = &g_port[handle];
	if (port->opened) {
		pthread_mutex_unlock(&g_lock);
		printf("[videoout] bus %d is already open as handle %d: RESOURCE_BUSY\n", bus_type, handle);
		return VO_ERROR_RESOURCE_BUSY;
	}
	memset(port, 0, sizeof *port);
	port->opened = 1;
	port->bus = bus_type;
	port->priority = p.set_priority ? p.priority : -1;
	port->affinity = p.set_affinity ? p.affinity : 0;
	port->flip.flip_arg = -1;
	port->flip.current_buffer = -1;
	port->grid0_ns = clk_now_ns();
	pthread_mutex_unlock(&g_lock);

	if (p.set_affinity)
		printf("[videoout] bus %d: the title asks its service thread for CPUs %#llx (priority %d); recorded only, "
		       "Ariel runs no VideoOut service thread\n", bus_type, (unsigned long long)p.affinity,
		       p.set_priority ? p.priority : -1);
	printf("[videoout] bus %d open: handle %d\n", bus_type, handle);
	return handle;
}

/* sceVideoOutAllowOutputResolutionWqhdDetection(handle) (NID w7Ipp9Xl7hg, the name by hashing):
 * the title says it can be told of a 2560x1440 output. 0 for an open port, any number of times
 * (AnyPS5 6c1efc7 Output.cpp:173-178 and its test GuestVideoOutWqhdDetection.cpp:43-44); a handle
 * with no open port is thrown at there (unmeasured) and stops the run. Ariel's output status
 * answers 1080 or 2160 only (below), as AnyPS5's does, so the permission changes nothing yet. */
int sceVideoOutAllowOutputResolutionWqhdDetection(int handle)
{
	ARIEL_CALL("%d", handle);
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutAllowOutputResolutionWqhdDetection: a handle with no open port (the "
			   "console's answer is not known)\n");
	return 0;
}

/* sceVideoOutGetOutputStatus(handle, status): the output the system drives, before and after the
 * title registers buffers (AnyPS5 Output.cpp:242-256: independent of the buffers). A null status
 * and an unknown handle are thrown at by AnyPS5 (unmeasured): they stop the run. Ariel's output is
 * SDR at 60 Hz (the PS5's 59.94 code, AnyPS5's answer for the default output mode); resolution
 * from the connector's mode by Ariel's own class rule (VO_RESOLUTION_2160 above; the board's
 * monitor, 2560x1080, is the 1080 class, docs/BOARD-FACTS.md). */
int sceVideoOutGetOutputStatus(int handle, void *status)
{
	ARIEL_CALL("%d, %p", handle, status);
	if (!status)
		ariel_stop("sceVideoOutGetOutputStatus: a null status (the console's answer is not known)\n");
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutGetOutputStatus: a handle with no open port (the console's answer is not known)\n");
	pthread_mutex_lock(&g_lock);
	read_output();
	unsigned w = g_out_w, h = g_out_h, hz = g_out_hz;
	pthread_mutex_unlock(&g_lock);
	if (!w) {
		/* no monitor: the console reports the output its system is set to whether a TV is on or not;
		 * Ariel's setting is 1920x1080 SDR (the author, 2026-11-08: "o programa deve rodar mesmo sem
		 * o monitor conectado"); the flips run on the headless clock (headless_fallback()) */
		w = 1920, h = 1080, hz = 60;
	}
	struct vo_output_status s = { 0 };
	s.resolution = (w >= 3840 || h >= 2160) ? VO_RESOLUTION_2160 : VO_RESOLUTION_1080;
	s.dynamic_range = VO_DYNAMIC_RANGE_SDR;
	s.refresh_rate = VO_REFRESH_59_94HZ;
	memcpy(status, &s, sizeof s);
	static int said;
	if (!said++)
		printf("[videoout] output %ux%u@%u: resolution %u, SDR, refresh code %llu\n", w, h, hz, s.resolution,
		       (unsigned long long)s.refresh_rate);
	return 0;
}

#define VO_ERROR_UNSUPPORTED_OUTPUT_MODE ((int)0x80290016u)
#define VO_ERROR_UNKNOWN_OUTPUT_MODE     ((int)0x8029001eu)
#define VO_OUTPUT_MODE_DEFAULT           0x1ull
#define VO_OUTPUT_MODE_119_88HZ          0xfull
#define VO_OUTPUT_MODE_0X12              0x12ull
#define VO_ERROR_INVALID_HANDLE          ((int)0x8029000bu)
/* the output options block (sceVideoOutInitializeOutputOptions): 16 words, word 0 0x00ff0000, word
 * 3 free (any value, as on the console), every other word 0 */
#define VO_OUTPUT_OPTION_WORDS           16
#define VO_OUTPUT_OPTION_WORD0           0x00ff0000u
#define VO_OUTPUT_OPTION_FREE_WORD       3
/* test builds only (system/Makefile), 0 in every real build: 1 the block's word 0 not checked */
#ifndef VO_OPTION_MUTATION
#define VO_OPTION_MUTATION 0
#endif

/* sceVideoOutIsOutputSupported(handle, mode, options, reserved_ptr, reserved) (NID Nv8c-Kb+DUM;
 * research/clean-room/av-videoout.md section 3): 1 supported, 0 known but not on this output, or
 * an error. The handle first, then the reserved arguments, then the options block (decided
 * 2026-12-21: a malformed block is refused whatever the mode is), then the mode: 1 yes; 15 when the
 * output Ariel drives runs at 120 Hz or more; the modes the consoles answered UNSUPPORTED for;
 * 0x12 answers 0x8029001E as two of the three consoles measured did (the third answered
 * UNSUPPORTED); any other value 0x8029001E. No state changes. sceVideoOutConfigureOutput turns 0
 * into UNAVAILABLE_OUTPUT_MODE. */
int sceVideoOutIsOutputSupported(int handle, uint64_t mode, const uint32_t *options, void *reserved_ptr,
				 uint64_t reserved)
{
	ARIEL_CALL("%d, %#llx, %p, %p, %#llx", handle, (unsigned long long)mode, (const void *)options, reserved_ptr,
		   (unsigned long long)reserved);
	if (!ariel_videoout_is_open(handle))
		return VO_ERROR_INVALID_HANDLE;
	if (reserved_ptr || reserved)
		return VO_ERROR_INVALID_VALUE;
	if (options) {
		if (options[0] != VO_OUTPUT_OPTION_WORD0 && VO_OPTION_MUTATION != 1)
			return VO_ERROR_INVALID_VALUE;
		for (int w = 1; w < VO_OUTPUT_OPTION_WORDS; w++)
			if (w != VO_OUTPUT_OPTION_FREE_WORD && options[w])
				return VO_ERROR_INVALID_VALUE;
	}

	switch (mode) {
	case VO_OUTPUT_MODE_DEFAULT:
		return 1;
	case VO_OUTPUT_MODE_119_88HZ: {
		pthread_mutex_lock(&g_lock);
		read_output();
		unsigned hz = g_out_hz;         /* 0 with no monitor: not available */
		pthread_mutex_unlock(&g_lock);
		return hz >= 120 ? 1 : 0;
	}
	case 0x4: case 0x7: case 0x8: case 0xc: case 0xd: case 0xe: case 0x10: case 0x11: case 0x13:
		return VO_ERROR_UNSUPPORTED_OUTPUT_MODE;
	case VO_OUTPUT_MODE_0X12: {
		static int said;
		if (!said++)
			printf("[videoout] output mode 0x12: answered 0x8029001e as two consoles did (a third one answered "
			       "0x80290016)\n");
		return VO_ERROR_UNKNOWN_OUTPUT_MODE;
	}
	default:
		return VO_ERROR_UNKNOWN_OUTPUT_MODE;
	}
}

/* sceVideoOutIsFlipPending(handle): the flips submitted and not yet shown, 0 on a new port (measured
 * on a PS5 with no buffer registered, AnyPS5 note :39); INVALID_HANDLE for a port not open.
 * sceVideoOutGetFlipStatus(handle, status): the 128-byte status, all zero on a new port except
 * flipArg and currentBuffer, -1 (measured, the same note); a null status answers INVALID_ADDRESS
 * on an open port (measured); a null status on a port not open is not measured (AnyPS5 throws): the
 * run stops; a port not open answers INVALID_HANDLE without writing (measured). */
#define VO_ERROR_INVALID_ADDRESS ((int)0x80290002u)

int sceVideoOutIsFlipPending(int handle)
{
	ARIEL_CALL_HOT("%d", handle);
	if (handle <= 0 || handle >= VO_NUM_MAX)
		return (int)0x8029000bu;
	pthread_mutex_lock(&g_lock);
	int r = g_port[handle].opened ? g_port[handle].flip.flip_pending_num : (int)0x8029000bu;
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVideoOutGetFlipStatus(int handle, void *status)
{
	ARIEL_CALL_HOT("%d, %p", handle, status);
	bool open = ariel_videoout_is_open(handle);
	if (!status) {
		if (!open)
			ariel_stop("sceVideoOutGetFlipStatus: a null status on a port not open (not measured)\n");
		return VO_ERROR_INVALID_ADDRESS;
	}
	if (!open)
		return (int)0x8029000bu;
	pthread_mutex_lock(&g_lock);
	memcpy(status, &g_port[handle].flip, sizeof g_port[handle].flip);
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* sceVideoOutSetFlipRate(handle, rate): 0, 1 or 2 (a flip at most every 1, 2 or 3 vblanks: 60, 30,
 * 20 per second at 60 Hz), else INVALID_VALUE; a port not open is thrown at by AnyPS5 (unmeasured):
 * the run stops (AnyPS5 Output.cpp:177-190). Recorded for the flips. */
static int g_flip_rate[VO_NUM_MAX];

int sceVideoOutSetFlipRate(int handle, int rate)
{
	ARIEL_CALL("%d, %d", handle, rate);
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutSetFlipRate: a port not open (the console's answer is not known)\n");
	if (rate < 0 || rate > 2)
		return VO_ERROR_INVALID_VALUE;
	pthread_mutex_lock(&g_lock);
	g_flip_rate[handle] = rate;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

int ariel_videoout_flip_rate(int handle)
{
	return handle > 0 && handle < VO_NUM_MAX ? g_flip_rate[handle] : 0;
}

/* The user's frame-rate cap (sdk/PROPOSAL-frame-rate-cap.md 1A, 3A, 4A; a deviation the user
 * chooses): port 1's flips paced at max(the title's rate, the cap), taken once per worker turn
 * (flip_rate_turn); g_flip_rate stays the title's. The cap: the word when one is set (read at each
 * turn, acquire), else ariel-run's --flip-rate-cap. A word outside 0..2 counts as 0, said once. */
static const _Atomic uint32_t *g_cap_word;
static int g_cap_option;
static bool g_cap_bad_said;     /* under g_lock */
static uint32_t g_cap_said;     /* under g_lock: the cap last said in the log (0 = none, as at the start) */

void ariel_videoout_flip_rate_cap_word(const _Atomic uint32_t *w)
{
	__atomic_store_n(&g_cap_word, w, __ATOMIC_RELEASE);
}

void ariel_videoout_flip_rate_cap_option(int n)
{
	__atomic_store_n(&g_cap_option, n >= 0 && n <= 2 ? n : 0, __ATOMIC_RELAXED);
}

/* under g_lock: the turn's rate; *bad gets a word outside 0..2 the first time one is seen
 * (-1 = none), *say the cap when it differs from the one last said (-1 = none: an uncapped run says
 * nothing), both for lines said after the lock (the proposal's Safety: every log of a capped run
 * reads as one) */
static uint64_t flip_rate_turn(int handle, int64_t *bad, int64_t *say)
{
	uint64_t rate = (uint64_t)g_flip_rate[handle];
	*bad = -1;
	*say = -1;
	if (handle != 1)
		return rate;
	const _Atomic uint32_t *w = __atomic_load_n(&g_cap_word, __ATOMIC_ACQUIRE);
	uint32_t cap = w ? __atomic_load_n(w, __ATOMIC_ACQUIRE) : (uint32_t)__atomic_load_n(&g_cap_option, __ATOMIC_RELAXED);
	if (cap > 2) {
		if (!g_cap_bad_said) {
			g_cap_bad_said = true;
			*bad = cap;
		}
		cap = 0;
	}
	if (cap != g_cap_said) {
		g_cap_said = cap;
		*say = cap;
	}
	return cap > rate ? cap : rate;
}

/* sceVideoOutConfigureOutput(handle, mode, options, reserved_ptr, reserved): IsOutputSupported's
 * answer first (an error is returned as it is), 0 = known but not available answers
 * UNAVAILABLE_OUTPUT_MODE (0x80290019, measured for mode 15 on a 60 Hz output, AnyPS5 note :27),
 * else the mode is recorded (AnyPS5 Output.cpp:400-417). Mode 15 also needs the title's
 * attribute3 bit 0x40 there (inferred, not isolated): Ariel does not read it yet, so a mode 15
 * that would be configured stops the run. */
#define VO_ERROR_UNAVAILABLE_OUTPUT_MODE ((int)0x80290019u)
static uint64_t g_output_mode[VO_NUM_MAX];

int sceVideoOutConfigureOutput(int handle, uint64_t mode, const uint32_t *options, void *reserved_ptr,
			       uint64_t reserved)
{
	ARIEL_CALL("%d, %#llx, %p, %p, %#llx", handle, (unsigned long long)mode, (const void *)options, reserved_ptr,
		   (unsigned long long)reserved);
	int s = sceVideoOutIsOutputSupported(handle, mode, options, reserved_ptr, reserved);
	if (s < 0)
		return s;
	if (s == 0)
		return VO_ERROR_UNAVAILABLE_OUTPUT_MODE;
	if (mode == VO_OUTPUT_MODE_119_88HZ)
		ariel_stop("sceVideoOutConfigureOutput: mode 15 needs the title's attribute3 (not read yet)\n");
	pthread_mutex_lock(&g_lock);
	g_output_mode[handle] = mode;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* sceVideoOutSetWindowModeMargins(handle, top, bottom): recorded, no margin applied (AnyPS5
 * Output.cpp:419-428; its note :28: the pane stays the full size); a port not open is thrown at
 * (unmeasured): the run stops */
int sceVideoOutSetWindowModeMargins(int handle, int top, int bottom)
{
	ARIEL_CALL("%d, %d, %d", handle, top, bottom);
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutSetWindowModeMargins: a port not open (the console's answer is not known)\n");
	return 0;
}

/* sceVideoOutInitializeOutputOptions(options) (NID +I4K03i3EL0): the 64-byte options a title hands
 * IsOutputSupported / ConfigureOutput, zeroed with word 0 = 0x00ff0000 (AnyPS5 Output.cpp:58,
 * 385-390; SceTypes.hpp:2398, 16 words), the first word IsOutputSupported checks; a null pointer
 * answers INVALID_ADDRESS (AnyPS5 returns it; not measured). Title C zeroes its 64 bytes, calls it,
 * then asks mode 15 with them (eboot.bin+0x5e6ba8f). */
#define VO_OUTPUT_OPTIONS_FIRST_WORD 0x00ff0000u

int sceVideoOutInitializeOutputOptions(uint32_t *options)
{
	ARIEL_CALL("%p", (void *)options);
	if (!options)
		return (int)0x80290002u;        /* INVALID_ADDRESS */
	memset(options, 0, 64);
	options[0] = VO_OUTPUT_OPTIONS_FIRST_WORD;
	return 0;
}

/* The colour settings: 16 bytes, float gamma then 3 reserved words, and a gamma range of 0.1..2.0
 * (AnyPS5 and shadPS4 agree on both, rank 5: research/clean-room/av-videoout.md V1; shadPS4's PS4
 * library answers INVALID_VALUE outside the range, the PS5's answer is not measured).
 * sceVideoOutColorSettingsSetGamma_(settings, gamma, size) (NID DYhhWbJSeRg) writes the gamma;
 * sceVideoOutAdjustColor_(handle, settings, size) (NID pv9CI5VC+R0) hands them to the port. No source
 * measured the answer to a size below 16, a null settings, a gamma outside the range or not finite,
 * and a port not open: those stop the run. Title B zeroes
 * 16 bytes on its stack, sets the gamma it was given and adjusts its port with size 16, ignoring
 * both answers (eboot.bin+0x15d1933, +0x15d1942; its caller is indirect, the value not traced).
 * The gamma is recorded and logged, not applied to the screen (AnyPS5 does not apply it either):
 * the scanout has no gamma ramp yet (docs/PS5-ALIGNMENT.md, "Known deviations"). */
struct vo_color_settings {
	float gamma;
	uint32_t reserved[3];
};
_Static_assert(sizeof(struct vo_color_settings) == 16, "SceVideoOutColorSettings");
static float g_gamma[VO_NUM_MAX];

int sceVideoOutColorSettingsSetGamma_(struct vo_color_settings *s, float gamma, uint32_t size)
{
	ARIEL_CALL("%p, %f, %u", (void *)s, (double)gamma, size);
	if (size < sizeof *s)
		ariel_stop("sceVideoOutColorSettingsSetGamma_: a settings size below 16 (AnyPS5 throws: not measured)\n");
	if (!s)
		ariel_stop("sceVideoOutColorSettingsSetGamma_: null settings (AnyPS5 throws: not measured)\n");
	if (!(gamma >= 0.1f && gamma <= 2.0f))  /* also false for a NaN */
		ariel_stop("sceVideoOutColorSettingsSetGamma_: a gamma outside 0.1..2.0 (AnyPS5 throws: not measured)\n");
	s->gamma = gamma;
	return 0;
}

int sceVideoOutAdjustColor_(int handle, const struct vo_color_settings *s, uint32_t size)
{
	ARIEL_CALL("%d, %p, %u", handle, (const void *)s, size);
	if (size < sizeof *s)
		ariel_stop("sceVideoOutAdjustColor_: a settings size below 16 (AnyPS5 throws: not measured)\n");
	if (!s)
		ariel_stop("sceVideoOutAdjustColor_: null settings (AnyPS5 throws: not measured)\n");
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutAdjustColor_: a port not open (AnyPS5 throws: not measured)\n");
	pthread_mutex_lock(&g_lock);
	g_gamma[handle] = s->gamma;
	pthread_mutex_unlock(&g_lock);
	printf("[videoout] port %d: gamma %.3f recorded, not applied to the screen\n", handle, (double)s->gamma);
	return 0;
}

/* title F's five VideoOut calls (AnyPS5 src/Output.cpp:334-345, 454-471, 583-590; the flip master
 * in VideoOutDriver.cpp:1036-1075): a slave port's flips follow a master port, the global blend
 * space is accepted and not applied, the latency calls validate their arguments and wait for
 * nothing. Unknown/open checks return the console's error codes; nothing stops the run. */
int sceVideoOutSetFlipMaster(int handle, int master_handle)
{
	ARIEL_CALL("%d, %d", handle, master_handle);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (handle <= 0 || handle >= VO_NUM_MAX || master_handle <= 0 || master_handle >= VO_NUM_MAX ||
	    !g_port[handle].opened || !g_port[master_handle].opened || handle == master_handle) {
		r = VO_ERROR_INVALID_HANDLE;
	} else {
		struct vo_port *slave = &g_port[handle], *master = &g_port[master_handle];
		if (slave->flip_master || slave->flip_slaves || master->flip_master)
			r = VO_ERROR_UNSUPPORTED_OPERATION;
		else if (slave->flip.flip_pending_num || master->flip.flip_pending_num)
			r = VO_ERROR_RESOURCE_BUSY;
		else {
			slave->flip_master = master_handle;
			master->flip_slaves++;
		}
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVideoOutClearFlipMaster(int handle)
{
	ARIEL_CALL("%d", handle);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (handle <= 0 || handle >= VO_NUM_MAX || !g_port[handle].opened) {
		r = VO_ERROR_INVALID_HANDLE;
	} else {
		int m = g_port[handle].flip_master;
		if (!m) {
			r = VO_ERROR_UNSUPPORTED_OPERATION;
		} else {
			g_port[handle].flip_master = 0;
			if (m > 0 && m < VO_NUM_MAX && g_port[m].flip_slaves > 0)
				g_port[m].flip_slaves--;
		}
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVideoOutSetGlobalBlendSpace(int handle, uint32_t space, uint32_t option)
{
	ARIEL_CALL("%d, %u, %u", handle, space, option);
	if (!ariel_videoout_is_open(handle))
		return VO_ERROR_INVALID_HANDLE;
	return 0;
}

int sceVideoOutLatencyControlWaitBeforeInput(int handle, const void *input)
{
	ARIEL_CALL("%d, %p", handle, input);
	if (!ariel_videoout_is_open(handle))
		return VO_ERROR_INVALID_HANDLE;
	if (!input)
		return VO_ERROR_INVALID_ADDRESS;
	volatile uint8_t probe = *(const volatile uint8_t *)input;
	(void)probe;
	return 0;
}

int sceVideoOutLatencyMeasureSetStartPoint(int handle, uint32_t point)
{
	ARIEL_CALL("%d, %u", handle, point);
	if (!ariel_videoout_is_open(handle))
		return VO_ERROR_INVALID_HANDLE;
	return 0;
}

/* ==================================== flip events ==================================== */

/* sceVideoOutAddFlipEvent(eq, handle, udata): the flip event on the title's queue (AnyPS5
 * src/Event.cpp:21-111): ident VIDEO_OUT_EVENT_FLIP 0, filter EVFILT_VIDEO_OUT -13, flags EV_ADD,
 * the title's udata; reset after each report (AnyPS5's resetFunc); a second add for the same
 * queue replaces the first. An unknown handle answers INVALID_HANDLE; a null or unknown queue is
 * thrown at by AnyPS5 (VIDEO_OUT_ERROR_INVALID_EVENT_QUEUE, unmeasured): it stops the run. */
#define VO_ERROR_INVALID_HANDLE ((int)0x8029000bu)
#define VO_EVENT_FLIP           0
#define EVFILT_VIDEO_OUT        (-13)
#define VO_MAX_EQ               8

static uint64_t g_flip_eq[VO_NUM_MAX][VO_MAX_EQ];

/* a video-out event `ident` of port `handle` on queue eq, kept in the port's list (the flip and the
 * vblank event share it: AnyPS5 Event.cpp:21-111, registerVideoOutEvent) */
static int add_event(uint64_t eq, int handle, void *udata, int ident, uint64_t list[][VO_MAX_EQ], const char *fn)
{
	char why[160];
	if (!ariel_videoout_is_open(handle))
		return VO_ERROR_INVALID_HANDLE;
	if (!eq || !ariel_equeue_valid(eq)) {
		snprintf(why, sizeof why, "%s: a null or unknown event queue (the console's answer is not known)\n", fn);
		ariel_stop(why);
	}
	int r = ariel_equeue_add_opts(eq, ident, EVFILT_VIDEO_OUT, 0x1 /* EV_ADD */, udata, ARIEL_EQ_RESET_ON_REPORT);
	if (r) {
		snprintf(why, sizeof why, "%s: the event cannot be added to the queue\n", fn);
		ariel_stop(why);
	}
	pthread_mutex_lock(&g_lock);
	int slot = -1;
	for (int i = 0; i < VO_MAX_EQ; i++) {
		if (list[handle][i] == eq) {
			slot = i;
			break;
		}
		if (!list[handle][i] && slot < 0)
			slot = i;
	}
	if (slot >= 0)
		list[handle][slot] = eq;
	pthread_mutex_unlock(&g_lock);
	if (slot < 0) {
		snprintf(why, sizeof why, "%s: more than 8 queues on one port\n", fn);
		ariel_stop(why);
	}
	return 0;
}

int sceVideoOutAddFlipEvent(uint64_t eq, int handle, void *udata)
{
	ARIEL_CALL("%#llx, %d, %p", (unsigned long long)eq, handle, udata);
	return add_event(eq, handle, udata, VO_EVENT_FLIP, g_flip_eq, "sceVideoOutAddFlipEvent");
}

/* sceVideoOutDeleteFlipEvent(eq, handle) (AnyPS5 src/Event.cpp:90-107, 141-145): an unknown
 * handle INVALID_HANDLE; a null or unknown queue stops the run (AnyPS5 throws); the queue is taken
 * off the port's list and the event out of the queue; an event not there answers 0. */
int sceVideoOutDeleteFlipEvent(uint64_t eq, int handle)
{
	ARIEL_CALL("%#llx, %d", (unsigned long long)eq, handle);
	if (!ariel_videoout_is_open(handle))
		return VO_ERROR_INVALID_HANDLE;
	if (!eq || !ariel_equeue_valid(eq))
		ariel_stop("sceVideoOutDeleteFlipEvent: a null or unknown event queue (the console's answer is not known)\n");
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < VO_MAX_EQ; i++)
		if (g_flip_eq[handle][i] == eq)
			g_flip_eq[handle][i] = 0;
	pthread_mutex_unlock(&g_lock);
	ariel_equeue_remove(eq, VO_EVENT_FLIP, EVFILT_VIDEO_OUT);
	return 0;
}

/* sceVideoOutVrrPegToFixedRate(handle, a, b) / sceVideoOutVrrUnpegFromFixedRate(handle): variable
 * refresh pinned to the fixed rate and released (AnyPS5 src/Output.cpp:541-560: a handle check,
 * any argument but 0 thrown at). The board's output runs at its fixed rate already; Ariel answers
 * 0, an unknown handle INVALID_HANDLE (AnyPS5 throws there), nonzero arguments stop the run. */
int sceVideoOutVrrPegToFixedRate(int handle, uint64_t a, uint64_t b)
{
	ARIEL_CALL("%d, %#llx, %#llx", handle, (unsigned long long)a, (unsigned long long)b);
	if (!ariel_videoout_is_open(handle))
		return VO_ERROR_INVALID_HANDLE;
	if (a || b)
		ariel_stop("sceVideoOutVrrPegToFixedRate: nonzero arguments (their meaning is not known)\n");
	return 0;
}

int sceVideoOutVrrUnpegFromFixedRate(int handle)
{
	ARIEL_CALL("%d", handle);
	return ariel_videoout_is_open(handle) ? 0 : VO_ERROR_INVALID_HANDLE;
}

/* A finished flip, on every queue registered for it. The record's data (AnyPS5 and
 * shadPS4 agree, rank 5: shadPS4 declares the same 12, 4 and 48 bit fields for its event data;
 * research/clean-room/av-videoout.md V1): bits 0-11 a time stamp's low bits, 12-15 the
 * flips since the last report (up to 15), 16-63 the flip argument's low 48 bits; fflags counts up
 * to 15 too. A flip while the event is still unreported adds to the one record (AnyPS5 queues a
 * second record instead: the spec, "Flip events"). */
struct flip_arg {
	int64_t arg;
};
static void flip_update(struct ariel_kevent *ev, bool pending, void *p)
{
	const struct flip_arg *f = p;
	uint64_t count = pending ? ((uint64_t)ev->data >> 12) & 0xf : 0;
	if (count < 0xf)
		count++;
	uint64_t ts = (clk_now_ns() % 1000000000ull) & 0xfffu;   /* tv_nsec & 0xfff, as before */
	ev->data = (intptr_t)(ts | count << 12 | ((uint64_t)f->arg & 0x0000ffffffffffffull) << 16);
	uint32_t ff = pending ? ev->fflags : 0;
	ev->fflags = ff < 0xf ? ff + 1 : ff;
}

void ariel_videoout_flip_done(int handle, int64_t flip_arg)
{
	if (handle <= 0 || handle >= VO_NUM_MAX)
		return;
	uint64_t eqs[VO_MAX_EQ];
	pthread_mutex_lock(&g_lock);
	memcpy(eqs, g_flip_eq[handle], sizeof eqs);
	pthread_mutex_unlock(&g_lock);
	struct flip_arg f = { flip_arg };
	for (int i = 0; i < VO_MAX_EQ; i++)
		if (eqs[i])
			ariel_equeue_trigger_fn(eqs[i], VO_EVENT_FLIP, EVFILT_VIDEO_OUT, flip_update, &f);
}

/* sceVideoOutGetEventId(ev): which video-out event a reported record is (AnyPS5 src/Event.cpp:171):
 * the record's ident for filter EVFILT_VIDEO_OUT and an ident of FLIP 0, VBLANK 1,
 * PRE_VBLANK_START 2, SET_MODE 8 or VRR_STATUS 16 (AnyPS5 VideoOutDriver.hpp:85-89);
 * INVALID_EVENT (0x8029000d) for another filter or ident; a null record INVALID_ADDRESS. None of
 * the three answers is measured on a PS5: AnyPS5 and the PS4 libraries of shadPS4 and fpPS4 agree
 * on the first two, the PS4 ones on the third, where AnyPS5 throws (AnyPS5 docs/dev/debt/
 * libSceVideoOut.md; level 2). Title A asks it of each record its flip queue reports
 * (eboot.bin+0x11e541b, after sceKernelGetEventFilter), then reads sceVideoOutGetFlipStatus. */
#define VO_ERROR_INVALID_EVENT ((int)0x8029000du)

int sceVideoOutGetEventId(const struct ariel_kevent *ev)
{
	ARIEL_CALL_HOT("%p", (const void *)ev);
	if (!ev)
		return (int)0x80290002u;        /* INVALID_ADDRESS */
	if (ev->filter != EVFILT_VIDEO_OUT)
		return VO_ERROR_INVALID_EVENT;
	switch (ev->ident) {
	case 0: case 1: case 2: case 8: case 16:
		return (int)ev->ident;
	default:
		return VO_ERROR_INVALID_EVENT;
	}
}

/* ===================================== the flip queue ===================================== */

/* sceVideoOutSubmitFlip(handle, index, flipMode, flipArg) queues a flip shown at a vblank (AnyPS5
 * src/Buffer.cpp:356-380, src/VideoOutDriver.cpp:520-527): index -1 BLANK and -2 BLACK need no
 * buffer, 0..15 a registered one; modes 1..6, every one shown at the next vsync there. A full queue
 * (16) answers FLIP_QUEUE_FULL. What AnyPS5 throws for (a port not open, a mode or an index out of
 * range, an unregistered buffer; unmeasured) stops the run.
 *
 * One worker per port shows the flips in order, each at the first vblank after it was submitted
 * and at least 1 + rate vblanks after the previous one (sceVideoOutSetFlipRate). Shown: count + 1,
 * the flip's argument, currentBuffer = its index, the process time and counter, one fewer pending,
 * then the flip event on every queue registered for it.
 *
 * The vblank: with no display attached (the gfx-ok runs, where the monitor is not Ariel's: the
 * "headless" output), a CLOCK_MONOTONIC grid at the connector's refresh rate; the scanout itself
 * attaches with the title's buffers (option 4A). */
#define VO_ERROR_FLIP_QUEUE_FULL ((int)0x80290012u)
#define VO_FLIP_QUEUE           16
#define VO_INDEX_BLACK          (-2)
#define VO_INDEX_BLANK          (-1)
#define VO_BUFFER_NUM_MAX       16

uint64_t sceKernelGetProcessTime(void);
uint64_t sceKernelGetProcessTimeCounter(void);

struct vo_flip {
	int index, mode;
	int64_t arg;
	uint64_t submitted_ns;
	uint32_t gpu_ns, gpu_extra_ns, gpu_flags;       /* the frame's GPU time (frame_ring.h ARIEL_FR_GPU*) */
};

struct vo_queue {
	pthread_t worker;
	bool running;
	pthread_cond_t cv;              /* CLOCK_MONOTONIC */
	struct vo_flip q[VO_FLIP_QUEUE];
	unsigned head, n;
	uint64_t period_ns, grid0_ns, last_vblank;     /* vblank k at grid0 + k * period */
	uint64_t last_shown_ns;         /* the screen: when the last flip's event came (its vblank) */
	bool any_shown;
	bool hold;                      /* the test's hook: the worker takes no flip while set */
	bool sampling;                  /* the worker reads a popped flip's buffer (its CPU sample):
	                                 * sceVideoOutClose waits for it as for the queue */
	struct {                        /* the last flips shown: argument, vblanks submitted, shown */
		int64_t arg;
		uint64_t submitted_k, shown_k;
	} hist[VO_FLIP_QUEUE];
	unsigned hist_n;
};
static struct vo_queue g_fq[VO_NUM_MAX];
static bool g_registered[VO_NUM_MAX][VO_BUFFER_NUM_MAX];       /* filled by RegisterBuffers */

static uint64_t mono_ns(void)
{
	return clk_now_ns();
}

static void sleep_until(uint64_t at_ns)
{
	clk_sleep_until(at_ns);
}

/* the port's vblank grid, g_lock held: vblank k at grid0 + k * period. The flip worker's once it
 * runs (it took the port's grid when it started, and keeps it across a close and a new open), else
 * the port's own from its open at the output's refresh rate (60 Hz with no monitor). */
static void port_grid(int handle, uint64_t *grid0, uint64_t *period)
{
	if (g_fq[handle].running) {
		*grid0 = g_fq[handle].grid0_ns;
		*period = g_fq[handle].period_ns;
		return;
	}
	read_output();
	*grid0 = g_port[handle].grid0_ns;
	*period = 1000000000ull / (g_out_hz ? g_out_hz : 60u);
}

/* ---- the screen (ariel-run --display; sdk/PROPOSAL-agc-runtime.md 4A and its amendment 1) ----
 * The system owns the mode and keeps the connector's own (sdk/PROPOSAL-display-plane.md A): at the
 * title's buffer registration the SDK display places the buffers' size on the primary plane,
 * centered with the aspect kept (1920x1080 at x 320 in 2560x1080); each registered buffer of port 1 becomes a KMS
 * framebuffer of the direct-memory BO behind it, at its offset (kernel_direct.c), in the DRM
 * format of its pixel format (ariel_videoout_drm_format(): XBGR8888, XRGB8888 or their 2101010 forms) and, tiled,
 * the plane's own SW_64KB_R_X modifier without DCC (IN_FORMATS; the title's DCC is decompressed
 * in place before each flip, agc_submit_gpu.c). The flip worker then shows a flip with
 * the SDK's flip on vblank (ariel_display_flip(), its event) instead of the headless clock; the
 * first one is the display's first commit (the plane only, the mode kept). The title's flip rate holds a flip until half a period past vblank
 * last + rate (the flip worker), so that the page flip lands on vblank last + 1 + rate. */
int ariel_direct_bo_at(uint64_t va, uint64_t len, amdgpu_bo_handle *bo, uint64_t *offset);
int ariel_direct_to_vram(uint64_t va, uint64_t len);
static struct ariel_display g_ds;
static bool g_ds_up;
#define VO_FPS_X 24u                    /* the counter: in the left black column of a 1920 buffer in 2560 */
#define VO_FPS_Y 24u
static bool g_fb_ok[16];
static void vo_on_flip(void *arg, const struct ariel_flip_event *ev);   /* frame telemetry, below */
static bool apart_running(void);        /* the system's blocking modeset apart, below */
/* the screen away (sdk/PROPOSAL-display-hotplug.md A; display_flip() below) */
static struct {
	bool away;
	uint64_t since_ns, last_poll_ns, total_ns;
	unsigned times, backs;
	bool back_refused;              /* a way back refused once: logged once */
	/* the system holding the screen (sdk/PROPOSAL-home-with-title-open.md 1A): away for that
	 * reason too, and no way back while it lasts */
	bool held;
	uint32_t hold;                  /* the hold acknowledged (the launcher's number) */
	uint64_t held_since_ns, held_total_ns;
	unsigned held_times;
	/* the lease revoked (the launcher closing the title, shell/launcher/launcher.c): away for good,
	 * no way back (the lessee's objects are gone, linux drm_lease.c _drm_lease_revoke()) */
	bool revoked;
} g_away;

static void display_stop(const char *what)
{
	char why[200];
	snprintf(why, sizeof why, "[videoout] the screen: %s\n", what);
	ariel_stop(why);
}

/* the display and the mode of the title's buffers */
/* --display with no monitor (none connected, or the shared monitor on another input): the run goes
 * on headless, its flips on the vblank clock, as without --display; decided once, at the first
 * buffer registration (a monitor that appears later is not taken up) */
static void headless_fallback(void)
{
	g_ariel.display = false;
	printf("[videoout] the screen: no monitor with a mode on any connector; the run goes on headless (flips on "
	       "a 60 Hz clock)\n");
}

static void display_up(unsigned w, unsigned h)
{
	if (g_ds_up || !g_ariel.display)
		return;
	pthread_mutex_lock(&g_lock);
	read_output();
	unsigned out_w = g_out_w;
	pthread_mutex_unlock(&g_lock);
	if (!out_w || ariel_display_open(&g_ds, g_ariel.dev)) {
		headless_fallback();
		return;
	}
	if (ariel_display_place(&g_ds, w, h))
		display_stop("the title's buffers cannot be placed in the connector's mode (ariel_display_place)");
	g_ds.on_flip = vo_on_flip;              /* frame telemetry: the kernel's vblank time and count */
	g_ds_up = true;
	/* the monitor going away and back (sdk/PROPOSAL-display-hotplug.md A): its uevents, or without
	 * them the flip events' bound and a status read every 500 ms while away */
	if (ariel_display_hotplug_fd(&g_ds) < 0)
		printf("[videoout] the screen: no uevent socket (%s); a monitor gone is seen by its flip events only\n",
		       strerror(errno));
	else
		printf("[videoout] the screen: hotplug uevents of %s watched\n", g_ds.hotplug_dev);
	printf("[videoout] the screen: connector %u, CRTC %u, its mode %s at %.3f Hz kept; the title's %ux%u "
	       "buffers at (%d, %d) %ux%u\n", g_ds.conn_id, g_ds.crtc_id, g_ds.mode.name, g_ds.refresh_hz, w, h,
	       g_ds.place.x, g_ds.place.y, g_ds.place.w, g_ds.place.h);
	if (g_ariel.fps) {
		/* a development aid: without the plane the run goes on without the counter */
		if (ariel_display_overlay(&g_ds, ARIEL_FPS_W, ARIEL_FPS_H))
			printf("[videoout] the screen: no overlay plane, no frame-rate counter (--fps)\n");
		else
			for (int i = 0; i < 2; i++)     /* the SDK's own BOs (display.c own_bo_create), in the title's VM */
				ariel_gpu_alloc_log(g_ds.overlay.buf[i].mem.va, g_ds.overlay.buf[i].mem.size, "VRAM",
						    i ? "the frame-rate counter's overlay buffer 1 (--fps)"
						      : "the frame-rate counter's overlay buffer 0 (--fps)");
		if (g_ds.overlay.on)
			printf("[videoout] the screen: the frame-rate counter on the overlay plane at (%u, %u), the flips "
			       "shown in each second (--fps)\n", VO_FPS_X, VO_FPS_Y);
	}
}

/* ---- the frame-rate counter (ariel-run --fps, sdk/PROPOSAL-overlay-plane.md A) ----
 * The flips of port 1 shown on the screen in each second (their flip events: the rate the player
 * sees, not the title's submissions). Once a second the flip worker draws the count into the
 * overlay's back buffer and it rides on the next flip; with no flip in the second, the worker
 * commits the overlay alone, so a stall reads 0. The flip worker alone touches it. */
static struct {
	uint64_t t0;                    /* the second's start; 0 before the first flip on the screen */
} g_fps;

/* ---- frame telemetry (sdk/PROPOSAL-frame-telemetry.md 1A, 2A; system/libs/frame_ring.h) ----
 * One record per flip of port 1, written by its flip worker. On the screen a picture's time and
 * vblank count are the kernel's flip event's (vo_on_flip(), set as the display's on_flip): not the
 * CPU's clock after the flip returns, which adds the worker's wake-up. The flip worker alone writes
 * g_ev and g_fw (vo_on_flip runs inside its dispatch calls). */
static struct ariel_frame_ring g_frames_own;   /* without a shared ring (ARIEL_PERF_FD): the summary's */
static struct ariel_frame_ring *g_frames = &g_frames_own;
static struct {
	bool fresh;                     /* an event came since the flip was asked */
	unsigned buffer;
	uint32_t seq;
	uint64_t vblank_ns;
} g_ev;
static struct {
	bool known, on_clock;           /* last_seq valid, and on which clock it was counted */
	uint32_t last_seq;
	bool cpu_clock;                 /* the test's control: the old way, the CPU's time after the flip */
	bool gpu_late;                  /* the test's control: a flip's GPU time lands in the next record */
	uint32_t late_gpu[3];           /* the control's carried values */
} g_fw;
static struct ariel_frame_rec g_fps_copy[ARIEL_FRAME_RING_N];   /* the flip worker's copy (the counter) */

static void vo_on_flip(void *arg, const struct ariel_flip_event *ev)
{
	(void)arg;
	g_ev.fresh = true;
	g_ev.buffer = ev->buffer;
	g_ev.seq = ev->sequence;
	g_ev.vblank_ns = ev->vblank_ns;
}

/* the record of a flip just shown: on the screen (screen true; same: the buffer was already there,
 * modeset: the first picture) or on the vblank clock at grid vblank k, time at_ns */
static void frame_record(const struct vo_flip *f, bool screen, bool same, bool modeset, uint64_t k, uint64_t at_ns,
			 uint64_t grid0_ns, uint64_t period_ns)
{
	struct ariel_frame_rec r = { .submitted_ns = f->submitted_ns, .flip_arg = f->arg, .index = f->index,
				     .gpu_ns = f->gpu_ns, .gpu_extra_ns = f->gpu_extra_ns, .gpu_flags = f->gpu_flags };
	if (g_fw.gpu_late) {            /* the control: the values handed to the next flip's record */
		r.gpu_ns = g_fw.late_gpu[0], r.gpu_extra_ns = g_fw.late_gpu[1], r.gpu_flags = g_fw.late_gpu[2];
		g_fw.late_gpu[0] = f->gpu_ns, g_fw.late_gpu[1] = f->gpu_extra_ns, g_fw.late_gpu[2] = f->gpu_flags;
	}
	bool counted = false;
	if (!screen) {
		r.flags = ARIEL_FR_CLOCK;
		r.shown_ns = at_ns;
		r.vblank_seq = (uint32_t)k;
		counted = true;
	} else if (same) {
		r.flags = ARIEL_FR_SCREEN | ARIEL_FR_SAME;
		r.shown_ns = mono_ns();
	} else if (g_fw.cpu_clock) {
		/* the control: the CPU's time and its grid count, as the counter did before 2026-11-17 */
		uint64_t now = mono_ns();
		r.flags = ARIEL_FR_SCREEN | ARIEL_FR_CPU;
		r.shown_ns = now;
		r.vblank_seq = (uint32_t)((now - grid0_ns) / period_ns);
		counted = true;
	} else if (!modeset && g_ev.fresh && g_ev.buffer == (unsigned)f->index) {
		r.flags = ARIEL_FR_SCREEN;
		r.shown_ns = g_ev.vblank_ns;
		r.vblank_seq = g_ev.seq;
		counted = true;
	} else {
		/* the modeset (no event), or an event not seen: the CPU's time, the count not known */
		r.flags = ARIEL_FR_SCREEN | (modeset ? ARIEL_FR_MODESET : ARIEL_FR_CPU);
		r.shown_ns = mono_ns();
	}
	g_ev.fresh = false;
	if (counted) {
		bool clock = !screen;
		if (g_fw.known && g_fw.on_clock == clock)
			r.held = r.vblank_seq - g_fw.last_seq;
		g_fw.known = true;
		g_fw.on_clock = clock;
		g_fw.last_seq = r.vblank_seq;
	} else if (!same) {
		g_fw.known = false;     /* a picture with no count: the next one's held is not known */
	}
	g_frames->period_ns = period_ns;
	ariel_frame_push(g_frames, &r);
}

/* the test's hooks (system/test_videoout.c): the records so far (the last ones, oldest first), and
 * the control that times flips with the CPU's clock instead of the flip event */
unsigned ariel_videoout_frames(struct ariel_frame_rec *out, unsigned max)
{
	return ariel_frame_copy(g_frames, out, max);
}

/* The ring in shared memory (ARIEL_PERF_FD; system/loader/ariel_run.c, before the title runs, so
 * before the flip worker exists): set up here, the records of port 1 go to it from now on */
void ariel_videoout_frame_ring(struct ariel_frame_ring *ring)
{
	ariel_frame_ring_init(ring);
	g_frames = ring;
}

void ariel_videoout_frame_clock_cpu(int on)
{
	g_fw.cpu_clock = on != 0;
}

void ariel_videoout_frame_gpu_late(int on)
{
	g_fw.gpu_late = on != 0;
}

/* a second over: the counter redrawn and set to show on the next commit; true if it was. The rate
 * is the pictures whose vblank fell in the second (the records', the same numbers as the HUD) */
static bool fps_second(uint64_t now)
{
	if (!g_ds.overlay.on || !g_fps.t0 || now - g_fps.t0 < 1000000000ull)
		return false;
	struct ariel_frame_stats st;
	unsigned nrec = ariel_frame_copy(g_frames, g_fps_copy, 256u);
	ariel_frame_stats(g_fps_copy, nrec, g_fps.t0, now, &st);
	unsigned fps = (unsigned)(st.fps + 0.5);
	unsigned pitch;
	uint32_t *px = ariel_display_overlay_back(&g_ds, &pitch);
	ariel_fps_draw(px, pitch, ARIEL_FPS_W, ARIEL_FPS_H, fps);
	ariel_display_overlay_show(&g_ds, true, VO_FPS_X, VO_FPS_Y);
	g_fps.t0 = now;
	return true;
}

/* The DRM format of a display buffer's pixel format, 0 for one the screen does not show. The two
 * 8-bit formats the titles register differ only in the order of the colour bytes (AnyPS5
 * DisplayFormat.cpp DisplayRedLow() and DisplayTexelFormat(); the constants DisplayBuffer.cpp:29-30):
 * R8G8B8A8 0x8000000022000000, red low = bytes R, G, B, A = DRM XBGR8888; B8G8R8A8
 * 0x8000000000000000, red high = bytes B, G, R, A = DRM XRGB8888 (drm_fourcc.h: both
 * little-endian, X = the alpha byte, which the plane ignores). Bit 56 (0x0100000000000000) makes
 * either the 10-bit variant, 2:10:10:10 in a dword with the same colour order (AnyPS5 1891347
 * DisplayFormat.cpp:9 PixelFormatUnormBit, :18-20 DisplayTenBit(), :41 the red-low one
 * A2B10G10R10, the other A2R10G10B10): 0x8100000022000000 = DRM XBGR2101010 ([31:0] x:B:G:R),
 * 0x8100000000000000 = DRM XRGB2101010 ([31:0] x:R:G:B, title F's, 2026-12-07); the display
 * engine scans both out with the same 64K_R_X modifier (kernel amdgpu_dm_plane.c rgb_formats and
 * format_mod_supported: a 4-byte format takes it). Half float and PQ (0x8100070422000000 and
 * 0x8100070400000000, BT.2100 transfer bits) are not mapped: no title has registered one. */
uint32_t ariel_videoout_drm_format(uint64_t pixel_format)
{
	if (pixel_format == 0x8000000022000000ull)
		return DRM_FORMAT_XBGR8888;
	if (pixel_format == 0x8000000000000000ull)
		return DRM_FORMAT_XRGB8888;
	if (pixel_format == 0x8100000022000000ull)
		return DRM_FORMAT_XBGR2101010;
	if (pixel_format == 0x8100000000000000ull)
		return DRM_FORMAT_XRGB2101010;
	return 0;
}

/* the primary plane's modifier for `fourcc` with TILE_VERSION GFX10, TILE 64K_R_X, no DCC (0: none) */
static uint64_t r_x_modifier(uint32_t fourcc)
{
	int fd = g_ariel.dev->fd;
	uint64_t found = 0;
	unsigned ci = 0;
	drmModeRes *res = drmModeGetResources(fd);
	for (int i = 0; res && i < res->count_crtcs; i++)
		if (res->crtcs[i] == g_ds.crtc_id)
			ci = (unsigned)i;
	drmModeFreeResources(res);
	drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
	drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
	for (uint32_t i = 0; pr && i < pr->count_planes && !found; i++) {
		drmModePlane *pl = drmModeGetPlane(fd, pr->planes[i]);
		drmModeObjectProperties *props = drmModeObjectGetProperties(fd, pr->planes[i], DRM_MODE_OBJECT_PLANE);
		bool primary = false;
		drmModePropertyBlobRes *blob = NULL;
		for (uint32_t j = 0; props && j < props->count_props; j++) {
			drmModePropertyRes *p = drmModeGetProperty(fd, props->props[j]);
			if (!p)
				continue;
			if (!strcmp(p->name, "type"))
				primary = props->prop_values[j] == DRM_PLANE_TYPE_PRIMARY;
			else if (!strcmp(p->name, "IN_FORMATS"))
				blob = drmModeGetPropertyBlob(fd, (uint32_t)props->prop_values[j]);
			drmModeFreeProperty(p);
		}
		if (pl && blob && primary && (pl->possible_crtcs & (1u << ci))) {
			drmModeFormatModifierIterator it = { 0 };
			while (drmModeFormatModifierBlobIterNext(blob, &it))
				if (it.fmt == fourcc && IS_AMD_FMT_MOD(it.mod) &&
				    AMD_FMT_MOD_GET(TILE_VERSION, it.mod) == AMD_FMT_MOD_TILE_VER_GFX10 &&
				    AMD_FMT_MOD_GET(TILE, it.mod) == AMD_FMT_MOD_TILE_GFX9_64K_R_X && !AMD_FMT_MOD_GET(DCC, it.mod)) {
					found = it.mod;
					break;
				}
		}
		if (blob)
			drmModeFreePropertyBlob(blob);
		drmModeFreeObjectProperties(props);
		drmModeFreePlane(pl);
	}
	drmModeFreePlaneResources(pr);
	return found;
}

/* slot of port 1 as a framebuffer; data: the title's address; tiled or linear (pitch in pixels) */
static void display_buffer(int slot, const void *data, unsigned w, unsigned h, bool tiled, unsigned pitch_px,
			   uint64_t pixel_format)
{
	if (slot >= ARIEL_DISPLAY_MAX_FB)
		display_stop("a display buffer past the SDK display's slots (ARIEL_DISPLAY_MAX_FB)");
	display_up(w, h);
	if (!g_ariel.display)
		return;                 /* no monitor: headless (headless_fallback()) */
	uint32_t fourcc = ariel_videoout_drm_format(pixel_format);
	if (!fourcc) {
		char why[160];
		snprintf(why, sizeof why, "pixel format %#llx is not one of 0x8000000022000000, 0x8000000000000000 "
			 "or their 10-bit forms 0x81...", (unsigned long long)pixel_format);
		display_stop(why);
	}
	/* the format's fourcc as text (XB24, XR24, XB30, XR30: drm_fourcc.h's four characters) */
	char fcc[5] = { (char)fourcc, (char)(fourcc >> 8), (char)(fourcc >> 16), (char)(fourcc >> 24), 0 };
	static uint32_t mod_fmt[4];             /* the plane's 64K_R_X modifier of each format, found once */
	static uint64_t mod_of[4];
	uint64_t *mp = NULL;
	for (int i = 0; i < 4 && !mp; i++)
		if (mod_fmt[i] == fourcc || !mod_fmt[i]) {
			mod_fmt[i] = fourcc;
			mp = &mod_of[i];
		}
	if (tiled && !*mp && !(*mp = r_x_modifier(fourcc))) {
		char why[96];
		snprintf(why, sizeof why, "the primary plane lists no 64K_R_X modifier without DCC for %s", fcc);
		display_stop(why);
	}
	uint64_t mod = *mp;
	uint32_t pitch = (tiled ? w : (pitch_px ? pitch_px : w)) * 4u;
	uint64_t len = (uint64_t)pitch * (tiled ? (h + 127u) / 128u * 128u : h);   /* 64K_R_X: 128-row blocks */
	amdgpu_bo_handle bo;
	uint64_t off;
	uint32_t gem;
	ariel_direct_to_vram((uint64_t)(uintptr_t)data, len);   /* scanout from VRAM; logged; GTT if refused */
	if (ariel_direct_bo_at((uint64_t)(uintptr_t)data, len, &bo, &off) || off > UINT32_MAX)
		display_stop("a display buffer not in one direct-memory BO");
	if (amdgpu_bo_export(bo, amdgpu_bo_handle_type_kms, &gem))
		display_stop("amdgpu_bo_export(kms) refused the BO");
	uint32_t handles[4] = { gem }, pitches[4] = { pitch }, offsets[4] = { (uint32_t)off };
	uint64_t mods[4] = { tiled ? mod : DRM_FORMAT_MOD_LINEAR };
	uint32_t fb;
	if (drmModeAddFB2WithModifiers(g_ariel.dev->fd, w, h, fourcc, handles, pitches, offsets, mods, &fb,
				       DRM_MODE_FB_MODIFIERS)) {
		char why[160];
		snprintf(why, sizeof why, "drmModeAddFB2WithModifiers refused display buffer %d (%s)", slot, strerror(errno));
		display_stop(why);
	}
	g_ds.fb[slot].fb_id = fb;
	if ((unsigned)slot + 1u > g_ds.nfb)
		g_ds.nfb = (unsigned)slot + 1u;
	g_fb_ok[slot] = true;
	printf("[videoout] the screen: display buffer %d = framebuffer %u (%s, BO offset %#" PRIx64 ", pitch %u, "
	       "modifier %#" PRIx64 ")\n", slot, fb, fcc, off, pitch, mods[0]);
}

/* shows display buffer `index` on the screen at the next vblank, back when it is on the CRTC */
/* where the time goes on the screen (ariel-run --run-for's summary): the flips shown there, the
 * time each spent from its turn in the queue to its flip event, and the time between the title's
 * submissions */
#define VO_TIMELINE_S 5u
#define VO_TIMELINE_N 120
static struct {
	unsigned screen, clock;
	uint64_t flip_sum_ns, flip_max_ns, gap_sum_ns, gap_max_ns, last_submit_ns;
	unsigned gaps;
	unsigned per_step[VO_TIMELINE_N];       /* flips shown in each VO_TIMELINE_S seconds of the run */
	unsigned lit_step[VO_TIMELINE_N];       /* 1 + the most non-black samples of a flipped buffer; 0 none */
	unsigned lit_last;                      /* 1 + the non-black samples of the last sample; 0 none */
	uint64_t sig_last;                      /* the last sample's signature (valid when lit_last) */
	uint64_t last_sample_ns;
} g_vstat;
static uint64_t g_vt0;

/* What a flipped buffer holds (ariel-run --run-for's summary): a title whose flips reach the
 * screen can still show black, and a headless run cannot look. Once a second the flip worker reads
 * VO_SAMPLES pixels of port 1's flipped buffer, evenly spaced over its first width x height pixels
 * (pitch x height when linear; a tiled buffer is padded past that, so the read stays inside it,
 * and tiling only moves pixels, it does not change how many are lit), and counts the ones whose
 * colour bits are not all zero. The 8-bit pixel formats the titles register keep alpha in the
 * dword's top byte (R8G8B8A8 0x8000000022000000 and B8G8R8A8 0x8000000000000000, AnyPS5
 * DisplayBuffer.cpp:29-30, red low and red high in the low three bytes), so the colour is the low
 * 24 bits; their 10-bit variants (bit 56, ariel_videoout_drm_format()) keep it in the top 2 bits,
 * so the colour is the low 30. Another format is not sampled. Returns the count, or -1 when not
 * sampled. */
#define VO_SAMPLES 4096u
#define VO_PF_B8G8R8A8 0x8000000000000000ull
#define VO_PF_R8G8B8A8 0x8000000022000000ull
#define VO_PF_TEN_BIT  0x0100000000000000ull
/* With sig: also the samples' signature (--pad-control's status, sdk/PROPOSAL-scripted-input.md step
 * 3), a 64-bit FNV-1a over the same samples' colour bytes in sample order (FNV offset basis
 * 0xcbf29ce484222325, prime 0x100000001b3: the published FNV-1a 64 parameters, Fowler, Noll, Vo,
 * draft-eastlake-fnv), so a screen that changes in one sampled pixel changes it (a development aid:
 * nothing the title sees) */
int ariel_videoout_sample(const void *data, uint32_t width, uint32_t height, uint32_t pitch, uint64_t pf,
			  uint64_t *sig)
{
	uint64_t pf8 = pf & ~VO_PF_TEN_BIT;
	if (!data || (pf8 != VO_PF_B8G8R8A8 && pf8 != VO_PF_R8G8B8A8))
		return -1;
	uint32_t mask = pf & VO_PF_TEN_BIT ? 0x3fffffffu : 0x00ffffffu;
	int nbytes = pf & VO_PF_TEN_BIT ? 4 : 3;
	uint64_t n = (uint64_t)(pitch ? pitch : width) * height;
	if (n < VO_SAMPLES)
		return -1;
	const volatile uint32_t *px = data;
	int lit = 0;
	uint64_t h = 0xcbf29ce484222325ull;
	for (uint64_t i = 0; i < VO_SAMPLES; i++) {
		uint32_t c = px[i * n / VO_SAMPLES] & mask;
		if (c)
			lit++;
#if VO_SIG_MUTATION != 1        /* control (make check): the signature over the count, not the pixels */
		for (int b = 0; b < nbytes; b++)
			h = (h ^ ((c >> (8 * b)) & 0xffu)) * 0x100000001b3ull;
#endif
	}
#if VO_SIG_MUTATION == 1
	(void)nbytes;
	for (int b = 0; b < 4; b++)
		h = (h ^ (((uint32_t)lit >> (8 * b)) & 0xffu)) * 0x100000001b3ull;
#endif
	if (sig)
		*sig = h;
	return lit;
}

int ariel_videoout_nonblack(const void *data, uint32_t width, uint32_t height, uint32_t pitch, uint64_t pf)
{
	return ariel_videoout_sample(data, width, height, pitch, pf, NULL);
}

__attribute__((constructor)) static void vstat_start(void)
{
	g_vt0 = mono_ns();
}

/* SW_64KB_R_X at 32 bpp: 64 KiB blocks of 128 x 128 pixels, both sides rounded up to them; linear:
 * pitch x height. The pitch in pixels in *pitch_out */
static uint64_t frame_bytes(uint32_t w, uint32_t h, bool tiled, uint32_t pitch_px, uint32_t *pitch_out)
{
	uint32_t pitch = tiled ? (w + 127u) / 128u * 128u : (pitch_px ? pitch_px : w);
	*pitch_out = pitch;
	return (uint64_t)pitch * 4u * (tiled ? (h + 127u) / 128u * 128u : h);
}

/* len bytes to dir/name (mode 0644, or 0600 for the --pad-control directory's); 0 or -1 (printed) */
static int frame_write(const char *dir, const char *name, const void *data, uint64_t len, mode_t mode,
		       const char *who)
{
	char path[4096];
	if ((size_t)snprintf(path, sizeof path, "%s/%s", dir, name) >= sizeof path)
		return -1;
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
	if (fd < 0) {
		printf("[videoout] %s: %s not written (errno %d)\n", who, path, errno);
		return -1;
	}
	const uint8_t *p = data;
	uint64_t done = 0;
	while (done < len) {
		ssize_t k = write(fd, p + done, len - done > (1u << 24) ? (1u << 24) : (size_t)(len - done));
		if (k <= 0)
			break;
		done += (uint64_t)k;
	}
	close(fd);
	if (done != len) {
		printf("[videoout] %s: %s short (%" PRIu64 " of %" PRIu64 " bytes)\n", who, path, done, len);
		return -1;
	}
	return 0;
}

/* one frames.txt line, without its newline */
static void frame_fields(char *out, size_t n, const char *name, uint32_t w, uint32_t h, bool tiled, uint32_t pitch,
			 uint64_t pf, uint64_t len, uint64_t ms)
{
	snprintf(out, n, "%s %u %u %s %u %#" PRIx64 " %" PRIu64 " %" PRIu64, name, w, h, tiled ? "tiled" : "linear",
		 pitch, pf, len, ms);
}

/* A flipped buffer written to a file, so a headless run can be looked at (ARIEL_FRAME_DUMP=<dir>;
 * the frame is the title's content: the dir is under private/, never committed). The bytes are the
 * buffer as the GPU left it: a tiled buffer (SW_64KB_R_X, the plane's modifier above) is written
 * whole, w x h rounded up to its 128-row blocks, and made linear offline by tools/texc --detile
 * with Mesa's addrlib. One line per frame in <dir>/frames.txt:
 *   <file> <w> <h> <tiled|linear> <pitch in pixels> <pixel format> <bytes> <ms since start>
 * Returns the bytes written, or -1 (nothing written, the reason printed). */
int ariel_videoout_frame_dump(const char *dir, const char *name, const void *data, uint32_t w, uint32_t h,
			      bool tiled, uint32_t pitch_px, uint64_t pf, uint64_t ms)
{
	if (!dir || !name || !data || !w || !h)
		return -1;
	uint32_t pitch;
	uint64_t len = frame_bytes(w, h, tiled, pitch_px, &pitch);
	if (frame_write(dir, name, data, len, 0644, "frame dump"))
		return -1;
	char path[4096];
	if ((size_t)snprintf(path, sizeof path, "%s/frames.txt", dir) < sizeof path) {
		int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
		if (fd >= 0) {
			char line[256];
			frame_fields(line, sizeof line, name, w, h, tiled, pitch, pf, len, ms);
			dprintf(fd, "%s\n", line);
			close(fd);
		}
	}
	printf("[videoout] frame dump: %s/%s, %ux%u %s, %" PRIu64 " bytes at %" PRIu64 " ms\n", dir, name, w, h,
	       tiled ? "tiled" : "linear", len, ms);
	return (int)(len > INT32_MAX ? INT32_MAX : len);
}

/* ARIEL_FRAME_DUMP_AT: the seconds since the start to write a frame at (comma separated; default
 * 3,15,30,44). The flip worker samples once a second, so a frame lands within a second after each.
 * ARIEL_FRAME_DUMP_BURST=N (default 1, at most 64): from each of those times, N flipped buffers in a
 * row, every flip sampled until the burst is over (frame-060s-0.bin ... frame-060s-<N-1>.bin; with
 * N = 1 the name stays frame-060s.bin). Writing a 3840x2160 frame holds the flip worker for a while,
 * so a burst slows the title's flips; the frames are still consecutive flips of the title. */
#define VO_DUMP_AT_MAX 16
#define VO_DUMP_BURST_MAX 64u
static unsigned g_dump_at[VO_DUMP_AT_MAX], g_dump_n, g_dump_next;
static unsigned g_dump_burst = 1, g_dump_left, g_dump_k, g_dump_s;
static const char *g_dump_dir;

/* the times and the burst length (and a reset); at = NULL or "" takes the default times */
void ariel_videoout_dump_setup(const char *at, unsigned burst)
{
	g_dump_n = g_dump_next = g_dump_left = g_dump_k = g_dump_s = 0;
	g_dump_burst = !burst ? 1u : burst > VO_DUMP_BURST_MAX ? VO_DUMP_BURST_MAX : burst;
	if (!at || !*at)
		at = "3,15,30,44";
	unsigned last = 0;
	for (const char *c = at; *c && g_dump_n < VO_DUMP_AT_MAX;) {
		char *end;
		unsigned long s = strtoul(c, &end, 10);
		if (end == c)
			break;
		if (!g_dump_n || s > last)      /* increasing only */
			g_dump_at[g_dump_n++] = (unsigned)s;
		last = (unsigned)s;
		c = *end == ',' ? end + 1 : end;
	}
}

/* a burst under way: the flip worker samples every flip, not once a second */
bool ariel_videoout_dump_burst_on(void)
{
	return g_dump_left > 0;
}

/* for a sampled flip at `ms` since the start: 1 and the file name if this frame is to be written */
int ariel_videoout_dump_due(uint64_t ms, char *name, size_t len)
{
	if (!g_dump_left) {
		if (g_dump_next >= g_dump_n || ms < (uint64_t)g_dump_at[g_dump_next] * 1000u)
			return 0;
		g_dump_s = g_dump_at[g_dump_next];
		while (g_dump_next < g_dump_n && ms >= (uint64_t)g_dump_at[g_dump_next] * 1000u)
			g_dump_next++;          /* one frame (or burst) for every time already passed */
		g_dump_left = g_dump_burst;
		g_dump_k = 0;
	}
	if (g_dump_burst == 1)
		snprintf(name, len, "frame-%03us.bin", g_dump_s);
	else
		snprintf(name, len, "frame-%03us-%u.bin", g_dump_s, g_dump_k);
	g_dump_k++;
	g_dump_left--;
	return 1;
}

static void frame_dump_init(void)
{
	g_dump_dir = getenv("ARIEL_FRAME_DUMP");
	if (!g_dump_dir || !*g_dump_dir) {
		g_dump_dir = NULL;
		return;
	}
	const char *burst = getenv("ARIEL_FRAME_DUMP_BURST");
	ariel_videoout_dump_setup(getenv("ARIEL_FRAME_DUMP_AT"), burst ? (unsigned)strtoul(burst, NULL, 10) : 1u);
	printf("[videoout] frame dump: %u time(s), %u frame(s) in a row from each, into %s\n", g_dump_n,
	       g_dump_burst, g_dump_dir);
}

static pthread_once_t g_dump_once = PTHREAD_ONCE_INIT;

/* in the flip worker, before choosing to sample: a burst under way wants this flip too */
static bool frame_dump_wants_flip(void)
{
	pthread_once(&g_dump_once, frame_dump_init);
	return g_dump_dir && ariel_videoout_dump_burst_on();
}

/* in the flip worker, after a sample: the frame due at this time, if any */
static void frame_dump_maybe(const void *data, uint32_t w, uint32_t h, bool tiled, uint32_t pitch_px, uint64_t pf)
{
	pthread_once(&g_dump_once, frame_dump_init);
	if (!g_dump_dir)
		return;
	uint64_t ms = (mono_ns() - g_vt0) / 1000000ull;
	char name[64];
	if (ariel_videoout_dump_due(ms, name, sizeof name))
		ariel_videoout_frame_dump(g_dump_dir, name, data, w, h, tiled, pitch_px, pf, ms);
}

/* ---- ariel-run --pad-control's `frame` (sdk/PROPOSAL-scripted-input.md section 3, step 2) ----
 * A development aid, off until the first request. A request asks the flip worker for its next
 * sample: in that turn, after the flip is published and while the buffer is the one shown (the
 * sampler's rule above: the title does not render into it until it leaves the screen), the worker
 * copies the buffer, the same pointer, size and format sample_target() gives, through the title's
 * CPU mapping into a staging copy in this process's memory (kept for the next request: about 9 MB
 * for a 1920x1080 tiled buffer, 33 MB for 3840x2160). That copy is its only extra work, timed on the
 * clock seam (CLOCK_MONOTONIC on the board). A writer thread then writes frame-<n>.bin (the bytes
 * as the frame dump writes them) and frame-<n>.txt (its frames.txt line) into the run's 0700
 * directory, off the flip worker's path and off the title's. No GPU work. One request at a time: a
 * second one while one is asked or being written is refused, naming it. */
enum { FR_IDLE, FR_ASKED, FR_COPIED, FR_DONE, FR_FAILED };
static struct {
	pthread_mutex_t mu;
	pthread_cond_t cv;
	int state;                      /* FR_*; read without mu by the flip worker (atomic) */
	bool writer;
	unsigned n;                     /* the last request's number (frame-<n>) */
	char dir[256];
	uint8_t *buf;                   /* the staging copy */
	uint64_t cap, len, copy_ns, ms;
	uint32_t w, h, pitch;
	bool tiled;
	uint64_t pf;
	char result[512];               /* FR_DONE: the reply's fields; FR_FAILED: why */
} g_fr = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER };
#ifdef ARIEL_VO_TEST
static int g_fr_next_buffer;            /* the test's control: the copy from the next slot, not the shown one */
void ariel_videoout_frame_next_buffer(int on)
{
	__atomic_store_n(&g_fr_next_buffer, on, __ATOMIC_RELAXED);
}
#endif

static bool frame_asked(void)
{
	return __atomic_load_n(&g_fr.state, __ATOMIC_ACQUIRE) == FR_ASKED;
}

static void *frame_writer(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_fr.mu);
	for (;;) {
		while (g_fr.state != FR_COPIED)
			clk_cond_wait(&g_fr.cv, &g_fr.mu);
		/* the staging copy is the writer's until the state moves on: the flip worker copies only
		 * into an asked request */
		unsigned n = g_fr.n;
		char dir[sizeof g_fr.dir], name[32], txt[32], line[256];
		snprintf(dir, sizeof dir, "%s", g_fr.dir);
		const uint8_t *buf = g_fr.buf;
		uint64_t len = g_fr.len, copy_ns = g_fr.copy_ns, ms = g_fr.ms;
		uint32_t w = g_fr.w, h = g_fr.h, pitch = g_fr.pitch;
		bool tiled = g_fr.tiled;
		uint64_t pf = g_fr.pf;
		pthread_mutex_unlock(&g_fr.mu);
		snprintf(name, sizeof name, "frame-%u.bin", n);
		snprintf(txt, sizeof txt, "frame-%u.txt", n);
		frame_fields(line, sizeof line, name, w, h, tiled, pitch, pf, len, ms);
		int ok = !frame_write(dir, name, buf, len, 0600, "pad-control frame");
		if (ok) {
			char l2[sizeof line + 1];
			snprintf(l2, sizeof l2, "%s\n", line);
			ok = !frame_write(dir, txt, l2, strlen(l2), 0600, "pad-control frame");
		}
		printf("[videoout] pad-control frame-%u: %ux%u %s, %" PRIu64 " bytes copied by the flip worker in %.3f ms; "
		       "%s\n", n, w, h, tiled ? "tiled" : "linear", len, (double)copy_ns / 1e6,
		       ok ? "written" : "not written");
		pthread_mutex_lock(&g_fr.mu);
		if (ok)
			snprintf(g_fr.result, sizeof g_fr.result, "%s/%s %u %u %s %u %#" PRIx64 " %" PRIu64 " %" PRIu64
				 " copy_ms=%.3f", dir, name, w, h, tiled ? "tiled" : "linear", pitch, pf, len, ms,
				 (double)copy_ns / 1e6);
		else
			snprintf(g_fr.result, sizeof g_fr.result, "frame-%u not written in %s", n, dir);
		__atomic_store_n(&g_fr.state, ok ? FR_DONE : FR_FAILED, __ATOMIC_RELEASE);
	}
	return NULL;
}

/* a request: the next sampled flip of port 1 copied, then written into dir (the run's 0700
 * directory). 0 asked (*n its number), -1 refused (why) */
int ariel_videoout_frame_ask(const char *dir, unsigned *n, char *why, size_t why_n)
{
	if (!dir || strlen(dir) >= sizeof g_fr.dir) {
		snprintf(why, why_n, "no directory for the frame");
		return -1;
	}
	pthread_mutex_lock(&g_fr.mu);
	if (g_fr.state == FR_ASKED || g_fr.state == FR_COPIED) {
		snprintf(why, why_n, "frame-%u still pending (%s)", g_fr.n,
			 g_fr.state == FR_ASKED ? "no flip sampled since it was asked" : "being written");
		pthread_mutex_unlock(&g_fr.mu);
		return -1;
	}
	if (!g_fr.writer) {
		pthread_t t;
		if (clk_thread_create(&t, NULL, frame_writer, NULL)) {
			pthread_mutex_unlock(&g_fr.mu);
			snprintf(why, why_n, "the frame writer thread cannot be started");
			return -1;
		}
		pthread_detach(t);
		g_fr.writer = true;
	}
	snprintf(g_fr.dir, sizeof g_fr.dir, "%s", dir);
	*n = ++g_fr.n;
	g_fr.result[0] = 0;
	__atomic_store_n(&g_fr.state, FR_ASKED, __ATOMIC_RELEASE);
	pthread_mutex_unlock(&g_fr.mu);
	return 0;
}

/* request n: 0 pending, 1 written (out: "<path> <w> <h> <tiled|linear> <pitch> <pixel format>
 * <bytes> <ms since start> copy_ms=<ms>"), -1 failed or not the last request (out: why) */
int ariel_videoout_frame_poll(unsigned n, char *out, size_t out_n)
{
	pthread_mutex_lock(&g_fr.mu);
	int r;
	if (!n || n != g_fr.n) {
		snprintf(out, out_n, "frame-%u is not the last request", n);
		r = -1;
	} else if (g_fr.state == FR_ASKED || g_fr.state == FR_COPIED) {
		r = 0;
	} else {
		snprintf(out, out_n, "%s", g_fr.result);
		r = g_fr.state == FR_DONE ? 1 : -1;
	}
	pthread_mutex_unlock(&g_fr.mu);
	return r;
}

/* in the flip worker, after the flip is published, for a sampled buffer still on the screen: the
 * asked request's copy (only the copy; the writer writes it) */
static void frame_copy(const void *data, uint32_t w, uint32_t h, bool tiled, uint32_t pitch_px, uint64_t pf)
{
	if (!frame_asked() || !data || !w || !h)
		return;
	uint32_t pitch;
	uint64_t len = frame_bytes(w, h, tiled, pitch_px, &pitch);
	pthread_mutex_lock(&g_fr.mu);
	if (g_fr.state != FR_ASKED) {
		pthread_mutex_unlock(&g_fr.mu);
		return;
	}
	if (g_fr.cap < len) {
		free(g_fr.buf);
		g_fr.buf = malloc(len);
		g_fr.cap = g_fr.buf ? len : 0;
	}
	if (!g_fr.buf) {
		snprintf(g_fr.result, sizeof g_fr.result, "frame-%u: no memory for a %" PRIu64 "-byte copy", g_fr.n, len);
		__atomic_store_n(&g_fr.state, FR_FAILED, __ATOMIC_RELEASE);
		pthread_mutex_unlock(&g_fr.mu);
		return;
	}
	uint64_t t0 = clk_now_ns();
	memcpy(g_fr.buf, data, len);
	g_fr.copy_ns = clk_now_ns() - t0;
	g_fr.len = len;
	g_fr.w = w, g_fr.h = h, g_fr.pitch = pitch, g_fr.tiled = tiled, g_fr.pf = pf;
	g_fr.ms = (mono_ns() - g_vt0) / 1000000ull;
	__atomic_store_n(&g_fr.state, FR_COPIED, __ATOMIC_RELEASE);
	clk_cond_signal(&g_fr.cv);
	pthread_mutex_unlock(&g_fr.mu);
}

/* the run summary's frame pacing (sdk/PROPOSAL-frame-telemetry.md): the last records of port 1 */
static void frame_report(void)
{
	static struct ariel_frame_rec copy[ARIEL_FRAME_RING_N];
	unsigned n = ariel_frame_copy(g_frames, copy, ARIEL_FRAME_RING_N);
	if (!n)
		return;
	unsigned screen = 0, clock = 0;
	for (unsigned i = 0; i < n; i++) {
		screen += (copy[i].flags & ARIEL_FR_SCREEN) && !(copy[i].flags & (ARIEL_FR_CPU | ARIEL_FR_MODESET | ARIEL_FR_SAME));
		clock += (copy[i].flags & ARIEL_FR_CLOCK) != 0;
	}
	struct ariel_frame_stats st;
	ariel_frame_stats(copy, n, copy[0].shown_ns, copy[n - 1].shown_ns + 1u, &st);
	printf("[run] video out: frame pacing of the last %u flip(s) (%u timed by the kernel's flip event, %u on the "
	       "vblank clock): %u picture(s), %.1f fps over their span; screen time p50 %.2f ms, p99 %.2f, max %.2f, "
	       "1%% low %.1f fps; vblanks held 1: %u, 2: %u, 3: %u, 4+: %u (%u not measured); %u held longer than the "
	       "median (%u), by %u vblank(s); submission to screen p50 %.2f ms; %u flip(s) of the buffer already "
	       "shown\n", n, screen, clock, st.pictures, st.fps, st.p50_ns / 1e6, st.p99_ns / 1e6, st.max_ns / 1e6,
	       st.low1_fps, st.held[1], st.held[2], st.held[3], st.held[4], st.unmeasured, st.long_frames,
	       st.held_median, st.long_vblanks, st.latency_p50_ns / 1e6, st.same);
	unsigned cpuflips = 0;
	for (unsigned i = 0; i < n; i++)
		cpuflips += (copy[i].gpu_flags & ARIEL_FR_GPU_CPUFLIP) != 0;
	if (st.gpu_known || cpuflips)
		printf("[run] video out: GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md), %u of the %u flip(s) known: "
		       "the title's p50 %.3f ms, p99 %.3f, max %.3f; the system's extra (DCC decompress) p50 %.3f ms; %u "
		       "flip(s) made from the CPU\n", st.gpu_known, st.gpu_flips, st.gpu_p50_ns / 1e6, st.gpu_p99_ns / 1e6,
		       st.gpu_max_ns / 1e6, st.gpu_extra_p50_ns / 1e6, cpuflips);
}

void ariel_videoout_report(void)
{
	pthread_mutex_lock(&g_lock);
	int last = -1;
	for (int i = 0; i < VO_TIMELINE_N; i++)
		if (g_vstat.per_step[i])
			last = i;
	printf("[run] video out: flips shown in each %u s since the run started (%s):", VO_TIMELINE_S,
	       g_vstat.screen ? "the screen" : "the vblank clock");
	for (int i = 0; i <= last; i++)
		printf(" %u", g_vstat.per_step[i]);
	printf("\n");
	printf("[run] video out: %u flip(s) on the screen (each %.2f ms on average from its turn to its flip event, at "
	       "most %.2f ms), %u on the vblank clock; between the title's submissions %.2f ms on average, at most %.2f "
	       "ms\n", g_vstat.screen, g_vstat.screen ? g_vstat.flip_sum_ns / 1e6 / g_vstat.screen : 0.0,
	       g_vstat.flip_max_ns / 1e6, g_vstat.clock, g_vstat.gaps ? g_vstat.gap_sum_ns / 1e6 / g_vstat.gaps : 0.0,
	       g_vstat.gap_max_ns / 1e6);
	frame_report();
	if (g_away.times)
		printf("[run] video out: the screen away %u time(s), %" PRIu64 " ms in all, back %u time(s)%s%s\n",
		       g_away.times, (g_away.total_ns + (g_away.away ? mono_ns() - g_away.since_ns : 0)) / 1000000u,
		       g_away.backs,
		       g_away.revoked ? "; away at the end, the lease revoked" : g_away.away ? "; away at the end" : "",
		       apart_running() ? " (the system's blocking modeset apart still running, ended with the run)" : "");
	if (g_away.held_times)
		printf("[run] video out: the screen held by the system %u time(s), %" PRIu64 " ms in all%s\n",
		       g_away.held_times,
		       (g_away.held_total_ns + (g_away.held ? mono_ns() - g_away.held_since_ns : 0)) / 1000000u,
		       g_away.held ? "; held at the end" : "");
	int lit_last = -1;
	for (int i = 0; i < VO_TIMELINE_N; i++)
		if (g_vstat.lit_step[i])
			lit_last = i;
	if (lit_last < 0) {
		printf("[run] video out: no flipped buffer sampled (no flip of a registered R8G8B8A8 or B8G8R8A8 "
		       "buffer)\n");
	} else {
		printf("[run] video out: the most non-black pixels of %u sampled in a flipped buffer (once a second), "
		       "in each %u s (- none sampled):", VO_SAMPLES, VO_TIMELINE_S);
		for (int i = 0; i <= lit_last; i++) {
			if (g_vstat.lit_step[i])
				printf(" %u", g_vstat.lit_step[i] - 1u);
			else
				printf(" -");
		}
		printf("\n");
	}
	pthread_mutex_unlock(&g_lock);
}

static bool sample_target(int handle, int index, const void **data, uint32_t *w, uint32_t *h, uint32_t *pitch,
			  uint64_t *pf);

/* ---- the screen going away and back (sdk/PROPOSAL-display-hotplug.md A) ----
 * A title never waits on the monitor. When a page flip's event does not come within the bound
 * (counted from before the flip call, whose EBUSY retries fall inside it; the kernel still
 * answering EBUSY at the bound counts the same: sdk/PROPOSAL-display-flip-bound.md A), or
 * a hotplug uevent of the card finds the connector gone, the screen is "away": the title's flips go
 * on the port's vblank clock (the headless path: events, count, buffers released), the pending
 * commit is left to the kernel. While away, every 500 ms and on each uevent the flip worker takes
 * the events that came and reads the connector (no probe); connected with a mode and no flip
 * pending (or 10 s since away, the kernel's own bound on a blocking commit's wait for the previous
 * one, drm_atomic_helper.c stall_checks()), the title's latest buffer is shown again and the page
 * flips resume. On a placed display (ariel_display_place(), ariel-run's) that return and the
 * title's first flip are both a flip like the others, bounded the same way (amendment 1, M-A): the
 * mode stays the system's; only an unplaced display still sets it up by a blocking modeset.
 * The forced way on a placed display (10 s away with a commit pending): the system's blocking
 * modeset on a thread of its own, the title on the clock meanwhile (decided 2026-11-30; the kernel's
 * reason and the design at apart_start() below). The
 * bound, 1 s: above the largest turn-to-event time measured on the board (455, 553, 595 ms in three
 * kms runs of title B, the first flip's modeset included) and below the 2 s of
 * the title's rendering wait (agc_submit.c), so that wait never fires first. Only the flip worker
 * touches g_away and the screen ops (but the modeset apart's thread, its one modeset). */
#define VO_AWAY_BOUND_MS        1000
#define VO_AWAY_POLL_NS         500000000ull
#define VO_AWAY_FORCE_NS        10000000000ull
struct vo_screen_ops {
	int (*modeset)(struct ariel_display *ds, unsigned buffer);
	int (*flip)(struct ariel_display *ds, unsigned buffer, uint64_t user, int timeout_ms);
	int (*dispatch)(struct ariel_display *ds, int timeout_ms);
	int (*connected)(struct ariel_display *ds);
	int (*hotplug_read)(struct ariel_display *ds);
	int (*lease_held)(struct ariel_display *ds);
};
/* the objects of the display's DRM lease: 1 some, 0 none (revoked), -1 not known (the ioctl
 * refused). DRM_IOCTL_MODE_GET_LEASE lists the lessee's own objects, or every object for a master
 * that is no lessee (linux drm_lease.c drm_mode_get_lease_ioctl()); a revocation empties the
 * lessee's set (drm_lease.c _drm_lease_revoke(), "Evacuate the lease"), and from then on every
 * object lookup of the lessee fails with ENOENT (drm_mode_object.c __drm_mode_object_find(),
 * _drm_lease_held()), the atomic flip's error */
static int vo_lease_held(struct ariel_display *ds)
{
	drmModeObjectListPtr l = drmModeGetLease(ds->dev->fd);
	if (!l)
		return -1;
	int r = l->count > 0;
	drmFree(l);                     /* drmMalloc'd (libdrm xf86drmMode.c drmModeGetLease()) */
	return r;
}
static struct vo_screen_ops g_sops = {
	ariel_display_modeset, ariel_display_flip, ariel_display_dispatch, ariel_display_connected,
	ariel_display_hotplug_read, vo_lease_held,
};
static int g_away_bound_ms = VO_AWAY_BOUND_MS;  /* 0: no bound (the test's control: the old stop at 2 s) */

/* g_away is written by the flip worker only, under g_lock (the run summary and the test read it
 * from other threads: ariel_videoout_screen_away()); the worker's own reads need no lock */
static void screen_away(const char *why)
{
	pthread_mutex_lock(&g_lock);
	g_away.away = true;
	g_away.since_ns = g_away.last_poll_ns = mono_ns();
	g_away.times++;
	pthread_mutex_unlock(&g_lock);
	printf("[videoout] the screen: away (%s); the title's flips go on the vblank clock\n", why);
}

/* The stages of a turn of port 1's flip worker (amendment 1, Concretely 4): the commit and the wait
 * for its event, added up by display_flip() and screen_back(); back: screen_back() brought the
 * screen back in this turn. Written and read by the flip worker only. */
static struct {
	uint64_t commit_ns, event_ns;
	uint64_t apart_ns;      /* a return by the blocking modeset apart: its time (not the worker's) */
	uint64_t late_ns;       /* a return whose event came late: commit to event (not the worker's) */
	bool back;
} g_turn;

/* the lines of the turns, counted for the test (ariel_videoout_turn_lines()): written by the flip
 * worker, read by the test's thread */
static unsigned g_turn_lines, g_late_lines;

/* a stage of a flip's turn at or past the away bound: its own line when it ends; true if printed */
static bool turn_stage_late(const char *stage, uint64_t ns)
{
	if (!g_away_bound_ms || ns < (uint64_t)g_away_bound_ms * 1000000u)
		return false;
	printf("[videoout] the screen: a flip's %s took %" PRIu64 " ms, at or past the %d ms bound\n", stage,
	       ns / 1000000u, g_away_bound_ms);
	__atomic_add_fetch(&g_late_lines, 1u, __ATOMIC_RELAXED);
	return true;
}

/* the screen's answer to a commit (g_turn): the commit and the wait for its event, each at or past
 * the bound, or together (the bound covers the two: no event within it is the screen away) */
static void turn_answer_late(void)
{
	bool c = turn_stage_late("commit", g_turn.commit_ns);
	bool e = turn_stage_late("event", g_turn.event_ns);
	if (!c && !e)
		turn_stage_late("commit and event", g_turn.commit_ns + g_turn.event_ns);
}

/* one line for the turn of the title's first flip on the screen or of a return */
static void turn_line(const char *what, uint64_t hold_ns, uint64_t look_ns)
{
	printf("[videoout] the screen: %s turn: hold %" PRIu64 " ms, monitor look %" PRIu64 " ms, commit %" PRIu64
	       " ms%s, event %" PRIu64 " ms%s\n", what, hold_ns / 1000000u, look_ns / 1000000u,
	       (g_turn.commit_ns + g_turn.apart_ns) / 1000000u, g_turn.apart_ns ? " (the system's blocking modeset apart)" : "",
	       (g_turn.event_ns + g_turn.late_ns) / 1000000u, g_turn.late_ns ? " (taken at a later look)" : "");
	__atomic_add_fetch(&g_turn_lines, 1u, __ATOMIC_RELAXED);
}

void ariel_videoout_turn_lines(unsigned *turn, unsigned *late)
{
	*turn = __atomic_load_n(&g_turn_lines, __ATOMIC_RELAXED);
	*late = __atomic_load_n(&g_late_lines, __ATOMIC_RELAXED);
}

/* a return whose commit was accepted but whose event did not come within the bound: never committed
 * again while it is pending (screen_watch() takes its event at each look, without waiting) */
static struct {
	bool pending;
	int index;
	uint64_t commit_ns;     /* when its commit was sent */
} g_back;
/* when the commit of ours still queued (g_ds.queued >= 0: a title's flip or a return) was sent:
 * the forced way's period counts from it (screen_watch()) */
static uint64_t g_queued_ns;

/* the system's blocking modeset apart (apart_start() below has the why and the design) */
static struct {
	int running;            /* the thread between its start and its result (atomic) */
	int done;               /* a result to take (atomic; written after result, err, ns) */
	int result, err;
	uint64_t ns;
	int index;
	uint64_t refused_ns;    /* the last refusal: the next try VO_AWAY_FORCE_NS after it */
	bool wedged;            /* refused: the old commit still counted pending (no nonblocking try) */
	unsigned held_times;    /* the system's holds when it started (a hold since: its take() committed) */
	uint64_t old_ns;        /* how long the commit it replaced had been queued (0: none, EBUSY) */
} g_apart;
static uint64_t g_away_force_ns = VO_AWAY_FORCE_NS;    /* the test may shorten it */

/* the screen while away: back by `index` (the title's latest buffer), true if back. Placed, the
 * system restoring the output is a flip like the others (amendment 1, M-A): `shown` reset, the
 * latest buffer's commit (the display's first commit again: the plane only, ALLOW_MODESET only if
 * the kernel asks for it) and its event, both within the away bound; refused or no event within
 * it, the screen stays away and the next 500 ms look tries again (a commit left pending: the
 * forced way after 10 s, screen_watch(): placed, the system's blocking modeset apart,
 * apart_start(); unplaced, this blocking modeset inline). Unplaced: the blocking modeset, as
 * before. */
static bool screen_back(int index, bool forced, bool wait)
{
	uint64_t now = mono_ns();
	g_ds.queued = -1;       /* a pending commit's late event is the kernel's (flip_handler warns) */
	g_ds.shown = -1;
	/* forced: the old commit's event, if it came, is taken now with no flip queued (flip_handler
	 * drops it), not later as the completion of the commit below or of the next page flip (review
	 * C1: that flip would be counted shown while still pending, its buffer still read). An event
	 * still to come lands in the commit's EBUSY retries (one pending commit per CRTC), also with
	 * no flip queued. Unplaced, the blocking modeset lets it come first: taken after it */
	for (int i = 0; forced && g_ds.place.on && i < 8; i++)
		if (g_sops.dispatch(&g_ds, 0))
			break;
	uint64_t m0 = mono_ns(), m1 = m0, m2 = m0;
	if (index >= 0 && index < 16 && g_fb_ok[index]) {
		int r;
		if (g_ds.place.on) {
			/* one try: EBUSY means the plane holds an unfinished commit (the launcher's, or an
			 * older one whose event never came: drm_atomic_helper_setup_commit()'s nonblocking
			 * check), which no nonblocking retry gets past; a 1 ms budget makes
			 * ariel_display_flip() try once, and only an accepted commit's event is waited for,
			 * within the bound */
			int budget = g_away_bound_ms ? g_away_bound_ms : 1000;
			r = g_sops.flip(&g_ds, (unsigned)index, 0, 1);
			m1 = mono_ns();
			if (!r)
				g_queued_ns = m0;
			if (r == -EBUSY) {
				/* a wedge: no more nonblocking tries; the force period from this refusal,
				 * then the system's blocking modeset apart (screen_watch(), apart_start()) */
				g_turn.commit_ns += m1 - m0;
				g_apart.wedged = true;
				g_apart.refused_ns = now;
				printf("[videoout] the screen: the way back refused with EBUSY (an unfinished commit on the "
				       "plane); no nonblocking try, the system's blocking modeset apart in %" PRIu64 " s\n",
				       g_away_force_ns / 1000000000u);
				return false;
			}
			/* in a flip turn, the event waited for within the bound (the turn's flip then finds its
			 * buffer shown); at an idle look not at all: the commit left pending, its event taken
			 * at the next look or turn without waiting, so a title flip asked meanwhile never
			 * waits on it */
			while (wait && !r && g_ds.queued >= 0) {
				int left = budget - (int)((mono_ns() - m0) / 1000000u);
				if (left <= 0)
					break;
				if (g_sops.dispatch(&g_ds, left < 100 ? left : 100) < 0)
					r = -1;
			}
			m2 = mono_ns();
			if (!r && g_ds.queued >= 0)
				r = 1;          /* no event within the bound: the commit left pending */
		} else {
			r = g_sops.modeset(&g_ds, (unsigned)index);
			m2 = m1 = mono_ns();
		}
		g_turn.commit_ns += m1 - m0;
		g_turn.event_ns += m2 - m1;
		if (r > 0) {
			/* accepted, its event not within the bound: left pending, never committed again;
			 * each look takes its event without waiting (screen_watch()), and if it has not
			 * come by the force period, the system's blocking modeset apart */
			g_back.pending = true;
			g_back.index = index;
			g_back.commit_ns = m0;
			if (wait)
				printf("[videoout] the screen: the way back had no flip event within the bound (commit %" PRIu64
				       " ms, event %" PRIu64 " ms); its event awaited at each look, no new commit\n",
				       (m1 - m0) / 1000000u, (m2 - m1) / 1000000u);
			return false;
		}
		if (r) {
			if (!g_away.back_refused)
				printf("[videoout] the screen: the way back %s (commit %" PRIu64 " ms, event %" PRIu64
				       " ms); still away, tried again every 500 ms\n",
				       r > 0 ? "had no flip event within the bound" : "refused", (m1 - m0) / 1000000u,
				       (m2 - m1) / 1000000u);
			g_away.back_refused = true;
			return false;
		}
	}       /* no buffer of the title shown yet (blank flips): its next flip is the first commit */
	for (int i = 0; forced && !g_ds.place.on && i < 8; i++)
		if (g_sops.dispatch(&g_ds, 0))
			break;
	g_turn.back = true;
	pthread_mutex_lock(&g_lock);
	g_away.away = false;
	g_away.back_refused = false;
	g_away.total_ns += now - g_away.since_ns;
	g_away.backs++;
	pthread_mutex_unlock(&g_lock);
	/* the commit's and its event's time: they run in the flip worker with the title's flips
	 * waiting, and the title's rendering wait stops at 2 s (agc_submit.c); the board's run-b-away
	 * reads it */
	printf("[videoout] the screen: back after %" PRIu64 " ms (connector %u connected%s; the %s %" PRIu64
	       " ms, its event %" PRIu64 " ms); page flips again\n", (now - g_away.since_ns) / 1000000u, g_ds.conn_id,
	       forced ? ", the old flip's event not come in 10 s" : "", g_ds.place.on ? "commit" : "modeset",
	       (m1 - m0) / 1000000u, (m2 - m1) / 1000000u);
	return true;
}

/* The system holding the screen (sdk/PROPOSAL-home-with-title-open.md 1A), read by the flip worker
 * of port 1 before each flip and every VO_HELD_POLL_NS while it idles. ARIEL_SYS_DISPLAY_HELD set:
 * the worker is between flips (display_flip() waits for each flip's event), so no page flip of the
 * title is pending; the screen goes away for this reason (its flips on the vblank clock, as with
 * the monitor gone) and `held_ack` answers the launcher's `hold`, after which the launcher (the
 * screen's owner) commits its own. Cleared: `held_ack` 0 and the way back at the next look
 * (screen_watch(): the title's latest buffer committed again). With no screen (headless) the hold
 * is only answered.
 *
 * Before port 1's first flip there is no flip worker: a title still loading (its block is set up
 * by ariel_run before the title runs, so the launcher asks it) would never answer, and the
 * launcher would revoke its lease. So ariel_videoout_held_early() (ariel_run, with the page) starts
 * a thread that makes the same look every VO_HELD_POLL_NS until the worker runs, then ends. A hold
 * answered before the title's screen is up (answered only) sends the screen away as soon as it is
 * up, at the next look (that thread's or the worker's before its first flip): the title's first
 * flip never commits over the system's screen. g_held_mu: one look at a time (the two threads
 * meet at the hand-over). */
#define VO_HELD_POLL_NS         10000000ull     /* idle: well inside the launcher's 100 ms bound */
static int g_held_off;                          /* the test's control: the page not read */
static int g_held_early_off;                    /* the test's control: no look before the first flip */
static uint32_t g_held_deferred;                /* the hold left unanswered during the modeset apart */
#ifdef ARIEL_VO_TEST
static int g_hold_delay_ms;                     /* the test's: one hold look made that much longer */
static int g_sample_delay_ms;                   /* the test's: the next CPU sample made that much longer */
#endif
static pthread_mutex_t g_held_mu = PTHREAD_MUTEX_INITIALIZER;

#ifdef ARIEL_VCLOCK
/* the test's (test_videoout on the virtual clock, vclock.c): this file's mutexes watched, so a park
 * holding one aborts at the park */
void ariel_videoout_vclock_watch(void)
{
	vclock_watch_mutex(&g_lock);
	vclock_watch_mutex(&g_held_mu);
	vclock_watch_mutex(&g_fr.mu);
}
#endif

static void held_look(void);

static void held_watch(void)
{
	pthread_mutex_lock(&g_held_mu);
	held_look();
	pthread_mutex_unlock(&g_held_mu);
}

static void held_look(void)
{
	struct ariel_frame_ring *pg = g_ariel.system_page;
	if (!pg || g_held_off)
		return;
	const bool held = (ariel_system_flags(pg) & ARIEL_SYS_DISPLAY_HELD) != 0;
	const uint64_t now = mono_ns();
	if (held) {
		const uint32_t hold = __atomic_load_n(&pg->hold, __ATOMIC_ACQUIRE);
		if (g_away.held && hold == g_away.hold) {
			if (g_ds_up && !g_away.away)    /* answered before the screen was up: away now */
				screen_away("the system holds the screen");
			return;
		}
		if (apart_running()) {
			/* A new hold while the system's blocking modeset apart is in flight: not answered
			 * until it has ended (the thread wakes the worker, whose next look answers).
			 * shell/launcher/hold.h: the flip worker lets its pending flip land and answers, and
			 * only then does the launcher commit its own screen (take()); with no answer within
			 * its 100 ms bound it revokes the lease instead. The kernel would serialize the
			 * launcher's commit behind the blocking one (drm_atomic_helper_commit() runs
			 * commit_tail() inside the ioctl), so an answer now would stall the launcher in
			 * take(); before the modeset moved apart, the worker running it never answered
			 * either. */
			if (g_held_deferred != hold)
				printf("[videoout] the screen: hold %u not answered while the system's blocking modeset "
				       "runs\n", hold);
			g_held_deferred = hold;
			return;
		}
		const bool first = !g_away.held;
		if (first && g_ds_up && !g_away.away)
			screen_away("the system holds the screen");
		g_back.pending = false; /* the system's screen next: a late event would not show the title's */
		/* the launcher's take() commits on the plane (its blocking modeset replaces the plane's
		 * state and its commit): the wedge is gone; given back, the return tries a nonblocking
		 * commit first, as any return */
		g_apart.wedged = false;
		/* and our own commit left pending (an event that never came): replaced by the launcher's,
		 * dropped; its event, if it ever comes, finds nothing queued (flip_handler drops it), and
		 * the give-back's return makes a nonblocking first commit */
		if (g_ds_up) {          /* the flip worker's look (the early look has no screen yet) */
			g_ds.queued = -1;
			g_ds.shown = -1;
		}
		pthread_mutex_lock(&g_lock);
		if (first) {
			g_away.held = true;
			g_away.held_since_ns = now;
			g_away.held_times++;
		}
		g_away.hold = hold;
		pthread_mutex_unlock(&g_lock);
		__atomic_store_n(&pg->held_ack, hold, __ATOMIC_RELEASE);
		if (first)
			printf("[videoout] the screen: held by the system (hold %u)%s\n", hold,
			       g_ds_up ? "" : "; no screen here, answered only");
		return;
	}
	if (!g_away.held)
		return;
	pthread_mutex_lock(&g_lock);
	g_away.held = false;
	g_away.held_total_ns += now - g_away.held_since_ns;
	pthread_mutex_unlock(&g_lock);
	__atomic_store_n(&pg->held_ack, 0u, __ATOMIC_RELEASE);
	g_away.last_poll_ns = 0;        /* the way back at the next look, not 500 ms later */
	printf("[videoout] the screen: given back by the system after %" PRIu64 " ms\n",
	       (now - g_away.held_since_ns) / 1000000u);
}

/* ---- the forced return on a placed display: the system's blocking modeset apart ----
 * (sdk/PROPOSAL-display-hotplug.md, "What M-A does not settle", the wedged commit, decided
 * 2026-11-30 "Commit bloqueante a parte"). A commit whose event never comes keeps every later
 * NONBLOCK commit on its plane refused with EBUSY: drm_atomic_helper_setup_commit() (linux
 * drm_atomic_helper.c) refuses a nonblocking commit while the plane's or connector's old commit
 * has not reached flip_done, which only its event completes (drm_file.c drm_send_event_helper());
 * the CRTC's commit_list is cleared by drm_atomic_helper_commit_cleanup_done() after the commit
 * tail's 10 s drm_atomic_helper_wait_for_flip_done() (amdgpu_dm.c amdgpu_dm_atomic_commit_tail()),
 * but only a blocking commit gets past the plane's, after drm_atomic_helper_wait_for_dependencies()
 * (up to 10 s per wait). So after VO_AWAY_FORCE_NS away with a commit pending, the flip worker
 * sends the title's latest buffer by the blocking modeset (ALLOW_MODESET, the screen op `modeset`)
 * on a system thread of its own and does not wait for it: the title stays on the vblank clock, and
 * while the thread runs the worker makes no DRM call on the display (screen_watch() returns at
 * once; away, display_flip() and the overlay commit make none). The thread's end wakes the worker;
 * at its next look the result is taken: done, and neither held nor revoked meanwhile, the stale
 * events are taken with no flip queued (flip_handler drops them) and the screen is back; refused,
 * the screen stays away and the next try waits another VO_AWAY_FORCE_NS. Nothing closes the
 * display at the end of a run (the process exit does; a modeset still running is ended with it,
 * the kernel finishing its commit); the run summary reads g_away only. Not seen on the board. */

static void *apart_main(void *arg)
{
	(void)arg;
	uint64_t t0 = mono_ns();
	int r = g_sops.modeset(&g_ds, (unsigned)g_apart.index);
	g_apart.err = errno;
	g_apart.result = r;
	g_apart.ns = mono_ns() - t0;
	__atomic_store_n(&g_apart.done, 1, __ATOMIC_RELEASE);
	__atomic_store_n(&g_apart.running, 0, __ATOMIC_RELEASE);
	pthread_mutex_lock(&g_lock);            /* the worker's next look now, not at its 500 ms poll */
	clk_cond_signal(&g_fq[1].cv);
	pthread_mutex_unlock(&g_lock);
	return NULL;
}

static bool apart_running(void)
{
	return __atomic_load_n(&g_apart.running, __ATOMIC_ACQUIRE) != 0;
}

/* the forced return: the blocking modeset of `index` started apart; the worker goes on */
static void apart_start(int index, uint64_t now)
{
	g_back.pending = false; /* a return left pending: the modeset takes over */
	g_apart.old_ns = g_ds.queued >= 0 ? now - g_queued_ns : 0;      /* 0: a wedge (EBUSY), none queued */
	g_ds.queued = -1;       /* the wedged commit's event, if it ever comes, is the kernel's */
	g_ds.shown = -1;
	g_apart.index = index;
	g_apart.held_times = g_away.held_times;
	__atomic_store_n(&g_apart.running, 1, __ATOMIC_RELEASE);
	printf("[videoout] the screen: the commit pending for %" PRIu64 " s; the system's blocking modeset sent apart, "
	       "the title stays on the clock\n", (now - g_away.since_ns) / 1000000000u);
	pthread_t t;
	if (clk_thread_create(&t, NULL, apart_main, NULL)) {
		__atomic_store_n(&g_apart.running, 0, __ATOMIC_RELEASE);
		g_apart.refused_ns = now;
		g_apart.wedged = true;
		printf("[videoout] the screen: the blocking modeset apart not started (pthread_create); still away\n");
		return;
	}
	pthread_detach(t);
}

/* the modeset apart's result, at the worker's look after the thread ended (any state of the hold) */
static void apart_take(void)
{
	if (!__atomic_load_n(&g_apart.done, __ATOMIC_ACQUIRE))
		return;
	__atomic_store_n(&g_apart.done, 0, __ATOMIC_RELAXED);
	uint64_t now = mono_ns();
	if (g_apart.result && g_sops.lease_held(&g_ds) == 0) {
		/* the system revoked the display's lease (closing the title): away for good, no more
		 * modeset (lease_revoked()'s reading; the screen already away) */
		pthread_mutex_lock(&g_lock);
		g_away.revoked = true;
		pthread_mutex_unlock(&g_lock);
		printf("[videoout] the screen: the blocking modeset apart refused, the display's lease revoked by the "
		       "system; away for good\n");
		return;
	}
	if (g_apart.result && (g_away.held || g_away.held_times != g_apart.held_times)) {
		/* a hold answered since it started: the launcher's take() committed on the plane (no
		 * wedge left); refused or not, given back the return tries a nonblocking first commit */
		printf("[videoout] the screen: the blocking modeset apart refused after %" PRIu64 " ms: %s; the system "
		       "held the screen meanwhile, given back a first commit again\n", g_apart.ns / 1000000u,
		       strerror(g_apart.err));
		g_ds.queued = -1;
		g_ds.shown = -1;
		return;
	}
	if (g_apart.result) {
		printf("[videoout] the screen: the blocking modeset apart refused after %" PRIu64 " ms: %s; still away, "
		       "tried again in %" PRIu64 " s\n", g_apart.ns / 1000000u, strerror(g_apart.err),
		       g_away_force_ns / 1000000000u);
		g_apart.refused_ns = now;
		g_apart.wedged = true;
		return;
	}
	g_apart.wedged = false;
	printf("[videoout] the screen: the blocking modeset apart done in %" PRIu64 " ms\n", g_apart.ns / 1000000u);
	if (g_away.held || g_away.revoked) {
		/* the system's screen meanwhile: still away; given back, the first commit again. The
		 * stale events taken now with nothing queued (flip_handler drops them), so that first
		 * commit cannot take the wedged commit's late event as its own completion */
		for (int i = 0; i < 8; i++)
			if (g_sops.dispatch(&g_ds, 0))
				break;
		g_ds.queued = -1;
		g_ds.shown = -1;
		return;
	}
	for (int i = 0; i < 8; i++)     /* stale events, nothing queued: flip_handler drops them */
		if (g_sops.dispatch(&g_ds, 0))
			break;
	g_ds.queued = -1;
	pthread_mutex_lock(&g_lock);
	g_away.away = false;
	g_away.back_refused = false;
	g_away.total_ns += now - g_away.since_ns;
	g_away.backs++;
	pthread_mutex_unlock(&g_lock);
	g_turn.back = true;     /* the return's turn line (the caller's) */
	g_turn.apart_ns = g_apart.ns;
	char old[64];
	if (g_apart.old_ns)
		snprintf(old, sizeof old, "the old commit's event not come in %" PRIu64 " ms", g_apart.old_ns / 1000000u);
	else
		snprintf(old, sizeof old, "the plane busy (EBUSY)");
	printf("[videoout] the screen: back after %" PRIu64 " ms (connector %u connected, %s; the system's blocking "
	       "modeset apart %" PRIu64 " ms); page flips again\n", (now - g_away.since_ns) / 1000000u, g_ds.conn_id, old,
	       g_apart.ns / 1000000u);
}

/* the test's: the next flip turn's hold look made `ms` longer (the hold stage's line) */
#ifdef ARIEL_VO_TEST
void ariel_videoout_hold_delay_ms(int ms)
{
	__atomic_store_n(&g_hold_delay_ms, ms, __ATOMIC_RELAXED);
}
/* the test's: the next flip turn's CPU sample made `ms` longer; the value it replaces (0 once a
 * sample took the previous one) */
int ariel_videoout_sample_delay_ms(int ms)
{
	return __atomic_exchange_n(&g_sample_delay_ms, ms, __ATOMIC_RELAXED);
}
#endif

/* the test's setter: the forced return's wait (0: the default 10 s) */
void ariel_videoout_screen_force_ms(int ms)
{
	g_away_force_ns = ms > 0 ? (uint64_t)ms * 1000000u : VO_AWAY_FORCE_NS;
}

/* the flip worker's look at the monitor, before a flip of port 1 and while it idles away; `latest`:
 * the buffer on the title's side (its last flip shown on the clock) */
static void screen_watch(int latest, bool turn)
{
	uint64_t now = mono_ns();
	if (apart_running())
		return;                 /* the system's blocking modeset apart: no DRM call meanwhile */
	apart_take();
	if (g_away.held || g_away.revoked)
		return;                 /* the system's screen: no look, no way back while it lasts */
	bool hp = g_sops.hotplug_read(&g_ds) > 0;
	if (!g_away.away) {
		if (hp && g_sops.connected(&g_ds) == 0) {
			char why[64];
			snprintf(why, sizeof why, "connector %u disconnected", g_ds.conn_id);
			screen_away(why);
		}
		return;
	}
	if (g_back.pending) {
		/* a return's commit pending: its event taken now without waiting (at every look and
		 * turn, not only every 500 ms) */
		for (int i = 0; i < 8 && g_ds.queued >= 0; i++)
			if (g_sops.dispatch(&g_ds, 0))
				break;
		if (g_ds.queued < 0 && g_sops.connected(&g_ds) != 1) {
			/* its event came with the monitor gone (a blip): the commit done, still away; the
			 * next look with the monitor there makes a return of its own */
			g_back.pending = false;
			g_ds.shown = -1;
		} else if (g_ds.queued < 0) {
			/* its own event came (flip_handler set shown): the screen back */
			g_back.pending = false;
			uint64_t t = mono_ns();
			g_turn.back = true;     /* the return's turn line (the caller's), the event's time */
			g_turn.late_ns = t - g_back.commit_ns;
			pthread_mutex_lock(&g_lock);
			g_away.away = false;
			g_away.back_refused = false;
			g_away.total_ns += t - g_away.since_ns;
			g_away.backs++;
			pthread_mutex_unlock(&g_lock);
			printf("[videoout] the screen: back after %" PRIu64 " ms (connector %u connected; the return's event "
			       "taken %" PRIu64 " ms after its commit%s); page flips again\n", (t - g_away.since_ns) / 1000000u,
			       g_ds.conn_id, (t - g_back.commit_ns) / 1000000u,
			       g_away_bound_ms && t - g_back.commit_ns >= (uint64_t)g_away_bound_ms * 1000000u ?
			       ", late: past the bound" : "");
			return;
		}
	}
	if (!hp && now - g_away.last_poll_ns < VO_AWAY_POLL_NS)
		return;
	g_away.last_poll_ns = now;
	for (int i = 0; i < 8 && g_ds.queued >= 0; i++)
		if (g_sops.dispatch(&g_ds, 0))
			break;          /* nothing more to take now */
	if (g_sops.connected(&g_ds) != 1)
		return;         /* a pending return's event still taken at each look (it may still come) */
	/* a refused modeset apart: the old commit still taken as pending, no nonblocking try */
	bool forced = g_ds.queued >= 0 || (g_ds.place.on && g_apart.wedged);
	/* the force period counts from the commit still queued (a title's flip or a return), not
	 * from the away start: a long absence, a hold or a monitor blip would otherwise force it at
	 * once; a wedge with nothing queued (EBUSY) from the away start, gated by its refusal below */
	uint64_t from = g_ds.queued >= 0 ? g_queued_ns : g_away.since_ns;
	if (forced && now - from < g_away_force_ns)
		return;
	if (forced && g_ds.place.on) {
		/* a commit whose event never came: no nonblocking commit gets past it (the kernel's
		 * plane check, above); the system's blocking modeset apart, once per force period */
		if (g_apart.refused_ns && now - g_apart.refused_ns < g_away_force_ns)
			return;
		if (latest >= 0 && latest < 16 && g_fb_ok[latest])
			apart_start(latest, now);
		return;
	}
	screen_back(latest, forced, turn);
}

/* a refused commit (modeset or flip): true when the display's lease holds no object, the system having
 * revoked it (closing the title); then the screen is away for good, the title's flips on the clock
 * until the system ends it. A refusal with the lease still held, or not known, is no revocation. */
static bool lease_revoked(void)
{
	if (g_sops.lease_held(&g_ds) != 0)
		return false;
	pthread_mutex_lock(&g_lock);
	g_away.revoked = true;
	pthread_mutex_unlock(&g_lock);
	screen_away("the display's lease revoked by the system");
	return true;
}

/* shows display buffer `index` on the screen at the next vblank; 0 when it is there, 1 when the
 * screen is away (the flip goes on the clock); a refusal with the monitor there and the lease held
 * stops the run */
static int display_flip(int index)
{
	if (g_away.away)
		return 1;
	int r = 0;
	if (g_ds.shown < 0 && !g_ds.place.on) {
		/* unplaced (the demos' way): the screen set up by a blocking modeset */
		uint64_t m0 = mono_ns();
		r = g_sops.modeset(&g_ds, (unsigned)index);
		g_turn.commit_ns += mono_ns() - m0;
	} else if (g_ds.shown == index)
		r = 0;                          /* already on the screen: shown again at once */
	else {
		/* one budget for the screen's answer, counted from before the flip: the flip's EBUSY
		 * retries and the wait for its event both fall within the away bound
		 * (sdk/PROPOSAL-display-flip-bound.md A, question 2). Placed, the title's first flip
		 * (shown < 0) takes this path too: the display's first commit is a flip like the others,
		 * the plane only, the mode kept (amendment 1, M-A) */
		uint64_t t0 = mono_ns();
		int budget = g_away_bound_ms ? g_away_bound_ms : 1000;
		r = g_sops.flip(&g_ds, (unsigned)index, 0, budget);
		if (!r)
			g_queued_ns = t0;
		if (r && r != -EBUSY && lease_revoked()) {
			g_turn.commit_ns += mono_ns() - t0;
			return 1;
		}
		if (r && r != -EBUSY && g_ds.overlay.on && g_ds.overlay.visible) {
			/* the counter is a development aid: refused, it goes, the title's flip stays */
			printf("[videoout] the screen: a flip with the overlay plane refused; the frame-rate counter off\n");
			g_ds.overlay.visible = false;
			int left = budget - (int)((mono_ns() - t0) / 1000000u);
			r = g_sops.flip(&g_ds, (unsigned)index, 0, left > 0 ? left : 1);
			if (!r)
				g_queued_ns = t0;
			if (!r)
				g_ds.overlay.on = false;
		}
		uint64_t t1 = mono_ns();
		g_turn.commit_ns += t1 - t0;
		if (r == -EBUSY && g_away_bound_ms) {
			/* the kernel refused the flip past the bound (a previous commit not done, or the
			 * plane unbound by a hotplug): the screen away; the watch brings it back by a
			 * commit of the plane again, which also binds it. Bound off (the test's control): the
			 * old stop below */
			char why[64];
			snprintf(why, sizeof why, "the flip refused (EBUSY) for %d ms", (int)((t1 - t0) / 1000000u));
			screen_away(why);
			return 1;
		}
		char why[64];
		why[0] = 0;
		for (int t = 0; !r && g_ds.queued >= 0; t++) {
			int waited = (int)((mono_ns() - t0) / 1000000u);
			if (g_away_bound_ms && waited >= g_away_bound_ms) {
				snprintf(why, sizeof why, "no flip event in %d ms", waited);
				break;
			}
			if (!g_away_bound_ms && t >= 20) {
				r = -2;
				break;
			}
			if (g_sops.dispatch(&g_ds, 100) < 0)
				r = -1;
			else if (g_sops.hotplug_read(&g_ds) > 0 && g_sops.connected(&g_ds) == 0) {
				snprintf(why, sizeof why, "connector %u disconnected", g_ds.conn_id);
				break;
			}
		}
		g_turn.event_ns += mono_ns() - t1;
		if (why[0]) {
			screen_away(why);
			return 1;
		}
	}
	if (r && g_sops.connected(&g_ds) == 0) {
		/* refused with the connector gone: the monitor left between the look and the commit */
		char why[96];
		snprintf(why, sizeof why, "connector %u disconnected, the %s refused", g_ds.conn_id,
			 g_ds.shown < 0 ? "first commit" : "flip");
		screen_away(why);
		return 1;
	}
	if (r && lease_revoked())
		return 1;
	if (r)
		display_stop(r == -2 ? "a flip event did not come in 2 s" : "the first commit or the flip was refused");
	return 0;
}

/* the test's fake display (system/test_videoout.c): the screen ops, `nfb` buffers that are
 * framebuffers, the screen on for port 1, and the bound (0: off, the control) */
void ariel_videoout_screen_fake(const struct vo_screen_ops *ops, unsigned nfb, int bound_ms)
{
	g_sops = *ops;
	g_away_bound_ms = bound_ms;
	memset(&g_away, 0, sizeof g_away);
	memset(&g_apart, 0, sizeof g_apart);
	memset(&g_back, 0, sizeof g_back);
	memset(&g_ds, 0, sizeof g_ds);
	g_ds.shown = g_ds.queued = -1;
	g_ds.hotplug_fd = -1;
	g_ds.conn_id = 77;
	g_ds.place.on = true;           /* placed, as ariel-run's display (ariel_display_place()) */
	g_ds.nfb = nfb;
	g_ds.on_flip = vo_on_flip;
	for (unsigned i = 0; i < nfb && i < 16; i++)
		g_fb_ok[i] = true;
	g_ds_up = true;
	g_ariel.display = true;
}

/* the system's hold for the test: times held, held now; `off` 1 is the control (the page not read) */
void ariel_videoout_screen_held(unsigned *times, int *held, int off)
{
	pthread_mutex_lock(&g_lock);
	if (off >= 0)
		g_held_off = off;
	*times = g_away.held_times;
	*held = g_away.held;
	pthread_mutex_unlock(&g_lock);
}

/* the hold's look before port 1's flip worker exists (held_watch() above) */
static void *held_early(void *arg)
{
	(void)arg;
	for (;;) {
		/* the worker's birth read under g_held_mu, with the look: the worker's first look (before
		 * its first flip) comes after fq->running is set (sceVideoOutSubmitFlip sets it under
		 * g_lock, which the new worker waits for), so an early look taken after the worker's
		 * sees running and makes none. Read outside the lock, a look could follow the worker's
		 * and answer a hold set in between while the worker's first flip (its first commit) is in
		 * flight: the launcher's commit beside the title's, the order 1A forbids. Not seen by a
		 * check (a window of microseconds at the first flip); reasoned from the locks. */
		pthread_mutex_lock(&g_held_mu);
		pthread_mutex_lock(&g_lock);
		const bool worker = g_fq[1].running;
		pthread_mutex_unlock(&g_lock);
		if (!worker)
			held_look();
		pthread_mutex_unlock(&g_held_mu);
		if (worker)
			return NULL;
		clk_sleep_ns(VO_HELD_POLL_NS);
	}
}

void ariel_videoout_held_early(void)
{
	if (!g_ariel.system_page || g_held_early_off)
		return;
	pthread_t t;
	if (clk_thread_create(&t, NULL, held_early, NULL)) {
		printf("[videoout] the system's hold: no look before the first flip (pthread_create)\n");
		return;
	}
	pthread_detach(t);
}

/* the test's hooks: the control (no look before the first flip), and the title's screen down or up
 * on the fake display (as before and after its buffers' registration) */
void ariel_videoout_held_early_off(int off)
{
	g_held_early_off = off;
}

void ariel_videoout_screen_fake_up(int up)
{
	pthread_mutex_lock(&g_lock);
	g_ds_up = up != 0;
	pthread_mutex_unlock(&g_lock);
}

/* the screen's state for the test and the run summary: times away, times back, away now */
void ariel_videoout_screen_away(unsigned *times, unsigned *backs, int *away)
{
	pthread_mutex_lock(&g_lock);
	*times = g_away.times;
	*backs = g_away.backs;
	*away = g_away.away;
	pthread_mutex_unlock(&g_lock);
}

/* the test's hooks (system/test_videoout.c, review R7): hold the port's flip worker (it takes no
 * flip while held, so a pending count read after a submission is the count, not a race with the
 * next vblank); and the vblanks of a flip shown lately (its argument): the one it was submitted in
 * and the one it was shown at, the worker's own record rather than the waiter's wall clock.
 * 0 if found, -1 if not among the last 16 */
void ariel_videoout_hold_flips(int handle, int hold)
{
	if (handle <= 0 || handle >= VO_NUM_MAX)
		return;
	pthread_mutex_lock(&g_lock);
	g_fq[handle].hold = hold != 0;
	if (g_fq[handle].running)
		clk_cond_signal(&g_fq[handle].cv);
	pthread_mutex_unlock(&g_lock);
}

int ariel_videoout_flip_vblanks(int handle, int64_t arg, uint64_t *submitted_k, uint64_t *shown_k)
{
	if (handle <= 0 || handle >= VO_NUM_MAX)
		return -1;
	int r = -1;
	pthread_mutex_lock(&g_lock);
	const struct vo_queue *fq = &g_fq[handle];
	unsigned n = fq->hist_n < VO_FLIP_QUEUE ? fq->hist_n : VO_FLIP_QUEUE;
	for (unsigned i = 1; i <= n && r; i++) {
		unsigned h = (fq->hist_n - i) % VO_FLIP_QUEUE;
		if (fq->hist[h].arg == arg) {
			*submitted_k = fq->hist[h].submitted_k;
			*shown_k = fq->hist[h].shown_k;
			r = 0;
		}
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

static void *flip_worker(void *arg)
{
	int handle = (int)(intptr_t)arg;
	struct vo_queue *fq = &g_fq[handle];
	pthread_mutex_lock(&g_lock);
	for (;;) {
		while (!fq->n || fq->hold) {
			/* the screen away: watched every 500 ms while the title does not flip either */
			bool watch = handle == 1 && g_ds_up && g_away.away;
			bool counter = handle == 1 && g_ds.overlay.on && g_fps.t0 && !g_away.away;
			/* the system's page: its hold answered while the title does not flip */
			bool page = handle == 1 && g_ariel.system_page && !g_held_off;
			if (!watch && !counter && !page) {
				clk_cond_wait(&fq->cv, &g_lock);
				continue;
			}
			/* the counter on: no flip for a second, the overlay committed alone (a stall reads 0) */
			uint64_t when = watch ? mono_ns() + (g_back.pending ? VO_HELD_POLL_NS : VO_AWAY_POLL_NS) :
				    g_fps.t0 + 1000000000ull + 1000000ull;
			if (page && (!(watch || counter) || mono_ns() + VO_HELD_POLL_NS < when))
				when = mono_ns() + VO_HELD_POLL_NS;
			clk_cond_timedwait(&fq->cv, &g_lock, when);
			if (!fq->n) {
				int latest = g_port[handle].flip.current_buffer;
				pthread_mutex_unlock(&g_lock);
				uint64_t i0 = mono_ns();
				if (page)
					held_watch();
				uint64_t i1 = mono_ns();
				if (watch) {
					g_turn.commit_ns = g_turn.event_ns = g_turn.apart_ns = g_turn.late_ns = 0;
					g_turn.back = false;
					screen_watch(latest, false);
					/* a return while the title does not flip: its stages too */
					uint64_t look = mono_ns() - i1 - (g_turn.commit_ns + g_turn.event_ns);
					turn_stage_late("hold", i1 - i0);
					turn_stage_late("monitor look", look);
					turn_answer_late();
					if (g_turn.back)
						turn_line("the return's", i1 - i0, look);
				} else if (counter && !g_away.away && fps_second(mono_ns()) &&
					 ariel_display_overlay_commit(&g_ds, 1000)) {
					printf("[videoout] the screen: the overlay commit refused; the frame-rate counter off\n");
					g_ds.overlay.on = false;
				}
				pthread_mutex_lock(&g_lock);
			}
		}
		struct vo_flip f = fq->q[fq->head];
		/* the first vblank after the submission, and 1 + rate after the previous flip's */
		uint64_t k = (f.submitted_ns - fq->grid0_ns) / fq->period_ns + 1;
		int64_t cap_bad, cap_say;
		const uint64_t rate = flip_rate_turn(handle, &cap_bad, &cap_say);     /* the turn's, once (the cap's floor) */
		uint64_t min_k = fq->any_shown ? fq->last_vblank + 1 + rate : 0;
		if (k < min_k)
			k = min_k;
		uint64_t at = fq->grid0_ns + k * fq->period_ns;
		bool screen = g_ariel.display && handle == 1 && f.index >= 0 && f.index < 16 && g_fb_ok[f.index];
		const bool want_screen = screen;      /* a turn meant for the screen (its flip may go away) */
		const void *s_data = NULL;
		uint32_t s_w = 0, s_h = 0, s_pitch = 0;
		uint64_t s_pf = 0;
		bool sample = false;
		uint64_t now = mono_ns();
		/* a --pad-control `frame` asked: this flip is sampled too (its buffer copied below) */
		if (handle == 1 && (now - g_vstat.last_sample_ns >= 1000000000ull || frame_dump_wants_flip() ||
				    frame_asked()) &&
		    sample_target(handle, f.index, &s_data, &s_w, &s_h, &s_pitch, &s_pf)) {
			sample = true;
			g_vstat.last_sample_ns = now;
		}
		/* the frame's copy: the shown buffer, the sample's own */
		const void *c_data = s_data;
		uint32_t c_w = s_w, c_h = s_h, c_pitch = s_pitch;
		uint64_t c_pf = s_pf;
#ifdef ARIEL_VO_TEST      /* the test's control: the next slot's buffer copied instead of the shown one */
		if (sample && __atomic_load_n(&g_fr_next_buffer, __ATOMIC_RELAXED) &&
		    !sample_target(handle, (f.index + 1) % VO_BUFFER_NUM_MAX, &c_data, &c_w, &c_h, &c_pitch, &c_pf))
			sample_target(handle, 0, &c_data, &c_w, &c_h, &c_pitch, &c_pf);
#endif
		pthread_mutex_unlock(&g_lock);
		if (cap_bad >= 0)
			printf("[videoout] the frame-rate cap's word reads %lld, not 0..2: read as 0 (said once)\n",
			       (long long)cap_bad);
		if (cap_say >= 0)
			printf("[videoout] the system's frame-rate cap: rate %lld%s\n", (long long)cap_say,
			       cap_say ? "" : " (off: the title's own rate)");
		/* the turn's stages timed (amendment 1, Concretely 4): the hold's look, the monitor's look,
		 * then the commit and its event (g_turn, display_flip() and screen_back()) */
		uint64_t s0 = mono_ns();
		if (handle == 1) {      /* g_turn is port 1's worker's alone */
			g_turn.commit_ns = g_turn.event_ns = g_turn.apart_ns = g_turn.late_ns = 0;
			g_turn.back = false;
			held_watch();   /* the system's hold: before this flip reaches the screen */
#ifdef ARIEL_VO_TEST      /* the test_videoout build only (system/Makefile) */
			int d = __atomic_exchange_n(&g_hold_delay_ms, 0, __ATOMIC_RELAXED);
			if (d)          /* the test's: a hold look that took long (its stage's own line) */
				clk_sleep_us((useconds_t)d * 1000u);
#endif
		}
		uint64_t s1 = mono_ns();
		if (screen) {
			/* the monitor: gone (a uevent), or back while away; away, this flip goes on the clock.
			 * A return in this turn shows this flip's own buffer (a framebuffer: `screen` above),
			 * so the flip below finds it on the screen and makes no second commit or wait: one
			 * bound per turn, never two (the title's rendering wait stops at 2 s) */
			screen_watch(f.index, true);
			screen = !g_away.away;
		}
		/* the monitor's look without a return's own commit and event */
		const uint64_t hold_ns = s1 - s0, look_ns = mono_ns() - s1 - (g_turn.commit_ns + g_turn.event_ns);
		if (handle == 1) {
			turn_stage_late("hold", hold_ns);
			turn_stage_late("monitor look", look_ns);
			turn_answer_late();     /* a way back's commit and event, if one was tried */
			if (g_turn.back)
				turn_line("the return's", hold_ns, look_ns);
			g_turn.commit_ns = g_turn.event_ns = g_turn.apart_ns = g_turn.late_ns = 0;     /* the flip's own below */
		}
		/* the screen back in this turn: this flip's picture is the return's commit (the first on
		 * the screen again), not the same buffer shown again */
		const bool returned = handle == 1 && g_turn.back;
		uint64_t t0 = mono_ns();
		bool was_modeset = false, was_same = false, was_blank = false;
		if (screen) {
			/* the flip rate: a page flip lands on the first vblank after it is asked for, so
			 * asking half a period before vblank last + 1 + rate shows it there */
			if (rate && fq->any_shown) {     /* the turn's rate, the cap's floor in it */
				uint64_t when = fq->last_shown_ns + rate * fq->period_ns + fq->period_ns / 2u;
				clk_sleep_until(when);
			}
			fps_second(mono_ns());          /* a second over: the counter rides on this flip */
			was_blank = g_ds.shown < 0;
			was_modeset = was_blank || (returned && g_ds.shown == f.index);
			was_same = g_ds.shown == f.index && !returned;
			g_ev.fresh = false;             /* an old flip's late event is not this one's */
			screen = !display_flip(f.index);
			if (!was_same)
				turn_answer_late();
			if (was_blank)          /* the first commit on the screen: once, and after a blank return */
				turn_line("the first flip's", hold_ns, look_ns);
			if (screen) {
				fq->last_shown_ns = mono_ns();
				if (!g_fps.t0)
					g_fps.t0 = fq->last_shown_ns;
			} else {
				g_fps.t0 = 0;           /* away: the counter starts again on the screen's return */
			}
			k = (mono_ns() - fq->grid0_ns) / fq->period_ns;
		} else {
			clk_sleep_until(at);
		}
		uint64_t spent = mono_ns() - t0;
		if (handle == 1)
			frame_record(&f, screen, was_same, was_modeset, k, at, fq->grid0_ns, fq->period_ns);
		/* The flip published as shown first (sdk/PROPOSAL-display-hotplug.md amendment 2, N-A 3): the
		 * buffer on the screen (or on the clock) is current_buffer, the queue popped, the title's flip
		 * event sent, and only then the CPU sample below. A CPU read of a BO with a pending move waits
		 * for the move's fence (ttm_bo_vm.c ttm_bo_vm_fault_idle()), which can wait for the title's
		 * own later jobs: read before the publish, it held the previous buffer busy for the title's
		 * rendering wait (title E, AR-203). The sampled buffer is the one now shown, so the title
		 * does not render into it until it leaves the screen. A turn whose flip went away (the
		 * monitor's look or display_flip()) samples nothing: its commit may still be pending. */
		if (want_screen && !screen)
			sample = false;
		pthread_mutex_lock(&g_lock);
		if (screen) {
			g_vstat.screen++;
			g_vstat.flip_sum_ns += spent;
			if (spent > g_vstat.flip_max_ns)
				g_vstat.flip_max_ns = spent;
		} else {
			g_vstat.clock++;
		}
		uint64_t step = (mono_ns() - g_vt0) / (VO_TIMELINE_S * 1000000000ull);
		if (step < VO_TIMELINE_N)
			g_vstat.per_step[step]++;
		fq->last_vblank = k;
		fq->any_shown = true;
		unsigned h = fq->hist_n++ % VO_FLIP_QUEUE;
		fq->hist[h].arg = f.arg;
		fq->hist[h].submitted_k = (f.submitted_ns - fq->grid0_ns) / fq->period_ns;
		fq->hist[h].shown_k = k;
		fq->head = (fq->head + 1) % VO_FLIP_QUEUE;
		fq->n--;
		fq->sampling = sample;  /* published before the sample: the close waits for it too */
		struct vo_flip_status *s = &g_port[handle].flip;
		s->count++;
		s->flip_arg = f.arg;
		s->current_buffer = f.index;
		s->process_time = sceKernelGetProcessTime();
		s->process_time_counter = sceKernelGetProcessTimeCounter();
		s->flip_pending_num--;
		pthread_mutex_unlock(&g_lock);
		ariel_videoout_flip_done(handle, f.arg);
		/* after the flip: the GPU work before it is done (its cut was reached) */
		int lit = -1;
		uint64_t sig = 0;
		if (sample) {
#ifdef ARIEL_VO_TEST      /* the test_videoout build only: a sample that took long */
			int d = __atomic_exchange_n(&g_sample_delay_ms, 0, __ATOMIC_RELAXED);
			if (d)
				clk_sleep_us((useconds_t)d * 1000u);
#endif
			lit = ariel_videoout_sample(s_data, s_w, s_h, s_pitch, s_pf, &sig);
			/* ARIEL_FRAME_DUMP: the same buffer to a file at the asked times */
			frame_dump_maybe(s_data, s_w, s_h, !s_pitch, s_pitch, s_pf);
			/* --pad-control's frame: the copy only, written by the frame writer thread */
			frame_copy(c_data, c_w, c_h, !c_pitch, c_pitch, c_pf);
		}
		pthread_mutex_lock(&g_lock);
		fq->sampling = false;
		if (lit >= 0) {
			uint64_t ls = (mono_ns() - g_vt0) / (VO_TIMELINE_S * 1000000000ull);
			if (ls < VO_TIMELINE_N && (unsigned)lit + 1u > g_vstat.lit_step[ls])
				g_vstat.lit_step[ls] = (unsigned)lit + 1u;
			g_vstat.lit_last = (unsigned)lit + 1u;
#if VO_SIG_MUTATION != 2        /* control (make check): the signature not stored */
			g_vstat.sig_last = sig;
#endif
		}
	}
	return NULL;
}

/* the last sampled flip: its non-black samples (of 4096), -1 before any, and its signature
 * (ariel_videoout_sample) in *sig, both read under one lock so they are the same sample's
 * (ariel-run --pad-control's status) */
int ariel_videoout_last_sample(uint64_t *sig)
{
	pthread_mutex_lock(&g_lock);
	int lit = (int)g_vstat.lit_last - 1;
	*sig = g_vstat.sig_last;
	pthread_mutex_unlock(&g_lock);
	return lit;
}

/* the flips shown on a port so far (ariel-run --run-for's summary) */
int ariel_videoout_flips(int handle)
{
	if (handle <= 0 || handle >= VO_NUM_MAX)
		return 0;
	pthread_mutex_lock(&g_lock);
	int n = (int)g_port[handle].flip.count;
	pthread_mutex_unlock(&g_lock);
	return n;
}

/* for a rendering wait (libSceAgcDriver): 1 while a flip of buffer `index` is submitted and not yet
 * shown (still in the flip queue); 0 once no such flip is pending. A buffer that is only the one
 * currently shown (current_buffer, no flip queued) is not busy: the reuse tracker captures the
 * flips of that buffer reserved before the wait and completes when those have been shown. */
int ariel_videoout_buffer_busy(int handle, int index)
{
	if (handle <= 0 || handle >= VO_NUM_MAX)
		return 0;
	pthread_mutex_lock(&g_lock);
	const struct vo_queue *fq = &g_fq[handle];
	/* A buffer is still in use off the screen when a flip of it is queued, or when it is the
	 * buffer on screen while another flip is queued to replace it. Shown with an empty queue is
	 * already safe for reuse. */
	int busy = fq->n && g_port[handle].flip.current_buffer == index;
	for (unsigned i = 0; i < fq->n && !busy; i++)
		busy = fq->q[(fq->head + i) % VO_FLIP_QUEUE].index == index;
	pthread_mutex_unlock(&g_lock);
	return busy;
}

/* detailed flip state at a rendering-wait timeout (agc_submit.c): what is on the screen, queued,
 * pending and whether the flip worker is inside a sample */
void ariel_videoout_flip_report(int handle)
{
	if (handle <= 0 || handle >= VO_NUM_MAX)
		return;
	pthread_mutex_lock(&g_lock);
	const struct vo_queue *fq = &g_fq[handle];
	const struct vo_port *p = &g_port[handle];
	printf("[videoout] flip report port %d: current_buffer %d pending %d queue %u head %u running %d hold %d "
	       "sampling %d flips %d ds_shown %d ds_queued %d place %d away %d back_pending %d\n",
	       handle, (int)p->flip.current_buffer, (int)p->flip.flip_pending_num, fq->n, fq->head,
	       (int)fq->running, (int)fq->hold, (int)fq->sampling, (int)p->flip.count, (int)g_ds.shown,
	       (int)g_ds.queued, (int)g_ds.place.on, (int)g_away.away, (int)g_back.pending);
	for (unsigned i = 0; i < fq->n; i++) {
		const struct vo_flip *f = &fq->q[(fq->head + i) % VO_FLIP_QUEUE];
		printf("[videoout] flip report   queue[%u]: index %d mode %d arg %#llx submitted_ns %llu gpu_flags %#x\n",
		       i, f->index, f->mode, (long long)f->arg, (unsigned long long)f->submitted_ns, f->gpu_flags);
	}
	pthread_mutex_unlock(&g_lock);
}

/* GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md 3A): for a flip the title makes from the CPU,
 * the busy time of its graphics buffers finished since the port's previous flip, from the source the
 * submission worker sets (agc_submit.c); the source answers 1 known, 0 unknown, -1 no stamps. A
 * flip in a title's buffer comes with its own frame (ariel_videoout_submit_flip_gpu). */
static int (*g_gpu_take)(uint32_t *gpu_ns, uint32_t *extra_ns);

void ariel_videoout_gpu_source(int (*take)(uint32_t *gpu_ns, uint32_t *extra_ns))
{
	__atomic_store_n(&g_gpu_take, take, __ATOMIC_RELEASE);
}

static int submit_flip(int handle, int index, int mode, int64_t arg, bool cpu, uint32_t gpu_ns, uint32_t extra_ns,
		       uint32_t gpu_flags);

int sceVideoOutSubmitFlip(int handle, int index, int mode, int64_t arg)
{
	ARIEL_CALL_HOT("%d, %d, %d, %#llx", handle, index, mode, (unsigned long long)arg);
	return submit_flip(handle, index, mode, arg, true, 0, 0, 0);
}

/* the submission worker's flip of a title's buffer (a flip cut), with the frame it closed at the
 * flip's mark: gpu_flags ARIEL_FR_GPU when known (frame_ring.h) */
int ariel_videoout_submit_flip_gpu(int handle, int index, int mode, int64_t arg, uint32_t gpu_ns, uint32_t extra_ns,
				   uint32_t gpu_flags)
{
	ARIEL_CALL_HOT("%d, %d, %d, %#llx, %u, %u, %#x", handle, index, mode, (unsigned long long)arg, gpu_ns, extra_ns,
		       gpu_flags);
	return submit_flip(handle, index, mode, arg, false, gpu_ns, extra_ns, gpu_flags);
}

static int submit_flip(int handle, int index, int mode, int64_t arg, bool cpu, uint32_t gpu_ns, uint32_t extra_ns,
		       uint32_t gpu_flags)
{
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutSubmitFlip: a port not open (the console's answer is not known)\n");
	if (mode < 1 || mode > 6)
		ariel_stop("sceVideoOutSubmitFlip: a flip mode out of 1..6 (the console's answer is not known)\n");
	if (index < VO_INDEX_BLACK || index >= VO_BUFFER_NUM_MAX)
		ariel_stop("sceVideoOutSubmitFlip: a buffer index out of -2..15 (the console's answer is not known)\n");
	pthread_mutex_lock(&g_lock);
	bool ok = index < 0 || g_registered[handle][index];
	pthread_mutex_unlock(&g_lock);
	if (!ok)
		ariel_stop("sceVideoOutSubmitFlip: a buffer index with no registered buffer (not known)\n");

	pthread_mutex_lock(&g_lock);
	struct vo_queue *fq = &g_fq[handle];
	if (fq->n == VO_FLIP_QUEUE) {
		pthread_mutex_unlock(&g_lock);
		return VO_ERROR_FLIP_QUEUE_FULL;
	}
	if (!fq->running) {
		read_output();
		unsigned hz = g_out_hz ? g_out_hz : 60;
		fq->period_ns = 1000000000ull / hz;
		fq->grid0_ns = g_port[handle].grid0_ns;  /* the port's grid: vblank k is k periods past its open */
		pthread_condattr_t ca;
		pthread_condattr_init(&ca);
		pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
		pthread_cond_init(&fq->cv, &ca);
		pthread_condattr_destroy(&ca);
		if (clk_thread_create(&fq->worker, NULL, flip_worker, (void *)(intptr_t)handle)) {
			pthread_mutex_unlock(&g_lock);
			ariel_stop("sceVideoOutSubmitFlip: the flip worker cannot be started\n");
		}
		pthread_detach(fq->worker);
		fq->running = true;
		if (g_ariel.display && handle == 1)
			printf("[videoout] port %d: flips of registered buffers shown on the screen (--display), others on a "
			       "%u Hz vblank clock\n", handle, hz);
		else
			printf("[videoout] port %d: no display attached: flips shown on a %u Hz vblank clock (headless)\n",
			       handle, hz);
	}
	struct vo_flip *f = &fq->q[(fq->head + fq->n) % VO_FLIP_QUEUE];
	f->index = index;
	f->mode = mode;
	f->arg = arg;
	f->submitted_ns = mono_ns();
	int (*take)(uint32_t *, uint32_t *) = cpu && handle == 1 ? __atomic_load_n(&g_gpu_take, __ATOMIC_ACQUIRE) : NULL;
	if (take) {             /* the CPU's flip: taken here, once the flip is sure to be queued (3A) */
		int known = take(&gpu_ns, &extra_ns);
		gpu_flags = known < 0 ? 0u : ARIEL_FR_GPU_CPUFLIP | (known ? ARIEL_FR_GPU : 0u);
	}
	if (!(gpu_flags & ARIEL_FR_GPU))
		gpu_ns = extra_ns = 0;
	f->gpu_ns = gpu_ns;
	f->gpu_extra_ns = extra_ns;
	f->gpu_flags = gpu_flags;
	if (g_vstat.last_submit_ns) {
		uint64_t gap = f->submitted_ns - g_vstat.last_submit_ns;
		g_vstat.gap_sum_ns += gap;
		g_vstat.gaps++;
		if (gap > g_vstat.gap_max_ns)
			g_vstat.gap_max_ns = gap;
	}
	g_vstat.last_submit_ns = f->submitted_ns;
	fq->n++;
	g_port[handle].flip.flip_pending_num++;
	g_port[handle].flip.submit_process_time_counter = sceKernelGetProcessTimeCounter();
	clk_cond_signal(&fq->cv);
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* ==================================== display buffers ==================================== */

/* SceVideoOutBufferAttribute2, 80 bytes (AnyPS5 core/libs/SceTypes.hpp:2295-2308) */
struct vo_attr2 {
	uint32_t reserved0;
	uint32_t tiling_mode;           /* 0 tiled, 1 linear (AnyPS5 Buffer.cpp:15-29) */
	uint32_t aspect_ratio;
	uint32_t width, height;
	uint32_t pitch_in_pixel;
	uint64_t option;
	uint64_t pixel_format;
	uint64_t dcc_cb_register_clear_color;
	uint32_t dcc_control;
	uint32_t pad0;
	uint64_t reserved1[3];
};
_Static_assert(sizeof(struct vo_attr2) == 80, "SceVideoOutBufferAttribute2");

struct vo_buffers {             /* SceVideoOutBuffers (SceTypes.hpp:2310-2314) */
	const void *data;
	const void *metadata;
	const void *reserved[2];
};

/* sceVideoOutSetBufferAttribute2: fills the attribute, everything else zero (AnyPS5
 * Buffer.cpp:127-141); a null attribute is thrown at: the run stops */
void sceVideoOutSetBufferAttribute2(struct vo_attr2 *a, uint64_t pixel_format, uint32_t tiling_mode, uint32_t width,
				    uint32_t height, uint64_t option, uint32_t dcc_control, uint64_t dcc_clear)
{
	ARIEL_CALL("%p, %#llx, %u, %u, %u, %#llx, %#x, %#llx", (void *)a, (unsigned long long)pixel_format, tiling_mode,
		   width, height, (unsigned long long)option, dcc_control, (unsigned long long)dcc_clear);
	if (!a)
		ariel_stop("sceVideoOutSetBufferAttribute2: a null attribute (not measured)\n");
	memset(a, 0, sizeof *a);
	a->tiling_mode = tiling_mode;
	a->width = width;
	a->height = height;
	a->option = option;
	a->pixel_format = pixel_format;
	a->dcc_cb_register_clear_color = dcc_clear;
	a->dcc_control = dcc_control;
}

#define VO_ERROR_SLOT_OCCUPIED  ((int)0x80290010u)
#define VO_ATTR_SETS            4

struct vo_set {
	bool used;
	struct vo_attr2 attr;
	int category;
};
static struct vo_set g_sets[VO_NUM_MAX][VO_ATTR_SETS];
static const void *g_buf_data[VO_NUM_MAX][VO_BUFFER_NUM_MAX];
static const void *g_buf_meta[VO_NUM_MAX][VO_BUFFER_NUM_MAX];
static int g_buf_set[VO_NUM_MAX][VO_BUFFER_NUM_MAX];

/* The CB_COLOR0_DCC_CONTROL fields a DCC display buffer may set (Ariel's own choice,
 * research/clean-room/av-videoout.md N2, decided 2026-12-21), by their names in Mesa
 * src/amd/registers/gfx10.json: the block layout of the compressed surface,
 * MAX_UNCOMPRESSED_BLOCK_SIZE bits 2-3, MIN_COMPRESSED_BLOCK_SIZE bit 4, MAX_COMPRESSED_BLOCK_SIZE
 * bits 5-6, INDEPENDENT_64B_BLOCKS bit 9, INDEPENDENT_128B_BLOCKS bit 20. Ariel never scans DCC
 * out (the buffer is decompressed in place with the title's own CB registers), so the layout is
 * all it takes; the fields that change what the data means (overwrite combiner, key clear, colour
 * transform, lossy precision, constant encode) stop the run until a title shows one. Registration
 * and sceVideoOutSubmitChangeBufferAttribute2 take the same set. */
#define VO_DCC_MAX_UNCOMPRESSED_BLOCK_SIZE (0x3u << 2)
#define VO_DCC_MIN_COMPRESSED_BLOCK_SIZE   (0x1u << 4)
#define VO_DCC_MAX_COMPRESSED_BLOCK_SIZE   (0x3u << 5)
#define VO_DCC_INDEPENDENT_64B_BLOCKS      (0x1u << 9)
#define VO_DCC_INDEPENDENT_128B_BLOCKS     (0x1u << 20)
#define VO_DCC_CONTROL_TAKEN (VO_DCC_MAX_UNCOMPRESSED_BLOCK_SIZE | VO_DCC_MIN_COMPRESSED_BLOCK_SIZE | \
			      VO_DCC_MAX_COMPRESSED_BLOCK_SIZE | VO_DCC_INDEPENDENT_64B_BLOCKS | \
			      VO_DCC_INDEPENDENT_128B_BLOCKS)
_Static_assert(VO_DCC_CONTROL_TAKEN == 0x10027cu, "the five block-layout fields of CB_COLOR0_DCC_CONTROL");
/* the attribute's option: 0, or 8 (strict colorimetry, presented as 0; one title passes it) */
#define VO_ATTR_OPTION_STRICT_COLORIMETRY 8ull

/* the flip worker's sample of buffer `index` (g_lock held): any registered one. A DCC buffer is
 * sampled too: its decompress pass runs in place before the flip, headless as well (agc_submit_gpu.c
 * decompress(); title A's run counts one pass per buffer), so its pixels are in place at the flip */
static bool sample_target(int handle, int index, const void **data, uint32_t *w, uint32_t *h, uint32_t *pitch,
			  uint64_t *pf)
{
	if (index < 0 || index >= VO_BUFFER_NUM_MAX || !g_registered[handle][index])
		return false;
	const struct vo_set *s = &g_sets[handle][g_buf_set[handle][index]];
	*data = g_buf_data[handle][index];
	*w = s->attr.width;
	*h = s->attr.height;
	/* 0 = tiled (the frame dump reads it so); linear: its pitch, the width when 0 */
	*pitch = s->attr.tiling_mode ? (s->attr.pitch_in_pixel ? s->attr.pitch_in_pixel : s->attr.width) : 0;
	*pf = s->attr.pixel_format;
	return true;
}

/* What a registration cannot take (the console's answer is not known): the reason, or NULL */
static const char *register_fault(int set, int start, int n, const struct vo_buffers *buffers,
				  const struct vo_attr2 *a, int category, const void *option)
{
	if (!buffers || !a)
		return "a null buffer list or attribute";
	if (option)
		return "an option pointer";
	if (set < 0 || set >= VO_ATTR_SETS)
		return "a set outside 0..3";
	if (start < 0 || start >= VO_BUFFER_NUM_MAX)
		return "a first slot outside 0..15";
	if (n < 1 || n > VO_BUFFER_NUM_MAX)
		return "a buffer count outside 1..16";
	if (category != 0 && category != 1)
		return "a category other than 0 (uncompressed) or 1 (DCC)";
	if (a->reserved0 || a->pad0 || a->reserved1[0] || a->reserved1[1] || a->reserved1[2])
		return "an attribute with reserved fields set";
	if (a->tiling_mode > 1)
		return "a tiling mode other than 0 (tiled) or 1 (linear)";
	if (a->tiling_mode == 0 && a->pitch_in_pixel)
		return "a pitch on a tiled buffer";
	if (a->aspect_ratio)
		return "an aspect ratio other than 0";
	if (a->option != 0 && a->option != VO_ATTR_OPTION_STRICT_COLORIMETRY)
		return "an attribute option other than 0 or 8";
	for (int i = 0; i < n; i++) {
		if (!buffers[i].data)
			return "a null buffer address";
		if (category == 0 && buffers[i].metadata)
			return "DCC metadata on an uncompressed buffer";
		if (category == 1 && !buffers[i].metadata)
			return "a DCC buffer without metadata";
	}
	if (category == 0 && (a->dcc_control || a->dcc_cb_register_clear_color))
		return "a DCC control or clear colour on an uncompressed buffer";
	if (category == 1 && a->tiling_mode == 1)
		return "a linear DCC buffer";
	if (category == 1 && (a->dcc_control & ~VO_DCC_CONTROL_TAKEN))
		return "DCC control fields other than the block layout";
	return NULL;
}

/* sceVideoOutRegisterBuffers2(handle, set, start, buffers, n, attribute, category, option)
 * (NID rKBUtgRrtbk; research/clean-room/av-videoout.md section 3). The measured answers: buffers
 * running past slot 15 INVALID_VALUE (answered before the occupied slots, as the PS4 library
 * does), a slot of the range already taken SLOT_OCCUPIED; nothing changes on either. What no source
 * measured stops the run (register_fault(), a port not open, a set already holding buffers). On
 * success the set takes the attribute and the category and each slot its buffer; on port 1 with
 * Ariel's screen each slot becomes a framebuffer, in slot order, after the lock is released. */
int sceVideoOutRegisterBuffers2(int handle, int set, int start, const struct vo_buffers *buffers, int n,
				const struct vo_attr2 *attr, int category, void *option)
{
	ARIEL_CALL("%d, %d, %d, %p, %d, %p, %d, %p", handle, set, start, (const void *)buffers, n, (const void *)attr,
		   category, option);
	char why[256];
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutRegisterBuffers2: a port not open (the console's answer is not known)\n");
	const char *fault = register_fault(set, start, n, buffers, attr, category, option);
	if (fault) {
		snprintf(why, sizeof why, "sceVideoOutRegisterBuffers2(port %d, set %d, slot %d, %d buffer(s), category "
			 "%d): %s (the console's answer is not known)\n", handle, set, start, n, category, fault);
		ariel_stop(why);
	}
	if (start + n > VO_BUFFER_NUM_MAX)
		return VO_ERROR_INVALID_VALUE;

	pthread_mutex_lock(&g_lock);
	for (int s = start; s < start + n; s++)
		if (g_registered[handle][s]) {
			pthread_mutex_unlock(&g_lock);
			return VO_ERROR_SLOT_OCCUPIED;
		}
	struct vo_set *vs = &g_sets[handle][set];
	if (vs->used) {
		pthread_mutex_unlock(&g_lock);
		snprintf(why, sizeof why, "sceVideoOutRegisterBuffers2: set %d of port %d already holds buffers (the "
			 "console's answer is not known)\n", set, handle);
		ariel_stop(why);
	}
	vs->used = true;
	vs->attr = *attr;
	vs->category = category;
	for (int i = 0; i < n; i++) {
		int s = start + i;
		g_registered[handle][s] = true;
		g_buf_data[handle][s] = buffers[i].data;
		g_buf_meta[handle][s] = buffers[i].metadata;
		g_buf_set[handle][s] = set;
	}
	pthread_mutex_unlock(&g_lock);

	printf("[videoout] port %d set %d: %d buffer(s) from slot %d, %ux%u, pixel format %#llx, %s, option %#llx, "
	       "%s\n", handle, set, n, start, attr->width, attr->height, (unsigned long long)attr->pixel_format,
	       attr->tiling_mode ? "linear" : "tiled", (unsigned long long)attr->option,
	       category ? "DCC" : "uncompressed");
	for (int i = 0; i < n; i++)
		printf("[videoout]   slot %d: %p, metadata %p\n", start + i, buffers[i].data, buffers[i].metadata);
	if (g_ariel.display && handle == 1)
		for (int i = 0; i < n; i++)
			display_buffer(start + i, buffers[i].data, attr->width, attr->height, attr->tiling_mode == 0,
				       attr->pitch_in_pixel, attr->pixel_format);
	return 0;
}

/* sceVideoOutSubmitChangeBufferAttribute2(handle, setIndex, attribute, option) (NID HuViW4HnrOw):
 * a new attribute for a registered set (AnyPS5 Buffer.cpp:283-311: the attribute replaces the
 * set's; its notes libSceVideoOut.md:26: a set out of 0..3 or not registered and an option other
 * than null are thrown at, not measured; the 13.42 module, read for the PS4 call, answers
 * INVALID_ADDRESS for a null attribute, note :47). Title A calls it with set 0, its stored
 * attribute and a null option when its colour target's clear colour changes: the new value is the
 * attribute's DCC clear colour (+0x28) (eboot.bin+0x11eb7dc). Ariel takes the DCC fields (clear
 * colour, DCC control within the bits registration takes); the scanout needs neither (the DCC
 * decompress pass runs with the title's own CB registers, research/libSceAgcDriver-spec/on-the-board.md). A
 * change of the layout (pixel format, tiling, size, pitch, option, aspect ratio, reserved bits)
 * would need new framebuffers on the screen: not written yet, it stops the run with its fields.
 * The other refusals stop as AnyPS5 throws: a port not open, a null attribute, a set out of range
 * or not registered, an option pointer. */
int sceVideoOutSubmitChangeBufferAttribute2(int handle, int set, const struct vo_attr2 *a, void *option)
{
	ARIEL_CALL("%d, %d, %p, %p", handle, set, (const void *)a, option);
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutSubmitChangeBufferAttribute2: a port not open (AnyPS5 throws: not measured)\n");
	if (!a)
		ariel_stop("sceVideoOutSubmitChangeBufferAttribute2: a null attribute (AnyPS5 throws: not measured)\n");
	if (set < 0 || set >= VO_ATTR_SETS || option)
		ariel_stop("sceVideoOutSubmitChangeBufferAttribute2: a set out of 0..3 or an option pointer (AnyPS5 "
			   "throws: not measured)\n");
	pthread_mutex_lock(&g_lock);
	struct vo_set *s = &g_sets[handle][set];
	if (!s->used) {
		pthread_mutex_unlock(&g_lock);
		ariel_stop("sceVideoOutSubmitChangeBufferAttribute2: a set not registered (AnyPS5 throws: not measured)\n");
	}
	const struct vo_attr2 *o = &s->attr;
	bool same_layout = a->reserved0 == o->reserved0 && a->tiling_mode == o->tiling_mode &&
			   a->aspect_ratio == o->aspect_ratio && a->width == o->width && a->height == o->height &&
			   a->pitch_in_pixel == o->pitch_in_pixel && a->option == o->option &&
			   a->pixel_format == o->pixel_format && a->pad0 == o->pad0 && a->reserved1[0] == o->reserved1[0] &&
			   a->reserved1[1] == o->reserved1[1] && a->reserved1[2] == o->reserved1[2];
	bool dcc_ok = s->category == 1 ? !(a->dcc_control & ~VO_DCC_CONTROL_TAKEN)
				       : !a->dcc_control && !a->dcc_cb_register_clear_color;
	if (!same_layout || !dcc_ok) {
		pthread_mutex_unlock(&g_lock);
		char why[300];
		snprintf(why, sizeof why, "sceVideoOutSubmitChangeBufferAttribute2: set %d changed to %ux%u, pixel format "
			 "%#llx, tiling %u, pitch %u, option %#llx, DCC control %#x: only the DCC clear colour and control "
			 "change is written\n", set, a->width, a->height, (unsigned long long)a->pixel_format, a->tiling_mode,
			 a->pitch_in_pixel, (unsigned long long)a->option, a->dcc_control);
		ariel_stop(why);
	}
	bool changed = s->attr.dcc_cb_register_clear_color != a->dcc_cb_register_clear_color ||
		       s->attr.dcc_control != a->dcc_control;
	s->attr = *a;
	pthread_mutex_unlock(&g_lock);
	if (changed)
		printf("[videoout] port %d set %d: DCC clear colour %#llx, DCC control %#x\n", handle, set,
		       (unsigned long long)a->dcc_cb_register_clear_color, a->dcc_control);
	return 0;
}

/* the registered display buffer whose data starts at va: its slot (and port in *handle, its
 * metadata in *meta), or -1 (the submission names a title's color target that is a display
 * buffer: what the scanout must read) */
int ariel_videoout_slot_at(uint64_t va, int *handle, uint64_t *meta)
{
	int slot = -1;
	pthread_mutex_lock(&g_lock);
	for (int h = 1; h < VO_NUM_MAX && slot < 0; h++)
		for (int i = 0; i < VO_BUFFER_NUM_MAX; i++)
			if (g_registered[h][i] && (uint64_t)(uintptr_t)g_buf_data[h][i] == va) {
				slot = i;
				*handle = h;
				*meta = (uint64_t)(uintptr_t)g_buf_meta[h][i];
				break;
			}
	pthread_mutex_unlock(&g_lock);
	return slot;
}

/* for the tests: the port behind a handle is open */
int ariel_videoout_is_open(int handle)
{
	if (handle <= 0 || handle >= VO_NUM_MAX)
		return 0;
	pthread_mutex_lock(&g_lock);
	int o = g_port[handle].opened;
	pthread_mutex_unlock(&g_lock);
	return o;
}

/* ============================ title H's four (lot 3, research/libSceVideoOut-spec.md) ============================ */

/*
 * sceVideoOutGetResolutionStatus(handle, status) (NID 6kPnj51T62Y): 48 bytes, full width and height,
 * pane width and height, u64 refresh rate at 16, float screen size in inches at 24, u16 flags at 28,
 * the rest reserved (AnyPS5 SceTypes.hpp:2385-2396 and Output.cpp:273-291; its note
 * libSceVideoOut.md:28: a PS5 on 13.40 answered 3840 x 2160 full and pane, refresh rate 3, flags 0,
 * its TV's 60.0 inches, the rest 0, and 0x8029000b for handles 0 to 8 with no port). Ariel answers
 * the size of the output class GetOutputStatus reports (1920 x 1080, or 3840 x 2160 for class 2:
 * the PS5's output modes, not the board monitor's 2560 x 1080), pane = full (no margins applied),
 * refresh rate 3 (59.94 Hz), screen size 0 (EDID's "undefined", as AnyPS5: the monitor's size is
 * not read), flags 0. A null status stops (AnyPS5 throws; not measured).
 */
struct vo_resolution_status {
	uint32_t full_width, full_height;
	uint32_t pane_width, pane_height;
	uint64_t refresh_rate;
	float screen_size_in_inch;
	uint16_t flags;
	uint16_t reserved0;
	uint32_t reserved1[3];
};
_Static_assert(sizeof(struct vo_resolution_status) == 48, "SceVideoOutResolutionStatus");
_Static_assert(__builtin_offsetof(struct vo_resolution_status, screen_size_in_inch) == 24, "screen size");

int sceVideoOutGetResolutionStatus(int handle, void *status)
{
	ARIEL_CALL("%d, %p", handle, status);
	if (!status)
		ariel_stop("sceVideoOutGetResolutionStatus: a null status (AnyPS5 throws: not measured)\n");
	if (!ariel_videoout_is_open(handle))
		return VO_ERROR_INVALID_HANDLE;
	pthread_mutex_lock(&g_lock);
	read_output();
	unsigned w = g_out_w, h = g_out_h;
	pthread_mutex_unlock(&g_lock);
	struct vo_resolution_status s = { 0 };
	bool uhd = w && (w >= 3840 || h >= 2160);       /* GetOutputStatus's class; no monitor: 1080 */
	s.full_width = s.pane_width = uhd ? 3840u : 1920u;
	s.full_height = s.pane_height = uhd ? 2160u : 1080u;
	s.refresh_rate = VO_REFRESH_59_94HZ;
	memcpy(status, &s, sizeof s);
	return 0;
}

/*
 * sceVideoOutWaitVblank(handle) (NID j6RaAUlaLv0): returns at the port's next vblank (AnyPS5
 * Output.cpp:370-382: it waits for the vblank count to move). Ariel's vblanks are the flip worker's
 * clock grid (the port's flips run on it; before the first flip, a grid started at the first wait,
 * at the output's refresh rate, 60 Hz with no monitor). With the screen (--display) the CRTC's own
 * vblank is not read here: the wait is on the grid, within one period of it. A port not open stops
 * (AnyPS5 throws; not measured). Answers 0.
 */
int sceVideoOutWaitVblank(int handle)
{
	ARIEL_CALL_HOT("%d", handle);
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutWaitVblank: a port not open (AnyPS5 throws: not measured)\n");
	uint64_t grid0, period;
	pthread_mutex_lock(&g_lock);
	port_grid(handle, &grid0, &period);
	pthread_mutex_unlock(&g_lock);
	uint64_t now = mono_ns();
	sleep_until(grid0 + ((now - grid0) / period + 1u) * period);
	return 0;
}

/*
 * The vblank event and status (research/libSceVideoOut-spec.md, "Lot 5"). Vblank k of a port is k
 * periods of the output's refresh rate past its open (the flip worker's grid, port_grid()), the
 * count AnyPS5 keeps from the open (VideoOutDriver.cpp:604-618). With the screen the CRTC's vblank
 * is not read: the grid stands in for it, as for sceVideoOutWaitVblank.
 *
 * sceVideoOutAddVblankEvent(eq, handle, udata) (NID Xru92wHJRmg): AnyPS5 Event.cpp:117-121, the
 * flip event's registration with ident VIDEO_OUT_EVENT_VBLANK 1, filter -13, EV_ADD, reset after
 * each report; at each vblank the record's data is the flip record's packing (Event.cpp:47-66) with
 * the vblank count as its payload (VideoOutDriver.cpp:616): bits 0-11 a time stamp, 12-15 the
 * vblanks since the last report (up to 15), 16-63 the count. One thread per port triggers it while
 * a queue holds it. Answers and stops as sceVideoOutAddFlipEvent. Title C adds it on its flip queue
 * right after the flip event, udata 0, the answer not read (eboot.bin+0x5e6b18e).
 */
#define VO_EVENT_VBLANK 1
static uint64_t g_vblank_eq[VO_NUM_MAX][VO_MAX_EQ];
static bool g_vblank_running[VO_NUM_MAX];

static void *vblank_worker(void *arg)
{
	int handle = (int)(intptr_t)arg;
	for (;;) {
		uint64_t grid0, period;
		pthread_mutex_lock(&g_lock);
		port_grid(handle, &grid0, &period);
		pthread_mutex_unlock(&g_lock);
		uint64_t k = (mono_ns() - grid0) / period + 1u;
		sleep_until(grid0 + k * period);
		uint64_t eqs[VO_MAX_EQ];
		bool any = false;
		pthread_mutex_lock(&g_lock);
		memcpy(eqs, g_vblank_eq[handle], sizeof eqs);
		for (int i = 0; i < VO_MAX_EQ; i++)
			any |= eqs[i] != 0;
		if (!any || !g_port[handle].opened) {
			g_vblank_running[handle] = false;
			pthread_mutex_unlock(&g_lock);
			return NULL;
		}
		pthread_mutex_unlock(&g_lock);
		struct flip_arg f = { (int64_t)k };
		for (int i = 0; i < VO_MAX_EQ; i++)
			if (eqs[i])
				ariel_equeue_trigger_fn(eqs[i], VO_EVENT_VBLANK, EVFILT_VIDEO_OUT, flip_update, &f);
	}
}

int sceVideoOutAddVblankEvent(uint64_t eq, int handle, void *udata)
{
	ARIEL_CALL("%#llx, %d, %p", (unsigned long long)eq, handle, udata);
	int r = add_event(eq, handle, udata, VO_EVENT_VBLANK, g_vblank_eq, "sceVideoOutAddVblankEvent");
	if (r)
		return r;
	pthread_mutex_lock(&g_lock);
	bool start = !g_vblank_running[handle];
	g_vblank_running[handle] = true;
	pthread_mutex_unlock(&g_lock);
	if (start) {
		pthread_t t;
		if (clk_thread_create(&t, NULL, vblank_worker, (void *)(intptr_t)handle))
			ariel_stop("sceVideoOutAddVblankEvent: the vblank thread cannot be started\n");
		pthread_detach(t);
	}
	return 0;
}

/*
 * sceVideoOutGetVblankStatus(handle, status) (NID 1FZBKy8HeNU): 40 bytes (AnyPS5 SceTypes.hpp:
 * 2331-2339): u64 count, u64 processTime, u64 a third word, u64 processTimeCounter, u8 flags, u8
 * phase, 6 bytes of padding. AnyPS5 Output.cpp:220-238 copies its last vblank's record. What a PS5
 * answered (AnyPS5 note libSceVideoOut.md:35, firmware 13.40, a retail title's own call): count
 * 0xb16b, processTime 941 s, the third word 0x1c485ffaadc (a running counter near 970 s at about
 * 2 GHz, "consistent with a TSC"; AnyPS5 writes 0), processTimeCounter, flags 0x04, phase 0.
 * Ariel, by the order of docs/PS5-ALIGNMENT.md (that measurement outranks AnyPS5's zeros): the
 * last vblank's count, its process time and counter (the time of vblank k on the grid, not of the
 * call), the third word the host's TSC at that vblank (inferred from the measurement: what it
 * counts from is not established), flags 0x04 as measured (its meaning not known), phase 0. A null
 * status or a port not open stop the run (AnyPS5 throws; not measured). Title C zeroes 40 bytes,
 * reads the status and then the flip status, and keeps the vblank's processTime when it is not
 * later than the last flip's (eboot.bin+0x5e6c659).
 */
struct vo_vblank_status {
	uint64_t count;
	uint64_t process_time;
	uint64_t tsc;
	uint64_t process_time_counter;
	uint8_t flags;
	uint8_t phase;
	uint8_t pad[6];
};
_Static_assert(sizeof(struct vo_vblank_status) == 40, "SceVideoOutVblankStatus");
#define VO_VBLANK_FLAGS_MEASURED 0x04u

uint64_t sceKernelGetProcessTimeCounterFrequency(void);

int sceVideoOutGetVblankStatus(int handle, struct vo_vblank_status *status)
{
	ARIEL_CALL_HOT("%d, %p", handle, (void *)status);
	if (!status)
		ariel_stop("sceVideoOutGetVblankStatus: a null status (AnyPS5 throws: not measured)\n");
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutGetVblankStatus: a port not open (AnyPS5 throws: not measured)\n");
	uint64_t grid0, period;
	pthread_mutex_lock(&g_lock);
	port_grid(handle, &grid0, &period);
	pthread_mutex_unlock(&g_lock);
	/* the clocks read together, then taken back to the last vblank */
	uint64_t now = mono_ns(), pt = sceKernelGetProcessTime(), ptc = sceKernelGetProcessTimeCounter();
	uint64_t tsc = clk_tsc();
	uint64_t k = (now - grid0) / period;
	uint64_t ago_ns = now - (grid0 + k * period);
	uint64_t ago_ticks = (uint64_t)((unsigned __int128)ago_ns * sceKernelGetProcessTimeCounterFrequency() /
					1000000000u);
	struct vo_vblank_status v = { 0 };
	v.count = k;
	v.process_time = pt > ago_ns / 1000u ? pt - ago_ns / 1000u : 0;
	v.process_time_counter = ptc > ago_ticks ? ptc - ago_ticks : 0;
	v.tsc = tsc - ago_ticks;
	v.flags = VO_VBLANK_FLAGS_MEASURED;
	memcpy(status, &v, sizeof v);
	return 0;
}

/*
 * sceVideoOutUnregisterBuffers(handle, setIndex) (NID N5KDtkIjjJ4): the set and its slots free again
 * (AnyPS5 Buffer.cpp:317-345). On a main-bus port the set holding the buffer on the screen is refused
 * with RESOURCE_BUSY and stays (measured by two homebrew titles on 12.02 and later, AnyPS5 note
 * libSceVideoOut.md:25; the overlay and sub buses not measured: Ariel refuses there too, the screen
 * being its own). Stops, where AnyPS5 throws: a port not open, a set out of 0..3 or not registered,
 * a buffer of the set in a flip not yet shown. A slot's framebuffer on the screen (--display) is
 * removed with it.
 */
int sceVideoOutUnregisterBuffers(int handle, int set)
{
	ARIEL_CALL("%d, %d", handle, set);
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutUnregisterBuffers: a port not open (AnyPS5 throws: not measured)\n");
	if (set < 0 || set >= VO_ATTR_SETS)
		ariel_stop("sceVideoOutUnregisterBuffers: a set out of 0..3 (AnyPS5 throws: not measured)\n");
	pthread_mutex_lock(&g_lock);
	if (!g_sets[handle][set].used) {
		pthread_mutex_unlock(&g_lock);
		ariel_stop("sceVideoOutUnregisterBuffers: a set not registered (AnyPS5 throws: not measured)\n");
	}
	int shown = g_port[handle].flip.current_buffer;
	if (shown >= 0 && shown < VO_BUFFER_NUM_MAX && g_registered[handle][shown] && g_buf_set[handle][shown] == set) {
		pthread_mutex_unlock(&g_lock);
		return VO_ERROR_RESOURCE_BUSY;
	}
	const struct vo_queue *fq = &g_fq[handle];
	for (unsigned i = 0; i < fq->n; i++) {
		int idx = fq->q[(fq->head + i) % VO_FLIP_QUEUE].index;
		if (idx >= 0 && g_registered[handle][idx] && g_buf_set[handle][idx] == set) {
			pthread_mutex_unlock(&g_lock);
			ariel_stop("sceVideoOutUnregisterBuffers: a buffer of the set in a flip not yet shown (AnyPS5 "
				   "throws: not measured)\n");
		}
	}
	bool rm[VO_BUFFER_NUM_MAX] = { false };
	int n = 0;
	for (int i = 0; i < VO_BUFFER_NUM_MAX; i++) {
		if (!g_registered[handle][i] || g_buf_set[handle][i] != set)
			continue;
		g_registered[handle][i] = false;
		g_buf_data[handle][i] = g_buf_meta[handle][i] = NULL;
		g_buf_set[handle][i] = 0;
		n++;
		/* the framebuffer goes unless on the CRTC; and none goes while the screen is away: the
		 * commit left pending to the kernel may hold one (g_ds.queued, the worker's, not read
		 * here), and a removed framebuffer in the plane's state turns the plane off (drm_framebuffer.c
		 * drm_framebuffer_remove()); kept to the run's end, as the shown one (review C1) */
		if (handle == 1 && g_fb_ok[i] && g_ds.shown != i && !g_away.away) {
			g_fb_ok[i] = false;
			rm[i] = true;
		}
	}
	memset(&g_sets[handle][set], 0, sizeof g_sets[handle][set]);
	pthread_mutex_unlock(&g_lock);
	for (int i = 0; i < VO_BUFFER_NUM_MAX; i++)
		if (rm[i]) {
			drmModeRmFB(g_ariel.dev->fd, g_ds.fb[i].fb_id);
			g_ds.fb[i].fb_id = 0;
		}
	printf("[videoout] port %d set %d: %d buffer(s) unregistered\n", handle, set, n);
	return 0;
}

/*
 * sceVideoOutClose(handle) (NID uquVH4-Du78): the port closed (AnyPS5 Output.cpp:149-152 and
 * VideoOutDriver.cpp:456-489: its flip and vblank events taken off the title's queues, the port
 * free to open again; 0 answered). A close after the title's flips went idle and its buffers were
 * unregistered answered 0 on a PS5 (AnyPS5 note libSceVideoOut.md:25). Ariel first lets the flips
 * already submitted be shown (up to 1 s; still queued then, the run stops: not known), then drops
 * the port's buffers and sets (a framebuffer on the screen stays until the run ends, with the last
 * image the title showed), its flip and vblank events (the vblank thread ends at its next tick). A port not open stops (AnyPS5 throws: not measured).
 */
int sceVideoOutClose(int handle)
{
	ARIEL_CALL("%d", handle);
	if (!ariel_videoout_is_open(handle))
		ariel_stop("sceVideoOutClose: a port not open (AnyPS5 throws: not measured)\n");
	unsigned queued = 0;
	for (int t = 0; t < 100; t++) {
		pthread_mutex_lock(&g_lock);
		queued = g_fq[handle].n + (g_fq[handle].sampling ? 1u : 0u);   /* a popped flip still sampled */
		pthread_mutex_unlock(&g_lock);
		if (!queued)
			break;
		clk_sleep_us(10000);
	}
	if (queued)
		ariel_stop("sceVideoOutClose: flips still queued 1 s after the close (not known)\n");
	uint64_t eqs[VO_MAX_EQ], vbs[VO_MAX_EQ];
	pthread_mutex_lock(&g_lock);
	memcpy(eqs, g_flip_eq[handle], sizeof eqs);
	memset(g_flip_eq[handle], 0, sizeof g_flip_eq[handle]);
	memcpy(vbs, g_vblank_eq[handle], sizeof vbs);
	memset(g_vblank_eq[handle], 0, sizeof g_vblank_eq[handle]);
	{
		int m = g_port[handle].flip_master;
		if (m > 0 && m < VO_NUM_MAX && g_port[m].flip_slaves > 0)
			g_port[m].flip_slaves--;
		for (int h = 1; h < VO_NUM_MAX; h++)
			if (g_port[h].flip_master == handle)
				g_port[h].flip_master = 0;
		g_port[handle].flip_master = 0;
		g_port[handle].flip_slaves = 0;
	}
	g_port[handle].opened = 0;
	memset(g_registered[handle], 0, sizeof g_registered[handle]);
	memset(g_buf_data[handle], 0, sizeof g_buf_data[handle]);
	memset(g_buf_meta[handle], 0, sizeof g_buf_meta[handle]);
	memset(g_buf_set[handle], 0, sizeof g_buf_set[handle]);
	memset(g_sets[handle], 0, sizeof g_sets[handle]);
	if (handle == 1)
		memset(g_fb_ok, 0, sizeof g_fb_ok);
	pthread_mutex_unlock(&g_lock);
	for (int i = 0; i < VO_MAX_EQ; i++) {
		if (eqs[i])
			ariel_equeue_remove(eqs[i], VO_EVENT_FLIP, EVFILT_VIDEO_OUT);
		if (vbs[i])
			ariel_equeue_remove(vbs[i], VO_EVENT_VBLANK, EVFILT_VIDEO_OUT);
	}
	printf("[videoout] port %d closed\n", handle);
	return 0;
}
