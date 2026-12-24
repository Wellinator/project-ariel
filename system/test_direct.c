// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board test of libs/kernel_direct.c (needs the GPU; tests/plans/system.tests `direct`,
 * gfx-ok): a fixed sceKernelReserveVirtualRange over the title's own mapping
 * (research/libkernel-spec/memory-ranges.md, "sceKernelReserveVirtualRange").
 *
 *   reserve 1 MiB, allocate 1 MiB of direct memory, map it fixed inside the reservation, write a
 *   pattern; reserve the same range again, fixed: the mapping goes (VirtualQuery reports a
 *   reservation, the host range has no access), the direct memory stays (mapped again at the same
 *   address, the pattern is still there).
 *   Control: the same reservation with no-overwrite (0x80) over the new mapping must be refused.
 *   The reports' read (libs/mem_peek.h): a label in a GTT and in a VRAM BO mapping reads its value,
 *   one munmapped is not readable (EIO); control: process_vm_readv of the BO mapping must fail.
 * Exit 0 = every expectation held and the control was refused as it must be.
 */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "agc_private.h"
#include "mem_peek.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

/* no title GPU work here; counted: sceKernelMunmap asks whether the queued work names the range
 * (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1, B1) and waits for no queue (A1; the settle,
 * which closes the queue, does not even link here) */
static unsigned g_names_calls;
int ariel_agc_submit_names(uint64_t va, uint64_t len, uint64_t *at) { (void)va, (void)len; *at = 0; g_names_calls++; return 0; }
/* no title buffer is ever pending here: a removed flexible mapping is unmapped at once */
bool ariel_agc_submit_mark(struct agc_mark *m) { memset(m, 0, sizeof *m); return false; }
bool ariel_agc_submit_finished(const struct agc_mark *m) { (void)m; return true; }
int sceKernelMunmap(void *addr, size_t len);
int ariel_memory_init(struct ariel_device *d);
int sceKernelReserveVirtualRange(void **addr, size_t len, int flags, size_t alignment);
int sceKernelAllocateMainDirectMemory(size_t len, size_t alignment, int memory_type, int64_t *out);
int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, int64_t start, size_t alignment);
int sceKernelReleaseDirectMemory(int64_t start, size_t len);
int sceKernelCheckedReleaseDirectMemory(int64_t start, size_t len);
int sceKernelDirectMemoryQuery(int64_t offset, int flags, void *info, size_t info_size);
struct vq { uint64_t start, end, offset; int32_t protection, memory_type; uint8_t bits; char name[32]; uint8_t m, r; };
int sceKernelVirtualQuery(const void *addr, int flags, struct vq *info, uint64_t info_size);
int ariel_direct_bo_at(uint64_t va, uint64_t len, amdgpu_bo_handle *bo, uint64_t *offset);
int ariel_direct_to_vram(uint64_t va, uint64_t len);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* the host's permissions of the region holding va ("rw-p", "---p"), from /proc/self/maps */
static void host_perms(uint64_t va, char out[5])
{
	strcpy(out, "none");
	FILE *f = fopen("/proc/self/maps", "r");
	char line[512];
	while (f && fgets(line, sizeof line, f)) {
		uint64_t a, b;
		char p[5];
		if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %4s", &a, &b, p) == 3 && va >= a && va < b) {
			memcpy(out, p, 5);
			break;
		}
	}
	if (f)
		fclose(f);
}

