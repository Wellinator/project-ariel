// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board probe (tests/plans/system-kfd.tests `kfd-probe`; no screen, no sudo, but ONLY
 * WITH THE AUTHOR AT THE BOARD: its first run, 20261112-091725-system, hung the board at the
 * second queue's AMDKFD_IOC_CREATE_QUEUE, EIO, and it needed a power cycle):
 * sdk/PROPOSAL-compute-queue/proposal.md, Concretely step 2. Can a title's compute queue be a KFD
 * user-mode PM4 queue (option 1A) on the BC-250, beside Ariel's graphics submissions?
 *
 *   kfd_probe <alu blob> <lds blob>      (tests/perf/alu_aco.asb tests/perf/lds_aco.asb)
 *
 * In order, each step printed as [ok] or [no] with what it saw:
 *   1. graphics before: a WRITE_DATA through Ariel's device on the graphics ring (the control
 *      of step 4: it must pass before the VM changes).
 *   2. /dev/kfd: version, the topology node of Ariel's render node (gpu_id, ctl_stack_size,
 *      cwsr_size, the CU and SIMD counts the kernel sizes the CWSR area from).
 *   3. AMDKFD_IOC_ACQUIRE_VM on Ariel's render-node file: the title's VM becomes KFD's
 *      (kfd_chardev.c kfd_ioctl_acquire_vm, amdgpu_vm_make_compute()).
 *   4. graphics after: the same WRITE_DATA, on the same file, after the VM became a compute VM.
 *   5. two PM4 queues (KFD_IOC_QUEUE_TYPE_COMPUTE) whose ring, read and write pointers, EOP
 *      buffer and CWSR area are render-node BOs (VM_ALWAYS_VALID, GTT), each one mapping of the
 *      exact size kfd_queue.c kfd_queue_acquire_buffers() demands, CPU address = GPU address
 *      as Ariel maps title memory; the doorbell page mmapped from /dev/kfd.
 *   6. queue 1 runs an INDIRECT_BUFFER of WRITE_DATA + an end-of-pipe RELEASE_MEM, rung by its
 *      doorbell; the value is new for this run (the label is cleared first).
 *   7. isolation: queue 1 held at a WAIT_REG_MEM on a gate while queue 2 runs a WRITE_DATA; the
 *      second must land while the first is still held, then the gate opens it. Control: the
 *      same two buffers on one queue; the second must be seen held behind the first.
 *   8. results (question 5 of the proposal; Mesa turns the BC-250's compute queues off for wrong
 *      results of unknown cause): phase 4's ALU kernel (float arithmetic) and LDS kernel (LDS,
 *      barriers, integer) dispatched on the graphics ring and on queue 1 with the same
 *      arguments, after the same compute preamble (ariel_cmd_compute_system_preamble()); the
 *      two outputs compared word for word, and each with the CPU reference (alu_ref.h,
 *      lds_ref.h). Control: the same kernel on queue 1 with another seed must differ from the
 *      graphics output (the comparison sees a changed argument).
 *
 * Packets on the queue (the MEC): INDIRECT_BUFFER as linux gfx_v10_0.c
 * gfx_v10_0_ring_emit_ib_compute() (nvd.h PACKET3_INDIRECT_BUFFER 0x3F, INDIRECT_BUFFER_VALID
 * bit 23, VMID 0: the queue's own, as ROCm's kfdtest PM4Packet.cpp PM4IndirectBufPacket); the
 * write pointer 64-bit in dwords, written to the write-pointer BO and then the 64-bit doorbell
 * (kfdtest PM4Queue.cpp SubmitPacket, "Vega10 and later"); the read pointer 32-bit dwords,
 * wrapping at the ring size (kfdtest PM4Queue.cpp Rptr). The doorbell page: the mmap offset
 * and the byte offset inside it split as ROCT queues.c hsaKmtCreateQueue() (SOC15), a slice of
 * 1024 doorbells of 8 bytes (queues.c DOORBELL_SIZE; kernel kfd_doorbell.c
 * kfd_doorbell_process_slice(), which refuses any other mmap size). Sizes: EOP 4096 bytes
 * (kfd_queue.c, eop_buffer_size for gfx >= 80000); CWSR mapping = cwsr_size + debug area
 * (wave count x 32 bytes, 64-aligned: kfd_queue.c DEBUGGER_BYTES_PER_WAVE / _ALIGN,
 * get_num_waves() = CUs x 32 on GFX10.1), page-aligned (kfd_queue_acquire_buffers()).
 *
 * Exit 0 = every step answered yes; 3 = a step answered no (named, the facts for the proposal);
 * 1 = setup (device, heaps, blobs); 4 = a wait timed out (graphics fence or a queue).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#include <linux/kfd_ioctl.h>
