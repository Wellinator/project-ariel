// SPDX-License-Identifier: MIT
/*
 * Project Ariel - RADV draw reference: records and submits ONE triangle draw with RADV, so that
 * RADV_DEBUG=dumpibs prints the command buffers RADV builds for it (preamble and main IB,
 * decoded register by register by Mesa's ac_parse_ib()).
 *
 *   radv_draw_ref vs.spv fs.spv [--device SUBSTRING] [--size WxH] [--bgra]
 *                [--depth d32|d16 [--zclear VALUE] [--depth-attach-only]] [--tex WxH]
 *
 * --bgra: the color attachment is B8G8R8A8_UNORM instead (Phase 3 step 1 part 4: the scanout
 * buffers are DRM XRGB8888, bytes B, G, R, X in memory; drm_fourcc.h).
 * --depth: adds a D32_SFLOAT / D16_UNORM depth attachment (Phase 3 step 3): OPTIMAL tiling (GFX10
 * has no linear depth), usage DEPTH_STENCIL_ATTACHMENT | SAMPLED, test LESS with writes on, no
 * stencil, loadOp LOAD (no clear in the IB) unless --zclear VALUE asks for loadOp CLEAR. Prints
 * the image's size and alignment. Run with RADV_DEBUG=nohiz for the depth target without HTILE.
 * --depth-attach-only: the depth image without SAMPLED, so RADV's HTILE is not TC-compatible
 * (sdk/PROPOSAL-htile.md, the depth-only mode).
 * --tex: the pixel shader samples a texture (Phase 3 step 4b): descriptor set 0 = binding 0 a
 * SAMPLED_IMAGE (R8G8B8A8_UNORM, LINEAR tiling, WxH, 1 level, the layout the SDK's desc.h
 * encodes), binding 1 a SAMPLER (nearest, nearest mip, clamp to edge, LOD 0..0), both visible to
 * the fragment stage, bound once before the draw. Prints the texture's size and row pitch.
 * --cube (with --tex; Phase 3 step 5): the vertex shader reads a static vertex input state (binding
 * 0, stride 20, input rate vertex; location 0 R32G32B32_SFLOAT at offset 0, location 1 R32G32_SFLOAT
 * at offset 12) and a uniform buffer (set 0 binding 2, 64 bytes, vertex stage), and the draw is
 * vkCmdDrawIndexed(36 indices, 1 instance, first index 0, vertex offset --vertex-offset N (default
 * 0), first instance 0) with an index buffer of --index u16|u32 (default u16). The buffers are
 * device-local and never written (nothing runs on the drm-shim).
 * --cull none|back|front (default none) and --front ccw|cw (default ccw): the rasterization state.
 * --blend PRESET (default off; the presets: k_blend below) and --write-mask M (default 0xF): the
 * color blend state of attachment 0, blend constants 0.25, 0.5, 0.75, 1.0 (static).
 * --timestamps (Phase 4, sdk/PROPOSAL-telemetry.md): a 2-query TIMESTAMP pool, reset on the host
 * (vkResetQueryPool, so no reset packets in the IB); vkCmdWriteTimestamp2 at TOP_OF_PIPE right
 * after vkBeginCommandBuffer (query 0) and at BOTTOM_OF_PIPE after vkCmdEndRendering (query 1).
 *
 * --instances N, --first-instance F (with --cube; Phase 4, sdk/PROPOSAL-instancing.md): the draw
 * becomes vkCmdDrawIndexed(36, N, 0, vertex offset, F) (defaults 1 and 0, the cube's).
 * --inst-attr (with --cube): a second binding at input rate INSTANCE (binding 1, stride 16;
 * location 2 R32G32B32A32_SFLOAT at offset 0), its own device-local buffer of 16 x N bytes, bound
 * at offset 0 (tests/perf/cube_inst.vert reads it).
 *
 * Usage with --cube:
 *   radv_draw_ref cube_vs.spv tri_tex_fs.spv --tex WxH --cube [--cull C] [--front F]
 *                 [--vertex-offset N] [--index u16|u32] [--depth d32|d16]
 *                 [--instances N] [--first-instance F] [--inst-attr]
 *
 * The draw matches Phase 3 step 1: legacy VS (run with RADV_DEBUG=nongg) + PS, no vertex input,
 * triangle list, 3 vertices, no culling, depth / stencil off, blending off, write mask RGBA,
 * 1 sample, one R8G8B8A8_UNORM color attachment with LINEAR tiling (the SDK draws into linear
 * VRAM, like the scanout of Phases 1/2), dynamic viewport / scissor = the whole target, push
 * constants for both stages (tests/graphics/tri.vert: 24 bytes, tri.frag: 16 bytes, one 32-byte range).
 * loadOp DONT_CARE / storeOp STORE: no clear in the IB.
 *
 * Offline, with the pinned Mesa and the AMDGPU drm-shim (submissions are accepted, nothing runs):
 *
 *   RADV_DEBUG=nongg,dumpibs LD_PRELOAD=$ARIEL_DRM_SHIM AMDGPU_GPU_ID=gfx1013 \
 *       radv_draw_ref tri_vs.spv tri_fs.spv 2> ibs.txt
 *
 * Sources: Vulkan 1.3 spec (dynamic rendering, VK_IMAGE_TILING_LINEAR color attachments need
 * VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT in linearTilingFeatures: checked at run time);
 * mesa src/amd/vulkan/winsys/amdgpu/radv_amdgpu_cs.c (dumpibs: cs_dump of the preamble and
 * main IBs at submit time, through ac_parse_ib).
 *
 * Exit codes: 0 ok, 1 setup error, 2 no matching device, 3 pipeline creation failed,
 * 4 linear R8G8B8A8_UNORM color attachments not supported.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define CHECK(x, rc_)                                                           \
	do {                                                                    \
		VkResult r_ = (x);                                              \
		if (r_ != VK_SUCCESS) {                                         \
			fprintf(stderr, "[error] %s = %d\n", #x, (int)r_);      \
			rc = (rc_);                                             \
			goto out;                                               \
		}                                                               \
	} while (0)

static void *read_file(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = n > 0 && n % 4 == 0 ? malloc((size_t)n) : NULL;
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	*size = (size_t)n;
	return p;
}

/* A device-local buffer of 'size' bytes with its memory bound (never written: nothing runs). */
static VkResult make_buffer(VkDevice dev, const VkPhysicalDeviceMemoryProperties *mp, VkDeviceSize size,
			    VkBufferUsageFlags usage, VkBuffer *buf, VkDeviceMemory *mem)
{
	VkBufferCreateInfo bci = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = usage };
	VkResult r = vkCreateBuffer(dev, &bci, NULL, buf);
	if (r != VK_SUCCESS)
		return r;
	VkMemoryRequirements mr;
	vkGetBufferMemoryRequirements(dev, *buf, &mr);
	uint32_t mti = UINT32_MAX;
	for (uint32_t i = 0; i < mp->memoryTypeCount && mti == UINT32_MAX; i++)
		if ((mr.memoryTypeBits & (1u << i)) && (mp->memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
			mti = i;
	if (mti == UINT32_MAX)
		return VK_ERROR_OUT_OF_DEVICE_MEMORY;
	VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
				     .memoryTypeIndex = mti };
	r = vkAllocateMemory(dev, &mai, NULL, mem);
	if (r != VK_SUCCESS)
		return r;
	return vkBindBufferMemory(dev, *buf, *mem, 0);
}

