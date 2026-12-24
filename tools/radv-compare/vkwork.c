// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 5: the Phase 4 workloads through Vulkan on RADV (sdk/PROPOSAL-radv-compare.md,
 * option 1A). A measuring instrument, not part of the SDK: headless (no WSI, no swapchain; Ariel's
 * workloads draw off screen too), one queue, the same flags, scene, frame loop, CSVs, cutoff and
 * exit codes as the Ariel program it mirrors, and the same judging before anything is timed.
 *
 *   vkwork alu [--spv tools/radv-compare/alu.spv] --arith split [--groups N] [--iters N] [--reps N]
 *              [--samples N] [--no-dispatch] [--expect-us R --tolerance PCT]
 *              [--csv PATH] [--tele-csv PATH] [--cutoff C] [--no-check] [--device N]
 *
 * alu (tests/perf/alu_test.c): the calibration's kernel (tests/perf/alu.comp compiled by glslang to
 * tools/radv-compare/alu.spv; the board's RADV compiles it to tests/perf/alu_aco.asb's code,
 * 20261105-122325-tools-aco), the same 20-byte argument block as push constants, the destination
 * through its buffer device address. Per repetition one command buffer, submitted and waited:
 *   vkCmdFillBuffer(destination + 64 KiB guard, MARK); a barrier transfer -> compute;
 *   vkCmdWriteTimestamp2(TOP_OF_PIPE); dispatch; vkCmdWriteTimestamp2(BOTTOM_OF_PIPE);
 *   a barrier compute -> host.
 * RADV emits the barrier's pending flushes before the TOP timestamp (radv_query.c
 * radv_CmdWriteTimestamp2() calls radv_emit_cache_flush() first), so TOP is written after the
 * fill, as Ariel's CP_SYNC fill. The interval is TOP to BOTTOM: RADV's form, the one
 * `alu_test --ts both` reports as "RADV's form" and writes in its CSV (sdk/PROPOSAL-telemetry.md 1A).
 * Checks, as alu_test: bit-exact against tests/perf/alu_ref.h on every repetition (every thread, or
 * N sampled with the last included), the guard intact, BOTTOM >= TOP.
 *
 * --no-dispatch: control; the check MUST then fail on every repetition (exit 0 if it does).
 * --no-check: record and submit without judging (the drm-shim, where nothing executes: for
 *   RADV_DEBUG=dumpibs); results are not read and nothing is timed.
 *
 *   vkwork overdraw --mode opaque|max [--layers K] [--frames F] [--size WxH] [--in-flight K]
 *                   [--tiling linear|optimal] [--csv PATH] [--tele-csv PATH] [--clock TEXT] [--cutoff C]
 *                   [--control skip-last] [--ref-only] [--no-check] [--vs SPV] [--ps SPV] [--device N]
 *
 * overdraw (tests/perf/overdraw.c): the scene and model of tests/perf/overdraw_scene.h; tests/graphics/tri.frag and
 * tools/radv-compare/od.vert (tri.vert, positions at push-constant offset 16). Per frame: TOP, an image barrier
 * from the previous frame's color writes, vkCmdBeginRendering with loadOp CLEAR, the K layers,
 * BOTTOM; 2 in flight. Judged first: one frame copied to a host buffer, every pixel against the
 * model; then F frames timed, [gpu period] bottom to bottom as overdraw prints it. --tiling linear
 * is the matched configuration (run with RADV_DEBUG=nohiz,nonggc), optimal RADV's (DCC).
 * Exit codes as overdraw's: 0 ok (or the control seen), 1 setup, 2 hang, 3 pixels wrong,
 * 4 timestamps, 7 cutoff. --no-check: one timed frame recorded and submitted, nothing read.
 *
 *   vkwork cubes --mode inst|draws [--instances N] [--frames F] [--size WxH] [--tiling linear|optimal]
 *                [--csv PATH] [--tele-csv PATH] [--clock TEXT] [--no-cutoff] [--in-flight K]
 *                [--control skip1] [--ref-only] [--no-check] [--vs SPV] [--ps SPV] [--device N]
 *
 * cubes (tests/perf/cubes.c): the scene and checks 1-3 of tests/perf/cubes_scene.h (the small grid per
 * pixel against tests/perf/inst_ref.h in both modes, the large grid in the view volume, one draw of N
 * = N draws of one bit for bit; control skip1); tests/perf/cube_inst.vert and tests/graphics/tri_tex.frag as
 * SPIR-V, set 0 = { 0 texture, 1 sampler, 2 the matrix UBO }; a D32_SFLOAT depth target (optimal:
 * GFX10 depth is never linear; HTILE unless RADV_DEBUG=nohiz), loadOp CLEAR for both targets.
 * inst = vkCmdDrawIndexed(36, N, 0, 0, 0); draws = vkCmdDrawIndexed(36, 1, 0, 0, i) per cube
 * (Vulkan's start instance). [gpu period] and [per cube] as cubes prints them.
 * Exit codes as cubes': 0 ok (or the control seen), 1 setup, 2 hang, 3 pixels or images wrong,
 * 4 timestamps, 7 cutoff.
 *
 * Exit codes (alu_test's): 0 ok, 1 setup, 2 fence timeout or device lost, 3 results wrong,
 * 4 timestamps out of order, 5 guard corrupted, 6 outside the calibration tolerance,
 * 7 thermal cutoff.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vulkan/vulkan.h>

#include "alu_ref.h"
#include "overdraw_scene.h"
#include "cubes_scene.h"
#include "calib.h"
#include "frame_csv.h"
#include "telemetry.h"

#define MARK            0x6A6A6A6Au
#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      5000000000ull
#define MAX_REPS        1000u
#define ALU_A           0.7182818f      /* alu_test.c */
#define SEED0           0x1234u

#define VK(call)                                                                                     \
	do {                                                                                         \
		VkResult r_ = (call);                                                                \
		if (r_ != VK_SUCCESS) {                                                              \
			fprintf(stderr, "[error] %s: VkResult %d (line %d)\n", #call, r_, __LINE__);  \
			goto out;                                                                    \
		}                                                                                    \
	} while (0)

/* ---- the Vulkan side every workload shares ---- */

struct vk {
	VkInstance inst;
	VkPhysicalDevice pd;
	VkPhysicalDeviceProperties props;
	VkPhysicalDeviceMemoryProperties mp;
	VkDevice dev;
	uint32_t qf;
	VkQueue q;
	VkCommandPool pool;
	double ns_per_tick;
	uint32_t ts_valid_bits;
};

struct vkbuf {
	VkBuffer buf;
	VkDeviceMemory mem;
	VkDeviceSize size;
	void *cpu;
	VkDeviceAddress va;
	bool coherent;
};

static int vk_open(struct vk *v, int want_dev)
{
	memset(v, 0, sizeof *v);
	VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "ariel-vkwork",
				  .apiVersion = VK_API_VERSION_1_3 };
	VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
	if (vkCreateInstance(&ici, NULL, &v->inst) != VK_SUCCESS) {
		fprintf(stderr, "[error] vkCreateInstance\n");
		return -1;
	}
	uint32_t n = 0;
	vkEnumeratePhysicalDevices(v->inst, &n, NULL);
	VkPhysicalDevice pds[16];
	if (n > 16)
		n = 16;
	vkEnumeratePhysicalDevices(v->inst, &n, pds);
	int pick = -1;
	for (uint32_t i = 0; i < n; i++) {
		VkPhysicalDeviceProperties p;
		vkGetPhysicalDeviceProperties(pds[i], &p);
		if (want_dev >= 0 ? (int)i == want_dev : (p.vendorID == 0x1002 && pick < 0))
			pick = (int)i;
	}
	if (pick < 0) {
		fprintf(stderr, "[error] no AMD Vulkan device (%u devices; --device N picks one)\n", n);
		return -1;
	}
	v->pd = pds[pick];
	vkGetPhysicalDeviceProperties(v->pd, &v->props);
	vkGetPhysicalDeviceMemoryProperties(v->pd, &v->mp);
	VkPhysicalDeviceDriverProperties drv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
	VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv };
	vkGetPhysicalDeviceProperties2(v->pd, &p2);

	uint32_t nq = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(v->pd, &nq, NULL);
	VkQueueFamilyProperties qfp[16];
	if (nq > 16)
		nq = 16;
	vkGetPhysicalDeviceQueueFamilyProperties(v->pd, &nq, qfp);
	v->qf = ~0u;
	for (uint32_t i = 0; i < nq && v->qf == ~0u; i++)
		if ((qfp[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
		    (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))
			v->qf = i;
	if (v->qf == ~0u) {
		fprintf(stderr, "[error] no graphics + compute queue family\n");
		return -1;
	}
	v->ts_valid_bits = qfp[v->qf].timestampValidBits;
	v->ns_per_tick = v->props.limits.timestampPeriod;
	if (!v->ts_valid_bits || v->ns_per_tick <= 0.0) {
		fprintf(stderr, "[error] the queue has no timestamps\n");
		return -1;
	}

	/* the graphics queue: Ariel's workloads all run on the GFX ring (ariel_ring) */
	float prio = 1.0f;
	VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = v->qf,
					.queueCount = 1, .pQueuePriorities = &prio };
	VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
						 .synchronization2 = VK_TRUE };
	VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
						 .pNext = &f13, .bufferDeviceAddress = VK_TRUE, .hostQueryReset = VK_TRUE };
	VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12,
					 .features = { .shaderInt64 = VK_TRUE } };
	VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f2, .queueCreateInfoCount = 1,
				   .pQueueCreateInfos = &qci };
	if (vkCreateDevice(v->pd, &dci, NULL, &v->dev) != VK_SUCCESS) {
		fprintf(stderr, "[error] vkCreateDevice (synchronization2, bufferDeviceAddress, hostQueryReset, shaderInt64)\n");
		return -1;
	}
	vkGetDeviceQueue(v->dev, v->qf, 0, &v->q);
	VkCommandPoolCreateInfo cpi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
					.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = v->qf };
	if (vkCreateCommandPool(v->dev, &cpi, NULL, &v->pool) != VK_SUCCESS)
		return -1;
	/* [dev] names the device; on the drm-shim it holds the host CPU (tools/radv_draw_ref) */
	printf("[dev] %s, driver %s %s, Vulkan %u.%u.%u, timestamp period %.6f ns, %u valid bits\n",
	       v->props.deviceName, drv.driverName, drv.driverInfo, VK_API_VERSION_MAJOR(v->props.apiVersion),
	       VK_API_VERSION_MINOR(v->props.apiVersion), VK_API_VERSION_PATCH(v->props.apiVersion), v->ns_per_tick,
	       v->ts_valid_bits);
	return 0;
}

static void vk_close(struct vk *v)
{
	if (v->dev) {
		vkDeviceWaitIdle(v->dev);
		vkDestroyCommandPool(v->dev, v->pool, NULL);
		vkDestroyDevice(v->dev, NULL);
	}
	if (v->inst)
		vkDestroyInstance(v->inst, NULL);
}