#include <xf86drm.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/shader.h"

#include "alu_ref.h"
#include "lds_ref.h"

#define TIMEOUT_NS              3000000000ull
#define HOLD_NS                 300000000ull    /* how long a held queue is watched */
#define RING_BYTES              (64u << 10)
#define EOP_BYTES               4096u           /* kfd_queue.c: eop_buffer_size, gfx >= 80000 */
#define DOORBELL_BYTES          8u              /* ROCT queues.c DOORBELL_SIZE(gfxv >= 0x90000) */
#define DOORBELL_SLICE          (1024u * DOORBELL_BYTES)
#define DEBUGGER_BYTES_PER_WAVE 32u             /* kfd_queue.c */
#define DEBUGGER_BYTES_ALIGN    64u
#define PM4_OP_INDIRECT_BUFFER  0x3Fu           /* nvd.h PACKET3_INDIRECT_BUFFER */
#define INDIRECT_BUFFER_VALID   (1u << 23)      /* nvd.h */
#define ALU_A                   0.7182818f      /* tests/perf/alu_test.c */
#define ALU_GROUPS              96u
#define ALU_ITERS               256u
#define LDS_WORDS               256u            /* lds_aco.asb: 1 KiB (tests/plans/perf-lds.tests) */
#define LDS_GROUPS              48u

/* labels: one 64-byte slot each in one GTT page */
enum { L_GFX = 0, L_Q1, L_GATE1, L_A, L_B, L_GATE2, L_C, L_D, L_DONE, L_COUNT };

static int g_no, g_timeout;

static void say(bool yes, const char *what, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(bool yes, const char *what, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	printf("[%s] %s: ", yes ? "ok" : "no", what);
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
	if (!yes)
		g_no++;
}

/* ---- one BO, mapped at the same CPU and GPU address (as system/libs/kernel_direct.c) ---- */
struct pbo {
	amdgpu_bo_handle bo;
	amdgpu_va_handle vh;
	uint64_t va, size;
	void *cpu;
};

static int pbo_new(struct ariel_device *d, uint64_t size, struct pbo *o, const char *what)
{
	memset(o, 0, sizeof *o);
	o->size = (size + 4095) & ~4095ull;
	struct amdgpu_bo_alloc_request req = { .alloc_size = o->size, .phys_alignment = 4096,
					       .preferred_heap = AMDGPU_GEM_DOMAIN_GTT,
					       .flags = AMDGPU_GEM_CREATE_VM_ALWAYS_VALID };
	uint32_t h;
	union drm_amdgpu_gem_mmap mm = { 0 };
	int fd = amdgpu_device_get_fd(d->dev);
	if (amdgpu_bo_alloc(d->dev, &req, &o->bo) || amdgpu_bo_export(o->bo, amdgpu_bo_handle_type_kms, &h)) {
		printf("[probe] %s: no BO of %" PRIu64 " bytes\n", what, o->size);
		return -1;
	}
	mm.in.handle = h;
	if (drmCommandWriteRead(fd, DRM_AMDGPU_GEM_MMAP, &mm, sizeof mm) ||
	    amdgpu_va_range_alloc(d->dev, amdgpu_gpu_va_range_general, o->size, 64 << 10, 0, &o->va, &o->vh, 0)) {
		printf("[probe] %s: no mmap offset or GPU address\n", what);
		return -1;
	}
	void *p = mmap((void *)(uintptr_t)o->va, o->size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED_NOREPLACE,
		       fd, (off_t)mm.out.addr_ptr);
	if (p == MAP_FAILED || (uint64_t)(uintptr_t)p != o->va) {
		printf("[probe] %s: CPU address 0x%" PRIx64 " not free (%s)\n", what, o->va, strerror(errno));
		return -1;
	}
	if (amdgpu_bo_va_op(o->bo, 0, o->size, o->va, 0, AMDGPU_VA_OP_MAP)) {
		printf("[probe] %s: GPU map at 0x%" PRIx64 " refused\n", what, o->va);
		return -1;
	}
	o->cpu = p;
	memset(p, 0, o->size);
	return 0;
}

static volatile uint32_t *label(const struct pbo *l, unsigned k)
{
	return (volatile uint32_t *)((uint8_t *)l->cpu + k * 64u);
}

static uint64_t label_va(const struct pbo *l, unsigned k)
{
	return l->va + k * 64u;
}

/* waits until *p == want; 0, or 1 on timeout */
static int wait_value(volatile uint32_t *p, uint32_t want, uint64_t timeout_ns)
{
	uint64_t end = ariel_now_ns() + timeout_ns;
	while (*p != want) {
		if (ariel_now_ns() > end)
			return 1;
		struct timespec ts = { 0, 100000 };
		nanosleep(&ts, NULL);
	}
	return 0;
}

/* ---- packets (cmdbuf.h's constants, the MEC's forms) ---- */
static bool emit_write(struct ariel_cmdbuf *cb, uint64_t va, uint32_t value)
{
	uint32_t *p = ariel_cmd_reserve(cb, 5);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_WRITE_DATA, 3);
	p[1] = WRITE_DATA_DST_SEL_MEM | WRITE_DATA_WR_CONFIRM;
	p[2] = (uint32_t)va;
	p[3] = (uint32_t)(va >> 32);
	p[4] = value;
	return true;
}