/* --compute-queue (sdk/PROPOSAL-compute-queue/proposal.md, 4A): a device with one queue of a compute-only
 * family (COMPUTE, no GRAPHICS: RADV_QUEUE_COMPUTE) and one empty command buffer submitted on it,
 * so the dump holds what RADV puts on a compute queue before any work: radv_queue.c
 * radv_update_preamble_cs(), RADV_QUEUE_COMPUTE = radv_emit_compute(device, cs, true), the
 * shader pointers and scratch (none here), then the initial cache flush. No shaders needed. */
static int compute_queue_ref(VkPhysicalDevice pd)
{
	int rc = 1;
	VkDevice dev = VK_NULL_HANDLE;
	VkCommandPool pool = VK_NULL_HANDLE;
	VkFence fence = VK_NULL_HANDLE;
	uint32_t nqf = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(pd, &nqf, NULL);
	VkQueueFamilyProperties qf[16];
	if (nqf > 16)
		nqf = 16;
	vkGetPhysicalDeviceQueueFamilyProperties(pd, &nqf, qf);
	uint32_t qfi = UINT32_MAX;
	for (uint32_t i = 0; i < nqf && qfi == UINT32_MAX; i++)
		if ((qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && !(qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
			qfi = i;
	if (qfi == UINT32_MAX) {
		fprintf(stderr, "[error] no compute-only queue family\n");
		return 1;
	}
	printf("[queue] compute-only family %u (flags 0x%x)\n", qfi, (unsigned)qf[qfi].queueFlags);
	float prio = 1.0f;
	VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
					.queueFamilyIndex = qfi, .queueCount = 1, .pQueuePriorities = &prio };
	VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
				   .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
	CHECK(vkCreateDevice(pd, &dci, NULL, &dev), 1);
	VkQueue queue;
	vkGetDeviceQueue(dev, qfi, 0, &queue);
	VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qfi };
	CHECK(vkCreateCommandPool(dev, &cpci, NULL, &pool), 1);
	VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
					     .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
					     .commandBufferCount = 1 };
	VkCommandBuffer cmd;
	CHECK(vkAllocateCommandBuffers(dev, &cbai, &cmd), 1);
	VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
					  .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	CHECK(vkBeginCommandBuffer(cmd, &cbbi), 1);
	CHECK(vkEndCommandBuffer(cmd), 1);
	VkFenceCreateInfo fnci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	CHECK(vkCreateFence(dev, &fnci, NULL, &fence), 1);
	VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
	fflush(stdout);
	CHECK(vkQueueSubmit(queue, 1, &si, fence), 1);
	CHECK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull), 1);
	printf("[ok] one empty command buffer submitted on the compute queue (dumpibs output on stderr)\n");
	rc = 0;
out:
	if (dev)
		vkDeviceWaitIdle(dev);
	if (fence)
		vkDestroyFence(dev, fence, NULL);
	if (pool)
		vkDestroyCommandPool(dev, pool, NULL);
	if (dev)
		vkDestroyDevice(dev, NULL);
	return rc;
}

/*
 * --compute-on-gfx SPV (sdk/PROPOSAL-compute-queue/amendment-1.md amendment 1, Concretely 2): on gfx1013 RADV
 * offers only the general queue family (radv_physical_device.c: no compute family when the kernel
 * IP has no queue, ac_gpu_info.c turns it off on this chip), so every Vulkan compute job of the
 * BC-250 runs on the graphics ring. One command buffer on that family with the jobs a title's Acb
 * writes, so the dump holds the graphics-ring form of each packet the compute walk lets through:
 * a small fill and copy (CP DMA: DMA_DATA, radv_fill_buffer / radv_copy_buffer below the compute
 * threshold), vkCmdUpdateBuffer (WRITE_DATA), a transfer -> compute barrier (EVENT_WRITE,
 * ACQUIRE_MEM), a direct and an indirect dispatch of SPV (SET_SH_REG, SET_BASE, DISPATCH_*), two
 * events set at TOP_OF_PIPE and after the compute shader and waited for (WRITE_DATA / RELEASE_MEM,
 * WAIT_REG_MEM), timestamps at TOP and BOTTOM (COPY_DATA of the clock, RELEASE_MEM). SPV is a
 * compute shader with no resources (tests/perf/cq_gfx.comp). Nothing runs on the drm-shim.
 */