/* A buffer in the first memory type with all of 'want' (and, if possible, all of 'prefer'). */
static int vk_buffer(struct vk *v, struct vkbuf *b, VkDeviceSize size, VkBufferUsageFlags usage,
		     VkMemoryPropertyFlags want, VkMemoryPropertyFlags prefer, const char *what)
{
	memset(b, 0, sizeof *b);
	b->size = size;
	VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size,
				   .usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT };
	if (vkCreateBuffer(v->dev, &bci, NULL, &b->buf) != VK_SUCCESS)
		return -1;
	VkMemoryRequirements mr;
	vkGetBufferMemoryRequirements(v->dev, b->buf, &mr);
	int t = -1;
	for (int pass = 0; pass < 2 && t < 0; pass++) {
		VkMemoryPropertyFlags need = pass ? want : want | prefer;
		for (uint32_t i = 0; i < v->mp.memoryTypeCount && t < 0; i++)
			if ((mr.memoryTypeBits & (1u << i)) && (v->mp.memoryTypes[i].propertyFlags & need) == need)
				t = (int)i;
	}
	if (t < 0) {
		fprintf(stderr, "[error] no memory type for %s\n", what);
		return -1;
	}
	VkMemoryPropertyFlags fl = v->mp.memoryTypes[t].propertyFlags;
	b->coherent = fl & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	VkMemoryAllocateFlagsInfo afi = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
					  .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT };
	VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &afi,
				     .allocationSize = mr.size, .memoryTypeIndex = (uint32_t)t };
	if (vkAllocateMemory(v->dev, &mai, NULL, &b->mem) != VK_SUCCESS ||
	    vkBindBufferMemory(v->dev, b->buf, b->mem, 0) != VK_SUCCESS)
		return -1;
	if ((fl & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) && vkMapMemory(v->dev, b->mem, 0, VK_WHOLE_SIZE, 0, &b->cpu))
		return -1;
	VkBufferDeviceAddressInfo dai = { .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = b->buf };
	b->va = vkGetBufferDeviceAddress(v->dev, &dai);
	printf("[mem] %s: %llu bytes, memory type %d (heap %u)%s%s%s\n", what, (unsigned long long)size, t,
	       v->mp.memoryTypes[t].heapIndex, fl & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT ? " device-local" : "",
	       fl & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT ? " host-visible" : "", b->coherent ? " coherent" : "");
	return 0;
}

static void vk_buffer_free(struct vk *v, struct vkbuf *b)
{
	if (!v->dev)
		return;
	if (b->buf)
		vkDestroyBuffer(v->dev, b->buf, NULL);
	if (b->mem)
		vkFreeMemory(v->dev, b->mem, NULL);
	memset(b, 0, sizeof *b);
}

static void vk_invalidate(struct vk *v, struct vkbuf *b)
{
	if (b->coherent)
		return;
	VkMappedMemoryRange r = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = b->mem, .size = VK_WHOLE_SIZE };
	vkInvalidateMappedMemoryRanges(v->dev, 1, &r);
}

static VkShaderModule vk_module(struct vk *v, const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return VK_NULL_HANDLE;
	}
	static uint32_t code[1 << 16];
	size_t n = fread(code, 1, sizeof code, f);
	fclose(f);
	if (n < 20 || n % 4 || code[0] != 0x07230203u) {
		fprintf(stderr, "[error] %s is not SPIR-V\n", path);
		return VK_NULL_HANDLE;
	}
	VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n, .pCode = code };
	VkShaderModule m = VK_NULL_HANDLE;
	if (vkCreateShaderModule(v->dev, &ci, NULL, &m) != VK_SUCCESS)
		fprintf(stderr, "[error] vkCreateShaderModule %s\n", path);
	return m;
}

static void barrier(VkCommandBuffer cb, VkPipelineStageFlags2 s0, VkAccessFlags2 a0, VkPipelineStageFlags2 s1,
		    VkAccessFlags2 a1)
{
	VkMemoryBarrier2 mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = s0, .srcAccessMask = a0,
				.dstStageMask = s1, .dstAccessMask = a1 };
	VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &mb };
	vkCmdPipelineBarrier2(cb, &di);
}

/* 0 ok, 2 device lost, 1 other */
static int vk_submit(struct vk *v, VkCommandBuffer cb, VkFence fence)
{
	VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb };
	VkResult r = vkQueueSubmit(v->q, 1, &si, fence);
	return r == VK_SUCCESS ? 0 : r == VK_ERROR_DEVICE_LOST ? 2 : 1;
}

/* 0 ok, 2 timeout / device lost, 1 other */
static int vk_wait(struct vk *v, VkFence fence)
{
	VkResult r = vkWaitForFences(v->dev, 1, &fence, VK_TRUE, TIMEOUT_NS);
	if (r == VK_TIMEOUT || r == VK_ERROR_DEVICE_LOST) {
		fprintf(stderr, "[error] fence did not signal (%d): likely GPU hang\n", r);
		return 2;
	}
	if (r != VK_SUCCESS)
		return 1;
	return vkResetFences(v->dev, 1, &fence) == VK_SUCCESS ? 0 : 1;
}

static uint64_t tick_ns(const struct vk *v, uint64_t ticks)
{
	return (uint64_t)((double)ticks * v->ns_per_tick + 0.5);
}

static int cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

static uint64_t pct(uint64_t *v, unsigned n, double p)
{
	qsort(v, n, sizeof *v, cmp_u64);
	return v[(unsigned)(p * (n - 1) + 0.5)];
}

/* ---- alu: tests/perf/alu_test.c through Vulkan ---- */

