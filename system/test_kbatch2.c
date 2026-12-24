// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of import-coverage batch 2's libkernel calls that need no GPU
 * (research/libkernel-spec/batch2.md): getrusage, signal, the 8- and 16-bit address waits, the
 * level-triggered user event and the event's data, the module information by address and
 * __elf_phdr_match_addr, the TSC pair; title F's sceKernelDeleteAmprEvent (libkernel-spec/apr.md,
 * "Title F") and sceKernelGetGPI (time_process.md), each checked through a function pointer and
 * then against defective stand-ins that must show faults. Run by `make -C system check`. Exit 0 =
 * every expectation held and every control failed as it must.
 */
#define _GNU_SOURCE
#include <elf.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"
#include "test_no_cancel.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_status(const char *msg) { printf("%s", msg); }
void ariel_stop(const char *why) { printf("[stop] %s", why); _exit(7); }
/* kernel_module.c's loader calls (not used by the calls tested) */
int ariel_load_runtime(const char *p, size_t a, const void *ap, int *r) { (void)p, (void)a, (void)ap, (void)r; return -1; }
int ariel_app0_path(const char *p, char *o, size_t n) { (void)p, (void)o, (void)n; return -1; }
bool ariel_lib_has_library(const char *l) { (void)l; return false; }
uint64_t ariel_lib_lookup(const char *l, const char *n) { (void)l, (void)n; return 0; }
uint64_t ariel_lib_lookup_nid(const char *n) { (void)n; return 0; }
uint64_t ariel_module_dlsym(int h, const char *n) { (void)h, (void)n; return 0; }
void ariel_nid(const char *name, char out[ARIEL_NID_BYTES]) { (void)name; memset(out, 0, ARIEL_NID_BYTES); }
int ariel_thread_cpu_clock(int tid, clockid_t *out) { (void)tid, (void)out; return -1; }

struct ps5_rusage { int64_t utime[2], stime[2], l[14]; };
int ariel_getrusage(int who, struct ps5_rusage *ru);
void *ariel_signal(int sig, void *handler);
int sceKernelSyncOnAddressWait8(uint8_t *, uint8_t, unsigned *, const char *);
int sceKernelSyncOnAddressWait16(uint16_t *, uint16_t, unsigned *, const char *);
int sceKernelCreateEqueue(uint64_t *out, const char *name);
int sceKernelWaitEqueue(uint64_t eq, struct ariel_kevent *ev, int num, int *out, const unsigned *timo);
int sceKernelAddUserEvent(uint64_t eq, int id);
int sceKernelTriggerUserEvent(uint64_t eq, int id, void *udata);
intptr_t sceKernelGetEventData(const struct ariel_kevent *ev);
uint64_t sceKernelReadTsc(void);
int sceKernelAddAmprEvent(uint64_t eq, int id, void *udata);
int sceKernelDeleteAmprEvent(uint64_t eq, int id);
int sceKernelDeleteEqueue(uint64_t eq);
uint64_t sceKernelGetGPI(void);
void sceKernelSetGPO(uint32_t bits);
uint64_t sceKernelGetTscFrequency(void);
struct module_info_ex {
	uint64_t st_size;
	char name[256];
	int32_t id;
	uint32_t tls_index;
	uint64_t tls_init_addr;
	uint32_t tls_init_size, tls_size, tls_offset, tls_align;
	uint64_t init_proc_addr, fini_proc_addr, reserved1, reserved2;
	uint64_t eh_frame_hdr_addr, eh_frame_addr;
	uint32_t eh_frame_hdr_size, eh_frame_size;
	struct { uint64_t address; uint32_t size; int32_t prot; } segments[4];
	uint32_t segment_count, ref_count;
};
int sceKernelGetModuleInfoFromAddr(uint64_t addr, int flags, struct module_info_ex *info);
int ariel_elf_phdr_match_addr(void *p, void *addr);

#define S_EINVAL ((int)0x80020016u)
#define S_ESRCH ((int)0x80020003u)
#define S_EFAULT ((int)0x8002000Eu)
#define S_EAGAIN ((int)0x80020023u)
#define S_ETIMEDOUT ((int)0x8002003Cu)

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