/* WAIT_REG_MEM, memory, equal, the ME (engine 0): system/libs/agc_submit_gpu.c gate() without its
 * PFP_SYNC_ME (the MEC has no PFP) */
static bool emit_wait(struct ariel_cmdbuf *cb, uint64_t va, uint32_t value)
{
	uint32_t *p = ariel_cmd_reserve(cb, 7);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_WAIT_REG_MEM, 5);
	p[1] = WAIT_REG_MEM_FUNC_EQUAL | WAIT_REG_MEM_SPACE_MEM;
	p[2] = (uint32_t)va;
	p[3] = (uint32_t)(va >> 32);
	p[4] = value;
	p[5] = 0xFFFFFFFFu;
	p[6] = 4;
	return true;
}

struct ib {
	uint64_t va;
	unsigned dw;
};

/* ---- a KFD PM4 queue ---- */
struct topo {
	uint32_t gpu_id, ctl_stack_size, cwsr_size, simd_count, simd_per_cu, num_xcc, gfx_target_version;
};

struct kq {
	const char *name;
	struct pbo ring, rptr, wptr, eop, cwsr;
	uint32_t id;
	volatile uint64_t *db;
	uint64_t wp;    /* dwords written, never wraps (64-bit write pointer) */
};

static int g_kfd = -1;
static uint8_t *g_db_page;
static uint64_t g_db_mmap_off = ~0ull;

