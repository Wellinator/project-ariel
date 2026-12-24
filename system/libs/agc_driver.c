// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAgcDriver, the GPU's submission and event side (sdk/PROPOSAL-agc-runtime.md
 * options 2A and 3A; research/libSceAgcDriver-spec.md). This file: the end-of-pipe events.
 *
 * Sources, evidence level 3, read only: AnyPS5 6c1efc7 core/libs/prx/libSceAgcDriver/Eq/src/Event.cpp
 * and Query.cpp, and its note docs/dev/debt/libSceAgcDriver.md:102 (the event's data as the PS5
 * 13.60 kernel builds it and the 10.01 module reads it, read from their code).
 *
 * sceAgcDriverAddEqEvent(eq, id, udata) puts on the title's queue the event a GPU end-of-pipe
 * interrupt raises: ident = id, filter -14 (EVFILT_GRAPHICS_CORE), flags EV_ADD | EV_CLEAR, data =
 * the id, the title's udata. When the GPU reaches a RELEASE_MEM that asks for an interrupt on that
 * queue, the event is triggered with data = queue | context << 16, context being the packet's
 * dword 7 masked to 28 bits. On amdgpu no GPU interrupt reaches user space: the submission worker
 * calls ariel_agc_eop_interrupt() when the fence of the run holding the packet signals (option 3A).
 */
#include <pthread.h>
#include <stdint.h>
#include <stddef.h>

#include "agc_private.h"
#include "ariel/pm4.h"
#include "process.h"

#define EVFILT_GRAPHICS_CORE    (-14)
#define EV_ADD                  0x1
#define EV_CLEAR                0x20
#define MAX_REG                 32

struct reg {
	uint64_t eq;
	uint32_t queue;
	uintptr_t ident;
};
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct reg g_reg[MAX_REG];
static unsigned g_nreg;

int sceAgcDriverAddEqEvent(uint64_t eq, int id, void *udata)
{
	ARIEL_CALL("%#llx, %d, %p", (unsigned long long)eq, id, udata);
	if (id < 0)
		ariel_stop("sceAgcDriverAddEqEvent: a negative event id (AnyPS5 throws: not measured)\n");
	if (!eq || !ariel_equeue_valid(eq))
		ariel_stop("sceAgcDriverAddEqEvent: a null or unknown event queue (AnyPS5 throws: not measured)\n");
	/* AnyPS5 also stores the id in data at the add; a wait reports data only after a trigger,
	 * which writes it, so the untriggered value is never seen */
	if (ariel_equeue_add(eq, (uintptr_t)id, EVFILT_GRAPHICS_CORE, EV_ADD | EV_CLEAR, udata))
		ariel_stop("sceAgcDriverAddEqEvent: the queue refused the event\n");
	pthread_mutex_lock(&g_lock);
	bool known = false;
	for (unsigned i = 0; i < g_nreg; i++)
		known |= g_reg[i].eq == eq && g_reg[i].ident == (uintptr_t)id;
	if (!known && g_nreg < MAX_REG)
		g_reg[g_nreg++] = (struct reg){ eq, (uint32_t)id, (uintptr_t)id };
	unsigned n = g_nreg;
	pthread_mutex_unlock(&g_lock);
	if (n >= MAX_REG && !known)
		ariel_stop("sceAgcDriverAddEqEvent: more than 32 registrations\n");
	return 0;
}