int main(void)
{
	static struct ariel_device dev;
	if (ariel_device_open(&dev, NULL, true) || ariel_memory_init(&dev))
		return 1;
	g_ariel.dev = &dev;
	const size_t len = 1u << 20;
	char perms[5];

	void *r = NULL;
	expect("reserve", sceKernelReserveVirtualRange(&r, len, 0, 0x40000), 0);
	int64_t phys = -1;
	expect("allocate", sceKernelAllocateMainDirectMemory(len, 0, 12, &phys), 0);
	void *m = r;
	expect("map inside the reservation", sceKernelMapDirectMemory(&m, len, 0x33, 0x10, phys, 0), 0);
	expect("mapped at the reservation", (long long)(uintptr_t)m, (long long)(uintptr_t)r);
	for (size_t k = 0; k < len / 4; k++)
		((volatile uint32_t *)m)[k] = 0xA5000000u ^ (uint32_t)k;

	/* the fixed reservation over it */
	void *again = r;
	expect("fixed reservation over the mapping", sceKernelReserveVirtualRange(&again, len, 0x10, 0), 0);
	expect("at the same address", (long long)(uintptr_t)again, (long long)(uintptr_t)r);
	struct vq q;
	memset(&q, 0x5a, sizeof q);
	expect("VirtualQuery", sceKernelVirtualQuery(r, 0, &q, sizeof q), 0);
	expect("a reservation: start", (long long)q.start, (long long)(uintptr_t)r);
	expect("a reservation: not direct, not committed", q.bits, 0);
	host_perms((uint64_t)(uintptr_t)r, perms);
	expect("the host range has no access", strcmp(perms, "---p"), 0);
	printf("[direct] after the reservation the host range reads \"%s\"\n", perms);

	/* the direct memory stayed: map it again, the pattern is there */
	void *m2 = r;
	expect("map the same direct memory again", sceKernelMapDirectMemory(&m2, len, 0x33, 0x10, phys, 0), 0);
	unsigned wrong = 0;
	for (size_t k = 0; k < len / 4; k++)
		wrong += ((volatile uint32_t *)m2)[k] != (0xA5000000u ^ (uint32_t)k);
	expect("the pattern kept (words wrong)", wrong, 0);

	/* control: no-overwrite over a mapping must be refused (ENOMEM) and leave it mapped */
	void *ctl = r;
	int e = sceKernelReserveVirtualRange(&ctl, len, 0x10 | 0x80, 0);
	host_perms((uint64_t)(uintptr_t)r, perms);
	g_checks++;
	if (e != (int)0x8002000c || strcmp(perms, "rw-s") != 0) {
		printf("[bad] control: no-overwrite over a mapping answered %#x, host range \"%s\"\n", (unsigned)e, perms);
		g_bad++;
	} else {
		printf("[direct] control (must be refused): no-overwrite over a mapping -> ENOMEM, still \"%s\": seen\n", perms);
	}
	/* release: the checked one refuses a range with a free page and frees nothing; the release of
	 * the whole allocation unmaps its view (inside the reservation: back to "---p") and frees it */
	expect("checked release with a free page after it", sceKernelCheckedReleaseDirectMemory(phys, 2 * len), (int)0x80020002);
	struct dq { int64_t start, end; int type; } d;
	expect("still allocated after the refusal", sceKernelDirectMemoryQuery(phys, 0, &d, sizeof d), 0);
	expect("checked release, len 0", sceKernelCheckedReleaseDirectMemory(phys, 0), 0);
	expect("release, len 0", sceKernelReleaseDirectMemory(phys, 0), (int)0x80020016);
	expect("checked release", sceKernelCheckedReleaseDirectMemory(phys, len), 0);
	expect("the offsets are free", sceKernelDirectMemoryQuery(phys, 0, &d, sizeof d), (int)0x8002000d);
	host_perms((uint64_t)(uintptr_t)r, perms);
	expect("the view went, the range still reserved", strcmp(perms, "---p"), 0);
	expect("releasing free memory", sceKernelReleaseDirectMemory(phys, len), 0);
	int64_t phys2 = -1;
	expect("allocate again", sceKernelAllocateMainDirectMemory(len, 0, 12, &phys2), 0);
	expect("the same offsets come back (first fit)", phys2, phys);

	/* munmap (libkernel-spec/memory-ranges.md, "sceKernelMunmap"): the argument checks; then the view and the reservation
	 * holding it go together, the host range is gone, the direct memory stays allocated */
	void *m3 = r;
	expect("map it in the reservation again", sceKernelMapDirectMemory(&m3, len, 0x33, 0x10, phys2, 0), 0);
	/* the reports' read (libs/mem_peek.h, PROPOSAL-vm-unmap-sync "Not covered by B1"): a label in direct
	 * memory, an mmap of an amdgpu BO (GTT here), reads its value; control: process_vm_readv, the read
	 * the reports first used, cannot (VM_IO | VM_PFNMAP: mm/gup.c check_vma_flags) and must be seen
	 * failing */
	((volatile uint64_t *)m3)[2] = 0xA11E1AB5C0FFEE01ull;
	uint64_t pv = 0;
	expect("a label in a GTT BO mapping reads its value", ariel_mem_peek((uint64_t)(uintptr_t)m3 + 16, 8, &pv) &&
	       pv == 0xA11E1AB5C0FFEE01ull, 1);
	{
		uint64_t x = 0;
		struct iovec here = { &x, 8 }, there = { (uint8_t *)m3 + 16, 8 };
		long got = syscall(SYS_process_vm_readv, (long)getpid(), &here, 1L, &there, 1L, 0L);
		int e = errno;
		g_checks++;
		if (got == 8) {
			printf("[bad] control: process_vm_readv read the BO mapping (%#" PRIx64 "): the test cannot tell the two reads apart\n", x);
			g_bad++;
		} else {
			printf("[direct] control (must fail): process_vm_readv of the BO mapping -> %ld (errno %d): seen\n", got, e);
		}
	}
	expect("munmap of a null address", sceKernelMunmap(NULL, len), (int)0x80020016);
	expect("munmap of 0 bytes", sceKernelMunmap(r, 0), (int)0x80020016);
	expect("munmap of 4 KiB (not a 16 KiB multiple)", sceKernelMunmap(r, 0x1000), (int)0x80020016);
	unsigned names0 = g_names_calls;
	expect("munmap of the reservation", sceKernelMunmap(r, len), 0);
	expect("the munmap asked once whether the title's queued GPU work names the range (B1)",
	       g_names_calls - names0, 1);
	errno = 0;
	expect("after the munmap the label is not readable (EIO), no fault",
	       !ariel_mem_peek((uint64_t)(uintptr_t)r + 16, 8, &pv) && errno == EIO, 1);
	host_perms((uint64_t)(uintptr_t)r, perms);
	printf("[direct] after the munmap the host range reads \"%s\"\n", perms);
	expect("the host range is gone", strcmp(perms, "none"), 0);
	expect("VirtualQuery finds nothing there", sceKernelVirtualQuery(r, 0, &q, sizeof q) != 0, 1);
	expect("the direct memory still allocated", sceKernelDirectMemoryQuery(phys2, 0, &d, sizeof d), 0);
	expect("munmap of a range with nothing in it", sceKernelMunmap(r, len), 0);
	/* control: the unmapped range expected still writable must be seen as wrong */
	g_checks++;
	if (!strcmp(perms, "rw-s")) {
		printf("[bad] control: the range still reads \"rw-s\" after the munmap\n");
		g_bad++;
	} else {
		printf("[direct] control (must fail): \"rw-s\" expected after the munmap, \"%s\" read: seen\n", perms);
	}
	expect("release it", sceKernelReleaseDirectMemory(phys2, len), 0);

	/* placement (sdk/PROPOSAL-direct-memory-placement.md A; the pool, sdk/PROPOSAL-direct-memory-pool.md
	 * 2A: the low offsets are GTT): a new allocation is GTT; moved to VRAM
	 * (a display buffer's registration) it keeps its address and contents for the CPU and the GPU */
	int64_t phys3 = -1;
	void *m4 = NULL;
	expect("allocate for the move", sceKernelAllocateMainDirectMemory(len, 0, 12, &phys3), 0);
	expect("map it anywhere", sceKernelMapDirectMemory(&m4, len, 0x33, 0, phys3, 0), 0);
	uint64_t va4 = (uint64_t)(uintptr_t)m4;
	for (size_t k = 0; k < len / 4; k++)
		((volatile uint32_t *)m4)[k] = 0x3C000000u ^ (uint32_t)k;
	amdgpu_bo_handle b0 = NULL, b1 = NULL;
	uint64_t o0 = 1, o1 = 1;
	struct amdgpu_bo_info bi;
	expect("its BO", ariel_direct_bo_at(va4, len, &b0, &o0), 0);
	expect("the BO's heap is GTT", !amdgpu_bo_query_info(b0, &bi) ? (long long)bi.preferred_heap : -1,
	       AMDGPU_GEM_DOMAIN_GTT);
	expect("moved to VRAM", ariel_direct_to_vram(va4, len), 1);
	expect("its BO after the move", ariel_direct_bo_at(va4, len, &b1, &o1), 0);
	expect("a new BO", b1 != b0, 1);
	/* the pool's BO holds the buffer at its direct offset; the moved range (the offsets widened to
	 * 64 KiB, sdk/PROPOSAL-direct-memory-pool.md 2A) holds it at the offset less that 64 KiB edge */
	expect("in the pool's BO at its direct offset", (long long)o0, (long long)phys3);
	expect("in the new BO at its offset from the 64 KiB edge", (long long)o1, (long long)(phys3 & 0xffff));
	expect("the new BO's heap is VRAM", !amdgpu_bo_query_info(b1, &bi) ? (long long)bi.preferred_heap : -1,
	       AMDGPU_GEM_DOMAIN_VRAM);
	wrong = 0;
	for (size_t k = 0; k < len / 4; k++)
		wrong += ((volatile uint32_t *)m4)[k] != (0x3C000000u ^ (uint32_t)k);
	expect("the CPU reads the pattern at the same address (words wrong)", wrong, 0);
	expect("a label in the VRAM BO mapping reads its value (TTM's access_memory)",
	       ariel_mem_peek(va4 + 4, 4, &pv) && pv == (0x3C000000u ^ 1u), 1);
	/* the GPU at the same address: a CP DMA copy of it into a readback buffer */
	struct ariel_heap ibh = { 0 }, rbh = { 0 };
	struct ariel_alloc iba, rba;
	if (ariel_heap_create(&dev, &ibh, "test-ib", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&dev, &rbh, "test-rb", ARIEL_HEAP_GTT_READBACK, 2 << 20, true) ||
	    !ariel_heap_alloc(&ibh, 64 << 10, 256, &iba) || !ariel_heap_alloc(&rbh, len, 256, &rba))
		return 1;
	memset(rba.cpu, 0, len);
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &iba);
	ariel_cmd_copy(&cb, rba.va, va4, len, true);
	int ndw = ariel_cmd_end(&cb, 8);
	uint64_t seq;
	expect("the GPU copy submitted", ndw > 0 && !ariel_submit_gfx(&dev, iba.va, (unsigned)ndw, NULL, &seq) &&
	       !ariel_wait_gfx(&dev, seq, 2000000000ull), 1);
	wrong = 0;
	for (size_t k = 0; k < len / 4; k++)
		wrong += ((volatile uint32_t *)rba.cpu)[k] != (0x3C000000u ^ (uint32_t)k);
	expect("the GPU reads the pattern at the same address (words wrong)", wrong, 0);
	expect("moving it again: already VRAM", ariel_direct_to_vram(va4, len), 0);
	/* control: a range in no direct mapping must be refused */
	g_checks++;
	if (ariel_direct_to_vram(0x10000, len) != -1) {
		printf("[bad] control: a move of unmapped memory was not refused\n");
		g_bad++;
	} else {
		printf("[direct] control (must be refused): the move of unmapped memory -> -1: seen\n");
	}
	expect("release the moved memory", sceKernelReleaseDirectMemory(phys3, len), 0);
	ariel_heap_destroy(&rbh);
	ariel_heap_destroy(&ibh);

	printf("[direct] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 3 : 0;
}