static int kq_create(struct ariel_device *d, const struct topo *t, struct kq *q)
{
	uint32_t cu = t->simd_count / t->simd_per_cu / (t->num_xcc ? t->num_xcc : 1);
	uint64_t dbg = ((uint64_t)cu * 32u * DEBUGGER_BYTES_PER_WAVE + DEBUGGER_BYTES_ALIGN - 1) /
		       DEBUGGER_BYTES_ALIGN * DEBUGGER_BYTES_ALIGN;
	uint64_t cwsr = ((uint64_t)t->cwsr_size + dbg) * (t->num_xcc ? t->num_xcc : 1);
	if (pbo_new(d, RING_BYTES, &q->ring, "ring") || pbo_new(d, 4096, &q->rptr, "read pointer") ||
	    pbo_new(d, 4096, &q->wptr, "write pointer") || pbo_new(d, EOP_BYTES, &q->eop, "EOP buffer") ||
	    pbo_new(d, cwsr, &q->cwsr, "CWSR area"))
		return -1;
	struct kfd_ioctl_create_queue_args a = {
		.ring_base_address = q->ring.va,
		.write_pointer_address = q->wptr.va,
		.read_pointer_address = q->rptr.va,
		.ring_size = RING_BYTES,
		.gpu_id = t->gpu_id,
		.queue_type = KFD_IOC_QUEUE_TYPE_COMPUTE,
		.queue_percentage = 100,        /* KFD_MAX_QUEUE_PERCENTAGE */
		.queue_priority = 7,            /* ROCT queues.c priority_map, NORMAL */
		.eop_buffer_address = q->eop.va,
		.eop_buffer_size = EOP_BYTES,
		.ctx_save_restore_address = q->cwsr.va,
		.ctx_save_restore_size = t->cwsr_size,
		.ctl_stack_size = t->ctl_stack_size,
	};
	if (ioctl(g_kfd, AMDKFD_IOC_CREATE_QUEUE, &a)) {
		say(false, q->name, "AMDKFD_IOC_CREATE_QUEUE refused: %s (ring 0x%" PRIx64 ", CWSR mapping %" PRIu64
		    " bytes = cwsr_size %u + debug %" PRIu64 ")", strerror(errno), q->ring.va, q->cwsr.size,
		    t->cwsr_size, dbg);
		return -1;
	}
	q->id = a.queue_id;
	uint64_t off = a.doorbell_offset & ~(uint64_t)(DOORBELL_SLICE - 1);
	uint32_t in_page = (uint32_t)(a.doorbell_offset & (DOORBELL_SLICE - 1));
	if (!g_db_page) {
		void *p = mmap(NULL, DOORBELL_SLICE, PROT_READ | PROT_WRITE, MAP_SHARED, g_kfd, (off_t)off);
		if (p == MAP_FAILED) {
			say(false, q->name, "the doorbell page (mmap offset 0x%" PRIx64 ", %u bytes) refused: %s", off,
			    DOORBELL_SLICE, strerror(errno));
			return -1;
		}
		g_db_page = p;
		g_db_mmap_off = off;
	} else if (off != g_db_mmap_off) {
		say(false, q->name, "doorbell offset 0x%" PRIx64 " in another page than the first queue's", off);
		return -1;
	}
	q->db = (volatile uint64_t *)(g_db_page + in_page);
	say(true, q->name, "queue id %u; ring 0x%" PRIx64 ", read pointer 0x%" PRIx64 ", write pointer 0x%" PRIx64
	    ", EOP 0x%" PRIx64 ", CWSR 0x%" PRIx64 " (%" PRIu64 " bytes); doorbell at byte %u of the page", q->id,
	    q->ring.va, q->rptr.va, q->wptr.va, q->eop.va, q->cwsr.va, q->cwsr.size, in_page);
	return 0;
}

static void kq_put(struct kq *q, const uint32_t *p, unsigned n)
{
	uint32_t *r = q->ring.cpu;
	unsigned ndw = (unsigned)(q->ring.size / 4);
	for (unsigned i = 0; i < n; i++)
		r[(q->wp + i) % ndw] = p[i];
	q->wp += n;
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	*(volatile uint64_t *)q->wptr.cpu = q->wp;
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	*q->db = q->wp;
}

static void kq_ib(struct kq *q, struct ib ib)
{
	uint32_t pkt[4] = { PM4_PKT3(PM4_OP_INDIRECT_BUFFER, 2), (uint32_t)ib.va, (uint32_t)(ib.va >> 32),
			    INDIRECT_BUFFER_VALID | ib.dw };
	kq_put(q, pkt, 4);
}

/* the CP has read everything written: read pointer (32-bit, wraps) == write pointer */
static int kq_idle(struct kq *q, uint64_t timeout_ns)
{
	return wait_value((volatile uint32_t *)q->rptr.cpu, (uint32_t)(q->wp % (q->ring.size / 4)), timeout_ns);
}

/* ---- topology ---- */
static int read_prop(const char *dir, const char *key, uint32_t *out)
{
	char path[512], name[128];
	snprintf(path, sizeof path, "%s/properties", dir);
	FILE *f = fopen(path, "r");
	if (!f)
		return -1;
	unsigned long long v;
	int found = -1;
	while (fscanf(f, "%127s %llu", name, &v) == 2)
		if (!strcmp(name, key)) {
			*out = (uint32_t)v;
			found = 0;
			break;
		}
	fclose(f);
	return found;
}