static int run_alu(int argc, char **argv)
{
	unsigned groups = 4096, iters = 4096, reps = 20, samples = ~0u;
	bool no_dispatch = false, no_check = false;
	const char *spv = "tools/radv-compare/alu.spv", *arith_s = NULL, *csv = NULL, *tele_csv = NULL;
	double expect_us = 0.0, tol_pct = -1.0;
	int cutoff_c = -1, want_dev = -1;
	static const struct option lo[] = {
		{ "spv", required_argument, 0, 'p' },
		{ "arith", required_argument, 0, 'a' },
		{ "groups", required_argument, 0, 'g' },
		{ "iters", required_argument, 0, 'i' },
		{ "reps", required_argument, 0, 'r' },
		{ "samples", required_argument, 0, 's' },
		{ "no-dispatch", no_argument, 0, 'n' },
		{ "no-check", no_argument, 0, 'N' },
		{ "expect-us", required_argument, 0, 'E' },
		{ "tolerance", required_argument, 0, 'T' },
		{ "csv", required_argument, 0, 'o' },
		{ "tele-csv", required_argument, 0, 'q' },
		{ "cutoff", required_argument, 0, 'X' },
		{ "device", required_argument, 0, 'D' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'p': spv = optarg; break;
		case 'a': arith_s = optarg; break;
		case 'g': groups = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'r': reps = (unsigned)strtoul(optarg, NULL, 0); break;
		case 's': samples = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'n': no_dispatch = true; break;
		case 'N': no_check = true; break;
		case 'E': expect_us = strtod(optarg, NULL); break;
		case 'T': tol_pct = strtod(optarg, NULL); break;
		case 'o': csv = optarg; break;
		case 'q': tele_csv = optarg; break;
		case 'X': cutoff_c = atoi(optarg); break;
		case 'D': want_dev = atoi(optarg); break;
		default:
			printf("usage: vkwork alu [--spv FILE] --arith fused|split [--groups N] [--iters N] [--reps N] "
			       "[--samples N] [--no-dispatch] [--no-check] [--expect-us R --tolerance PCT] [--csv PATH] "
			       "[--tele-csv PATH] [--cutoff C] [--device N]\n");
			return 1;
		}
	}
	if (!arith_s || (strcmp(arith_s, "fused") && strcmp(arith_s, "split"))) {
		fprintf(stderr, "[error] --arith fused|split is required\n");
		return 1;
	}
	if ((expect_us > 0.0) != (tol_pct >= 0.0) || expect_us < 0.0 || tol_pct > 50.0) {
		fprintf(stderr, "[error] --expect-us R (> 0) and --tolerance PCT (0..50) go together\n");
		return 1;
	}
	if (!groups || groups > (1u << 20) || !iters || !reps || reps > MAX_REPS) {
		fprintf(stderr, "[error] --groups 1..2^20, --iters > 0, --reps 1..%u\n", MAX_REPS);
		return 1;
	}
	if (no_check && (no_dispatch || expect_us > 0.0 || csv || tele_csv || cutoff_c >= 0)) {
		fprintf(stderr, "[error] --no-check records and submits only: no control, timing or CSV with it\n");
		return 1;
	}
	enum alu_arith arith = !strcmp(arith_s, "fused") ? ALU_FUSED : ALU_SPLIT;
	uint64_t threads = (uint64_t)groups * ALU_WG, bytes = threads * 4;
	if (samples == ~0u)
		samples = threads * iters <= (1u << 24) ? 0 : 1024;
	if (samples > threads)
		samples = 0;

	int rc = 1;
	const bool workload = csv || tele_csv || cutoff_c >= 0;
	if (workload && cutoff_c < 0)
		cutoff_c = TELE_CUTOFF_C;
	struct tele tl = { 0 };
	struct frame_row *rows = workload ? calloc(reps, sizeof *rows) : NULL;
	uint64_t *t_ns = calloc(reps, sizeof *t_ns);
	bool tripped = false;
	struct vk v = { 0 };
	struct vkbuf dst = { 0 };
	VkShaderModule mod = VK_NULL_HANDLE;
	VkPipelineLayout pl = VK_NULL_HANDLE;
	VkPipeline pipe = VK_NULL_HANDLE;
	VkQueryPool qp = VK_NULL_HANDLE;
	VkFence fence = VK_NULL_HANDLE;
	VkCommandBuffer cb = VK_NULL_HANDLE;
	if (!t_ns || (workload && !rows) || vk_open(&v, want_dev))
		goto out;
	printf("[cfg] alu: %u workgroups x %u threads = %" PRIu64 " threads, %u loop iterations, %u repetitions, "
	       "a = %a, expected arithmetic %s, check %s, timestamps TOP/BOTTOM (RADV's form)%s\n", groups, ALU_WG,
	       threads, iters, reps, ALU_A, arith_s, no_check ? "NONE (--no-check)" : samples ? "sampled" : "every thread",
	       no_dispatch ? "  NO DISPATCH (control)" : "");

	/* the destination: device-local and mapped if the device has it (Ariel's vram heap is both) */
	if (vk_buffer(&v, &dst, bytes + GUARD_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
		      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, "destination + guard"))
		goto out;
	if (!(mod = vk_module(&v, spv)))
		goto out;
	VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .size = sizeof(struct alu_args) };
	VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
					    .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
	VK(vkCreatePipelineLayout(v.dev, &plci, NULL, &pl));
	VkComputePipelineCreateInfo cpci = {
		.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
		.stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
			   .module = mod, .pName = "main" },
		.layout = pl,
	};
	VK(vkCreateComputePipelines(v.dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe));
	VkQueryPoolCreateInfo qpci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
				       .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 };
	VK(vkCreateQueryPool(v.dev, &qpci, NULL, &qp));
	VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	VK(vkCreateFence(v.dev, &fci, NULL, &fence));
	VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = v.pool,
					     .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
	VK(vkAllocateCommandBuffers(v.dev, &cbai, &cb));

	if (workload) {
		char tdev[512];
		if (tele_find_device(tdev, sizeof tdev) || tele_open(&tl, tdev) <= 0 || tele_start(&tl, 100, cutoff_c, 36000)) {
			fprintf(stderr, "[error] the workload form needs the telemetry for its %d C cutoff\n", cutoff_c);
			goto out;
		}
		printf("[cfg] workload form: frame CSV %s, telemetry CSV %s, cutoff %d C\n", csv ? csv : "none",
		       tele_csv ? tele_csv : "none", cutoff_c);
	}

	const volatile uint32_t *out = dst.cpu;
	unsigned bad_reps = 0, guard_bad = 0, order_bad = 0, reps_run = reps;
	uint64_t other_match = 0, other_checked = 0;
	for (unsigned k = 0; k < reps; k++) {
		if (workload && tele_tripped(&tl)) {
			printf("[tele] THERMAL CUTOFF: the edge reached %d C before repetition %u\n", cutoff_c, k);
			tripped = true;
			reps_run = k;
			break;
		}
		if (rows)
			rows[k].frame = k, rows[k].cpu_begin_ns = tele_now_ns();
		uint32_t seed = SEED0 + k;
		vkResetQueryPool(v.dev, qp, 0, 2);
		VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
						.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
		VK(vkBeginCommandBuffer(cb, &bi));
		vkCmdFillBuffer(cb, dst.buf, 0, bytes + GUARD_BYTES, MARK);
		barrier(cb, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
			VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
		vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, qp, 0);
		if (!no_dispatch) {
			struct alu_args a = { .dst = dst.va, .iters = iters, .seed = seed, .a = ALU_A };
			vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
			vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof a, &a);
			vkCmdDispatch(cb, groups, 1, 1);
		}
		vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, qp, 1);
		barrier(cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT,
			VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
			VK_ACCESS_2_HOST_READ_BIT);
		VK(vkEndCommandBuffer(cb));
		int sr = vk_submit(&v, cb, fence);
		if (rows)
			rows[k].cpu_submit_ns = tele_now_ns();
		if (sr || (sr = vk_wait(&v, fence))) {
			rc = sr;
			goto out;
		}
		if (no_check)
			continue;

		uint64_t ts[2];
		VK(vkGetQueryPoolResults(v.dev, qp, 0, 2, sizeof ts, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
		if (ts[1] < ts[0] && !order_bad++)
			fprintf(stderr, "[ERROR] repetition %u: BOTTOM %" PRIu64 " before TOP %" PRIu64 "\n", k, ts[1], ts[0]);
		t_ns[k] = ts[1] >= ts[0] ? tick_ns(&v, ts[1] - ts[0]) : 0;
		if (rows)
			rows[k].gpu_begin_ns = tick_ns(&v, ts[0]), rows[k].gpu_end_ns = tick_ns(&v, ts[1]);

		vk_invalidate(&v, &dst);
		uint64_t n = samples ? samples : threads, bad = 0, first = 0;
		uint32_t got0 = 0, want0 = 0;
		for (uint64_t s = 0; s < n; s++) {
			uint32_t i = (uint32_t)(n == threads ? s : (s == n - 1 ? threads - 1 : s * (threads / n)));
			uint32_t want = alu_ref_thread(i, iters, seed, ALU_A, arith, NULL, NULL), got = out[i];
			if (got != want && !bad++)
				first = i, got0 = got, want0 = want;
			if (k == 0) {
				other_checked++;
				other_match += got == alu_ref_thread(i, iters, seed, ALU_A, !arith, NULL, NULL);
			}
		}
		if (bad && !bad_reps++)
			fprintf(no_dispatch ? stdout : stderr, "%s repetition %u: %" PRIu64 " of %" PRIu64
				" checked threads wrong; first thread %" PRIu64 " = 0x%08x (expected 0x%08x)\n",
				no_dispatch ? "[info]" : "[ERROR]", k, bad, n, first, got0, want0);
		uint64_t gbad = 0;
		for (uint64_t w = 0; w < GUARD_BYTES / 4; w++)
			gbad += out[threads + w] != MARK;
		if (gbad && !guard_bad++)
			fprintf(stderr, "[ERROR] repetition %u: %" PRIu64 " guard dwords changed: out-of-bounds write\n", k, gbad);
	}
	if (no_check) {
		printf("[info] %u repetitions recorded and submitted, NOT judged and NOT timed (--no-check)\n", reps);
		rc = 0;
		goto out;
	}

	if (workload) {
		tele_stop(&tl);
		struct frame_summary sum;
		if (!frame_summarize(rows, reps_run, &sum)) {
			char nm[64];
			snprintf(nm, sizeof nm, "vk alu %u x %u", groups, iters);
			frame_print_summary(nm, &sum, expect_us > 0.0 ? "locked (judged by --expect-us below)" : "not judged",
					    tl.rows ? tele_max_edge_mC(&tl) : -1);
		}
		if (csv && frame_csv_write(csv, rows, reps_run))
			printf("[warn] could not write %s\n", csv);
		if (tele_csv && tl.rows && tele_write_csv(&tl, tele_csv))
			printf("[warn] could not write %s\n", tele_csv);
		if (tripped) {
			printf("[stop] %u of %u repetitions run before the cutoff\n", reps_run, reps);
			rc = TELE_EXIT_THERMAL;
			goto out;
		}
	}
	printf("[%s] timestamps: %u of %u repetitions out of order\n", order_bad ? "ERROR" : "ok", order_bad, reps);
	if (no_dispatch) {
		printf("[info] control (no dispatch): %u of %u repetitions show wrong results%s\n", bad_reps, reps,
		       bad_reps == reps ? ": the check detects a missing result" : ": WARNING, the check missed it");
		rc = bad_reps != reps ? 3 : order_bad ? 4 : 0;
		goto out;
	}
	printf("[info] repetition 0: %" PRIu64 " of %" PRIu64 " checked threads also equal the %s reference\n",
	       other_match, other_checked, arith == ALU_FUSED ? "split" : "fused");
	if (!bad_reps && !guard_bad)
		printf("[ok] results bit-exact (%s arithmetic) in all %u repetitions, guard intact\n", arith_s, reps);
	uint64_t mn = pct(t_ns, reps, 0.0), p50 = pct(t_ns, reps, 0.5), mx = t_ns[reps - 1];
	double flop = (double)threads * iters * ALU_FLOP_PER_IT;
	printf("[time] ALU kernel, RADV (TOP to BOTTOM): min %.1f us  p50 %.1f us  max %.1f us  (p50 %.1f GFLOP/s, "
	       "%u FMA per iteration and thread)\n", mn / 1e3, p50 / 1e3, mx / 1e3, p50 ? flop / p50 : 0.0, ALU_FMA_PER_IT);
	rc = guard_bad ? 5 : bad_reps ? 3 : order_bad ? 4 : 0;
	if (expect_us > 0.0) {
		struct calib_result cr = calib_judge(t_ns, reps, expect_us, tol_pct);
		printf("[%s] calibration: %u of %u repetitions outside %.2f %% of R = %.1f us (min %+.3f %%, max %+.3f %%)%s\n",
		       cr.outside ? "ERROR" : "ok", cr.outside, reps, tol_pct, expect_us, cr.min_dev_pct, cr.max_dev_pct,
		       cr.outside ? ": the clock is not in R's state" : ": the clock state is R's");
		if (cr.outside && !rc)
			rc = 6;
	} else
		printf("[time] (clock not judged: no --expect-us)\n");

out:
	tele_free(&tl);
	free(rows);
	free(t_ns);
	if (v.dev) {
		vkDeviceWaitIdle(v.dev);
		if (fence)
			vkDestroyFence(v.dev, fence, NULL);
		if (qp)
			vkDestroyQueryPool(v.dev, qp, NULL);
		if (pipe)
			vkDestroyPipeline(v.dev, pipe, NULL);
		if (pl)
			vkDestroyPipelineLayout(v.dev, pl, NULL);
		if (mod)
			vkDestroyShaderModule(v.dev, mod, NULL);
		vk_buffer_free(&v, &dst);
	}
	vk_close(&v);
	printf("[end] exit code %d\n", rc);
	return rc;
}

/* ---- overdraw: tests/perf/overdraw.c through Vulkan ---- */

#define OD_MAX_LAYERS   128u
#define OD_MAX_FRAMES   100000u
#define OD_MAX_INFLIGHT 4u

struct od {
	struct vk *v;
	VkImage img;
	VkDeviceMemory img_mem;
	VkImageView view;
	VkPipelineLayout pl;
	VkPipeline pipe;
	unsigned w, h;
};

/* The push-constant block: the pixel shader's color at 0 (tests/graphics/tri.frag), the positions at 16
 * (tools/radv-compare/od.vert); one range for both stages. */
struct od_pc {
	float color[4];
	float pos[6];
};

static VkPipeline od_pipeline(struct vk *v, VkPipelineLayout pl, VkShaderModule vs, VkShaderModule fs, enum mode m)
{
	VkPipelineShaderStageCreateInfo st[2] = {
		{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
		  .module = vs, .pName = "main" },
		{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
		  .module = fs, .pName = "main" },
	};
	VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
	VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
						      .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
	VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
						 .viewportCount = 1, .scissorCount = 1 };
	VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
						      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE,
						      .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f };
	VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
						    .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
	/* max: MAX in color and alpha (the factors are ignored by MAX in Vulkan; ONE as the SDK's object) */
	VkPipelineColorBlendAttachmentState ba = {
		.blendEnable = m == MODE_MAX,
		.srcColorBlendFactor = VK_BLEND_FACTOR_ONE, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE,
		.colorBlendOp = VK_BLEND_OP_MAX,
		.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
		.alphaBlendOp = VK_BLEND_OP_MAX,
		.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
				  VK_COLOR_COMPONENT_A_BIT,
	};
	VkPipelineColorBlendStateCreateInfo cbs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
						    .attachmentCount = 1, .pAttachments = &ba };
	const VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
						.dynamicStateCount = 2, .pDynamicStates = dyn };
	const VkFormat fmt = VK_FORMAT_R8G8B8A8_UNORM;
	VkPipelineRenderingCreateInfo ri = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
					     .colorAttachmentCount = 1, .pColorAttachmentFormats = &fmt };
	VkGraphicsPipelineCreateInfo gci = {
		.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = 2, .pStages = st,
		.pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
		.pMultisampleState = &ms, .pColorBlendState = &cbs, .pDynamicState = &ds, .layout = pl,
	};
	VkPipeline p = VK_NULL_HANDLE;
	if (vkCreateGraphicsPipelines(v->dev, VK_NULL_HANDLE, 1, &gci, NULL, &p) != VK_SUCCESS)
		fprintf(stderr, "[error] vkCreateGraphicsPipelines\n");
	return p;
}

static void image_barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 s0,
			  VkAccessFlags2 a0, VkPipelineStageFlags2 s1, VkAccessFlags2 a1)
{
	VkImageMemoryBarrier2 ib = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = s0, .srcAccessMask = a0,
		.dstStageMask = s1, .dstAccessMask = a1, .oldLayout = from, .newLayout = to,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = img,
		.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
	};
	VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1,
				.pImageMemoryBarriers = &ib };
	vkCmdPipelineBarrier2(cb, &di);
}

/* One frame: [TOP], the target's barrier (from UNDEFINED on the first frame, else from the previous
 * frame's color writes), vkCmdBeginRendering with loadOp CLEAR to the background, the K layers,
 * [BOTTOM]; with 'rb' the target is then copied to rb for the judging. qp = NULL: no timestamps. */