static int errno_bsd(void) { return ariel_thread()->errno_bsd; }

/* the test binary's own text, for the dl_phdr_info form of __elf_phdr_match_addr */
static int own_image(struct dl_phdr_info *i, size_t size, void *data)
{
	(void)size;
	if (*i->dlpi_name)
		return 0;       /* the executable has an empty name */
	memcpy(data, i, sizeof *i);
	return 1;
}

static void a_function(void) {}

#define EVFILT_AMPR_T (-25)
#define EVFILT_USER_T (-11)
#define S_ENOENT ((int)0x80020002u)

/* sceKernelDeleteAmprEvent's checks (AnyPS5 1891347 Equeue.cpp:963-970), against any function of
 * its signature; returns how many failed (each printed) */
static int ampr_delete_faults(const char *who, int (*del)(uint64_t, int))
{
	int bad0 = g_bad;
	uint64_t q = 0;
	expect("ampr delete: CreateEqueue", sceKernelCreateEqueue(&q, "ampr"), 0);
	expect("ampr delete: AddAmprEvent 7", sceKernelAddAmprEvent(q, 7, (void *)0x1234), 0);
	expect("ampr delete: AddAmprEvent 8", sceKernelAddAmprEvent(q, 8, NULL), 0);
	expect("ampr delete: a user event of the same id 7", sceKernelAddUserEvent(q, 7), 0);
	expect(who, del(q, 7), 0);
	expect("ampr delete: the AMPR event 7 is gone", ariel_equeue_remove(q, 7, EVFILT_AMPR_T), S_ENOENT);
	expect("ampr delete: the user event 7 stays", ariel_equeue_remove(q, 7, EVFILT_USER_T), 0);
	expect("ampr delete: the AMPR event 8 stays", ariel_equeue_remove(q, 8, EVFILT_AMPR_T), 0);
	expect("ampr delete: an id with no event answers 0", del(q, 99), 0);
	expect("ampr delete: a null queue answers 0", del(0, 7), 0);
	expect("ampr delete: a queue that is not live answers 0", del(q + 0x777, 7), 0);
	expect("ampr delete: DeleteEqueue", sceKernelDeleteEqueue(q), 0);
	expect("ampr delete: a deleted queue answers 0", del(q, 8), 0);
	return g_bad - bad0;
}

/* stand-ins: the delete's own result returned (as sceKernelDeleteUserEvent returns it), and the
 * user filter removed instead of the AMPR one */
static int del_returns_result(uint64_t eq, int id) { return ariel_equeue_remove(eq, (uintptr_t)(intptr_t)id, EVFILT_AMPR_T); }
static int del_wrong_filter(uint64_t eq, int id)
{
	if (eq)
		(void)ariel_equeue_remove(eq, (uintptr_t)(intptr_t)id, EVFILT_USER_T);
	return 0;
}

/* sceKernelGetGPI's checks, in children (the GPO bits are process state): 0 before any SetGPO and
 * after SetGPO(0); after SetGPO with bits the run stops by name (exit 7). Returns the faults */
static int gpi_faults(uint64_t (*gpi)(void))
{
	int faults = 0;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		int f = gpi() != 0;
		sceKernelSetGPO(0);
		f += gpi() != 0;
		fflush(stdout);
		_exit(f);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	if (!WIFEXITED(st) || WEXITSTATUS(st)) {
		printf("[bad] GetGPI: not 0 before or after SetGPO(0) (status %#x)\n", (unsigned)st);
		faults++;
	}
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		sceKernelSetGPO(0x5);
		(void)gpi();
		fflush(stdout);
		_exit(0);
	}
	waitpid(pid, &st, 0);
	if (!WIFEXITED(st) || WEXITSTATUS(st) != 7) {
		printf("[bad] GetGPI after SetGPO(5): the run did not stop by name (status %#x)\n", (unsigned)st);
		faults++;
	}
	return faults;
}