static int find_node(int drm_fd, struct topo *t)
{
	struct stat st;
	if (fstat(drm_fd, &st))
		return -1;
	uint32_t minor_want = minor(st.st_rdev);
	const char *base = "/sys/class/kfd/kfd/topology/nodes";
	DIR *dir = opendir(base);
	if (!dir)
		return -1;
	struct dirent *e;
	int r = -1;
	while ((e = readdir(dir))) {
		if (e->d_name[0] == '.')
			continue;
		char nd[512], p[600];
		snprintf(nd, sizeof nd, "%s/%s", base, e->d_name);
		uint32_t m;
		if (read_prop(nd, "drm_render_minor", &m) || m != minor_want)
			continue;
		snprintf(p, sizeof p, "%s/gpu_id", nd);
		FILE *f = fopen(p, "r");
		if (!f || fscanf(f, "%u", &t->gpu_id) != 1) {
			if (f)
				fclose(f);
			continue;
		}
		fclose(f);
		if (read_prop(nd, "ctl_stack_size", &t->ctl_stack_size) || read_prop(nd, "cwsr_size", &t->cwsr_size) ||
		    read_prop(nd, "simd_count", &t->simd_count) || read_prop(nd, "simd_per_cu", &t->simd_per_cu) ||
		    read_prop(nd, "gfx_target_version", &t->gfx_target_version))
			continue;
		if (read_prop(nd, "num_xcc", &t->num_xcc))
			t->num_xcc = 1;
		r = 0;
		break;
	}
	closedir(dir);
	return r;
}

/* ---- compute kernels ---- */
struct kernel {
	const char *name;
	struct ariel_cs cs;
	unsigned groups, threads;
};

static void *read_file(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *b = NULL;
	if (sz > 0 && !posix_memalign(&b, 64, (size_t)sz) && fread(b, 1, (size_t)sz, f) == (size_t)sz)
		*n = (size_t)sz;
	else {
		free(b);
		b = NULL;
	}
	fclose(f);
	return b;
}

/* one IB: invalidate everything, the compute preamble, the dispatch, wait for it, write back
 * and signal 'token' on the done label */
static int build_dispatch(struct ariel_cmdbuf *cb, const struct ariel_alloc *mem, const struct ariel_gfx_device *g,
			  const struct kernel *k, const void *args, size_t arg_bytes, const struct ariel_alloc *karg,
			  uint64_t done_va, uint32_t token, unsigned pad, struct ib *out)
{
	memcpy(karg->cpu, args, arg_bytes);
	__builtin_ia32_sfence();
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	if (ariel_cs_abi_user(&k->cs.abi, args, arg_bytes, karg->va, user) < 0)
		return -1;
	ariel_cmd_begin(cb, mem);
	bool ok = ariel_cmd_acquire_mem_all(cb, ARIEL_GCR_ACQUIRE_ALL) && ariel_cmd_compute_system_preamble(cb, g) &&
		  ariel_cmd_dispatch(cb, &k->cs, user, k->groups, 1, 1) && ariel_cmd_cs_partial_flush(cb) &&
		  ariel_cmd_signal(cb, done_va, token);
	int dw = ok ? ariel_cmd_end(cb, pad) : -1;
	if (dw < 0)
		return -1;
	*out = (struct ib){ mem->va, (unsigned)dw };
	return 0;
}