static bool od_record(const struct od *o, VkCommandBuffer cb, unsigned layers, unsigned k, bool first, VkQueryPool qp,
		      uint32_t q, const struct vkbuf *rb)
{
	VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
					.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	if (vkResetCommandBuffer(cb, 0) != VK_SUCCESS || vkBeginCommandBuffer(cb, &bi) != VK_SUCCESS)
		return false;
	if (qp)
		vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, qp, q);
	const VkPipelineStageFlags2 cao = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	const VkAccessFlags2 cw = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, crw = cw | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
	image_barrier(cb, o->img, first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		      VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, first ? VK_PIPELINE_STAGE_2_NONE : cao, first ? 0 : cw, cao, crw);
	VkRenderingAttachmentInfo cai = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = o->view,
		.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
		.clearValue.color.float32 = { k_bg[0] / 255.0f, k_bg[1] / 255.0f, k_bg[2] / 255.0f, k_bg[3] / 255.0f },
	};
	VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { { 0, 0 }, { o->w, o->h } },
			       .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &cai };
	vkCmdBeginRendering(cb, &ri);
	vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, o->pipe);
	VkViewport vpt = { 0.0f, 0.0f, (float)o->w, (float)o->h, 0.0f, 1.0f };
	VkRect2D sc = { { 0, 0 }, { o->w, o->h } };
	vkCmdSetViewport(cb, 0, 1, &vpt);
	vkCmdSetScissor(cb, 0, 1, &sc);
	const VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	struct od_pc pc;
	memcpy(pc.pos, k_full, sizeof pc.pos);
	for (unsigned i = 0; i < layers; i++) {
		layer_color(i, k, pc.color);
		/* the whole block once, then the color alone per layer (Ariel: set_ps_args per layer) */
		vkCmdPushConstants(cb, o->pl, both, 0, i ? sizeof pc.color : sizeof pc, &pc);
		vkCmdDraw(cb, 3, 1, 0, 0);
	}
	vkCmdEndRendering(cb);
	if (qp)
		vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, qp, q + 1);
	if (rb) {
		image_barrier(cb, o->img, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, cao, cw,
			      VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
		VkBufferImageCopy r = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
					.imageExtent = { o->w, o->h, 1 } };
		vkCmdCopyImageToBuffer(cb, o->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb->buf, 1, &r);
		barrier(cb, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
			VK_ACCESS_2_HOST_READ_BIT);
		/* back to the attachment layout the timed frames start from */
		image_barrier(cb, o->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			      VK_PIPELINE_STAGE_2_COPY_BIT, 0, cao, crw);
	}
	return vkEndCommandBuffer(cb) == VK_SUCCESS;
}

static int run_overdraw(int argc, char **argv)
{
	unsigned w = 1920, h = 1080, k = 16, frames = 300, inflight = 2;
	int cutoff_c = TELE_CUTOFF_C, want_dev = -1;
	bool refonly = false, bad = false, skip_last = false, no_check = false, linear = true;
	enum mode mode = MODE_OPAQUE;
	const char *mode_s = NULL, *csv = NULL, *tele_csv = NULL, *clock_s = "auto (not locked: not judged)";
	const char *vs_path = "tools/radv-compare/od_vs.spv", *ps_path = "tools/radv-compare/tri_fs.spv";
	static const struct option lo[] = {
		{ "mode", required_argument, 0, 'm' }, { "layers", required_argument, 0, 'k' },
		{ "frames", required_argument, 0, 'f' }, { "size", required_argument, 0, 's' },
		{ "in-flight", required_argument, 0, 'K' }, { "csv", required_argument, 0, 'o' },
		{ "tele-csv", required_argument, 0, 't' }, { "clock", required_argument, 0, 'c' },
		{ "cutoff", required_argument, 0, 'X' }, { "control", required_argument, 0, 'C' },
		{ "ref-only", no_argument, 0, 'R' }, { "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'p' },
		{ "tiling", required_argument, 0, 'T' }, { "no-check", no_argument, 0, 'N' },
		{ "device", required_argument, 0, 'D' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'm':
			mode_s = optarg;
			mode = !strcmp(optarg, "max") ? MODE_MAX : MODE_OPAQUE;
			bad |= strcmp(optarg, "max") && strcmp(optarg, "opaque");
			break;
		case 'k': k = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'f': frames = (unsigned)strtoul(optarg, NULL, 0); break;
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'K': inflight = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'o': csv = optarg; break;
		case 't': tele_csv = optarg; break;
		case 'c': clock_s = optarg; break;
		case 'X': cutoff_c = atoi(optarg); break;
		case 'C': skip_last = !strcmp(optarg, "skip-last"); bad |= !skip_last; break;
		case 'R': refonly = true; break;
		case 'v': vs_path = optarg; break;
		case 'p': ps_path = optarg; break;
		case 'T':
			linear = !strcmp(optarg, "linear");
			bad |= !linear && strcmp(optarg, "optimal");
			break;
		case 'N': no_check = true; break;
		case 'D': want_dev = atoi(optarg); break;
		default: bad = true; break;
		}
	}
	bad |= !w || !h || w > 4096 || h > 4096 || !k || k > OD_MAX_LAYERS || !frames || frames > OD_MAX_FRAMES;
	bad |= !inflight || inflight > OD_MAX_INFLIGHT || cutoff_c < 1 || !mode_s || (skip_last && k < 2);
	bad |= no_check && (skip_last || refonly || csv || tele_csv);
	if (bad) {
		printf("usage: vkwork overdraw --mode opaque|max [--layers 1..%u] [--frames 1..%u] [--size WxH] "
		       "[--in-flight 1..%u] [--tiling linear|optimal] [--csv PATH] [--tele-csv PATH] [--clock TEXT] "
		       "[--cutoff C] [--control skip-last (K > 1)] [--ref-only] [--no-check] [--vs SPV] [--ps SPV] "
		       "[--device N]\n", OD_MAX_LAYERS, OD_MAX_FRAMES, OD_MAX_INFLIGHT);
		return 1;
	}

	/* ---- the model: tests/perf/overdraw.c's, the same word ---- */
	struct ariel_blend_control bc;
	if (!blend_object(&bc)) {
		fprintf(stderr, "[error] the blend object refused MAX / ONE / ONE\n");
		return 1;
	}
	const uint32_t word = mode == MODE_MAX ? bc.cb_blend_control : 0;
	uint8_t want[4], ctl[4];
	bool exact[4], cexact[4];
	if (model(word, k, k, want, exact) || (skip_last && model(word, k - 1, k, ctl, cexact))) {
		printf("[ERROR] the model refused the blend word 0x%08x or hit a rounding tie\n[end] exit code 3\n", word);
		return 3;
	}
	unsigned tol[4], ctl_gap = 0;
	for (unsigned ch = 0; ch < 4; ch++) {
		tol[ch] = exact[ch] ? 0 : 1;
		if (skip_last) {
			const unsigned dlt = (unsigned)abs((int)want[ch] - (int)ctl[ch]);
			ctl_gap = dlt > ctl_gap + tol[ch] ? dlt - tol[ch] : ctl_gap;
		}
	}
	printf("[ref] %s, %u layers over 0x%08x (word 0x%08x): every pixel 0x%08x, tolerance R %u G %u B %u A %u LSB\n",
	       mode == MODE_MAX ? "max" : "opaque", k, pack(k_bg), word, pack(want), tol[0], tol[1], tol[2], tol[3]);
	if (skip_last) {
		printf("[%s] control skip-last: %u layers give 0x%08x, beyond the tolerance by %u LSB\n", ctl_gap ? "ok" : "ERROR",
		       k - 1, pack(ctl), ctl_gap);
		if (!ctl_gap)
			return 3;
	}
	if (refonly) {
		printf("[ok] reference only\n[end] exit code 0\n");
		return 0;
	}

	int rc = 1;
	struct vk v = { 0 };
	struct od o = { .v = &v, .w = w, .h = h };
	struct vkbuf rb = { 0 };
	struct tele tl = { 0 };
	struct frame_row *rows = calloc(frames, sizeof *rows);
	uint64_t *tsv = calloc(2 * (size_t)frames, sizeof *tsv);
	VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
	VkQueryPool qp = VK_NULL_HANDLE;
	VkFence fence[OD_MAX_INFLIGHT] = { 0 };
	VkCommandBuffer cbs[OD_MAX_INFLIGHT] = { 0 };
	if (!rows || !tsv || vk_open(&v, want_dev))
		goto out;
	const char *dbg = getenv("RADV_DEBUG");
	printf("[cfg] vk overdraw %ux%u R8G8B8A8_UNORM %s tiling, %u full-screen layers, mode %s, %u frames, %u in flight, "
	       "loadOp CLEAR; RADV_DEBUG=%s; clock %s%s\n", w, h, linear ? "LINEAR" : "OPTIMAL", k,
	       mode == MODE_MAX ? "max (blend MAX)" : "opaque (blending off)", frames, inflight, dbg ? dbg : "(unset)",
	       clock_s, skip_last ? "  CONTROL: skip-last" : no_check ? "  NOT JUDGED (--no-check)" : "");

	/* the target */
	VkImageCreateInfo ici = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
		.extent = { w, h, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = linear ? VK_IMAGE_TILING_LINEAR : VK_IMAGE_TILING_OPTIMAL,
		.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
		.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
	};
	VK(vkCreateImage(v.dev, &ici, NULL, &o.img));
	VkMemoryRequirements mr;
	vkGetImageMemoryRequirements(v.dev, o.img, &mr);
	int mt = -1;
	for (uint32_t i = 0; i < v.mp.memoryTypeCount && mt < 0; i++)
		if ((mr.memoryTypeBits & (1u << i)) && (v.mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
			mt = (int)i;
	if (mt < 0) {
		fprintf(stderr, "[error] no device-local memory for the target\n");
		goto out;
	}
	VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
				     .memoryTypeIndex = (uint32_t)mt };
	VK(vkAllocateMemory(v.dev, &mai, NULL, &o.img_mem));
	VK(vkBindImageMemory(v.dev, o.img, o.img_mem, 0));
	if (linear) {
		VkImageSubresource sr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 };
		VkSubresourceLayout sl;
		vkGetImageSubresourceLayout(v.dev, o.img, &sr, &sl);
		printf("[mem] target: %llu bytes (row pitch %llu), memory type %d\n", (unsigned long long)mr.size,
		       (unsigned long long)sl.rowPitch, mt);
	} else
		printf("[mem] target: %llu bytes (optimal: RADV's layout and metadata), memory type %d\n",
		       (unsigned long long)mr.size, mt);
	VkImageViewCreateInfo vci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = o.img,
				      .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
				      .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
	VK(vkCreateImageView(v.dev, &vci, NULL, &o.view));
	if (vk_buffer(&v, &rb, (VkDeviceSize)w * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
		      VK_MEMORY_PROPERTY_HOST_CACHED_BIT, "readback"))
		goto out;

	/* the pipeline */
	if (!(vs = vk_module(&v, vs_path)) || !(fs = vk_module(&v, ps_path)))
		goto out;
	VkPushConstantRange pcr = { .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
				    .size = sizeof(struct od_pc) };
	VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
					    .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
	VK(vkCreatePipelineLayout(v.dev, &plci, NULL, &o.pl));
	if (!(o.pipe = od_pipeline(&v, o.pl, vs, fs, mode)))
		goto out;
	VkQueryPoolCreateInfo qpci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
				       .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 * frames };
	VK(vkCreateQueryPool(v.dev, &qpci, NULL, &qp));
	vkResetQueryPool(v.dev, qp, 0, 2 * frames);
	VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = v.pool,
					     .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = inflight };
	VK(vkAllocateCommandBuffers(v.dev, &cbai, cbs));
	for (unsigned i = 0; i < inflight; i++) {
		VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		VK(vkCreateFence(v.dev, &fci, NULL, &fence[i]));
	}

	/* ---- the judged frame (not with --no-check: the dump then holds the one timed frame alone) ---- */
	if (no_check)
		goto timed;
	if (!od_record(&o, cbs[0], skip_last ? k - 1 : k, k, true, VK_NULL_HANDLE, 0, &rb)) {
		fprintf(stderr, "[error] recording failed\n");
		goto out;
	}
	{
		int sr = vk_submit(&v, cbs[0], fence[0]);
		if (sr || (sr = vk_wait(&v, fence[0]))) {
			rc = sr;
			goto out;
		}
	}
	if (!no_check) {
		vk_invalidate(&v, &rb);
		const volatile uint32_t *ci = rb.cpu;
		uint64_t wrong = 0;
		unsigned shown = 0;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				const uint32_t got = ci[(uint64_t)y * w + x];
				bool ok = true;
				for (unsigned ch = 0; ch < 4; ch++)
					ok &= (unsigned)abs((int)(got >> (8 * ch) & 0xFF) - (int)want[ch]) <= tol[ch];
				if (!ok && shown++ < 4 && !skip_last)
					printf("[px]  (%u, %u) 0x%08x, expected 0x%08x\n", x, y, got, pack(want));
				wrong += !ok;
			}
		if (skip_last) {
			rc = wrong ? 0 : 3;
			printf("%s control skip-last: %" PRIu64 " of %u px outside the tolerance%s\n", rc ? "[ERROR]" : "[ok]",
			       wrong, w * h, rc ? ": the check MISSED it" : "");
			goto out;
		}
		if (wrong) {
			printf("[ERROR] %" PRIu64 " of %u px outside the tolerance\n", wrong, w * h);
			rc = 3;
			goto out;
		}
		printf("[ok] judged frame: every one of %u px equals the model's 0x%08x within the tolerance\n", w * h,
		       pack(want));
	}

	/* ---- the timed frames ---- */