int sceAgcDriverDeleteEqEvent(uint64_t eq, int id)
{
	ARIEL_CALL("%#llx, %d", (unsigned long long)eq, id);
	if (id < 0)
		ariel_stop("sceAgcDriverDeleteEqEvent: a negative event id (AnyPS5 throws: not measured)\n");
	if (!eq || !ariel_equeue_valid(eq))
		ariel_stop("sceAgcDriverDeleteEqEvent: a null or unknown event queue (AnyPS5 throws: not measured)\n");
	if (ariel_equeue_remove(eq, (uintptr_t)id, EVFILT_GRAPHICS_CORE))
		ariel_stop("sceAgcDriverDeleteEqEvent: the event is not registered (AnyPS5 throws: not measured)\n");
	pthread_mutex_lock(&g_lock);
	for (unsigned i = 0; i < g_nreg; i++)
		if (g_reg[i].eq == eq && g_reg[i].ident == (uintptr_t)id) {
			g_reg[i] = g_reg[--g_nreg];
			break;
		}
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* a GPU end-of-pipe interrupt on `queue` with the RELEASE_MEM's context word */
struct eop { uint64_t data; };
static void eop_update(struct ariel_kevent *ev, bool pending, void *arg)
{
	(void)pending;
	ev->data = (intptr_t)((const struct eop *)arg)->data;
}

static void raise_event(uint32_t queue, uint32_t context,
			void (*fn)(struct ariel_kevent *ev, bool pending, void *arg))
{
	struct reg regs[MAX_REG];
	pthread_mutex_lock(&g_lock);
	unsigned n = g_nreg;
	for (unsigned i = 0; i < n; i++)
		regs[i] = g_reg[i];
	pthread_mutex_unlock(&g_lock);
	for (unsigned i = 0; i < n; i++) {
		if (regs[i].queue != queue)
			continue;
		struct eop e = { (uint64_t)(uint8_t)queue | (uint64_t)(context & 0x0fffffffu) << 16 };
		ariel_equeue_trigger_fn(regs[i].eq, regs[i].ident, EVFILT_GRAPHICS_CORE, fn, &e);
	}
}

void ariel_agc_eop_interrupt(uint32_t queue, uint32_t context)
{
	raise_event(queue, context, eop_update);
}

/*
 * The end of a submission (research/libSceAgcDriver-spec/end-of-submission.md): the same event,
 * context 0, its data written only when the event is not already pending. A title release's
 * interrupt raised just before it keeps its context for the wait that collects both: that is the
 * context a title can read (sceAgcDriverGetEqContextId). What the console does with two
 * interrupts pending before a wait is not established.
 */
static void eos_update(struct ariel_kevent *ev, bool pending, void *arg)
{
#if AGC_EOS_MUTATION != 2       /* control (make check): the title's pending context overwritten */
	if (pending)
		return;
#endif
	ev->data = (intptr_t)((const struct eop *)arg)->data;
}

void ariel_agc_eos_event(uint32_t queue)
{
	raise_event(queue, 0, eos_update);
}

/* the event's context (data >> 16) and type (data's low 32 bits), as the 10.01 module reads them
 * (AnyPS5 Query.cpp:13-33, note :102); a null event or one of another filter is thrown at there */
uint32_t sceAgcDriverGetEqContextId(const struct ariel_kevent *ev)
{
	ARIEL_CALL_HOT("%p", (const void *)ev);
	if (!ev || ev->filter != EVFILT_GRAPHICS_CORE)
		ariel_stop("sceAgcDriverGetEqContextId: a null event or not a graphics event (not measured)\n");
	return (uint32_t)((uint64_t)ev->data >> 16);
}

int sceAgcDriverGetEqEventType(const struct ariel_kevent *ev)
{
	ARIEL_CALL_HOT("%p", (const void *)ev);
	if (!ev)
		ariel_stop("sceAgcDriverGetEqEventType: a null event (not measured)\n");
	if (ev->filter == EVFILT_GRAPHICS_CORE)
		return (int)(uint32_t)(uint64_t)ev->data;
	if (ev->data < INT32_MIN || ev->data > INT32_MAX)
		ariel_stop("sceAgcDriverGetEqEventType: an event type out of int range (not measured)\n");
	return (int)ev->data;
}

/*
 * sceAgcDriverSetTFRing(base, size): the tessellation factor ring (AnyPS5 6c1efc7
 * State/src/Configuration.cpp:31, level 3: it records the pair and answers 0; its note,
 * libSceAgcDriver.md:338, gives the console's default as 0xff0000000 and 128 KiB, measured by a
 * third party). On the PS5 the ring is GPU state the system owns. On the board it is the uconfig
 * registers VGT_TF_MEMORY_BASE / VGT_TF_RING_SIZE that mesa writes in its queue preamble (radv
 * radv_queue.c:385 radv_emit_tess_factor_ring -> ac_emit_cp_tess_rings): Ariel records the ring
 * here, and the submission path (option 2A) will write those registers before the title's
 * buffers. A null base or a size of 0 stops the run (AnyPS5 throws; the console's answer is not
 * known).
 */
static uint64_t g_tf_base;
static uint32_t g_tf_size;

int sceAgcDriverSetTFRing(const volatile void *base, uint32_t size)
{
	ARIEL_CALL("%p, %#x", (const void *)base, size);
	if (!base || !size)
		ariel_stop("sceAgcDriverSetTFRing: a null base or a size of 0 (the console's answer is not known)\n");
	pthread_mutex_lock(&g_lock);
	g_tf_base = (uint64_t)(uintptr_t)base;
	g_tf_size = size;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* for the submission path and the tests: the ring the title set (0 0 before) */
void ariel_agc_tf_ring(uint64_t *base, uint32_t *size)
{
	pthread_mutex_lock(&g_lock);
	*base = g_tf_base;
	*size = g_tf_size;
	pthread_mutex_unlock(&g_lock);
}

/*
 * sceAgcDriverGetTFRing(base, size) (NID e-YMQ+2tj9M): the ring sceAgcDriverSetTFRing recorded,
 * answering 0 (AnyPS5 Configuration.cpp:38). Before a title sets one, base 0xff0000000 and size
 * 128 KiB, the console's default (AnyPS5 note libSceAgcDriver.md:338, measured by a third party). Title H
 * sets its ring, reads it back and goes on only when both words are the ones it set
 * (eboot.bin+0x271cc3, +0x272007: its base, 0x1b000). A null pointer stops (AnyPS5 throws).
 */
#define AGC_TF_RING_DEFAULT_BASE 0xff0000000ull
#define AGC_TF_RING_DEFAULT_SIZE 0x20000u

int sceAgcDriverGetTFRing(uint64_t *base, uint32_t *size)
{
	ARIEL_CALL("%p, %p", (void *)base, (void *)size);
	if (!base || !size)
		ariel_stop("sceAgcDriverGetTFRing: a null pointer (the console's answer is not known)\n");
	pthread_mutex_lock(&g_lock);
	*base = g_tf_base ? g_tf_base : AGC_TF_RING_DEFAULT_BASE;
	*size = g_tf_base ? g_tf_size : AGC_TF_RING_DEFAULT_SIZE;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/*
 * sceAgcDriverGetWaitRenderingPacketSizeInDwords() (NID 0MtUJ3BpGhE) and
 * sceAgcDriverWaitUntilSafeForRendering(cmd, capacity, mode, handle, index) (NID u8BkdHb1+Po): the
 * driver-level form of sceAgcDcbWaitUntilSafeForRendering, writing the rendering wait at *cmd and
 * moving *cmd past it. Signature and checks: AnyPS5 Submit/src/Dcb.cpp:97-99, 141-151 (level 2, not
 * measured; no other source), which answers 4 dwords and writes its own NOP. Ariel writes its own
 * rendering wait (agc_private.h: 4 dwords, the same length), the packet its submission already holds
 * work behind (sceAgcDcbWaitUntilSafeForRendering), and answers 0. A port not open gets the packet
 * too, as AnyPS5 (the submission's wait finds no busy buffer there). Stops, where AnyPS5 throws: a
 * null cursor, a capacity under 4 dwords, a mode other than 0, an index out of 0..15.
 */
uint32_t sceAgcDriverGetWaitRenderingPacketSizeInDwords(void)
{
	ARIEL_CALL("%s", "");
	return AGC_WAIT_DWORDS;
}

uint32_t sceAgcDriverWaitUntilSafeForRendering(uint32_t **cmd, uint32_t capacity, uint32_t mode, uint32_t handle,
					       int index)
{
	ARIEL_CALL_HOT("%p, %u, %u, %u, %d", (void *)cmd, capacity, mode, handle, index);
	if (!cmd || !*cmd)
		ariel_stop("sceAgcDriverWaitUntilSafeForRendering: a null cursor (AnyPS5 throws)\n");
	if (capacity < AGC_WAIT_DWORDS || mode != 0 || index < 0 || index > 15)
		ariel_stop("sceAgcDriverWaitUntilSafeForRendering: a capacity under 4 dwords, a mode other than 0 or "
			   "an index out of 0..15 (AnyPS5 throws)\n");
	uint32_t *p = *cmd;
	p[0] = PM4_PKT3(PM4_OP_NOP, AGC_WAIT_DWORDS - 2u);
	p[1] = AGC_WAIT_MAGIC;
	p[2] = handle;
	p[3] = (uint32_t)index;
	*cmd = p + AGC_WAIT_DWORDS;
	return 0;
}

/*
 * sceAgcDriverSetHsOffchipParam(a, b): the references disagree on the arguments (AnyPS5
 * Configuration.cpp:23, three u64; OpenAGC 3c7e807 game_compat.c:183, pipe id, list address,
 * entry count) and agree on the behaviour: nothing kept, 0 answered. Title A reaches it through an
 * inline SDK wrapper (eboot.bin+0x3a54e0) that takes a size in bytes and calls the import with
 * (0, (u16)((bytes >> 15) - 1)): for its 16 MiB, (0, 0x1ff). That is the shape of the uconfig
 * register VGT_HS_OFFCHIP_PARAM (mesa gfx10.json, 0x3093c): OFFCHIP_BUFFERING bits 0-8, the
 * number of off-chip buffers less one, and OFFCHIP_GRANULARITY bits 9-10, 0 = 8K dwords = 32 KiB
 * per buffer; mesa writes it with the tessellation rings (ac_emit_cp_tess_rings). Which argument
 * is which field is inferred, not known. Ariel records both and answers 0; nothing is written to
 * the GPU yet (title A has no hull shader so far).
 */
static uint32_t g_hs_offchip[2];

int sceAgcDriverSetHsOffchipParam(uint32_t a, uint32_t b)
{
	ARIEL_CALL("%#x, %#x", a, b);
	pthread_mutex_lock(&g_lock);
	g_hs_offchip[0] = a;
	g_hs_offchip[1] = b;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

void ariel_agc_hs_offchip(uint32_t out[2])
{
	pthread_mutex_lock(&g_lock);
	out[0] = g_hs_offchip[0];
	out[1] = g_hs_offchip[1];
	pthread_mutex_unlock(&g_lock);
}

/* ---- resource registration (the debugger's list of GPU resources; title B registers them) ----
 * AnyPS5 6c1efc7 libSceAgcDriver/Resource/src/Lifecycle.cpp:8-20 and Registration.cpp:10-160,
 * Unimplemented.cpp:25-28 (level 3): a retail system has no resource registry, so owners and
 * resources answer RESOURCE_REGISTRATION_UNAVAILABLE 0x8A6C9018; the set-up calls answer 0; the
 * user memory asked for is 0x4000 bytes (a null pointer 0x80020065); the longest name 0xfc (a
 * null pointer: AnyPS5 throws; Ariel stops the run). */
#define AGC_RR_UNAVAILABLE ((int)0x8A6C9018u)

uint32_t sceAgcDriverInitResourceRegistration(void)
{
	ARIEL_CALL("");
	return 0;
}

uint32_t sceAgcDriverQueryResourceRegistrationUserMemoryRequirements(uint64_t *size)
{
	ARIEL_CALL("%p", (void *)size);
	if (!size)
		return 0x80020065u;
	*size = 0x4000;
	return 0;
}

int sceAgcDriverGetResourceRegistrationMaxNameLength(uint32_t *max)
{
	ARIEL_CALL("%p", (void *)max);
	if (!max)
		ariel_stop("sceAgcDriverGetResourceRegistrationMaxNameLength: a null pointer (AnyPS5 throws)\n");
	*max = 0xfc;
	return 0;
}

int sceAgcDriverRegisterDefaultOwner(uint32_t owner)
{
	ARIEL_CALL("%u", owner);
	return 0;
}

int sceAgcDriverGetDefaultOwner(uint32_t *owner)
{
	ARIEL_CALL_HOT("%p", (void *)owner);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverRegisterOwner(uint32_t *owner, const char *name)
{
	ARIEL_CALL_HOT("%p, \"%s\"", (void *)owner, name ? name : "(null)");
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverRegisterResource(uint32_t *res, uint32_t owner, const void *mem, size_t size, const char *name,
				 uint32_t type, uint64_t user)
{
	ARIEL_CALL_HOT("%p, %u, %p, %#zx, \"%s\", %u, %#llx", (void *)res, owner, mem, size, name ? name : "(null)",
		       type, (unsigned long long)user);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverUnregisterResource(uint32_t res)
{
	ARIEL_CALL_HOT("%u", res);
	return AGC_RR_UNAVAILABLE;
}

/* The rest of the registry (title D; research/libSceAgcDriver-spec/registry-and-flat-slot.md "The rest of the resource
 * registry"): AnyPS5 6c1efc7 Resource/src/Registration.cpp:62-86,107-154 answers
 * RESOURCE_REGISTRATION_UNAVAILABLE and touches no argument; the stand-in in title D's dump,
 * libSceAgcDriver.sprx agrees (each of the 11 exports only returns 0x8A6C9018), so a
 * null or bad argument answers the same and no out-parameter is written. */
int sceAgcDriverRegisterGdsResource(uint32_t *res, uint32_t owner, uint32_t gds_offset, uint32_t gds_size,
				    const char *name, uint32_t type, uint64_t user)
{
	ARIEL_CALL_HOT("%p, %u, %#x, %#x, \"%s\", %u, %#llx", (void *)res, owner, gds_offset, gds_size,
		       name ? name : "(null)", type, (unsigned long long)user);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverUnregisterOwnerAndResources(uint32_t owner)
{
	ARIEL_CALL_HOT("%u", owner);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverUnregisterAllResourcesForOwner(uint32_t owner)
{
	ARIEL_CALL_HOT("%u", owner);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverGetOwnerName(uint32_t owner, const char **name)
{
	ARIEL_CALL_HOT("%u, %p", owner, (void *)name);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverGetResourceName(uint32_t res, const char **name)
{
	ARIEL_CALL_HOT("%u, %p", res, (void *)name);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverGetResourceType(uint32_t res, uint32_t *type)
{
	ARIEL_CALL_HOT("%u, %p", res, (void *)type);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverGetResourceUserData(uint32_t res, uint64_t *user)
{
	ARIEL_CALL_HOT("%u, %p", res, (void *)user);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverSetResourceUserData(uint32_t res, uint64_t user)
{
	ARIEL_CALL_HOT("%u, %#llx", res, (unsigned long long)user);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverGetResourceBaseAddressAndSizeInBytes(uint32_t res, void **mem, size_t *size)
{
	ARIEL_CALL_HOT("%u, %p, %p", res, (void *)mem, (void *)size);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverGetResourceShaderGuid(uint32_t res, void *guid)
{
	ARIEL_CALL_HOT("%u, %p", res, guid);
	return AGC_RR_UNAVAILABLE;
}

int sceAgcDriverFindResourcesPublic(const void *callback, void *user)
{
	ARIEL_CALL_HOT("%p, %p", callback, user);
	return AGC_RR_UNAVAILABLE;
}

/* ---- the debug side (validation, capture, trace, shader debugging; title A and C's job manager,
 * research/libSceAgcDriver-spec/batch-3-and-lot-4.md "Lot 4") ----
 * AnyPS5 6c1efc7 libSceAgcDriver/Unimplemented.cpp:10,21-53 and State/src/Status.cpp:10-40 (level
 * 3): a retail system has no submit validation, no capture and no trace, so the queries answer
 * false, the requests answer 0x8A6C1000 (AnyPS5's DEBUG_UNAVAILABLE, the capture requests' error
 * too) and their arguments are not touched; sceAgcDriverGetShaderDebuggingStatus answers 1 (AnyPS5
 * gives no meaning for the value; what the console answers is not known). */
#define AGC_DEBUG_UNAVAILABLE ((int)0x8A6C1000u)

int sceAgcDriverGetShaderDebuggingStatus(void)
{
	ARIEL_CALL_HOT("");
	return 1;
}

int sceAgcDriverSetValidationErrorOutputFrequency(uint32_t frequency)
{
	ARIEL_CALL("%u", frequency);
	return AGC_DEBUG_UNAVAILABLE;
}

int sceAgcDriverSetSubmitValidationMode(uint32_t mode)
{
	ARIEL_CALL("%u", mode);
	return AGC_DEBUG_UNAVAILABLE;
}

int sceAgcDriverGetSubmitValidationMode(uint32_t *mode)
{
	ARIEL_CALL("%p", (void *)mode);
	return AGC_DEBUG_UNAVAILABLE;
}

int sceAgcDriverSetSubmitValidationConfig(const void *config)
{
	ARIEL_CALL("%p", config);
	return AGC_DEBUG_UNAVAILABLE;
}

int sceAgcDriverGetSubmitValidationConfig(void *config)
{
	ARIEL_CALL("%p", config);
	return AGC_DEBUG_UNAVAILABLE;
}

bool sceAgcDriverIsSubmitValidationEnabled(void)
{
	ARIEL_CALL_HOT("");
	return false;
}

bool sceAgcDriverIsCaptureInProgress(void)
{
	ARIEL_CALL_HOT("");
	return false;
}

bool sceAgcDriverIsTraceInProgress(void)
{
	ARIEL_CALL_HOT("");
	return false;
}

int sceAgcDriverRequestCaptureStart(const char *path)
{
	ARIEL_CALL("%p", (const void *)path);
	return AGC_DEBUG_UNAVAILABLE;
}

int sceAgcDriverRequestCaptureStop(void)
{
	ARIEL_CALL("");
	return AGC_DEBUG_UNAVAILABLE;
}

int sceAgcDriverTriggerCapture(void)
{
	ARIEL_CALL("");
	return AGC_DEBUG_UNAVAILABLE;
}

/* ---- workload streams (the profiler's per-stream workload markers) ----
 * AnyPS5 6c1efc7 libSceAgcDriver/Resource/src/Registration.cpp:11-15,53-60,88-94 (level 3): ids 1
 * to 31; an id outside them or registered already 0x8A6C0033 (WORKLOAD_STREAM_INVALID_ID), checked
 * before a null stream 0x8A6C0035 (WORKLOAD_STREAM_NULL); unregistering an id not registered
 * 0x8A6C003A (WORKLOAD_STREAM_NOT_REGISTERED). Only the set of ids is kept: nothing reads the
 * stream (no profiler is attached). */
#define AGC_WS_INVALID_ID      ((int)0x8A6C0033u)
#define AGC_WS_NULL            ((int)0x8A6C0035u)
#define AGC_WS_NOT_REGISTERED  ((int)0x8A6C003Au)

static uint32_t g_streams;

int sceAgcDriverRegisterWorkloadStream(uint32_t id, const void *stream)
{
	ARIEL_CALL("%u, %p", id, stream);
	if (id < 1 || id > 31)
		return AGC_WS_INVALID_ID;
	pthread_mutex_lock(&g_lock);
	int r = g_streams & 1u << id ? AGC_WS_INVALID_ID : !stream ? AGC_WS_NULL : 0;
	if (!r)
		g_streams |= 1u << id;
	pthread_mutex_unlock(&g_lock);
	return r;
}

bool ariel_agc_workload_stream_registered(uint32_t id)
{
	if (id < 1 || id > 31)
		return false;
	pthread_mutex_lock(&g_lock);
	bool r = g_streams & 1u << id;
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceAgcDriverUnregisterWorkloadStream(uint32_t id)
{
	ARIEL_CALL("%u", id);
	if (id < 1 || id > 31)
		return AGC_WS_INVALID_ID;
	pthread_mutex_lock(&g_lock);
	int r = g_streams & 1u << id ? 0 : AGC_WS_NOT_REGISTERED;
	g_streams &= ~(1u << id);
	pthread_mutex_unlock(&g_lock);
	return r;
}