static int compute_gfx_ref(VkPhysicalDevice pd, const char *spv_path)
{
	int rc = 1;
	VkDevice dev = VK_NULL_HANDLE;
	VkCommandPool pool = VK_NULL_HANDLE;
	VkFence fence = VK_NULL_HANDLE;
	VkShaderModule sm = VK_NULL_HANDLE;
	VkPipelineLayout pl = VK_NULL_HANDLE;
	VkPipeline pipe = VK_NULL_HANDLE;
	VkEvent ev[2] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
	VkQueryPool qpool = VK_NULL_HANDLE;
	VkBuffer buf[3] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
	VkDeviceMemory mem[3] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE };
	size_t spv_size = 0;
	uint32_t *spv = read_file(spv_path, &spv_size);
	if (!spv) {
		fprintf(stderr, "[error] cannot read %s\n", spv_path);
		return 1;
	}
	uint32_t nqf = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(pd, &nqf, NULL);
	VkQueueFamilyProperties qf[16];
	if (nqf > 16)
		nqf = 16;
	vkGetPhysicalDeviceQueueFamilyProperties(pd, &nqf, qf);
	uint32_t qfi = UINT32_MAX;
	for (uint32_t i = 0; i < nqf; i++)
		printf("[queue] family %u: flags 0x%x, %u queue(s)\n", i, (unsigned)qf[i].queueFlags, qf[i].queueCount);
	for (uint32_t i = 0; i < nqf && qfi == UINT32_MAX; i++)
		if ((qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
			qfi = i;
	if (qfi == UINT32_MAX) {
		fprintf(stderr, "[error] no general (graphics + compute) queue family\n");
		goto out;
	}
	float prio = 1.0f;
	VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
					.queueFamilyIndex = qfi, .queueCount = 1, .pQueuePriorities = &prio };
	VkPhysicalDeviceVulkan12Features v12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
						 .hostQueryReset = VK_TRUE };
	VkPhysicalDeviceVulkan13Features v13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
						 .pNext = &v12, .synchronization2 = VK_TRUE };
	VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &v13,
				   .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci };
	CHECK(vkCreateDevice(pd, &dci, NULL, &dev), 1);
	VkQueue queue;
	vkGetDeviceQueue(dev, qfi, 0, &queue);
	VkPhysicalDeviceMemoryProperties mp;
	vkGetPhysicalDeviceMemoryProperties(pd, &mp);
	const VkBufferUsageFlags use = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
				       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
	for (int i = 0; i < 3; i++)
		CHECK(make_buffer(dev, &mp, 256, use, &buf[i], &mem[i]), 1);
	VkShaderModuleCreateInfo smci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = spv_size,
					  .pCode = spv };
	CHECK(vkCreateShaderModule(dev, &smci, NULL, &sm), 1);
	VkPipelineLayoutCreateInfo plci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	CHECK(vkCreatePipelineLayout(dev, &plci, NULL, &pl), 1);
	VkComputePipelineCreateInfo cpci = {
		.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
		.stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			   .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main" },
		.layout = pl,
	};
	CHECK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe), 1);
	VkEventCreateInfo eci = { .sType = VK_STRUCTURE_TYPE_EVENT_CREATE_INFO };
	for (int i = 0; i < 2; i++)
		CHECK(vkCreateEvent(dev, &eci, NULL, &ev[i]), 1);
	VkQueryPoolCreateInfo qpci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
				       .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 };
	CHECK(vkCreateQueryPool(dev, &qpci, NULL, &qpool), 1);
	vkResetQueryPool(dev, qpool, 0, 2);
	VkCommandPoolCreateInfo cpoci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qfi };
	CHECK(vkCreateCommandPool(dev, &cpoci, NULL, &pool), 1);
	VkCommandBufferAllocateInfo cbai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
					     .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
					     .commandBufferCount = 1 };
	VkCommandBuffer cmd;
	CHECK(vkAllocateCommandBuffers(dev, &cbai, &cmd), 1);
	VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
					  .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	CHECK(vkBeginCommandBuffer(cmd, &cbbi), 1);
	vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, qpool, 0);
	vkCmdFillBuffer(cmd, buf[0], 0, 256, 0x11111111u);
	VkBufferCopy region = { 0, 0, 256 };
	vkCmdCopyBuffer(cmd, buf[0], buf[1], 1, &region);
	static const uint32_t dims[4] = { 1, 1, 1, 0 };
	vkCmdUpdateBuffer(cmd, buf[2], 0, sizeof dims, dims);
	VkMemoryBarrier2 mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
				.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
				.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
				.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
				.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT };
	VkDependencyInfo dep = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1,
				 .pMemoryBarriers = &mb };
	vkCmdPipelineBarrier2(cmd, &dep);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
	vkCmdDispatch(cmd, 4, 2, 1);
	/* event 0 at the top of the pipe, event 1 once the compute shader is done */
	VkMemoryBarrier2 eb[2] = {
		{ .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
		  .dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT },
		{ .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		  .srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
		  .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT },
	};
	VkDependencyInfo edep[2] = {
		{ .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &eb[0] },
		{ .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &eb[1] },
	};
	vkCmdSetEvent2(cmd, ev[0], &edep[0]);
	vkCmdSetEvent2(cmd, ev[1], &edep[1]);
	vkCmdWaitEvents2(cmd, 2, ev, edep);
	vkCmdDispatchIndirect(cmd, buf[2], 0);
	vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, qpool, 1);
	CHECK(vkEndCommandBuffer(cmd), 1);
	VkFenceCreateInfo fnci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	CHECK(vkCreateFence(dev, &fnci, NULL, &fence), 1);
	VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
	fflush(stdout);
	CHECK(vkQueueSubmit(queue, 1, &si, fence), 1);
	CHECK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull), 1);
	printf("[ok] the Acb jobs submitted on general family %u (dumpibs output on stderr)\n", qfi);
	rc = 0;
out:
	if (dev)
		vkDeviceWaitIdle(dev);
	if (fence)
		vkDestroyFence(dev, fence, NULL);
	if (pool)
		vkDestroyCommandPool(dev, pool, NULL);
	if (qpool)
		vkDestroyQueryPool(dev, qpool, NULL);
	for (int i = 0; i < 2; i++)
		if (ev[i])
			vkDestroyEvent(dev, ev[i], NULL);
	if (pipe)
		vkDestroyPipeline(dev, pipe, NULL);
	if (pl)
		vkDestroyPipelineLayout(dev, pl, NULL);
	if (sm)
		vkDestroyShaderModule(dev, sm, NULL);
	for (int i = 0; i < 3; i++) {
		if (buf[i])
			vkDestroyBuffer(dev, buf[i], NULL);
		if (mem[i])
			vkFreeMemory(dev, mem[i], NULL);
	}
	if (dev)
		vkDestroyDevice(dev, NULL);
	free(spv);
	return rc;
}

/* --blend presets (blending survey, sdk/PROPOSAL-blend.md). Each one chosen to show a different
 * field of the blend state: off; straight alpha with a separate alpha equation (text and UI);
 * premultiplied alpha; additive; MIN / MAX (factors ignored by the API); reverse subtract; the
 * constant color (blend constants used); SRC_ALPHA_SATURATE (color only in Vulkan). Vulkan enum
 * values from vulkan_core.h. */