timed:;
	char tdev[512];
	if (!no_check && (tele_find_device(tdev, sizeof tdev) || tele_open(&tl, tdev) <= 0 ||
			  tele_start(&tl, 100, cutoff_c, 36000))) {
		fprintf(stderr, "[error] the workload needs the telemetry for its %d C cutoff\n", cutoff_c);
		goto out;
	}
	rc = 0;
	unsigned done = 0;
	bool used[OD_MAX_INFLIGHT] = { false };
	const uint64_t t_start = tele_now_ns();
	const unsigned nframes = no_check ? 1 : frames;    /* --no-check: one frame, as the plans' steady state */
	for (unsigned f = 0; f < nframes; f++) {
		if (!no_check && tele_tripped(&tl)) {
			const int64_t at = (int64_t)atomic_load(&tl.trip_ns) - (int64_t)t_start;
			printf("[tele] THERMAL CUTOFF: the edge reached %d C at frame %u; trip %+.1f ms from the loop's start, seen "
			       "%.1f ms after it\n", cutoff_c, f, at / 1e6, (double)(tele_now_ns() - t_start) / 1e6);
			rc = TELE_EXIT_THERMAL;
			break;
		}
		const unsigned s = f % inflight;
		if (used[s] && (rc = vk_wait(&v, fence[s]))) {
			fprintf(stderr, "[ERROR] frame %u: the slot's previous frame did not finish (GPU hang?)\n", f);
			break;
		}
		rows[f].frame = f;
		rows[f].cpu_begin_ns = tele_now_ns();
		if (!od_record(&o, cbs[s], k, k, false, qp, 2 * f, NULL) || vk_submit(&v, cbs[s], fence[s])) {
			fprintf(stderr, "[error] frame %u: recording or submit failed\n", f);
			rc = 1;
			break;
		}
		used[s] = true;
		rows[f].cpu_submit_ns = tele_now_ns();
		done = f + 1;
	}
	for (unsigned s = 0; s < inflight; s++)
		if (used[s] && vk_wait(&v, fence[s]) && rc != 1) {
			fprintf(stderr, "[ERROR] the last frames did not finish (GPU hang?)\n");
			rc = 2;
		}
	tele_stop(&tl);
	if (no_check) {
		printf("[info] %u timed frame recorded and submitted (no judged frame), NOT judged and NOT timed "
		       "(--no-check)\n", done);
		goto out;
	}
	if (done && vkGetQueryPoolResults(v.dev, qp, 0, 2 * done, 2 * (size_t)done * 8, tsv, 8,
					  VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) != VK_SUCCESS) {
		fprintf(stderr, "[ERROR] timestamps not available\n");
		rc = rc ? rc : 4;
		goto out;
	}
	unsigned ts_bad = 0, np = 0, overlap = 0, sp_idle = 0, sp_long = 0;
	for (unsigned f = 0; f < done; f++) {
		const uint64_t t0 = tsv[2 * f], t2 = tsv[2 * f + 1];
		if (!t0 || !t2 || t0 >= t2) {
			if (ts_bad++ < 4)
				printf("[ERROR] frame %u: timestamps %" PRIu64 " %" PRIu64 "\n", f, t0, t2);
			continue;
		}
		rows[f].gpu_begin_ns = tick_ns(&v, t0);
		rows[f].gpu_end_ns = tick_ns(&v, t2);
	}
	uint64_t *per = calloc(done ? done : 1, sizeof *per);
	for (unsigned f = 1; per && f < done; f++)
		if (rows[f].gpu_end_ns && rows[f - 1].gpu_end_ns && rows[f].gpu_end_ns >= rows[f - 1].gpu_end_ns) {
			per[np++] = rows[f].gpu_end_ns - rows[f - 1].gpu_end_ns;
			overlap += rows[f].gpu_begin_ns < rows[f - 1].gpu_end_ns;
		}
	const struct frame_stat ps = frame_stat_of(per, np);
	free(per);
	for (unsigned f = 1; f < done; f++) {      /* the spikes, tests/perf/cubes.c's rule */
		if (!rows[f].gpu_end_ns || !rows[f - 1].gpu_end_ns || rows[f].gpu_end_ns < rows[f - 1].gpu_end_ns)
			continue;
		const uint64_t p = rows[f].gpu_end_ns - rows[f - 1].gpu_end_ns;
		const uint64_t idle = rows[f].gpu_begin_ns > rows[f - 1].gpu_end_ns ? rows[f].gpu_begin_ns - rows[f - 1].gpu_end_ns : 0;
		if (2 * p < 3 * ps.p50)
			continue;
		if (2 * idle > p - ps.p50)
			sp_idle++;
		else
			sp_long++;
	}
	if (ts_bad && !rc)
		rc = 4;
	struct frame_summary sum;
	if (frame_summarize(rows, done, &sum)) {
		rc = rc ? rc : 1;
		goto out;
	}
	if (csv && frame_csv_write(csv, rows, done))
		printf("[warn] could not write %s\n", csv);
	if (tele_csv && tl.rows && tele_write_csv(&tl, tele_csv))
		printf("[warn] could not write %s\n", tele_csv);
	char name[64];
	snprintf(name, sizeof name, "vk overdraw %s %u", mode == MODE_MAX ? "max" : "opaque", k);
	frame_print_summary(name, &sum, clock_s, tl.rows ? tele_max_edge_mC(&tl) : -1);
	printf("[gpu period] bottom to bottom p50 %.1f p99 %.1f max %.1f us over %u frame pairs; [spikes] %u idle, %u longer; "
	       "top before the previous bottom in %u\n", ps.p50 / 1e3, ps.p99 / 1e3, ps.max / 1e3, np, sp_idle, sp_long, overlap);
	printf("%s vk overdraw: %u layers, %s, %s tiling, %u of %u frames, %u with bad timestamps\n",
	       rc ? (rc == TELE_EXIT_THERMAL ? "[stop]" : "[ERROR]") : "[ok]", k, mode == MODE_MAX ? "max" : "opaque",
	       linear ? "linear" : "optimal", done, frames, ts_bad);
out:
	tele_free(&tl);
	free(rows);
	free(tsv);
	if (v.dev) {
		vkDeviceWaitIdle(v.dev);
		for (unsigned i = 0; i < OD_MAX_INFLIGHT; i++)
			if (fence[i])
				vkDestroyFence(v.dev, fence[i], NULL);
		if (qp)
			vkDestroyQueryPool(v.dev, qp, NULL);
		if (o.pipe)
			vkDestroyPipeline(v.dev, o.pipe, NULL);
		if (o.pl)
			vkDestroyPipelineLayout(v.dev, o.pl, NULL);
		if (vs)
			vkDestroyShaderModule(v.dev, vs, NULL);
		if (fs)
			vkDestroyShaderModule(v.dev, fs, NULL);
		if (o.view)
			vkDestroyImageView(v.dev, o.view, NULL);
		if (o.img)
			vkDestroyImage(v.dev, o.img, NULL);
		if (o.img_mem)
			vkFreeMemory(v.dev, o.img_mem, NULL);
		vk_buffer_free(&v, &rb);
	}
	vk_close(&v);
	printf("[end] exit code %d\n", rc);
	return rc;
}

/* ---- cubes: tests/perf/cubes.c through Vulkan ---- */

#define CU_MAX_N        32768u
#define CU_MAX_FRAMES   100000u

enum cmode { CM_INST, CM_DRAWS };

struct cset {                           /* one set of cubes: its instance buffer, matrix UBO, descriptor set */
	unsigned n;
	struct vkbuf inst, ubo;
	VkDescriptorSet ds;
};

struct cubes {
	struct vk *v;
	unsigned w, h;
	VkImage img, zimg, tex;
	VkDeviceMemory img_mem, zmem, tex_mem;
	VkImageView view, zview, tview;
	VkSampler smp;
	struct vkbuf vbuf, ibuf;
	VkDescriptorSetLayout dsl;
	VkDescriptorPool dpool;
	VkPipelineLayout pl;
	VkPipeline pipe;
	bool started;                   /* the targets have been through one frame (their layouts are set) */
};

static int image_mem(struct vk *v, VkImage img, VkDeviceMemory *mem, VkDeviceSize *size)
{
	VkMemoryRequirements mr;
	vkGetImageMemoryRequirements(v->dev, img, &mr);
	for (uint32_t i = 0; i < v->mp.memoryTypeCount; i++)
		if ((mr.memoryTypeBits & (1u << i)) && (v->mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
			VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
						     .memoryTypeIndex = i };
			if (size)
				*size = mr.size;
			return vkAllocateMemory(v->dev, &mai, NULL, mem) == VK_SUCCESS &&
			       vkBindImageMemory(v->dev, img, *mem, 0) == VK_SUCCESS ? 0 : -1;
		}
	return -1;
}