/* stand-in: shadPS4's 0 for every call, without the stop */
static uint64_t gpi_always_zero(void) { return 0; }

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);

	/* a fake module image: 64 KiB, text [0, 0x8000) R+X, data [0x8000, 0x10000) R+W */
	static uint8_t image[0x10000] __attribute__((aligned(0x4000)));
	struct ariel_module *m = &g_ariel.mods[1];
	m->name = "eboot.bin", m->base = image, m->span = sizeof image;
	m->nseg = 2;
	m->seg_vaddr[0] = 0, m->seg_size[0] = 0x8000, m->seg_prot[0] = PF_R | PF_X;
	m->seg_vaddr[1] = 0x8000, m->seg_size[1] = 0x8000, m->seg_prot[1] = PF_R | PF_W;
	m->init = 0x100, m->fini = 0x200;
	g_ariel.nmods = 1;

	/* control: an address one past the module must not be found */
	struct module_info_ex mi;
	int control_ok = !expect("control (must fail): one past the module found",
				 sceKernelGetModuleInfoFromAddr((uint64_t)(uintptr_t)image + sizeof image, 1, &mi), 0);
	g_bad -= control_ok;

	/* getrusage (AnyPS5 Process.cpp:1074-1100) */
	struct ps5_rusage ru;
	memset(&ru, 0x55, sizeof ru);
	expect("getrusage(-1) answers 0", ariel_getrusage(-1, &ru), 0);
	expect("getrusage(-1): children all zero", ru.utime[0] | ru.utime[1] | ru.l[0] | ru.l[13], 0);
	expect("getrusage(0) answers 0", ariel_getrusage(0, &ru), 0);
	expect("getrusage(0): maxrss (KiB) above 0", ru.l[0] > 0, 1);
	expect("getrusage(1) answers 0", ariel_getrusage(1, &ru), 0);
	expect("getrusage(2) is -1", ariel_getrusage(2, &ru), -1);
	expect("getrusage(2) errno EINVAL", errno_bsd(), 22);
	expect("getrusage(0, NULL) is -1", ariel_getrusage(0, NULL), -1);
	expect("getrusage(0, NULL) errno EFAULT", errno_bsd(), 14);

	/* signal (Signals.cpp:644-660) */
	void *h1 = (void *)(uintptr_t)0x1000, *h2 = (void *)(uintptr_t)0x2000;
	expect("signal(SIGUSR1 30) first: SIG_DFL", (long long)(uintptr_t)ariel_signal(30, h1), 0);
	expect("signal(30) again: the previous handler", (long long)(uintptr_t)ariel_signal(30, h2), 0x1000);
	expect("signal(0): SIG_ERR", (long long)(intptr_t)ariel_signal(0, h1), -1);
	expect("signal(0): errno EINVAL", errno_bsd(), 22);
	expect("signal(129): SIG_ERR", (long long)(intptr_t)ariel_signal(129, h1), -1);
	expect("signal(SIGKILL, handler): SIG_ERR", (long long)(intptr_t)ariel_signal(9, h1), -1);
	expect("signal(SIGSTOP 17, handler): SIG_ERR", (long long)(intptr_t)ariel_signal(17, h1), -1);
	expect("signal(SIGKILL, SIG_DFL): accepted", (long long)(intptr_t)ariel_signal(9, NULL), 0);

	/* the 8- and 16-bit waits (SyncOnAddress.cpp:788-810) */
	uint8_t b = 7;
	uint16_t w = 0x1234;
	unsigned t = 0;
	expect("Wait8 timeout 0: ETIMEDOUT", sceKernelSyncOnAddressWait8(&b, 7, &t, "b"), S_ETIMEDOUT);
	t = 1000;
	expect("Wait8 NULL: EFAULT", sceKernelSyncOnAddressWait8(NULL, 7, &t, "b"), S_EFAULT);
	expect("Wait8 other value: EAGAIN", sceKernelSyncOnAddressWait8(&b, 8, &t, "b"), S_EAGAIN);
	t = 1000;
	expect("Wait8 equal, no wake: ETIMEDOUT", sceKernelSyncOnAddressWait8(&b, 7, &t, "b"), S_ETIMEDOUT);
	t = 1000;
	expect("Wait16 high byte differs: EAGAIN", sceKernelSyncOnAddressWait16(&w, 0x0034, &t, "w"), S_EAGAIN);
	t = 1000;
	expect("Wait16 equal, no wake: ETIMEDOUT", sceKernelSyncOnAddressWait16(&w, 0x1234, &t, "w"), S_ETIMEDOUT);

	/* the level-triggered user event (Equeue.cpp:752-760) and the data accessor */
	uint64_t eq = 0;
	expect("CreateEqueue", sceKernelCreateEqueue(&eq, "q"), 0);
	expect("AddUserEvent", sceKernelAddUserEvent(eq, 5), 0);
	expect("AddUserEvent on a bad queue: EBADF", sceKernelAddUserEvent(eq + 0x777, 5), (int)0x80020009u);
	expect("TriggerUserEvent", sceKernelTriggerUserEvent(eq, 5, (void *)(uintptr_t)0xabc), 0);
	struct ariel_kevent ev[2];
	int n = 0;
	unsigned timo = 1000;
	expect("WaitEqueue: one event", sceKernelWaitEqueue(eq, ev, 2, &n, &timo), 0);
	expect("WaitEqueue: count", n, 1);
	expect("GetEventData: the trigger's argument", sceKernelGetEventData(&ev[0]), 0xabc);
	expect("the event has no EV_CLEAR (level)", ev[0].flags & 0x20, 0);
	n = 0, timo = 1000;
	expect("level: still reported at the next wait", sceKernelWaitEqueue(eq, ev, 2, &n, &timo), 0);
	expect("level: count", n, 1);

	/* module information by address (ModuleInfo.cpp:281-313, 557-593) */
	expect("FromAddr flags 3: EINVAL", sceKernelGetModuleInfoFromAddr((uint64_t)(uintptr_t)image, 3, &mi), S_EINVAL);
	expect("FromAddr NULL info: EFAULT", sceKernelGetModuleInfoFromAddr((uint64_t)(uintptr_t)image, 1, NULL), S_EFAULT);
	expect("FromAddr outside: ESRCH", sceKernelGetModuleInfoFromAddr(0x1000, 1, &mi), S_ESRCH);
	expect("FromAddr inside the data", sceKernelGetModuleInfoFromAddr((uint64_t)(uintptr_t)image + 0x9000, 2, &mi), 0);
	expect("st_size", mi.st_size, 0x1A8);
	expect("name", strcmp(mi.name, "eboot.bin"), 0);
	expect("id", mi.id, 1);
	expect("segment count", mi.segment_count, 2);
	expect("segment 0 address", mi.segments[0].address, (long long)(uintptr_t)image);
	expect("segment 0 prot R|X = 1|4", mi.segments[0].prot, 5);
	expect("segment 1 prot R|W = 1|2", mi.segments[1].prot, 3);
	expect("init address", mi.init_proc_addr, (long long)(uintptr_t)image + 0x100);
	expect("ref_count", mi.ref_count, 1);

	/* __elf_phdr_match_addr (research/clean-room/kernel_module.md 2.1): FreeBSD's strict end, so the
	 * pointer's 8 bytes must end before the segment does (decision 3 of 2026-12-20) */
	expect("match: inside the text", ariel_elf_phdr_match_addr(&mi, image + 0x10), 1);
	expect("match: the text's last 8 bytes", ariel_elf_phdr_match_addr(&mi, image + 0x8000 - 8), 0);
	expect("match: 9 bytes before the text's end", ariel_elf_phdr_match_addr(&mi, image + 0x8000 - 9), 1);
	expect("match: crossing the text's end", ariel_elf_phdr_match_addr(&mi, image + 0x8000 - 7), 0);
	expect("match: the text's first byte", ariel_elf_phdr_match_addr(&mi, image), 1);
	expect("match: in the data (not executable)", ariel_elf_phdr_match_addr(&mi, image + 0x9000), 0);
	expect("match: a null info", ariel_elf_phdr_match_addr(NULL, image + 0x10), 0);
	/* a made-up dl_phdr_info: base 0x10000000, an executable PT_LOAD at 0x1000 of 0x100 bytes, a
	 * writable one at 0x2000, and an executable PT_NOTE that is not a load */
	Elf64_Phdr ph[3] = {
		{ .p_type = PT_LOAD, .p_flags = PF_R | PF_X, .p_vaddr = 0x1000, .p_memsz = 0x100 },
		{ .p_type = PT_LOAD, .p_flags = PF_R | PF_W, .p_vaddr = 0x2000, .p_memsz = 0x100 },
		{ .p_type = PT_NOTE, .p_flags = PF_R | PF_X, .p_vaddr = 0x3000, .p_memsz = 0x100 },
	};
	struct dl_phdr_info made = { .dlpi_addr = 0x10000000, .dlpi_name = "made", .dlpi_phdr = ph, .dlpi_phnum = 3 };
	expect("match (dl_phdr_info): 8 bytes before the end", ariel_elf_phdr_match_addr(&made, (void *)(uintptr_t)(0x10001100 - 8)), 0);
	expect("match (dl_phdr_info): 9 bytes before the end", ariel_elf_phdr_match_addr(&made, (void *)(uintptr_t)(0x10001100 - 9)), 1);
	expect("match (dl_phdr_info): the segment's start", ariel_elf_phdr_match_addr(&made, (void *)0x10001000), 1);
	expect("match (dl_phdr_info): one before the start", ariel_elf_phdr_match_addr(&made, (void *)0x10000fff), 0);
	expect("match (dl_phdr_info): writable, not executable", ariel_elf_phdr_match_addr(&made, (void *)0x10002010), 0);
	expect("match (dl_phdr_info): not a PT_LOAD", ariel_elf_phdr_match_addr(&made, (void *)0x10003010), 0);
	expect("match (dl_phdr_info): dlpi_addr is added", ariel_elf_phdr_match_addr(&made, (void *)0x1010), 0);
	struct dl_phdr_info self;
	memset(&self, 0, sizeof self);
	dl_iterate_phdr(own_image, &self);
	expect("match (dl_phdr_info): a function of this program",
	       ariel_elf_phdr_match_addr(&self, (void *)(uintptr_t)a_function), 1);
	expect("match (dl_phdr_info): a stack address", ariel_elf_phdr_match_addr(&self, &self), 0);

	/* the TSC pair */
	uint64_t t0 = sceKernelReadTsc(), t1 = sceKernelReadTsc();
	expect("ReadTsc does not go back", t1 >= t0, 1);
	uint64_t hz = sceKernelGetTscFrequency();
	expect("TSC frequency between 1 and 10 GHz", hz > 1000000000ull && hz < 10000000000ull, 1);

	/* title F: sceKernelDeleteAmprEvent, then its controls (their faults are expected, not counted) */
	ampr_delete_faults("DeleteAmprEvent of the AMPR event 7 answers 0", sceKernelDeleteAmprEvent);
	int keep_bad = g_bad, keep_checks = g_checks;
	printf("[control] DeleteAmprEvent returning the delete's result: 4 faults expected\n");
	int ampr_c1 = ampr_delete_faults("control: delete 7", del_returns_result);
	printf("[control] DeleteAmprEvent removing the user filter: 2 faults expected\n");
	int ampr_c2 = ampr_delete_faults("control: delete 7", del_wrong_filter);
	g_bad = keep_bad, g_checks = keep_checks;

	/* title F: sceKernelGetGPI, then its control */
	g_bad += gpi_faults(sceKernelGetGPI);
	g_checks += 2;
	printf("[control] GetGPI always 0 (no stop): 1 fault expected\n");
	int gpi_c = gpi_faults(gpi_always_zero);

	bool controls_ok = control_ok && ampr_c1 == 4 && ampr_c2 == 2 && gpi_c == 1;
	printf("[kbatch2] %d expectations, %d wrong; control %s; DeleteAmprEvent controls %d and %d faults (want 4 "
	       "and 2), GetGPI control %d (want 1)\n", g_checks - 1, g_bad, control_ok ? "failed as it must" : "DID NOT FAIL",
	       ampr_c1, ampr_c2, gpi_c);
	return g_bad || !controls_ok;
}