int main(int argc, char **argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: kfd_probe <alu blob> <lds blob>\n");
		return 1;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	struct ariel_device d;
	struct ariel_gfx_device g;
	if (ariel_device_open(&d, NULL, true) || ariel_gfx_device_init(&g, &d)) {
		printf("[probe] no amdgpu render node\n");
		return 1;
	}
	struct ariel_heap ibh = { 0 }, data = { 0 }, code = { 0 };
	struct pbo labels;
	if (ariel_heap_create(&d, &ibh, "probe-ib", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &code, "probe-code", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &data, "probe-data", ARIEL_HEAP_GTT_READBACK, 8 << 20, true) ||
	    pbo_new(&d, 4096, &labels, "labels")) {
		printf("[probe] could not create the heaps\n");
		return 1;
	}
	struct ariel_alloc ibm[16];
	for (unsigned i = 0; i < 16; i++)
		if (!ariel_heap_alloc(&ibh, 64 << 10, 256, &ibm[i]))
			return 1;
	uint32_t salt = (uint32_t)(ariel_now_ns() & 0xffff) << 8;
	unsigned pad = d.ib_pad_dw;
	struct ariel_cmdbuf cb;
	struct ib ib;
	uint64_t seq;

	/* 1. graphics before */
	uint32_t v1 = 0x11000000u | salt;
	ariel_cmd_begin(&cb, &ibm[0]);
	emit_write(&cb, label_va(&labels, L_GFX), v1);
	ib = (struct ib){ ibm[0].va, (unsigned)ariel_cmd_end(&cb, pad) };
	if (ariel_submit_gfx(&d, ib.va, ib.dw, NULL, &seq) || ariel_wait_gfx(&d, seq, TIMEOUT_NS)) {
		printf("[probe] the graphics ring did not run the first buffer\n");
		return 4;
	}
	say(*label(&labels, L_GFX) == v1, "graphics before ACQUIRE_VM", "label 0x%08x, want 0x%08x",
	    *label(&labels, L_GFX), v1);

	/* 2. /dev/kfd and the topology node of this render node */
	g_kfd = open("/dev/kfd", O_RDWR | O_CLOEXEC);
	if (g_kfd < 0) {
		say(false, "/dev/kfd", "open: %s", strerror(errno));
		return 3;
	}
	struct kfd_ioctl_get_version_args ver = { 0 };
	if (ioctl(g_kfd, AMDKFD_IOC_GET_VERSION, &ver)) {
		say(false, "/dev/kfd", "AMDKFD_IOC_GET_VERSION: %s", strerror(errno));
		return 3;
	}
	struct topo t = { 0 };
	int drm_fd = amdgpu_device_get_fd(d.dev);
	if (find_node(drm_fd, &t)) {
		say(false, "topology", "no KFD node with the render minor of %s", d.node);
		return 3;
	}
	say(true, "/dev/kfd", "interface %u.%u (header %d.%d); node gpu_id %u, gfx_target_version %u, ctl_stack_size %u,"
	    " cwsr_size %u, simd_count %u, simd_per_cu %u, num_xcc %u", ver.major_version, ver.minor_version,
	    KFD_IOCTL_MAJOR_VERSION, KFD_IOCTL_MINOR_VERSION, t.gpu_id, t.gfx_target_version, t.ctl_stack_size,
	    t.cwsr_size, t.simd_count, t.simd_per_cu, t.num_xcc);

	/* 3. ACQUIRE_VM on Ariel's own render-node file */
	struct kfd_ioctl_acquire_vm_args av = { .drm_fd = (uint32_t)drm_fd, .gpu_id = t.gpu_id };
	if (ioctl(g_kfd, AMDKFD_IOC_ACQUIRE_VM, &av)) {
		say(false, "ACQUIRE_VM", "refused: %s", strerror(errno));
		return 3;
	}
	say(true, "ACQUIRE_VM", "the render node's VM (fd %d) is the KFD process's", drm_fd);

	/* 4. graphics after, on the same file */
	uint32_t v2 = 0x22000000u | salt;
	ariel_cmd_begin(&cb, &ibm[1]);
	emit_write(&cb, label_va(&labels, L_GFX), v2);
	ib = (struct ib){ ibm[1].va, (unsigned)ariel_cmd_end(&cb, pad) };
	int r = ariel_submit_gfx(&d, ib.va, ib.dw, NULL, &seq);
	int w = r ? -1 : ariel_wait_gfx(&d, seq, TIMEOUT_NS);
	say(!r && !w && *label(&labels, L_GFX) == v2, "graphics after ACQUIRE_VM",
	    "submit %d, wait %d, label 0x%08x, want 0x%08x", r, w, *label(&labels, L_GFX), v2);

	/* 5. two PM4 queues */
	struct kq q1 = { .name = "queue 1" }, q2 = { .name = "queue 2" };
	if (kq_create(&d, &t, &q1) || kq_create(&d, &t, &q2))
		return 3;

	/* 6. one buffer on queue 1 */
	uint32_t v3 = 0x33000000u | salt;
	ariel_cmd_begin(&cb, &ibm[2]);
	emit_write(&cb, label_va(&labels, L_Q1), v3);
	ariel_cmd_signal(&cb, label_va(&labels, L_DONE), 1);
	kq_ib(&q1, (struct ib){ ibm[2].va, (unsigned)ariel_cmd_end(&cb, pad) });
	int tw = wait_value(label(&labels, L_DONE), 1, TIMEOUT_NS);
	say(!tw && *label(&labels, L_Q1) == v3 && !kq_idle(&q1, TIMEOUT_NS), "queue 1 runs a buffer",
	    "label 0x%08x (want 0x%08x), end-of-pipe signal %s, read pointer %u of write pointer %" PRIu64,
	    *label(&labels, L_Q1), v3, tw ? "not seen" : "seen", *(volatile uint32_t *)q1.rptr.cpu, q1.wp);
	if (tw)
		g_timeout++;

	/* 7. isolation: queue 1 held at a gate, queue 2 runs */
	struct ib held, freeb;
	ariel_cmd_begin(&cb, &ibm[3]);
	emit_wait(&cb, label_va(&labels, L_GATE1), 1);
	emit_write(&cb, label_va(&labels, L_A), 0xA1A1A1A1u);
	held = (struct ib){ ibm[3].va, (unsigned)ariel_cmd_end(&cb, pad) };
	ariel_cmd_begin(&cb, &ibm[4]);
	emit_write(&cb, label_va(&labels, L_B), 0xB2B2B2B2u);
	freeb = (struct ib){ ibm[4].va, (unsigned)ariel_cmd_end(&cb, pad) };
	kq_ib(&q1, held);
	kq_ib(&q2, freeb);
	int bw = wait_value(label(&labels, L_B), 0xB2B2B2B2u, TIMEOUT_NS);
	uint32_t a_held = *label(&labels, L_A);
	*label(&labels, L_GATE1) = 1;
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	int aw = wait_value(label(&labels, L_A), 0xA1A1A1A1u, TIMEOUT_NS);
	say(!bw && a_held == 0 && !aw, "two queues are independent",
	    "queue 2's write %s while queue 1 was held (its label 0x%08x then); after the gate, queue 1's write %s",
	    bw ? "NOT seen" : "seen", a_held, aw ? "NOT seen" : "seen");
	if (bw || aw)
		g_timeout++;
	/* control: both buffers on one queue; the second is held behind the first */
	ariel_cmd_begin(&cb, &ibm[5]);
	emit_wait(&cb, label_va(&labels, L_GATE2), 1);
	emit_write(&cb, label_va(&labels, L_C), 0xC3C3C3C3u);
	held = (struct ib){ ibm[5].va, (unsigned)ariel_cmd_end(&cb, pad) };
	ariel_cmd_begin(&cb, &ibm[6]);
	emit_write(&cb, label_va(&labels, L_D), 0xD4D4D4D4u);
	freeb = (struct ib){ ibm[6].va, (unsigned)ariel_cmd_end(&cb, pad) };
	kq_ib(&q2, held);
	kq_ib(&q2, freeb);
	int dw0 = wait_value(label(&labels, L_D), 0xD4D4D4D4u, HOLD_NS);
	*label(&labels, L_GATE2) = 1;
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	int dw1 = wait_value(label(&labels, L_D), 0xD4D4D4D4u, TIMEOUT_NS);
	int cw = wait_value(label(&labels, L_C), 0xC3C3C3C3u, TIMEOUT_NS);
	say(dw0 && !dw1 && !cw, "control: one queue holds its second buffer",
	    "second write %s in %llu ms while the first was held; after the gate both %s", dw0 ? "not seen" : "SEEN",
	    (unsigned long long)(HOLD_NS / 1000000), !dw1 && !cw ? "seen" : "NOT seen");
	if (dw1 || cw)
		g_timeout++;

	/* 8. the same kernels on the graphics ring and on queue 1 */
	struct kernel ks[2] = { { .name = "ALU kernel", .groups = ALU_GROUPS }, { .name = "LDS kernel", .groups = LDS_GROUPS } };
	for (unsigned ki = 0; ki < 2; ki++) {
		struct kernel *k = &ks[ki];
		size_t bsz = 0;
		void *blob = read_file(argv[1 + ki], &bsz);
		char err[256];
		if (!blob || ariel_cs_load_blob(&k->cs, &d, &code, blob, bsz, err, sizeof err)) {
			printf("[probe] %s: blob %s refused: %s\n", k->name, argv[1 + ki], blob ? err : "unreadable");
			return 1;
		}
		free(blob);
		unsigned wg = ki ? LDS_WG : ALU_WG;
		size_t want_args = ki ? sizeof(struct lds_args) : sizeof(struct alu_args);
		if (k->cs.block[0] != wg || k->cs.block[1] != 1 || k->cs.block[2] != 1 || k->cs.abi.arg_bytes != want_args) {
			printf("[probe] %s: blob %s is not phase 4's kernel (workgroup %ux%ux%u, %u argument bytes)\n",
			       k->name, argv[1 + ki], k->cs.block[0], k->cs.block[1], k->cs.block[2], k->cs.abi.arg_bytes);
			return 1;
		}
		k->threads = k->groups * wg;
	}
	for (unsigned ki = 0; ki < 2; ki++) {
		struct kernel *k = &ks[ki];
		uint64_t bytes = (uint64_t)k->threads * 4;
		struct ariel_alloc dst[3], karg[3];
		for (int i = 0; i < 3; i++)
			if (!ariel_heap_alloc(&data, bytes, 1 << 12, &dst[i]) || !ariel_heap_alloc(&ibh, 256, 256, &karg[i]))
				return 1;
		uint32_t seed = 0x5EED0000u + ki;
		static const char *where[3] = { "graphics ring", "queue 1", "queue 1, seed + 1 (control)" };
		for (int i = 0; i < 3; i++) {
			memset(dst[i].cpu, 0x6A, bytes);
			uint32_t s = seed + (i == 2);
			struct alu_args aa = { .dst = dst[i].va, .iters = ALU_ITERS, .seed = s, .a = ALU_A };
			struct lds_args la = { .dst = dst[i].va, .seed = s };
			const void *args = ki ? (const void *)&la : (const void *)&aa;
			size_t nb = ki ? sizeof la : sizeof aa;
			uint32_t token = 0x100u + ki * 8u + (uint32_t)i;
			if (build_dispatch(&cb, &ibm[7 + ki * 3 + i], &g, k, args, nb, &karg[i], label_va(&labels, L_DONE),
					   token, pad, &ib)) {
				printf("[probe] %s: could not record the dispatch\n", k->name);
				return 1;
			}
			if (i == 0) {
				if (ariel_submit_gfx(&d, ib.va, ib.dw, NULL, &seq) || ariel_wait_gfx(&d, seq, TIMEOUT_NS)) {
					printf("[probe] %s: the graphics ring did not finish\n", k->name);
					return 4;
				}
			} else {
				kq_ib(&q1, ib);
				if (wait_value(label(&labels, L_DONE), token, TIMEOUT_NS)) {
					say(false, k->name, "%s did not finish in 3 s", where[i]);
					g_timeout++;
					goto out;
				}
			}
		}
		const uint32_t *og = dst[0].cpu, *ok = dst[1].cpu, *oc = dst[2].cpu;
		uint64_t diff = 0, ref_bad = 0, ctl_diff = 0, first = 0;
		uint32_t *ref = malloc((size_t)k->threads * 4);
		if (!ref)
			return 1;
		if (ki)
			for (unsigned gi = 0; gi < k->groups; gi++)
				lds_ref_group(gi, LDS_WORDS, seed, ref + (size_t)gi * LDS_WG);
		else
			for (unsigned i = 0; i < k->threads; i++)
				ref[i] = alu_ref_thread(i, ALU_ITERS, seed, ALU_A, ALU_SPLIT, NULL, NULL);
		for (unsigned i = 0; i < k->threads; i++) {
			if (og[i] != ok[i] && !diff++)
				first = i;
			ref_bad += og[i] != ref[i];
			ctl_diff += oc[i] != og[i];
		}
		free(ref);
		say(ref_bad == 0, k->name, "graphics ring against the CPU reference: %" PRIu64 " of %u words differ",
		    ref_bad, k->threads);
		say(diff == 0, k->name, "queue 1 against the graphics ring: %" PRIu64 " of %u words differ%s", diff,
		    k->threads, diff ? "" : " (bit for bit)");
		if (diff)
			printf("[probe] %s: first differing word %" PRIu64 ": queue 0x%08x, graphics 0x%08x\n", k->name,
			       first, ok[first], og[first]);
		say(ctl_diff > 0, "control", "%s with another seed: %" PRIu64 " of %u words differ from the graphics ring",
		    k->name, ctl_diff, k->threads);
	}

out:
	/* open every gate, so no queue is left held, then let the process exit take the queues */
	*label(&labels, L_GATE1) = 1;
	*label(&labels, L_GATE2) = 1;
	struct kfd_ioctl_destroy_queue_args dq = { .queue_id = q1.id };
	int d1 = ioctl(g_kfd, AMDKFD_IOC_DESTROY_QUEUE, &dq);
	dq.queue_id = q2.id;
	int d2 = ioctl(g_kfd, AMDKFD_IOC_DESTROY_QUEUE, &dq);
	say(!d1 && !d2, "queues destroyed", "%d %d", d1, d2);
	printf("[result] %s\n", g_timeout ? "a wait timed out" : g_no ? "a step answered no" : "every step answered yes");
	return g_timeout ? 4 : g_no ? 3 : 0;
}