static VkImageView image_view(struct vk *v, VkImage img, VkFormat fmt, VkImageAspectFlags aspect)
{
	VkImageViewCreateInfo vci = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
				      .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmt,
				      .subresourceRange = { aspect, 0, 1, 0, 1 } };
	VkImageView view = VK_NULL_HANDLE;
	vkCreateImageView(v->dev, &vci, NULL, &view);
	return view;
}

static VkPipeline cubes_pipeline(struct vk *v, VkPipelineLayout pl, VkShaderModule vs, VkShaderModule fs)
{
	VkPipelineShaderStageCreateInfo st[2] = {
		{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
		  .module = vs, .pName = "main" },
		{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
		  .module = fs, .pName = "main" },
	};
	/* tests/perf/cube_inst.vert: binding 0 per vertex (vec3 at 0, vec2 at 12, stride 20), binding 1 per
	 * instance (vec4 at location 2, stride 16) */
	const VkVertexInputBindingDescription vb[2] = {
		{ 0, sizeof(struct vtx), VK_VERTEX_INPUT_RATE_VERTEX },
		{ 1, 16, VK_VERTEX_INPUT_RATE_INSTANCE },
	};
	const VkVertexInputAttributeDescription va[3] = {
		{ 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
		{ 1, 0, VK_FORMAT_R32G32_SFLOAT, 12 },
		{ 2, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0 },
	};
	VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
						    .vertexBindingDescriptionCount = 2, .pVertexBindingDescriptions = vb,
						    .vertexAttributeDescriptionCount = 3, .pVertexAttributeDescriptions = va };
	VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
						      .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
	VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
						 .viewportCount = 1, .scissorCount = 1 };
	/* cubes.c: cull back, front counterclockwise; depth LESS with writes */
	VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
						      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_BACK_BIT,
						      .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f };
	VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
						    .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
	VkPipelineDepthStencilStateCreateInfo dss = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
						      .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE,
						      .depthCompareOp = VK_COMPARE_OP_LESS };
	VkPipelineColorBlendAttachmentState ba = { .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
								     VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT };
	VkPipelineColorBlendStateCreateInfo cbs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
						    .attachmentCount = 1, .pAttachments = &ba };
	const VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
						.dynamicStateCount = 2, .pDynamicStates = dyn };
	const VkFormat fmt = VK_FORMAT_R8G8B8A8_UNORM;
	VkPipelineRenderingCreateInfo ri = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
					     .colorAttachmentCount = 1, .pColorAttachmentFormats = &fmt,
					     .depthAttachmentFormat = VK_FORMAT_D32_SFLOAT };
	VkGraphicsPipelineCreateInfo gci = {
		.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = 2, .pStages = st,
		.pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
		.pMultisampleState = &ms, .pDepthStencilState = &dss, .pColorBlendState = &cbs, .pDynamicState = &ds,
		.layout = pl,
	};
	VkPipeline p = VK_NULL_HANDLE;
	if (vkCreateGraphicsPipelines(v->dev, VK_NULL_HANDLE, 1, &gci, NULL, &p) != VK_SUCCESS)
		fprintf(stderr, "[error] vkCreateGraphicsPipelines\n");
	return p;
}

/* One frame: [TOP], the two targets' barriers, vkCmdBeginRendering (color cleared to 'clear', the
 * packed RGBA8 word cubes.c fills with; depth to 1.0), the cubes, [BOTTOM]; with rb the color target
 * is copied to rb. skip < n: that cube is left out of the draws (control). */
static bool cubes_record(struct cubes *C, VkCommandBuffer cb, const struct cset *s, enum cmode m, uint32_t clear,
			 unsigned skip, VkQueryPool qp, uint32_t q, const struct vkbuf *rb)
{
	VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
					.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	if (vkResetCommandBuffer(cb, 0) != VK_SUCCESS || vkBeginCommandBuffer(cb, &bi) != VK_SUCCESS)
		return false;
	if (qp)
		vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, qp, q);
	const bool first = !C->started;
	const VkPipelineStageFlags2 cao = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	const VkPipelineStageFlags2 zst = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	const VkAccessFlags2 cw = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, crw = cw | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
	const VkAccessFlags2 zw = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			     zrw = zw | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
	VkImageMemoryBarrier2 ib[2] = {
		{ .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = first ? VK_PIPELINE_STAGE_2_NONE : cao,
		  .srcAccessMask = first ? 0 : cw, .dstStageMask = cao, .dstAccessMask = crw,
		  .oldLayout = first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		  .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		  .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = C->img,
		  .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } },
		{ .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = first ? VK_PIPELINE_STAGE_2_NONE : zst,
		  .srcAccessMask = first ? 0 : zw, .dstStageMask = zst, .dstAccessMask = zrw,
		  .oldLayout = first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
		  .newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		  .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = C->zimg,
		  .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 } },
	};
	VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 2,
				.pImageMemoryBarriers = ib };
	vkCmdPipelineBarrier2(cb, &di);
	C->started = true;
	VkRenderingAttachmentInfo cai = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = C->view,
		.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
		.clearValue.color.float32 = { (clear & 0xFF) / 255.0f, (clear >> 8 & 0xFF) / 255.0f,
					      (clear >> 16 & 0xFF) / 255.0f, (clear >> 24) / 255.0f },
	};
	VkRenderingAttachmentInfo zai = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = C->zview,
		.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp = VK_ATTACHMENT_STORE_OP_STORE, .clearValue.depthStencil = { 1.0f, 0 },
	};
	VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { { 0, 0 }, { C->w, C->h } },
			       .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &cai, .pDepthAttachment = &zai };
	vkCmdBeginRendering(cb, &ri);
	vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, C->pipe);
	vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, C->pl, 0, 1, &s->ds, 0, NULL);
	const VkBuffer vbs[2] = { C->vbuf.buf, s->inst.buf };
	const VkDeviceSize offs[2] = { 0, 0 };
	vkCmdBindVertexBuffers(cb, 0, 2, vbs, offs);
	vkCmdBindIndexBuffer(cb, C->ibuf.buf, 0, VK_INDEX_TYPE_UINT16);
	VkViewport vpt = { 0.0f, 0.0f, (float)C->w, (float)C->h, 0.0f, 1.0f };
	VkRect2D sc = { { 0, 0 }, { C->w, C->h } };
	vkCmdSetViewport(cb, 0, 1, &vpt);
	vkCmdSetScissor(cb, 0, 1, &sc);
	if (m == CM_INST)
		vkCmdDrawIndexed(cb, NI, s->n, 0, 0, 0);
	else
		for (unsigned i = 0; i < s->n; i++)     /* Vulkan's start instance: firstInstance */
			if (i != skip)
				vkCmdDrawIndexed(cb, NI, 1, 0, 0, i);
	vkCmdEndRendering(cb);
	if (qp)
		vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, qp, q + 1);
	if (rb) {
		image_barrier(cb, C->img, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, cao, cw,
			      VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
		VkBufferImageCopy r = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
					.imageExtent = { C->w, C->h, 1 } };
		vkCmdCopyImageToBuffer(cb, C->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb->buf, 1, &r);
		barrier(cb, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
			VK_ACCESS_2_HOST_READ_BIT);
		image_barrier(cb, C->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
			      VK_PIPELINE_STAGE_2_COPY_BIT, 0, cao, crw);
	}
	return vkEndCommandBuffer(cb) == VK_SUCCESS;
}

/* one judged frame, recorded, submitted, waited and read back into rb; 0, 1 or 2 */
static int cubes_once(struct cubes *C, VkCommandBuffer cb, VkFence fence, const struct cset *s, enum cmode m,
		      uint32_t clear, unsigned skip, const struct vkbuf *rb)
{
	if (!cubes_record(C, cb, s, m, clear, skip, VK_NULL_HANDLE, 0, rb)) {
		fprintf(stderr, "[error] recording failed\n");
		return 1;
	}
	int r = vk_submit(C->v, cb, fence);
	if (r || (r = vk_wait(C->v, fence)))
		return r;
	vk_invalidate(C->v, (struct vkbuf *)rb);
	return 0;
}

static int cset_init(struct cubes *C, struct cset *s, unsigned n, const float mvpf[16], const char *what)
{
	struct vk *v = C->v;
	s->n = n;
	char nm[64];
	snprintf(nm, sizeof nm, "%s instances", what);
	if (vk_buffer(v, &s->inst, (VkDeviceSize)n * sizeof(struct inst4), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
		      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, nm))
		return -1;
	fill_grid(s->inst.cpu, n);
	snprintf(nm, sizeof nm, "%s matrix", what);
	if (vk_buffer(v, &s->ubo, 256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
		      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, nm))
		return -1;
	memcpy(s->ubo.cpu, mvpf, 64);
	VkDescriptorSetAllocateInfo dai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = C->dpool,
					    .descriptorSetCount = 1, .pSetLayouts = &C->dsl };
	if (vkAllocateDescriptorSets(v->dev, &dai, &s->ds) != VK_SUCCESS)
		return -1;
	VkDescriptorImageInfo ii = { .imageView = C->tview, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
	VkDescriptorImageInfo si = { .sampler = C->smp };
	VkDescriptorBufferInfo bi = { .buffer = s->ubo.buf, .range = 64 };
	VkWriteDescriptorSet wr[3] = {
		{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s->ds, .dstBinding = 0, .descriptorCount = 1,
		  .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &ii },
		{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s->ds, .dstBinding = 1, .descriptorCount = 1,
		  .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, .pImageInfo = &si },
		{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s->ds, .dstBinding = 2, .descriptorCount = 1,
		  .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi },
	};
	vkUpdateDescriptorSets(v->dev, 3, wr, 0, NULL);
	return 0;
}

/* The checker texture of tests/graphics/cube_ref.h (TEX_W x TEX_H, k_col), uploaded through a staging
 * buffer into an optimal-tiled image left in SHADER_READ_ONLY_OPTIMAL. Nearest sampling reads each
 * texel exactly whatever the tiling. upload = false (--no-check): the image and its view only, so
 * the dump holds the one frame. */