struct blend_preset {
	const char *name;
	VkBool32 enable;
	VkBlendFactor sc, dc, sa, da;
	VkBlendOp cop, aop;
};
static const struct blend_preset k_blend[] = {
	{ "off", VK_FALSE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO,
	  VK_BLEND_OP_ADD, VK_BLEND_OP_ADD },
	{ "alpha", VK_TRUE, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_ONE,
	  VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, VK_BLEND_OP_ADD },
	{ "premul", VK_TRUE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_ONE,
	  VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, VK_BLEND_OP_ADD },
	{ "add", VK_TRUE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE,
	  VK_BLEND_OP_ADD, VK_BLEND_OP_ADD },
	{ "minmax", VK_TRUE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE,
	  VK_BLEND_OP_MAX, VK_BLEND_OP_MIN },
	{ "revsub", VK_TRUE, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_DST_ALPHA,
	  VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_REVERSE_SUBTRACT, VK_BLEND_OP_SUBTRACT },
	{ "const", VK_TRUE, VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA,
	  VK_BLEND_FACTOR_CONSTANT_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR, VK_BLEND_OP_ADD, VK_BLEND_OP_ADD },
	{ "srcsat", VK_TRUE, VK_BLEND_FACTOR_SRC_ALPHA_SATURATE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE,
	  VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, VK_BLEND_OP_ADD },
};

