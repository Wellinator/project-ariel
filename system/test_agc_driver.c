// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/agc_driver.c against research/libSceAgcDriver-spec.md: the
 * end-of-pipe events on the title's queue and their data. Run by `make -C system check`.
 * Exit 0 = every expectation held and the control failed as it must.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

int sceKernelCreateEqueue(uint64_t *out, const char *name);
int sceKernelWaitEqueue(uint64_t eq, struct ariel_kevent *ev, int num, int *out, const unsigned *timo);
int sceAgcDriverAddEqEvent(uint64_t eq, int id, void *udata);
int sceAgcDriverDeleteEqEvent(uint64_t eq, int id);
void ariel_agc_eop_interrupt(uint32_t queue, uint32_t context);
void ariel_agc_eos_event(uint32_t queue);
uint32_t sceAgcDriverGetEqContextId(const struct ariel_kevent *ev);
int sceAgcDriverGetEqEventType(const struct ariel_kevent *ev);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

static int add_status(uint64_t eq, int id)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0)
		_exit(sceAgcDriverAddEqEvent(eq, id, NULL) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int sceAgcDriverGetShaderDebuggingStatus(void);
int sceAgcDriverSetValidationErrorOutputFrequency(uint32_t frequency);
int sceAgcDriverSetSubmitValidationMode(uint32_t mode);
int sceAgcDriverGetSubmitValidationMode(uint32_t *mode);
int sceAgcDriverSetSubmitValidationConfig(const void *config);
int sceAgcDriverGetSubmitValidationConfig(void *config);
bool sceAgcDriverIsSubmitValidationEnabled(void);
bool sceAgcDriverIsCaptureInProgress(void);
bool sceAgcDriverIsTraceInProgress(void);
int sceAgcDriverRequestCaptureStart(const char *path);
int sceAgcDriverRequestCaptureStop(void);
int sceAgcDriverTriggerCapture(void);
int sceAgcDriverRegisterWorkloadStream(uint32_t id, const void *stream);
int sceAgcDriverUnregisterWorkloadStream(uint32_t id);
int sceAgcDriverSetTFRing(const volatile void *base, uint32_t size);
void ariel_agc_tf_ring(uint64_t *base, uint32_t *size);
int sceAgcDriverSetHsOffchipParam(uint32_t a, uint32_t b);
uint32_t sceAgcDriverInitResourceRegistration(void);
uint32_t sceAgcDriverQueryResourceRegistrationUserMemoryRequirements(uint64_t *size);
int sceAgcDriverGetResourceRegistrationMaxNameLength(uint32_t *max);
int sceAgcDriverRegisterDefaultOwner(uint32_t owner);
int sceAgcDriverGetDefaultOwner(uint32_t *owner);
int sceAgcDriverRegisterOwner(uint32_t *owner, const char *name);
int sceAgcDriverRegisterResource(uint32_t *res, uint32_t owner, const void *mem, size_t size, const char *name, uint32_t type, uint64_t user);
int sceAgcDriverUnregisterResource(uint32_t res);
int sceAgcDriverRegisterGdsResource(uint32_t *res, uint32_t owner, uint32_t gds_offset, uint32_t gds_size,
				    const char *name, uint32_t type, uint64_t user);
int sceAgcDriverUnregisterOwnerAndResources(uint32_t owner);
int sceAgcDriverUnregisterAllResourcesForOwner(uint32_t owner);
int sceAgcDriverGetOwnerName(uint32_t owner, const char **name);
int sceAgcDriverGetResourceName(uint32_t res, const char **name);
int sceAgcDriverGetResourceType(uint32_t res, uint32_t *type);
int sceAgcDriverGetResourceUserData(uint32_t res, uint64_t *user);
int sceAgcDriverSetResourceUserData(uint32_t res, uint64_t user);
int sceAgcDriverGetResourceBaseAddressAndSizeInBytes(uint32_t res, void **mem, size_t *size);
int sceAgcDriverGetResourceShaderGuid(uint32_t res, void *guid);
int sceAgcDriverFindResourcesPublic(const void *callback, void *user);
void ariel_agc_hs_offchip(uint32_t out[2]);

static int tf_stops(const void *base, uint32_t size)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0)
		_exit(sceAgcDriverSetTFRing(base, size) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int sceAgcDriverGetTFRing(uint64_t *base, uint32_t *size);
uint32_t sceAgcDriverGetWaitRenderingPacketSizeInDwords(void);
uint32_t sceAgcDriverWaitUntilSafeForRendering(uint32_t **cmd, uint32_t capacity, uint32_t mode, uint32_t handle,
					       int index);

static int wait_stops(uint32_t capacity, uint32_t mode, int index)
{
	static uint32_t buf[8];
	uint32_t *cur = buf;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0)
		_exit(sceAgcDriverWaitUntilSafeForRendering(&cur, capacity, mode, 1, index) == 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* ---- calls that answer one constant and write nothing: the rest of the resource registry and the
 * debug side (research/clean-room/lot6-tests.md, 3.1 and 3.2). Each is behind an adaptor that passes
 * one whole struct of outputs, or null for every pointer, so one checker judges them all ---- */
struct outputs {
	uint32_t word;
	uint32_t pad;
	uint64_t wide;
	const char *text;
	void *base;
	size_t size;
	uint8_t bytes[472];             /* room past any record: the validation configuration's size is not known */
};
typedef long long (*constant_call)(uint32_t arg, struct outputs *o);
struct constant_case { const char *name; constant_call call; long long want; };

static int g_found;
static void found(void) { g_found++; }

#define UNREGISTERED ((int)0x8A6C9018)          /* no registry on this system */
#define NO_VALIDATION ((int)0x8A6C1000)
#define CONSTANT(name, args) static long long call_##name(uint32_t arg, struct outputs *o) { return sceAgcDriver##name args; }
CONSTANT(RegisterGdsResource, (o ? &o->word : NULL, arg, 64, 16, o ? "counters" : NULL, 3, 0x7700000011ull))
CONSTANT(UnregisterOwnerAndResources, (arg))
CONSTANT(UnregisterAllResourcesForOwner, (arg))
CONSTANT(GetOwnerName, (arg, o ? &o->text : NULL))
CONSTANT(GetResourceName, (arg, o ? &o->text : NULL))
CONSTANT(GetResourceType, (arg, o ? &o->word : NULL))
CONSTANT(GetResourceUserData, (arg, o ? &o->wide : NULL))
CONSTANT(SetResourceUserData, (arg, o ? 0x7700000022ull : 0))
CONSTANT(GetResourceBaseAddressAndSizeInBytes, (arg, o ? &o->base : NULL, o ? &o->size : NULL))
CONSTANT(GetResourceShaderGuid, (arg, o ? o->bytes : NULL))
CONSTANT(FindResourcesPublic, (o ? (const void *)found : NULL, o))
CONSTANT(GetDefaultOwner, (o ? &o->word : NULL))
CONSTANT(RegisterOwner, (o ? &o->word : NULL, o ? "streaming" : NULL))
CONSTANT(RegisterResource, (o ? &o->word : NULL, arg, o ? o->bytes : NULL, 96, o ? "heap" : NULL, 2, 5))
static const struct constant_case g_registry[] = {
#define REGISTRY(name) { #name, call_##name, UNREGISTERED }
	REGISTRY(RegisterGdsResource), REGISTRY(UnregisterOwnerAndResources), REGISTRY(UnregisterAllResourcesForOwner),
	REGISTRY(GetOwnerName), REGISTRY(GetResourceName), REGISTRY(GetResourceType), REGISTRY(GetResourceUserData),
	REGISTRY(SetResourceUserData), REGISTRY(GetResourceBaseAddressAndSizeInBytes), REGISTRY(GetResourceShaderGuid),
	REGISTRY(FindResourcesPublic),
	/* the kept checks of these three look at the answer alone */
	REGISTRY(GetDefaultOwner), REGISTRY(RegisterOwner), REGISTRY(RegisterResource),
};

CONSTANT(SetValidationErrorOutputFrequency, (arg))
CONSTANT(SetSubmitValidationMode, (arg))
CONSTANT(GetSubmitValidationMode, (o ? &o->word : NULL))
CONSTANT(SetSubmitValidationConfig, (o))
CONSTANT(GetSubmitValidationConfig, (o))
CONSTANT(GetShaderDebuggingStatus, ())
CONSTANT(IsSubmitValidationEnabled, ())
CONSTANT(IsCaptureInProgress, ())
CONSTANT(IsTraceInProgress, ())
CONSTANT(RequestCaptureStart, (o ? "/app0/frame" : NULL))
CONSTANT(RequestCaptureStop, ())
CONSTANT(TriggerCapture, ())
static const struct constant_case g_debug[] = {
	{ "SetValidationErrorOutputFrequency", call_SetValidationErrorOutputFrequency, NO_VALIDATION },
	{ "SetSubmitValidationMode", call_SetSubmitValidationMode, NO_VALIDATION },
	{ "GetSubmitValidationMode", call_GetSubmitValidationMode, NO_VALIDATION },
	{ "SetSubmitValidationConfig", call_SetSubmitValidationConfig, NO_VALIDATION },
	{ "GetSubmitValidationConfig", call_GetSubmitValidationConfig, NO_VALIDATION },
	/* the 5.50 library's answer; a later firmware's is not known */
	{ "GetShaderDebuggingStatus", call_GetShaderDebuggingStatus, 1 },
	/* rank 6 from here on: one emulator's answers, unmeasured */
	{ "IsSubmitValidationEnabled", call_IsSubmitValidationEnabled, 0 },
	{ "IsCaptureInProgress", call_IsCaptureInProgress, 0 },
	{ "IsTraceInProgress", call_IsTraceInProgress, 0 },
	{ "RequestCaptureStart", call_RequestCaptureStart, NO_VALIDATION },
	{ "RequestCaptureStop", call_RequestCaptureStop, NO_VALIDATION },
	{ "TriggerCapture", call_TriggerCapture, NO_VALIDATION },
};

/* what a case got wrong; `report` makes each part an expectation of the run */
enum { WRONG_ANSWER = 1, WRONG_WRITE = 2, WRONG_NULL = 4, WRONG_CALLBACK = 8 };
static int constant_faults(const struct constant_case *c, int report)
{
	static const uint32_t args[] = { 0, 1, 0x40000007 };    /* owner 0 is what a title with no owner passes */
	int faults = 0;
	g_found = 0;
	for (unsigned k = 0; k < sizeof args / sizeof *args; k++) {
		struct outputs o, was;
		memset(&o, 0xb6, sizeof o);
		was = o;
		faults |= c->call(args[k], &o) != c->want ? WRONG_ANSWER : 0;
		faults |= memcmp(&o, &was, sizeof o) ? WRONG_WRITE : 0;
		faults |= c->call(args[k], NULL) != c->want ? WRONG_NULL : 0;
	}
	faults |= g_found ? WRONG_CALLBACK : 0;
	if (report) {
		char what[128];
		static const char *const part[] = { "the answer", "nothing written", "the same with null pointers",
						    "no callback made" };
		for (int k = 0; k < 4; k++) {
			snprintf(what, sizeof what, "%s: %s", c->name, part[k]);
			expect(what, faults >> k & 1, 0);
		}
	}
	return faults;
}

/* the validation configuration is not read (research/clean-room/lot6-tests.md, 3.2): at an address
 * where any access faults, the call still answers. In a child, which a fault ends: 0 = answered as
 * wanted, 1 = another answer, -1 = ended by a signal */
static int no_access_status(constant_call call, long long want)
{
	void *page = mmap(NULL, (size_t)sysconf(_SC_PAGESIZE), PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (page == MAP_FAILED)
		return 2;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0)
		_exit(call(0, page) == want ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	munmap(page, (size_t)sysconf(_SC_PAGESIZE));
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the defects the checker must tell apart, each a call of the registry gone wrong */
static long long bad_zero(uint32_t arg, struct outputs *o) { return 0; }
static long long bad_writes(uint32_t arg, struct outputs *o)
{
	if (o)
		o->bytes[15] = 0;               /* the shader id's last byte */
	return UNREGISTERED;
}
static long long bad_null(uint32_t arg, struct outputs *o) { return o ? UNREGISTERED : (int)0x80020016; }
static long long bad_calls_back(uint32_t arg, struct outputs *o)
{
	if (o)
		found();
	return UNREGISTERED;
}
/* a configuration call that reads it and answers as it should: constant_faults cannot see it */
static long long bad_reads(uint32_t arg, struct outputs *o)
{
	if (o)
		(void)*(volatile uint8_t *)o;
	return NO_VALIDATION;
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	uint64_t eq = 0;
	struct ariel_kevent ev[4];
	int n = -1;
	unsigned zero = 0;
	sceKernelCreateEqueue(&eq, "Eop Event Queue GfxDeviceAgc");
	expect("negative id stops", add_status(eq, -1), 7);
	expect("unknown queue stops", add_status(0x999, 0), 7);
	expect("add id 0", sceAgcDriverAddEqEvent(eq, 0, (void *)0xab), 0);
	expect("nothing before an interrupt", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), (int)0x8002003Cu);
	ariel_agc_eop_interrupt(1, 0x1234);
	expect("an interrupt on another queue is not ours", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), (int)0x8002003Cu);
	ariel_agc_eop_interrupt(0, 0xf0001234u);
	expect("the interrupt on queue 0", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), 0);
	expect("ident 0, filter -14, ADD|CLEAR", ev[0].ident == 0 && ev[0].filter == -14 && ev[0].flags == 0x21, 1);
	expect("udata", (long long)(uintptr_t)ev[0].udata, 0xab);
	expect("data = queue | context (28 bits) << 16", (uint64_t)ev[0].data, 0x00001234ull << 16 | 0);
	expect("context id", sceAgcDriverGetEqContextId(&ev[0]), 0x1234);
	expect("event type = data's low 32 bits", sceAgcDriverGetEqEventType(&ev[0]), (int)(0x1234u << 16));
	expect("EV_CLEAR: reported once", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), (int)0x8002003Cu);
	expect("delete", sceAgcDriverDeleteEqEvent(eq, 0), 0);
	ariel_agc_eop_interrupt(0, 1);
	expect("deleted: no event", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), (int)0x8002003Cu);

	/* the end-of-submission event (research/libSceAgcDriver-spec/end-of-submission.md): alone,
	 * data = queue 0 | context 0; after a title release's interrupt (context 0x4321) with no wait
	 * between, the pending event keeps the title's context. Control: AGC_EOS_MUTATION=2
	 * (test_agc_driver_m2) overwrites it, and the two "end of submission: pending" checks fail */
	expect("end of submission: add id 0 again", sceAgcDriverAddEqEvent(eq, 0, (void *)0xab), 0);
	ariel_agc_eos_event(0);
	n = -1;
	expect("end of submission: alone, the event on queue 0", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), 0);
	expect("end of submission: alone, one event, data 0 (queue 0, context 0)", n == 1 && ev[0].ident == 0 &&
	       ev[0].data == 0, 1);
	ariel_agc_eop_interrupt(0, 0x4321);
	ariel_agc_eos_event(0);
	n = -1;
	expect("end of submission: after a release's interrupt, one event", sceKernelWaitEqueue(eq, ev, 4, &n, &zero) == 0 &&
	       n == 1, 1);
	expect("end of submission: pending, the title's data kept", (long long)ev[0].data, 0x4321ll << 16);
	expect("end of submission: pending, the title's context kept", sceAgcDriverGetEqContextId(&ev[0]), 0x4321);
	expect("end of submission: EV_CLEAR, nothing after", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), (int)0x8002003Cu);
	expect("end of submission: delete", sceAgcDriverDeleteEqEvent(eq, 0), 0);

	/* the tessellation factor ring: recorded as given, null / 0 stop */
	uint64_t tb = 1;
	uint32_t ts = 1;
	ariel_agc_tf_ring(&tb, &ts);
	expect("no ring before the title sets one", tb == 0 && ts == 0, 1);
	/* GetTFRing before a ring is set: the console's default (AnyPS5 note :338, a third party's
	 * measurement), 0xff0000000 and 128 KiB */
	uint64_t gb = 0;
	uint32_t gsz = 0;
	expect("GetTFRing before: answers 0", sceAgcDriverGetTFRing(&gb, &gsz), 0);
	expect("GetTFRing before: the console's default", gb == 0xff0000000ull && gsz == 0x20000u, 1);
	static uint8_t ring[0x100];
	expect("SetTFRing", sceAgcDriverSetTFRing(ring, 0x1b000), 0);
	ariel_agc_tf_ring(&tb, &ts);
	expect("ring base recorded", (long long)tb, (long long)(uintptr_t)ring);
	expect("ring size recorded", ts, 0x1b000);
	/* title H's check (eboot.bin+0x272007): the base and 0x1b000 back as it set them */
	expect("GetTFRing after: answers 0", sceAgcDriverGetTFRing(&gb, &gsz), 0);
	expect("GetTFRing after: the title's ring", gb == (uint64_t)(uintptr_t)ring && gsz == 0x1b000u, 1);
	expect("GetTFRing control: not the default any more", gb != 0xff0000000ull, 1);

	/* the driver-level rendering wait: 4 dwords, the same packet as sceAgcDcbWaitUntilSafeForRendering
	 * (agc_private.h: NOP count 2 = 0xc0021000, magic 0x54494100, handle, index), the cursor moved */
	expect("wait packet size", sceAgcDriverGetWaitRenderingPacketSizeInDwords(), 4);
	{
		uint32_t wbuf[6] = { 0, 0, 0, 0, 0xcafe, 0xcafe };
		uint32_t *cur = wbuf;
		expect("wait: answers 0", sceAgcDriverWaitUntilSafeForRendering(&cur, 4, 0, 1, 2), 0);
		expect("wait: the packet", wbuf[0] == 0xc0021000u && wbuf[1] == 0x54494100u && wbuf[2] == 1 && wbuf[3] == 2, 1);
		expect("wait: cursor + 4 dwords, nothing past", cur == wbuf + 4 && wbuf[4] == 0xcafe, 1);
		expect("wait: a capacity of 3 stops", wait_stops(3, 0, 0), 7);
		expect("wait: mode 1 stops", wait_stops(4, 1, 0), 7);
		expect("wait: index -1 stops", wait_stops(4, 0, -1), 7);
		expect("wait control: capacity 4, mode 0, index 15 does not stop", wait_stops(4, 0, 15), 0);
	}
	expect("a null base stops", tf_stops(NULL, 0x100), 7);
	expect("a size of 0 stops", tf_stops(ring, 0), 7);
	uint32_t hs[2] = { 1, 1 };
	ariel_agc_hs_offchip(hs);
	expect("no off-chip values before they are set", hs[0] == 0 && hs[1] == 0, 1);
	expect("SetHsOffchipParam (title A's 0, 0x1ff)", sceAgcDriverSetHsOffchipParam(0, 0x1ff), 0);
	ariel_agc_hs_offchip(hs);
	expect("off-chip values recorded", hs[0] == 0 && hs[1] == 0x1ff, 1);

	/* resource registration: no registry on a retail system (research/clean-room/lot6-tests.md, 3.1:
	 * the stand-in library title D's dump holds, and one emulator) */
	uint64_t rr_mem = 0;
	uint32_t rr_len = 0, rr_h = 0;
	expect("init resource registration", sceAgcDriverInitResourceRegistration(), 0);
	expect("user memory, null", sceAgcDriverQueryResourceRegistrationUserMemoryRequirements(NULL), 0x80020065);
	expect("user memory", sceAgcDriverQueryResourceRegistrationUserMemoryRequirements(&rr_mem), 0);
	expect("user memory 0x4000", rr_mem, 0x4000);
	expect("max name length", sceAgcDriverGetResourceRegistrationMaxNameLength(&rr_len), 0);
	expect("max name length 0xfc", rr_len, 0xfc);
	expect("register default owner", sceAgcDriverRegisterDefaultOwner(1), 0);
	expect("get default owner unavailable", sceAgcDriverGetDefaultOwner(&rr_h), (int)0x8A6C9018);
	expect("register owner unavailable", sceAgcDriverRegisterOwner(&rr_h, "x"), (int)0x8A6C9018);
	expect("register resource unavailable", sceAgcDriverRegisterResource(&rr_h, 1, hs, 8, "r", 1, 0), (int)0x8A6C9018);
	expect("unregister resource unavailable", sceAgcDriverUnregisterResource(1), (int)0x8A6C9018);

	for (unsigned k = 0; k < sizeof g_registry / sizeof *g_registry; k++)
		constant_faults(&g_registry[k], 1);
	for (unsigned k = 0; k < sizeof g_debug / sizeof *g_debug; k++)
		constant_faults(&g_debug[k], 1);
	static const struct { struct constant_case c; int fault; } defects[] = {
		{ { "control: an answer of 0 is seen", bad_zero, UNREGISTERED }, WRONG_ANSWER | WRONG_NULL },
		{ { "control: a written output is seen", bad_writes, UNREGISTERED }, WRONG_WRITE },
		{ { "control: another answer for null is seen", bad_null, UNREGISTERED }, WRONG_NULL },
		{ { "control: a callback made is seen", bad_calls_back, UNREGISTERED }, WRONG_CALLBACK },
		{ { "control: the debug side, an answer of 0 is seen", bad_zero, NO_VALIDATION }, WRONG_ANSWER | WRONG_NULL },
	};
	for (unsigned k = 0; k < sizeof defects / sizeof *defects; k++)
		expect(defects[k].c.name, constant_faults(&defects[k].c, 0), defects[k].fault);
	expect("SetSubmitValidationConfig: the configuration not read", no_access_status(call_SetSubmitValidationConfig,
	       NO_VALIDATION), 0);
	expect("GetSubmitValidationConfig: the configuration not read", no_access_status(call_GetSubmitValidationConfig,
	       NO_VALIDATION), 0);
	static const struct constant_case reads = { "reads", bad_reads, NO_VALIDATION };
	expect("control: a configuration read is not seen by the answers", constant_faults(&reads, 0), 0);
	expect("control: a configuration read is seen by the fault", no_access_status(bad_reads, NO_VALIDATION), -1);

	/* the workload streams */
	uint32_t dbg = 0;
	expect("workload stream 0 invalid", sceAgcDriverRegisterWorkloadStream(0, &dbg), (int)0x8A6C0033);
	expect("workload stream 32 invalid", sceAgcDriverRegisterWorkloadStream(32, &dbg), (int)0x8A6C0033);
	expect("workload stream 5 null", sceAgcDriverRegisterWorkloadStream(5, NULL), (int)0x8A6C0035);
	expect("workload stream 5", sceAgcDriverRegisterWorkloadStream(5, &dbg), 0);
	expect("workload stream 5 again", sceAgcDriverRegisterWorkloadStream(5, &dbg), (int)0x8A6C0033);
	expect("workload stream 5 again, null: the id first", sceAgcDriverRegisterWorkloadStream(5, NULL),
	       (int)0x8A6C0033);
	expect("workload stream 31", sceAgcDriverRegisterWorkloadStream(31, &dbg), 0);
	expect("unregister 6, not registered", sceAgcDriverUnregisterWorkloadStream(6), (int)0x8A6C003A);
	expect("unregister 0 invalid", sceAgcDriverUnregisterWorkloadStream(0), (int)0x8A6C0033);
	expect("unregister 5", sceAgcDriverUnregisterWorkloadStream(5), 0);
	expect("unregister 5 again", sceAgcDriverUnregisterWorkloadStream(5), (int)0x8A6C003A);
	expect("workload stream 5 after unregister", sceAgcDriverRegisterWorkloadStream(5, &dbg), 0);

	/* control: an interrupt on another queue expected to reach this one must be seen as wrong */
	sceAgcDriverAddEqEvent(eq, 2, NULL);
	ariel_agc_eop_interrupt(3, 5);
	int before = g_bad;
	printf("[agcdriver] control (must fail):\n");
	expect("control: queue 3's interrupt on queue 2's event", sceKernelWaitEqueue(eq, ev, 4, &n, &zero), 0);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[agcdriver] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}
	printf("[agcdriver] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