static int cubes_texture(struct cubes *C, VkCommandBuffer cb, VkFence fence, bool upload)
{
	struct vk *v = C->v;
	VkImageCreateInfo ici = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
		.extent = { TEX_W, TEX_H, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
	};
	struct vkbuf st;
	if (vkCreateImage(v->dev, &ici, NULL, &C->tex) != VK_SUCCESS || image_mem(v, C->tex, &C->tex_mem, NULL) ||
	    !(C->tview = image_view(v, C->tex, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT)) ||
	    vk_buffer(v, &st, TEX_W * TEX_H * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
		      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0, "texture staging"))
		return -1;
	if (!upload) {
		vk_buffer_free(v, &st);
		return 0;
	}
	uint32_t *tp = st.cpu;
	for (unsigned y = 0; y < TEX_H; y++)
		for (unsigned x = 0; x < TEX_W; x++)
			tp[y * TEX_W + x] = k_col[x / 4][((x % 4) + y) & 1];
	VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
					.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	int rc = -1;
	if (vkBeginCommandBuffer(cb, &bi) == VK_SUCCESS) {
		image_barrier(cb, C->tex, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
			      VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
		VkBufferImageCopy r = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { TEX_W, TEX_H, 1 } };
		vkCmdCopyBufferToImage(cb, st.buf, C->tex, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
		image_barrier(cb, C->tex, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			      VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
			      VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
		if (vkEndCommandBuffer(cb) == VK_SUCCESS && !vk_submit(v, cb, fence) && !vk_wait(v, fence))
			rc = 0;
	}
	vk_buffer_free(v, &st);
	return rc;
}

static int run_cubes(int argc, char **argv)
{
	unsigned w = 1000, h = 600, n = 4096, frames = 300, inflight = 2;
	bool refonly = false, bad = false, skip1 = false, cutoff = true, no_check = false, linear = true;
	enum cmode mode = CM_INST;
	int want_dev = -1;
	const char *mode_s = NULL, *csv = NULL, *tele_csv = NULL, *clock_s = "auto (not locked: not judged)";
	const char *vs_path = "tools/radv-compare/cube_inst_vs.spv", *ps_path = "tools/radv-compare/tri_tex_fs.spv";
	static const struct option lo[] = {
		{ "mode", required_argument, 0, 'm' }, { "instances", required_argument, 0, 'n' },
		{ "frames", required_argument, 0, 'f' }, { "size", required_argument, 0, 's' },
		{ "csv", required_argument, 0, 'o' }, { "tele-csv", required_argument, 0, 't' },
		{ "clock", required_argument, 0, 'k' }, { "no-cutoff", no_argument, 0, 'N' },
		{ "in-flight", required_argument, 0, 'K' }, { "control", required_argument, 0, 'C' },
		{ "ref-only", no_argument, 0, 'R' }, { "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'p' },
		{ "tiling", required_argument, 0, 'T' }, { "no-check", no_argument, 0, 'X' },
		{ "device", required_argument, 0, 'D' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'm':
			mode_s = optarg;
			mode = !strcmp(optarg, "draws") ? CM_DRAWS : CM_INST;
			bad |= strcmp(optarg, "draws") && strcmp(optarg, "inst");
			break;
		case 'n': n = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'f': frames = (unsigned)strtoul(optarg, NULL, 0); break;
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'o': csv = optarg; break;
		case 't': tele_csv = optarg; break;
		case 'k': clock_s = optarg; break;
		case 'N': cutoff = false; break;
		case 'K': inflight = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'C': skip1 = !strcmp(optarg, "skip1"); bad |= !skip1; break;
		case 'R': refonly = true; break;
		case 'v': vs_path = optarg; break;
		case 'p': ps_path = optarg; break;
		case 'T':
			linear = !strcmp(optarg, "linear");
			bad |= !linear && strcmp(optarg, "optimal");
			break;
		case 'X': no_check = true; break;
		case 'D': want_dev = atoi(optarg); break;
		default: bad = true; break;
		}
	}
	bad |= !inflight || inflight > OD_MAX_INFLIGHT;
	bad |= !w || !h || w > 4096 || h > 4096 || n < 2 || n > CU_MAX_N || !frames || frames > CU_MAX_FRAMES;
	bad |= (!refonly && !mode_s) || (refonly && skip1) || (no_check && (skip1 || refonly || csv || tele_csv));
	if (bad) {
		printf("usage: vkwork cubes --mode inst|draws [--instances 2..%u] [--frames 1..%u] [--size WxH] "
		       "[--tiling linear|optimal] [--csv PATH] [--tele-csv PATH] [--clock TEXT] [--no-cutoff] [--in-flight 1..%u] "
		       "[--control skip1] [--ref-only] [--no-check] [--vs SPV] [--ps SPV] [--device N]\n", CU_MAX_N,
		       CU_MAX_FRAMES, OD_MAX_INFLIGHT);
		return 1;
	}

	/* ---- the CPU side: tests/perf/cubes.c's references (cubes_scene.h) ---- */
	struct vtx cv[NV];
	uint32_t cidx[NI];
	build_cube(cv, cidx);
	struct inst4 *grid = malloc((size_t)n * sizeof *grid);
	struct pxref *px = malloc((size_t)w * h * SMALL_POSES * sizeof *px);
	uint32_t *img = malloc((size_t)w * h * sizeof *img);
	struct frame_row *rows = calloc(frames, sizeof *rows);
	uint64_t *tsv = calloc(2 * (size_t)frames, sizeof *tsv);
	if (!grid || !px || !img || !rows || !tsv)
		return 1;
	fill_grid(grid, n);
	float big_mvpf[16], small_mvpf[SMALL_POSES][16];
	int rc = check_fit(n, w, h, cv, grid, big_mvpf);
	for (unsigned k = 0; k < SMALL_POSES && !rc && !no_check; k++)
		rc = small_ref(px + (size_t)k * w * h, k, w, h, cv, cidx, small_mvpf[k]);
	if (refonly || rc) {
		printf("%s reference only, %ux%u, large grid %u cubes, small grid %u cubes x %u poses\n[end] exit code %d\n",
		       rc ? "[ERROR]" : "[ok]", w, h, n, SMALL_N, SMALL_POSES, rc);
		return rc;
	}

	rc = 1;
	struct vk v = { 0 };
	struct cubes C = { .v = &v, .w = w, .h = h };
	struct cset small = { 0 }, big = { 0 };
	struct vkbuf rb = { 0 };
	struct tele tl = { 0 };
	VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
	VkQueryPool qp = VK_NULL_HANDLE;
	VkFence fence[OD_MAX_INFLIGHT] = { 0 };
	VkCommandBuffer cbs[OD_MAX_INFLIGHT] = { 0 };
	if (vk_open(&v, want_dev))
		goto out;
	const char *dbg = getenv("RADV_DEBUG");
	printf("[cfg] vk cubes %ux%u R8G8B8A8_UNORM %s + D32_SFLOAT; large grid %u cubes (%u triangles), mode %s, %u frames, "
	       "%u in flight, loadOp CLEAR; RADV_DEBUG=%s; clock %s%s\n", w, h, linear ? "LINEAR" : "OPTIMAL", n, n * NI / 3,
	       mode == CM_INST ? "inst (one draw)" : "draws (one draw per cube)", frames, inflight, dbg ? dbg : "(unset)",
	       clock_s, skip1 ? "  CONTROL: skip1" : no_check ? "  NOT JUDGED (--no-check)" : "");

	/* ---- the targets ---- */
	VkImageCreateInfo ici = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
		.extent = { w, h, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = linear ? VK_IMAGE_TILING_LINEAR : VK_IMAGE_TILING_OPTIMAL,
		.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
	};
	VkDeviceSize csize = 0, zsize = 0;
	VK(vkCreateImage(v.dev, &ici, NULL, &C.img));
	ici.format = VK_FORMAT_D32_SFLOAT, ici.tiling = VK_IMAGE_TILING_OPTIMAL;   /* depth is never linear (GFX10 addrlib) */
	ici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	VK(vkCreateImage(v.dev, &ici, NULL, &C.zimg));
	if (image_mem(&v, C.img, &C.img_mem, &csize) || image_mem(&v, C.zimg, &C.zmem, &zsize) ||
	    !(C.view = image_view(&v, C.img, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT)) ||
	    !(C.zview = image_view(&v, C.zimg, VK_FORMAT_D32_SFLOAT, VK_IMAGE_ASPECT_DEPTH_BIT))) {
		fprintf(stderr, "[error] the targets\n");
		goto out;
	}
	printf("[mem] color target %llu bytes, depth target %llu bytes (RADV's sizes: with HTILE unless nohiz)\n",
	       (unsigned long long)csize, (unsigned long long)zsize);
	if (vk_buffer(&v, &rb, (VkDeviceSize)w * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
		      VK_MEMORY_PROPERTY_HOST_CACHED_BIT, "readback") ||
	    vk_buffer(&v, &C.vbuf, sizeof cv, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
		      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
		      "cube vertices") ||
	    vk_buffer(&v, &C.ibuf, NI * 2, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
		      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
		      "cube indices (16-bit)"))
		goto out;
	memcpy(C.vbuf.cpu, cv, sizeof cv);
	for (unsigned i = 0; i < NI; i++)
		((uint16_t *)C.ibuf.cpu)[i] = (uint16_t)cidx[i];

	/* ---- commands, the texture, the descriptors, the pipeline ---- */
	VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = v.pool,
					     .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = inflight };
	VK(vkAllocateCommandBuffers(v.dev, &cbai, cbs));
	for (unsigned i = 0; i < inflight; i++) {
		VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		VK(vkCreateFence(v.dev, &fci, NULL, &fence[i]));
	}
	if (cubes_texture(&C, cbs[0], fence[0], !no_check)) {
		fprintf(stderr, "[error] the texture\n");
		goto out;
	}
	/* cube_ref.h's sampler: nearest everywhere, clamp to edge */
	VkSamplerCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST,
				    .minFilter = VK_FILTER_NEAREST, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
				    .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
				    .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
				    .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE };
	VK(vkCreateSampler(v.dev, &sci, NULL, &C.smp));
	const VkDescriptorSetLayoutBinding dslb[3] = {
		{ 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
		{ 1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
		{ 2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL },
	};
	VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
						  .bindingCount = 3, .pBindings = dslb };
	VK(vkCreateDescriptorSetLayout(v.dev, &dslci, NULL, &C.dsl));
	const VkDescriptorPoolSize dps[3] = { { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2 }, { VK_DESCRIPTOR_TYPE_SAMPLER, 2 },
					      { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 } };
	VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 2,
					    .poolSizeCount = 3, .pPoolSizes = dps };
	VK(vkCreateDescriptorPool(v.dev, &dpci, NULL, &C.dpool));
	VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
					    .pSetLayouts = &C.dsl };
	VK(vkCreatePipelineLayout(v.dev, &plci, NULL, &C.pl));
	if (!(vs = vk_module(&v, vs_path)) || !(fs = vk_module(&v, ps_path)) || !(C.pipe = cubes_pipeline(&v, C.pl, vs, fs)))
		goto out;
	if (cset_init(&C, &small, SMALL_N, small_mvpf[0], "small grid") || cset_init(&C, &big, n, big_mvpf, "large grid")) {
		fprintf(stderr, "[error] the cube sets\n");
		goto out;
	}
	VkQueryPoolCreateInfo qpci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
				       .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 * frames };
	VK(vkCreateQueryPool(v.dev, &qpci, NULL, &qp));
	vkResetQueryPool(v.dev, qp, 0, 2 * frames);
	const uint32_t bclear = 0x203040FFu;
	if (no_check)
		goto timed;

	/* ---- check 1: the small grid per pixel, both modes ---- */
	rc = 3;
	for (unsigned k = 0; k < SMALL_POSES && !skip1; k++)
		for (unsigned m = 0; m < 2; m++) {
			const uint32_t clear = 0x3C5A0000u ^ ((2 * k + m) * 0x9E37u);
			memcpy(small.ubo.cpu, small_mvpf[k], sizeof small_mvpf[k]);
			int r = cubes_once(&C, cbs[0], fence[0], &small, (enum cmode)m, clear, UINT32_MAX, &rb);
			if (r) {
				rc = r;
				goto out;
			}
			const volatile uint32_t *ci = rb.cpu;
			const struct pxref *pk = px + (size_t)k * w * h;
			uint64_t judged = 0, wrong = 0;
			unsigned shown = 0;
			for (unsigned y = 0; y < h; y++)
				for (unsigned x = 0; x < w; x++) {
					const struct pxref *p = &pk[(size_t)y * w + x];
					if (p->cls == PX_SKIP)
						continue;
					const uint32_t want = p->cls == PX_FACE ? p->color : clear, got = ci[(size_t)y * w + x];
					judged++;
					if (got != want && shown++ < 6)
						printf("[px]  (%u, %u) %s %u: 0x%08x, expected 0x%08x\n", x, y,
						       p->cls == PX_FACE ? "instance" : "outside", p->cls == PX_FACE ? p->tri / 12u : 0u,
						       got, want);
					wrong += got != want;
				}
			printf("[%s] small grid pose %u, %s: %" PRIu64 " judged px, %" PRIu64 " wrong\n", wrong ? "ERROR" : "ok", k,
			       m == CM_INST ? "one draw of 16" : "16 draws of one", judged, wrong);
			if (wrong)
				goto out;
		}

	/* ---- check 3: the large grid, the two modes equal ---- */
	{
		int r = cubes_once(&C, cbs[0], fence[0], &big, CM_INST, bclear, UINT32_MAX, &rb);
		if (r) {
			rc = r;
			goto out;
		}
		memcpy(img, rb.cpu, (size_t)w * h * 4);
		if ((r = cubes_once(&C, cbs[0], fence[0], &big, CM_DRAWS, bclear, skip1 ? n / 2 : UINT32_MAX, &rb))) {
			rc = r;
			goto out;
		}
		const volatile uint32_t *ci = rb.cpu;
		uint64_t differ = 0, cubes_px = 0;
		for (size_t i = 0; i < (size_t)w * h; i++) {
			differ += ci[i] != img[i];
			cubes_px += img[i] != bclear;
		}
		const uint64_t clear_px = (uint64_t)w * h - cubes_px;
		if (skip1) {
			rc = differ ? 0 : 3;
			printf("%s control skip1 (cube %u left out of the %u draws): the images differ in %" PRIu64 " px%s\n",
			       rc ? "[ERROR]" : "[ok]", n / 2, n, differ, rc ? ": the comparison MISSED it" : "");
			goto out;
		}
		printf("[%s] large grid: one draw of %u and %u draws of one give %s images (%" PRIu64 " px differ); %" PRIu64
		       " px show cubes, %" PRIu64 " the clear color\n", differ || !cubes_px || !clear_px ? "ERROR" : "ok", n, n,
		       differ ? "DIFFERENT" : "equal", differ, cubes_px, clear_px);
		if (differ || !cubes_px || !clear_px)
			goto out;
	}

	/* ---- the measurement ---- */