int main(int argc, char **argv)
{
	const char *vs_path = NULL, *fs_path = NULL, *want_dev = "RADV";
	unsigned width = 2560, height = 1080;
	bool bad = false, bgra = false, zclear = false, cube = false, index32 = false, zattach_only = false;
	VkCullModeFlags cull = VK_CULL_MODE_NONE;
	VkFrontFace front = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	int vertex_offset = 0;
	unsigned tex_w = 0, tex_h = 0;
	VkFormat zfmt = VK_FORMAT_UNDEFINED;
	float zclear_value = 1.0f;
	int blend = 0;                  /* k_blend[0] = off */
	unsigned write_mask = 0xF;
	bool timestamps = false, inst_attr = false, compute_q = false;
	const char *cq_gfx = NULL;      /* --compute-on-gfx SPV */
	unsigned instances = 1, first_instance = 0;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--bgra"))
			bgra = true;
		else if (!strcmp(argv[i], "--depth") && i + 1 < argc) {
			i++;
			if (!strcmp(argv[i], "d32"))
				zfmt = VK_FORMAT_D32_SFLOAT;
			else if (!strcmp(argv[i], "d16"))
				zfmt = VK_FORMAT_D16_UNORM;
			else
				bad = true;
		} else if (!strcmp(argv[i], "--depth-attach-only")) {
			zattach_only = true;
		} else if (!strcmp(argv[i], "--zclear") && i + 1 < argc) {
			zclear = true;
			bad |= sscanf(argv[++i], "%f", &zclear_value) != 1;
		}
		else if (!strcmp(argv[i], "--tex") && i + 1 < argc)
			bad |= sscanf(argv[++i], "%ux%u", &tex_w, &tex_h) != 2 || !tex_w || !tex_h;
		else if (!strcmp(argv[i], "--cube"))
			cube = true;
		else if (!strcmp(argv[i], "--cull") && i + 1 < argc) {
			i++;
			if (!strcmp(argv[i], "none"))
				cull = VK_CULL_MODE_NONE;
			else if (!strcmp(argv[i], "back"))
				cull = VK_CULL_MODE_BACK_BIT;
			else if (!strcmp(argv[i], "front"))
				cull = VK_CULL_MODE_FRONT_BIT;
			else
				bad = true;
		} else if (!strcmp(argv[i], "--front") && i + 1 < argc) {
			i++;
			if (!strcmp(argv[i], "ccw"))
				front = VK_FRONT_FACE_COUNTER_CLOCKWISE;
			else if (!strcmp(argv[i], "cw"))
				front = VK_FRONT_FACE_CLOCKWISE;
			else
				bad = true;
		} else if (!strcmp(argv[i], "--vertex-offset") && i + 1 < argc)
			bad |= sscanf(argv[++i], "%d", &vertex_offset) != 1;
		else if (!strcmp(argv[i], "--index") && i + 1 < argc) {
			i++;
			if (!strcmp(argv[i], "u16"))
				index32 = false;
			else if (!strcmp(argv[i], "u32"))
				index32 = true;
			else
				bad = true;
		}
		else if (!strcmp(argv[i], "--blend") && i + 1 < argc) {
			i++;
			blend = -1;
			for (int b = 0; b < (int)(sizeof k_blend / sizeof k_blend[0]); b++)
				if (!strcmp(argv[i], k_blend[b].name))
					blend = b;
			bad |= blend < 0;
		} else if (!strcmp(argv[i], "--write-mask") && i + 1 < argc)
			write_mask = (unsigned)strtoul(argv[++i], NULL, 0), bad |= write_mask > 0xF;
		else if (!strcmp(argv[i], "--timestamps"))
			timestamps = true;
		else if (!strcmp(argv[i], "--compute-queue"))
			compute_q = true;
		else if (!strcmp(argv[i], "--compute-on-gfx") && i + 1 < argc)
			cq_gfx = argv[++i], compute_q = true;
		else if (!strcmp(argv[i], "--instances") && i + 1 < argc)
			bad |= sscanf(argv[++i], "%u", &instances) != 1 || !instances;
		else if (!strcmp(argv[i], "--first-instance") && i + 1 < argc)
			bad |= sscanf(argv[++i], "%u", &first_instance) != 1;
		else if (!strcmp(argv[i], "--inst-attr"))
			inst_attr = true;
		else if (!strcmp(argv[i], "--device") && i + 1 < argc)
			want_dev = argv[++i];
		else if (!strcmp(argv[i], "--size") && i + 1 < argc)
			bad |= sscanf(argv[++i], "%ux%u", &width, &height) != 2 || !width || !height;
		else if (!vs_path && argv[i][0] != '-')
			vs_path = argv[i];
		else if (!fs_path && argv[i][0] != '-')
			fs_path = argv[i];
		else
			bad = true;
	}
	if ((!compute_q && (!vs_path || !fs_path)) || bad || (zclear && !zfmt) || (zattach_only && !zfmt) || (cube && !tex_w) ||
	    (!cube && (inst_attr || instances != 1 || first_instance))) {
		printf("usage: %s vs.spv fs.spv [--device SUBSTRING] [--size WxH] [--bgra]"
		       " [--depth d32|d16 [--zclear VALUE] [--depth-attach-only]] [--tex WxH [--cube [--vertex-offset N]"
		       " [--index u16|u32] [--instances N] [--first-instance F] [--inst-attr]]] [--cull none|back|front] [--front ccw|cw]"
		       " [--blend off|alpha|premul|add|minmax|revsub|const|srcsat] [--write-mask 0..15] [--timestamps]\n"
		       "       %s --compute-queue | --compute-on-gfx SPV [--device SUBSTRING]\n", argv[0], argv[0]);
		return 1;
	}
	size_t vs_size = 0, fs_size = 0;
	uint32_t *vs_spv = compute_q ? NULL : read_file(vs_path, &vs_size);
	uint32_t *fs_spv = compute_q ? NULL : read_file(fs_path, &fs_size);
	if (!compute_q && (!vs_spv || !fs_spv)) {
		fprintf(stderr, "[error] cannot read %s (or size not a multiple of 4)\n", vs_spv ? fs_path : vs_path);
		return 1;
	}

	int rc = 1;
	VkInstance inst = VK_NULL_HANDLE;
	VkDevice dev = VK_NULL_HANDLE;
	VkShaderModule vs_mod = VK_NULL_HANDLE, fs_mod = VK_NULL_HANDLE;
	VkPipelineLayout layout = VK_NULL_HANDLE;
	VkPipeline pipe = VK_NULL_HANDLE;
	VkImage img = VK_NULL_HANDLE;
	VkImageView view = VK_NULL_HANDLE, zview = VK_NULL_HANDLE;
	VkImage zimg = VK_NULL_HANDLE;
	VkDeviceMemory mem = VK_NULL_HANDLE, zmem = VK_NULL_HANDLE;
	VkImage timg = VK_NULL_HANDLE;
	VkImageView tview = VK_NULL_HANDLE;
	VkDeviceMemory tmem = VK_NULL_HANDLE;
	VkSampler smp = VK_NULL_HANDLE;
	VkBuffer vbuf = VK_NULL_HANDLE, ibuf = VK_NULL_HANDLE, ubuf = VK_NULL_HANDLE, nbuf = VK_NULL_HANDLE;
	VkDeviceMemory vmem = VK_NULL_HANDLE, imem = VK_NULL_HANDLE, umem = VK_NULL_HANDLE, nmem = VK_NULL_HANDLE;
	VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
	VkDescriptorPool dpool = VK_NULL_HANDLE;
	VkDescriptorSet dset = VK_NULL_HANDLE;
	VkCommandPool pool = VK_NULL_HANDLE;
	VkFence fence = VK_NULL_HANDLE;
	VkQueryPool qpool = VK_NULL_HANDLE;
	VkPhysicalDevice *pds = NULL;
	const VkFormat fmt = bgra ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R8G8B8A8_UNORM;
	const char *fmt_name = bgra ? "B8G8R8A8_UNORM" : "R8G8B8A8_UNORM";

	VkApplicationInfo app = {
		.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
		.pApplicationName = "ariel-radv-draw-ref",
		.apiVersion = VK_API_VERSION_1_3,
	};
	VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
	CHECK(vkCreateInstance(&ici, NULL, &inst), 1);

	uint32_t npd = 0;
	CHECK(vkEnumeratePhysicalDevices(inst, &npd, NULL), 1);
	pds = calloc(npd ? npd : 1, sizeof *pds);
	CHECK(vkEnumeratePhysicalDevices(inst, &npd, pds), 1);
	VkPhysicalDevice pd = VK_NULL_HANDLE;
	for (uint32_t i = 0; i < npd; i++) {
		VkPhysicalDeviceProperties p;
		vkGetPhysicalDeviceProperties(pds[i], &p);
		bool match = strstr(p.deviceName, want_dev) != NULL;
		printf("[dev] %u: %s%s\n", i, p.deviceName, match && !pd ? "  <- selected" : "");
		if (match && !pd)
			pd = pds[i];
	}
	if (!pd) {
		fprintf(stderr, "[error] no device whose name contains \"%s\"\n", want_dev);
		rc = 2;
		goto out;
	}
	if (compute_q) {
		rc = cq_gfx ? compute_gfx_ref(pd, cq_gfx) : compute_queue_ref(pd);
		goto out;
	}
	VkFormatProperties fp;
	vkGetPhysicalDeviceFormatProperties(pd, fmt, &fp);
	if (!(fp.linearTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) {
		fprintf(stderr, "[error] %s: no linear color attachment support\n", fmt_name);
		rc = 4;
		goto out;
	}
	const char *zfmt_name = zfmt == VK_FORMAT_D32_SFLOAT ? "D32_SFLOAT" : "D16_UNORM";
	if (zfmt) {
		vkGetPhysicalDeviceFormatProperties(pd, zfmt, &fp);
		if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
			fprintf(stderr, "[error] %s: no optimal depth attachment support\n", zfmt_name);
			rc = 4;
			goto out;
		}
	}

	uint32_t nqf = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(pd, &nqf, NULL);
	VkQueueFamilyProperties qf[16];
	if (nqf > 16)
		nqf = 16;
	vkGetPhysicalDeviceQueueFamilyProperties(pd, &nqf, qf);
	uint32_t qfi = UINT32_MAX;
	for (uint32_t i = 0; i < nqf && qfi == UINT32_MAX; i++)
		if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
			qfi = i;
	if (qfi == UINT32_MAX) {
		fprintf(stderr, "[error] no graphics queue family\n");
		goto out;
	}
	float prio = 1.0f;
	VkDeviceQueueCreateInfo qci = {
		.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
		.queueFamilyIndex = qfi, .queueCount = 1, .pQueuePriorities = &prio,
	};
	VkPhysicalDeviceVulkan13Features v13 = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
		.dynamicRendering = VK_TRUE, .synchronization2 = VK_TRUE,
	};
	/* --timestamps: host query reset, so the IB has no reset packets */
	VkPhysicalDeviceVulkan12Features v12 = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &v13,
		.hostQueryReset = VK_TRUE,
	};
	VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &v12 };
	VkDeviceCreateInfo dci = {
		.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f2,
		.queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
	};
	CHECK(vkCreateDevice(pd, &dci, NULL, &dev), 1);
	VkQueue queue;
	vkGetDeviceQueue(dev, qfi, 0, &queue);

	/* ---- pipeline: the same state as aco_probe's graphics mode ---- */
	VkShaderModuleCreateInfo vci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
					 .codeSize = vs_size, .pCode = vs_spv };
	VkShaderModuleCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
					 .codeSize = fs_size, .pCode = fs_spv };
	CHECK(vkCreateShaderModule(dev, &vci, NULL, &vs_mod), 3);
	CHECK(vkCreateShaderModule(dev, &fci, NULL, &fs_mod), 3);
	VkPushConstantRange pcr = {
		.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, .offset = 0, .size = 32,
	};
	/* --tex: set 0 = { 0: sampled image, 1: sampler } for the fragment stage; --cube adds
	 * { 2: uniform buffer } for the vertex stage */
	VkDescriptorSetLayoutBinding dslb[3] = {
		{ .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .descriptorCount = 1,
		  .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT },
		{ .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, .descriptorCount = 1,
		  .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT },
		{ .binding = 2, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = 1,
		  .stageFlags = VK_SHADER_STAGE_VERTEX_BIT },
	};
	if (tex_w) {
		VkDescriptorSetLayoutCreateInfo dslci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
							  .bindingCount = cube ? 3 : 2, .pBindings = dslb };
		CHECK(vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl), 1);
	}
	VkPipelineLayoutCreateInfo plci = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.setLayoutCount = tex_w ? 1 : 0, .pSetLayouts = &dsl,
		.pushConstantRangeCount = 1, .pPushConstantRanges = &pcr,
	};
	CHECK(vkCreatePipelineLayout(dev, &plci, NULL, &layout), 1);
	VkPipelineShaderStageCreateInfo stages[2] = {
		{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
		  .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs_mod, .pName = "main" },
		{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
		  .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs_mod, .pName = "main" },
	};
	/* --cube: a static vertex input state (not VK_DYNAMIC_STATE_VERTEX_INPUT_EXT): one binding,
	 * stride 20, position vec3 + uv vec2 */
	VkVertexInputBindingDescription vib[2] = {
		{ .binding = 0, .stride = 20, .inputRate = VK_VERTEX_INPUT_RATE_VERTEX },
		{ .binding = 1, .stride = 16, .inputRate = VK_VERTEX_INPUT_RATE_INSTANCE },     /* --inst-attr */
	};
	VkVertexInputAttributeDescription via[3] = {
		{ .location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = 0 },
		{ .location = 1, .binding = 0, .format = VK_FORMAT_R32G32_SFLOAT, .offset = 12 },
		{ .location = 2, .binding = 1, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 },
	};
	VkPipelineVertexInputStateCreateInfo vi = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
		.vertexBindingDescriptionCount = cube ? (inst_attr ? 2 : 1) : 0, .pVertexBindingDescriptions = vib,
		.vertexAttributeDescriptionCount = cube ? (inst_attr ? 3 : 2) : 0, .pVertexAttributeDescriptions = via,
	};
	VkPipelineInputAssemblyStateCreateInfo ia = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
		.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
	};
	VkPipelineViewportStateCreateInfo vp = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1,
	};
	VkPipelineRasterizationStateCreateInfo rs = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
		.polygonMode = VK_POLYGON_MODE_FILL, .cullMode = cull, .frontFace = front, .lineWidth = 1.0f,
	};
	VkPipelineMultisampleStateCreateInfo ms = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
		.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
	};
	const struct blend_preset *bp = &k_blend[blend];
	VkPipelineColorBlendAttachmentState att = {
		.blendEnable = bp->enable, .srcColorBlendFactor = bp->sc, .dstColorBlendFactor = bp->dc,
		.colorBlendOp = bp->cop, .srcAlphaBlendFactor = bp->sa, .dstAlphaBlendFactor = bp->da,
		.alphaBlendOp = bp->aop, .colorWriteMask = write_mask,
	};
	VkPipelineColorBlendStateCreateInfo cbs = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
		.attachmentCount = 1, .pAttachments = &att,
		.blendConstants = { 0.25f, 0.5f, 0.75f, 1.0f },        /* static: RADV writes them only if used */
	};
	printf("[blend] %s: enable %d, color %d %d op %d, alpha %d %d op %d, write mask 0x%x\n", bp->name, bp->enable,
	       bp->sc, bp->dc, bp->cop, bp->sa, bp->da, bp->aop, write_mask);
	VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo dys = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn,
	};
	VkPipelineRenderingCreateInfo ri = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
		.colorAttachmentCount = 1, .pColorAttachmentFormats = &fmt,
		.depthAttachmentFormat = zfmt,
	};
	/* --depth: test LESS with writes on, no stencil, no depth bounds */
	VkPipelineDepthStencilStateCreateInfo dss = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
		.depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE, .depthCompareOp = VK_COMPARE_OP_LESS,
	};
	VkGraphicsPipelineCreateInfo gpci = {
		.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri,
		.stageCount = 2, .pStages = stages,
		.pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp,
		.pRasterizationState = &rs, .pMultisampleState = &ms,
		.pDepthStencilState = zfmt ? &dss : NULL, .pColorBlendState = &cbs,
		.pDynamicState = &dys, .layout = layout,
	};
	CHECK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe), 3);

	/* ---- linear color target ---- */
	VkImageCreateInfo imci = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = fmt,
		.extent = { width, height, 1 }, .mipLevels = 1, .arrayLayers = 1,
		.samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_LINEAR,
		.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
	};
	CHECK(vkCreateImage(dev, &imci, NULL, &img), 1);
	VkMemoryRequirements mr;
	vkGetImageMemoryRequirements(dev, img, &mr);
	VkPhysicalDeviceMemoryProperties mp;
	vkGetPhysicalDeviceMemoryProperties(pd, &mp);
	uint32_t mti = UINT32_MAX;
	for (uint32_t i = 0; i < mp.memoryTypeCount && mti == UINT32_MAX; i++)
		if ((mr.memoryTypeBits & (1u << i)) &&
		    (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
			mti = i;
	if (mti == UINT32_MAX) {
		fprintf(stderr, "[error] no device-local memory type for the image\n");
		goto out;
	}
	VkMemoryAllocateInfo mai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
				     .allocationSize = mr.size, .memoryTypeIndex = mti };
	CHECK(vkAllocateMemory(dev, &mai, NULL, &mem), 1);
	CHECK(vkBindImageMemory(dev, img, mem, 0), 1);
	VkSubresourceLayout sl;
	VkImageSubresource sub = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT };
	vkGetImageSubresourceLayout(dev, img, &sub, &sl);
	printf("[img] %ux%u linear, %llu bytes, row pitch %llu\n", width, height,
	       (unsigned long long)mr.size, (unsigned long long)sl.rowPitch);
	if (bgra)       /* own line: tri_run.txt (R8G8B8A8) keeps its exact content */
		printf("[img] format %s\n", fmt_name);
	VkImageViewCreateInfo ivci = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img, .viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = fmt, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
	};
	CHECK(vkCreateImageView(dev, &ivci, NULL, &view), 1);

	/* ---- --depth: optimal-tiled depth target (GFX10 has no linear depth: addrlib allows only
	 * the Z swizzle modes for depth, gfx10addrlib.cpp), also SAMPLED (read back as a texture) */
	if (zfmt) {
		VkImageCreateInfo zci = imci;
		zci.format = zfmt;
		zci.tiling = VK_IMAGE_TILING_OPTIMAL;
		/* --depth-attach-only: no SAMPLED, so RADV picks plain (not TC-compatible) HTILE
		 * (radv_image.c radv_use_tc_compat_htile_for_image()) */
		zci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
			    (zattach_only ? 0 : VK_IMAGE_USAGE_SAMPLED_BIT);
		CHECK(vkCreateImage(dev, &zci, NULL, &zimg), 1);
		VkMemoryRequirements zmr;
		vkGetImageMemoryRequirements(dev, zimg, &zmr);
		uint32_t zmti = UINT32_MAX;
		for (uint32_t i = 0; i < mp.memoryTypeCount && zmti == UINT32_MAX; i++)
			if ((zmr.memoryTypeBits & (1u << i)) &&
			    (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
				zmti = i;
		if (zmti == UINT32_MAX) {
			fprintf(stderr, "[error] no device-local memory type for the depth image\n");
			goto out;
		}
		VkMemoryAllocateInfo zmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
					      .allocationSize = zmr.size, .memoryTypeIndex = zmti };
		CHECK(vkAllocateMemory(dev, &zmai, NULL, &zmem), 1);
		CHECK(vkBindImageMemory(dev, zimg, zmem, 0), 1);
		printf("[depth] %s %ux%u optimal, %llu bytes, alignment %llu\n", zfmt_name, width, height,
		       (unsigned long long)zmr.size, (unsigned long long)zmr.alignment);
		VkImageViewCreateInfo zvci = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = zimg, .viewType = VK_IMAGE_VIEW_TYPE_2D,
			.format = zfmt, .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 },
		};
		CHECK(vkCreateImageView(dev, &zvci, NULL, &zview), 1);
	}

	/* ---- --tex: linear R8G8B8A8_UNORM texture + nearest sampler in descriptor set 0 ---- */
	if (tex_w) {
		vkGetPhysicalDeviceFormatProperties(pd, VK_FORMAT_R8G8B8A8_UNORM, &fp);
		if (!(fp.linearTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
			fprintf(stderr, "[error] R8G8B8A8_UNORM: no linear sampled-image support\n");
			rc = 4;
			goto out;
		}
		VkImageCreateInfo tci = imci;
		tci.format = VK_FORMAT_R8G8B8A8_UNORM;
		tci.extent = (VkExtent3D){ tex_w, tex_h, 1 };
		tci.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
		CHECK(vkCreateImage(dev, &tci, NULL, &timg), 1);
		VkMemoryRequirements tmr;
		vkGetImageMemoryRequirements(dev, timg, &tmr);
		uint32_t tmti = UINT32_MAX;
		for (uint32_t i = 0; i < mp.memoryTypeCount && tmti == UINT32_MAX; i++)
			if ((tmr.memoryTypeBits & (1u << i)) &&
			    (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
				tmti = i;
		if (tmti == UINT32_MAX) {
			fprintf(stderr, "[error] no device-local memory type for the texture\n");
			goto out;
		}
		VkMemoryAllocateInfo tmai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
					      .allocationSize = tmr.size, .memoryTypeIndex = tmti };
		CHECK(vkAllocateMemory(dev, &tmai, NULL, &tmem), 1);
		CHECK(vkBindImageMemory(dev, timg, tmem, 0), 1);
		VkSubresourceLayout tsl;
		vkGetImageSubresourceLayout(dev, timg, &sub, &tsl);
		printf("[tex] R8G8B8A8_UNORM %ux%u linear, %llu bytes, row pitch %llu\n", tex_w, tex_h,
		       (unsigned long long)tmr.size, (unsigned long long)tsl.rowPitch);
		VkImageViewCreateInfo tvci = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = timg, .viewType = VK_IMAGE_VIEW_TYPE_2D,
			.format = VK_FORMAT_R8G8B8A8_UNORM, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
		};
		CHECK(vkCreateImageView(dev, &tvci, NULL, &tview), 1);
		VkSamplerCreateInfo sci = {
			.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST,
			.minFilter = VK_FILTER_NEAREST, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
			.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
			.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
			.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .minLod = 0.0f, .maxLod = 0.0f,
		};
		CHECK(vkCreateSampler(dev, &sci, NULL, &smp), 1);
		VkDescriptorPoolSize dps[3] = { { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1 }, { VK_DESCRIPTOR_TYPE_SAMPLER, 1 },
						{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1 } };
		VkDescriptorPoolCreateInfo dpci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
						    .maxSets = 1, .poolSizeCount = cube ? 3 : 2, .pPoolSizes = dps };
		CHECK(vkCreateDescriptorPool(dev, &dpci, NULL, &dpool), 1);
		VkDescriptorSetAllocateInfo dsai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
						     .descriptorPool = dpool, .descriptorSetCount = 1, .pSetLayouts = &dsl };
		CHECK(vkAllocateDescriptorSets(dev, &dsai, &dset), 1);
		VkDescriptorImageInfo dii[2] = {
			{ .imageView = tview, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
			{ .sampler = smp },
		};
		/* --cube: the vertex buffer (24 vertices x 20 bytes), the index buffer (36 indices) and the
		 * uniform buffer (one mat4) */
		VkDescriptorBufferInfo dbi = { 0 };
		if (cube) {
			CHECK(make_buffer(dev, &mp, 24 * 20, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &vbuf, &vmem), 1);
			CHECK(make_buffer(dev, &mp, 36 * (index32 ? 4 : 2), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, &ibuf, &imem), 1);
			CHECK(make_buffer(dev, &mp, 64, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &ubuf, &umem), 1);
			dbi = (VkDescriptorBufferInfo){ .buffer = ubuf, .offset = 0, .range = 64 };
			printf("[cube] vertex buffer 480 bytes (stride 20), %u-bit indices x 36, vertex offset %d, "
			       "uniform buffer 64 bytes\n", index32 ? 32 : 16, vertex_offset);
			if (inst_attr)
				CHECK(make_buffer(dev, &mp, 16 * instances, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &nbuf, &nmem), 1);
			if (inst_attr || instances != 1 || first_instance)
				printf("[inst] %u instances, first instance %u, %s\n", instances, first_instance,
			       inst_attr ? "binding 1 at instance rate (stride 16, location 2 at 0)" : "no per-instance binding");
		}
		VkWriteDescriptorSet wds[3] = {
			{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 0,
			  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &dii[0] },
			{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 1,
			  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, .pImageInfo = &dii[1] },
			{ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dset, .dstBinding = 2,
			  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &dbi },
		};
		vkUpdateDescriptorSets(dev, cube ? 3 : 2, wds, 0, NULL);
	}

	/* ---- record: transition, render, one draw ---- */
	VkCommandPoolCreateInfo cpci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = qfi };
	CHECK(vkCreateCommandPool(dev, &cpci, NULL, &pool), 1);
	VkCommandBufferAllocateInfo cbai = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
		.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1,
	};
	VkCommandBuffer cmd;
	CHECK(vkAllocateCommandBuffers(dev, &cbai, &cmd), 1);
	VkCommandBufferBeginInfo cbbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
					  .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	if (timestamps) {
		VkQueryPoolCreateInfo qpci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
					       .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 };
		CHECK(vkCreateQueryPool(dev, &qpci, NULL, &qpool), 1);
		vkResetQueryPool(dev, qpool, 0, 2);
	}
	CHECK(vkBeginCommandBuffer(cmd, &cbbi), 1);
	if (timestamps)
		vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, qpool, 0);
	VkImageMemoryBarrier2 bar = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
		.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
		.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
		.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
	};
	VkImageMemoryBarrier2 bars[2] = { bar, {
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
		.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
		.dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
		.dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
				 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = zimg, .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 },
	} };
	VkDependencyInfo dep = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
				 .imageMemoryBarrierCount = zfmt ? 2 : 1, .pImageMemoryBarriers = bars };
	vkCmdPipelineBarrier2(cmd, &dep);
	/* --tex: its own barrier (UNDEFINED -> SHADER_READ_ONLY_OPTIMAL, read by the fragment stage) */
	VkImageMemoryBarrier2 tbar = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
		.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
		.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
		.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
		.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = timg, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
	};
	VkDependencyInfo tdep = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
				  .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &tbar };
	if (tex_w)
		vkCmdPipelineBarrier2(cmd, &tdep);
	VkRenderingAttachmentInfo cai = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = view,
		.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
	};
	/* --depth: LOAD (no clear in the IB) unless --zclear asks for loadOp CLEAR */
	VkRenderingAttachmentInfo zai = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = zview,
		.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
		.loadOp = zclear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD,
		.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
		.clearValue = { .depthStencil = { .depth = zclear_value } },
	};
	VkRenderingInfo rinfo = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { { 0, 0 }, { width, height } },
		.layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &cai,
		.pDepthAttachment = zfmt ? &zai : NULL,
	};
	vkCmdBeginRendering(cmd, &rinfo);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
	if (tex_w)
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &dset, 0, NULL);
	VkViewport vpt = { 0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f };
	VkRect2D sc = { { 0, 0 }, { width, height } };
	vkCmdSetViewport(cmd, 0, 1, &vpt);
	vkCmdSetScissor(cmd, 0, 1, &sc);
	/* VS: v0, v1, v2 (clip space); FS reads its color from the same block's first 16 bytes. */
	const float pc[8] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f, 0.0f, 0.0f };
	vkCmdPushConstants(cmd, layout, pcr.stageFlags, 0, sizeof pc, pc);
	if (cube) {
		VkDeviceSize vb_offset = 0;
		vkCmdBindVertexBuffers(cmd, 0, 1, &vbuf, &vb_offset);
		if (inst_attr)
			vkCmdBindVertexBuffers(cmd, 1, 1, &nbuf, &vb_offset);
		vkCmdBindIndexBuffer(cmd, ibuf, 0, index32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
		vkCmdDrawIndexed(cmd, 36, instances, 0, vertex_offset, first_instance);
	} else
		vkCmdDraw(cmd, 3, 1, 0, 0);
	vkCmdEndRendering(cmd);
	if (timestamps)
		vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, qpool, 1);
	CHECK(vkEndCommandBuffer(cmd), 1);

	VkFenceCreateInfo fnci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	CHECK(vkCreateFence(dev, &fnci, NULL, &fence), 1);
	VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
	fflush(stdout);
	CHECK(vkQueueSubmit(queue, 1, &si, fence), 1);
	CHECK(vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull), 1);
	printf("[ok] one draw recorded and submitted (dumpibs output on stderr)\n");
	rc = 0;

out:
	if (dev)
		vkDeviceWaitIdle(dev);
	if (fence)
		vkDestroyFence(dev, fence, NULL);
	if (qpool)
		vkDestroyQueryPool(dev, qpool, NULL);
	if (pool)
		vkDestroyCommandPool(dev, pool, NULL);
	if (dpool)
		vkDestroyDescriptorPool(dev, dpool, NULL);
	if (smp)
		vkDestroySampler(dev, smp, NULL);
	if (vbuf)
		vkDestroyBuffer(dev, vbuf, NULL);
	if (nbuf)
		vkDestroyBuffer(dev, nbuf, NULL);
	if (nmem)
		vkFreeMemory(dev, nmem, NULL);
	if (ibuf)
		vkDestroyBuffer(dev, ibuf, NULL);
	if (ubuf)
		vkDestroyBuffer(dev, ubuf, NULL);
	if (vmem)
		vkFreeMemory(dev, vmem, NULL);
	if (imem)
		vkFreeMemory(dev, imem, NULL);
	if (umem)
		vkFreeMemory(dev, umem, NULL);
	if (tview)
		vkDestroyImageView(dev, tview, NULL);
	if (timg)
		vkDestroyImage(dev, timg, NULL);
	if (tmem)
		vkFreeMemory(dev, tmem, NULL);
	if (zview)
		vkDestroyImageView(dev, zview, NULL);
	if (zimg)
		vkDestroyImage(dev, zimg, NULL);
	if (zmem)
		vkFreeMemory(dev, zmem, NULL);
	if (view)
		vkDestroyImageView(dev, view, NULL);
	if (img)
		vkDestroyImage(dev, img, NULL);
	if (mem)
		vkFreeMemory(dev, mem, NULL);
	if (pipe)
		vkDestroyPipeline(dev, pipe, NULL);
	if (layout)
		vkDestroyPipelineLayout(dev, layout, NULL);
	if (dsl)
		vkDestroyDescriptorSetLayout(dev, dsl, NULL);
	if (vs_mod)
		vkDestroyShaderModule(dev, vs_mod, NULL);
	if (fs_mod)
		vkDestroyShaderModule(dev, fs_mod, NULL);
	if (dev)
		vkDestroyDevice(dev, NULL);
	if (inst)
		vkDestroyInstance(inst, NULL);
	free(pds);
	free(vs_spv);
	free(fs_spv);
	printf("[end] exit code %d\n", rc);
	return rc;
}