timed:;
	char tdev[512];
	const bool have_tele = !no_check && !tele_find_device(tdev, sizeof tdev) && tele_open(&tl, tdev) > 0;
	if (!no_check && cutoff && (!have_tele || tele_start(&tl, 100, TELE_CUTOFF_C, 36000))) {
		fprintf(stderr, "[error] the %d C cutoff needs the telemetry (or pass --no-cutoff)\n", TELE_CUTOFF_C);
		rc = 1;
		goto out;
	}
	if (!no_check && !cutoff && have_tele && tele_start(&tl, 100, 0, 36000)) {
		rc = 1;
		goto out;
	}
	rc = 0;
	unsigned done = 0;
	bool used[OD_MAX_INFLIGHT] = { false };
	const unsigned nframes = no_check ? 1 : frames;
	for (unsigned f = 0; f < nframes; f++) {
		if (!no_check && cutoff && tele_tripped(&tl)) {
			printf("[tele] THERMAL CUTOFF: the edge reached %d C at frame %u\n", TELE_CUTOFF_C, f);
			rc = TELE_EXIT_THERMAL;
			break;
		}
		const unsigned s = f % inflight;
		if (used[s] && (rc = vk_wait(&v, fence[s]))) {
			fprintf(stderr, "[ERROR] frame %u: the slot's previous frame did not finish (GPU hang?)\n", f);
			break;
		}
		rows[f].frame = f;
		rows[f].cpu_begin_ns = tele_now_ns();
		if (!cubes_record(&C, cbs[s], &big, mode, bclear, UINT32_MAX, qp, 2 * f, NULL) || vk_submit(&v, cbs[s], fence[s])) {
			fprintf(stderr, "[error] frame %u: recording or submit failed\n", f);
			rc = 1;
			break;
		}
		used[s] = true;
		rows[f].cpu_submit_ns = tele_now_ns();
		done = f + 1;
	}
	for (unsigned s = 0; s < inflight; s++)
		if (used[s] && vk_wait(&v, fence[s]) && rc != 1) {
			fprintf(stderr, "[ERROR] the last frames did not finish (GPU hang?)\n");
			rc = 2;
		}
	tele_stop(&tl);
	if (no_check) {
		printf("[info] %u timed frame recorded and submitted (no judged frame), NOT judged and NOT timed (--no-check)\n",
		       done);
		goto out;
	}
	if (done && vkGetQueryPoolResults(v.dev, qp, 0, 2 * done, 2 * (size_t)done * 8, tsv, 8,
					  VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) != VK_SUCCESS) {
		fprintf(stderr, "[ERROR] timestamps not available\n");
		rc = rc ? rc : 4;
		goto out;
	}
	unsigned ts_bad = 0;
	for (unsigned f = 0; f < done; f++) {
		const uint64_t t0 = tsv[2 * f], t1 = tsv[2 * f + 1];
		if (!t0 || !t1 || t0 >= t1) {
			if (ts_bad++ < 4)
				printf("[ERROR] frame %u: timestamps top %" PRIu64 " bottom %" PRIu64 "\n", f, t0, t1);
			continue;
		}
		rows[f].gpu_begin_ns = tick_ns(&v, t0);
		rows[f].gpu_end_ns = tick_ns(&v, t1);
	}
	if (ts_bad && !rc)
		rc = 4;
	struct frame_summary sum;
	if (frame_summarize(rows, done, &sum)) {
		rc = rc ? rc : 1;
		goto out;
	}
	if (csv && frame_csv_write(csv, rows, done))
		printf("[warn] could not write %s\n", csv);
	if (tele_csv && tl.rows && tele_write_csv(&tl, tele_csv))
		printf("[warn] could not write %s\n", tele_csv);
	char name[64];
	snprintf(name, sizeof name, "vk cubes %s %u", mode == CM_INST ? "inst" : "draws", n);
	frame_print_summary(name, &sum, clock_s, tl.rows ? tele_max_edge_mC(&tl) : -1);
	uint64_t *per = calloc(done ? done : 1, sizeof *per);
	unsigned np = 0, overlap = 0, sp_idle = 0, sp_long = 0;
	uint64_t idle_max = 0;
	for (unsigned f = 1; per && f < done; f++) {
		if (!rows[f].gpu_end_ns || !rows[f - 1].gpu_end_ns || rows[f].gpu_end_ns < rows[f - 1].gpu_end_ns)
			continue;
		per[np++] = rows[f].gpu_end_ns - rows[f - 1].gpu_end_ns;
		overlap += rows[f].gpu_begin_ns < rows[f - 1].gpu_end_ns;
	}
	const struct frame_stat ps = frame_stat_of(per, np);
	for (unsigned f = 1; f < done; f++) {      /* the spikes, cubes.c's rule */
		if (!rows[f].gpu_end_ns || !rows[f - 1].gpu_end_ns || rows[f].gpu_end_ns < rows[f - 1].gpu_end_ns)
			continue;
		const uint64_t p = rows[f].gpu_end_ns - rows[f - 1].gpu_end_ns;
		const uint64_t idle = rows[f].gpu_begin_ns > rows[f - 1].gpu_end_ns ? rows[f].gpu_begin_ns - rows[f - 1].gpu_end_ns : 0;
		idle_max = idle > idle_max ? idle : idle_max;
		if (2 * p < 3 * ps.p50)
			continue;
		if (2 * idle > p - ps.p50)
			sp_idle++;
		else
			sp_long++;
	}
	free(per);
	printf("[gpu period] bottom to bottom p50 %.1f p99 %.1f max %.1f us over %u frame pairs; top before the previous "
	       "bottom in %u (top to bottom then overstates the frame)\n", ps.p50 / 1e3, ps.p99 / 1e3, ps.max / 1e3, np, overlap);
	printf("[spikes] %u periods >= 1.5 x p50: %u with the GPU idle before the frame's top, %u a longer frame; idle "
	       "before a top at most %.1f us (%u in flight)\n", sp_idle + sp_long, sp_idle, sp_long, idle_max / 1e3, inflight);
	printf("[per cube] %u frames; gpu period p50 %.1f ns per cube, cpu p50 %.1f ns per cube; %u frames with bad "
	       "timestamps\n", done, (double)ps.p50 / n, (double)sum.cpu.p50 / n, ts_bad);
	printf("%s vk cubes: %u cubes, %s, %s tiling, %u of %u frames\n", rc ? "[ERROR]" : "[ok]", n,
	       mode == CM_INST ? "one instanced draw" : "one draw per cube", linear ? "linear" : "optimal", done, frames);
out:
	tele_free(&tl);
	if (v.dev) {
		vkDeviceWaitIdle(v.dev);
		for (unsigned i = 0; i < OD_MAX_INFLIGHT; i++)
			if (fence[i])
				vkDestroyFence(v.dev, fence[i], NULL);
		if (qp)
			vkDestroyQueryPool(v.dev, qp, NULL);
		if (C.pipe)
			vkDestroyPipeline(v.dev, C.pipe, NULL);
		if (C.pl)
			vkDestroyPipelineLayout(v.dev, C.pl, NULL);
		if (vs)
			vkDestroyShaderModule(v.dev, vs, NULL);
		if (fs)
			vkDestroyShaderModule(v.dev, fs, NULL);
		if (C.dpool)
			vkDestroyDescriptorPool(v.dev, C.dpool, NULL);
		if (C.dsl)
			vkDestroyDescriptorSetLayout(v.dev, C.dsl, NULL);
		if (C.smp)
			vkDestroySampler(v.dev, C.smp, NULL);
		VkImageView views[3] = { C.view, C.zview, C.tview };
		VkImage imgs[3] = { C.img, C.zimg, C.tex };
		VkDeviceMemory mems[3] = { C.img_mem, C.zmem, C.tex_mem };
		for (unsigned i = 0; i < 3; i++) {
			if (views[i])
				vkDestroyImageView(v.dev, views[i], NULL);
			if (imgs[i])
				vkDestroyImage(v.dev, imgs[i], NULL);
			if (mems[i])
				vkFreeMemory(v.dev, mems[i], NULL);
		}
		struct vkbuf *bufs[7] = { &rb, &C.vbuf, &C.ibuf, &small.inst, &small.ubo, &big.inst, &big.ubo };
		for (unsigned i = 0; i < 7; i++)
			vk_buffer_free(&v, bufs[i]);
	}
	vk_close(&v);
	free(rows);
	free(tsv);
	free(px);
	free(img);
	free(grid);
	printf("[end] exit code %d\n", rc);
	return rc;
}

int main(int argc, char **argv)
{
	if (argc >= 2 && !strcmp(argv[1], "cubes"))
		return run_cubes(argc - 1, argv + 1);
	if (argc >= 2 && !strcmp(argv[1], "alu"))
		return run_alu(argc - 1, argv + 1);
	if (argc >= 2 && !strcmp(argv[1], "overdraw"))
		return run_overdraw(argc - 1, argv + 1);
	fprintf(stderr, "usage: %s alu|overdraw|cubes [...]\n", argv[0]);
	return 1;
}
