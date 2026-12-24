// SPDX-License-Identifier: MIT
/*
 * Project Ariel - RADV descriptor reference: the exact bytes RADV writes for buffer, image and
 * sampler descriptors on gfx1013, through VK_EXT_descriptor_buffer (vkGetDescriptorEXT returns
 * what the driver would put in descriptor memory). Reference for the SDK's encoders
 * (sdk/include/ariel/desc.h, tests/graphics/desc_test), like tools/radv_draw_ref for the draw state.
 *
 *   LD_PRELOAD=$ARIEL_DRM_SHIM AMDGPU_GPU_ID=gfx1013 radv_desc_ref > desc_ref.txt
 *
 * Offline, with the pinned Mesa and the AMDGPU drm-shim. Output, one descriptor per line:
 *   buffer   <kind> va=0x<va> range=<bytes>           : <4 dwords>
 *   image    <format> <w>x<h> va=0x<va> pitch=<B>    : <8 dwords> [<extra dwords>]
 *   sampler  mag=.. min=.. mip=.. u=.. v=.. w=.. maxlod=.. : <4 dwords>
 * Images are 2D, linear tiling, one mip level, one layer, identity swizzle, bound at offset 0 of
 * their own memory; their VA is read through a buffer aliasing that memory. 'pitch' is
 * VkSubresourceLayout.rowPitch.
 *
 * Sources: Vulkan 1.3 spec + VK_EXT_descriptor_buffer (vkGetDescriptorEXT, descriptor sizes in
 * VkPhysicalDeviceDescriptorBufferPropertiesEXT); mesa src/amd/vulkan radv_descriptors.h
 * radv_write_buffer_descriptor(), radv_sampler.c radv_make_sampler_descriptor(),
 * radv_image_view.c (ac_build_texture_descriptor + ac_set_mutable_tex_desc_fields).
 *
 * --depth: depth targets' sampled-image descriptors (below). --tex: mip chains, linear and tiled
 * (tex_images(), with RADV_EXPERIMENTAL=hic). --hic: the bytes of tiled chains filled by host image
 * copy (hic_images(), with RADV_EXPERIMENTAL=hic).
 *
 * Exit codes: 0 ok, 1 setup error, 2 no matching device, 4 a feature is missing.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include <zlib.h>

#include "../texc/tex_pattern.h"

#define CHECK(x)                                                                \
	do {                                                                    \
		VkResult r_ = (x);                                              \
		if (r_ != VK_SUCCESS) {                                         \
			fprintf(stderr, "[error] %s = %d\n", #x, (int)r_);      \
			exit(1);                                                \
		}                                                               \
	} while (0)

static VkDevice g_dev;
static VkPhysicalDevice g_pd;
static PFN_vkGetDescriptorEXT g_get_desc;
static VkPhysicalDeviceDescriptorBufferPropertiesEXT g_dbp = {
	.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_PROPERTIES_EXT,
};

static uint32_t mem_type(uint32_t bits)
{
	VkPhysicalDeviceMemoryProperties mp;
	vkGetPhysicalDeviceMemoryProperties(g_pd, &mp);
	for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
		if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
			return i;
	fprintf(stderr, "[error] no device-local memory type\n");
	exit(1);
}

static VkDeviceMemory alloc(VkDeviceSize size, uint32_t bits)
{
	VkMemoryAllocateFlagsInfo fi = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
					 .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT };
	VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &fi,
				    .allocationSize = size, .memoryTypeIndex = mem_type(bits) };
	VkDeviceMemory m;
	CHECK(vkAllocateMemory(g_dev, &ai, NULL, &m));
	return m;
}

/* A buffer over [0, size) of 'mem' (or of new memory); returns its device address. */
static uint64_t buffer_at(VkDeviceMemory *mem, VkDeviceSize size, VkBuffer *out)
{
	VkBufferCreateInfo bci = {
		.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size,
		.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
			 VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
	};
	VkBuffer b;
	CHECK(vkCreateBuffer(g_dev, &bci, NULL, &b));
	VkMemoryRequirements mr;
	vkGetBufferMemoryRequirements(g_dev, b, &mr);
	if (!*mem)
		*mem = alloc(mr.size, mr.memoryTypeBits);
	CHECK(vkBindBufferMemory(g_dev, b, *mem, 0));
	VkBufferDeviceAddressInfo ai = { .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = b };
	*out = b;
	return vkGetBufferDeviceAddress(g_dev, &ai);
}

static void print_dw(const uint32_t *d, unsigned n, unsigned main_n)
{
	printf(":");
	for (unsigned i = 0; i < n; i++)
		printf("%s %08x", i == main_n ? " [" : "", d[i]);
	printf("%s\n", n > main_n ? " ]" : "");
}

static void buffers(void)
{
	static const struct {
		VkDescriptorType t;
		const char *name;
	} kinds[] = {
		{ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, "ssbo" },
		{ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, "ubo" },
	};
	static const VkDeviceSize ranges[] = { 4, 6, 64, 1000, 4096, 1u << 20 };
	VkDeviceMemory mem = VK_NULL_HANDLE;
	VkBuffer b;
	uint64_t va = buffer_at(&mem, 2u << 20, &b);
	for (unsigned k = 0; k < 2; k++)
		for (unsigned r = 0; r < sizeof ranges / sizeof ranges[0]; r++)
			for (unsigned o = 0; o < 2; o++) {
				uint64_t a = va + o * 256;
				VkDescriptorAddressInfoEXT ai = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_ADDRESS_INFO_EXT,
								  .address = a, .range = ranges[r] };
				VkDescriptorGetInfoEXT gi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
							      .type = kinds[k].t };
				size_t sz;
				if (kinds[k].t == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
					gi.data.pStorageBuffer = &ai;
					sz = g_dbp.storageBufferDescriptorSize;
				} else {
					gi.data.pUniformBuffer = &ai;
					sz = g_dbp.uniformBufferDescriptorSize;
				}
				uint32_t d[16] = { 0 };
				g_get_desc(g_dev, &gi, sz, d);
				printf("buffer   %s va=0x%llx range=%llu ", kinds[k].name, (unsigned long long)a,
				       (unsigned long long)ranges[r]);
				print_dw(d, (unsigned)(sz / 4), 4);
			}
}

static void images(void)
{
	static const struct {
		VkFormat f;
		const char *name;
	} fmts[] = {
		{ VK_FORMAT_R8G8B8A8_UNORM, "R8G8B8A8_UNORM" },
		{ VK_FORMAT_B8G8R8A8_UNORM, "B8G8R8A8_UNORM" },
		{ VK_FORMAT_R8G8B8A8_SRGB, "R8G8B8A8_SRGB" },
		{ VK_FORMAT_R32_SFLOAT, "R32_SFLOAT" },
	};
	static const unsigned sizes[][2] = { { 256, 256 }, { 1000, 600 }, { 1, 1 }, { 4096, 2 } };
	for (unsigned f = 0; f < sizeof fmts / sizeof fmts[0]; f++) {
		VkFormatProperties fp;
		vkGetPhysicalDeviceFormatProperties(g_pd, fmts[f].f, &fp);
		if (!(fp.linearTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
			printf("image    %s: no linear sampled support\n", fmts[f].name);
			continue;
		}
		for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
			VkImageCreateInfo ici = {
				.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
				.format = fmts[f].f, .extent = { sizes[s][0], sizes[s][1], 1 }, .mipLevels = 1,
				.arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_LINEAR,
				.usage = VK_IMAGE_USAGE_SAMPLED_BIT, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			};
			VkImage img;
			CHECK(vkCreateImage(g_dev, &ici, NULL, &img));
			VkMemoryRequirements mr;
			vkGetImageMemoryRequirements(g_dev, img, &mr);
			VkDeviceMemory mem = alloc(mr.size < 4096 ? 4096 : mr.size, mr.memoryTypeBits);
			CHECK(vkBindImageMemory(g_dev, img, mem, 0));
			VkBuffer alias;
			uint64_t va = buffer_at(&mem, mr.size < 4096 ? 4096 : mr.size, &alias);
			VkSubresourceLayout sl;
			VkImageSubresource sub = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT };
			vkGetImageSubresourceLayout(g_dev, img, &sub, &sl);
			VkImageViewCreateInfo ivci = {
				.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
				.viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmts[f].f,
				.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
			};
			VkImageView view;
			CHECK(vkCreateImageView(g_dev, &ivci, NULL, &view));
			VkDescriptorImageInfo ii = { .imageView = view, .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
			VkDescriptorGetInfoEXT gi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
						      .type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
						      .data.pSampledImage = &ii };
			uint32_t d[32] = { 0 };
			g_get_desc(g_dev, &gi, g_dbp.sampledImageDescriptorSize, d);
			printf("image    %s %ux%u va=0x%llx offset=%llu pitch=%llu ", fmts[f].name, sizes[s][0],
			       sizes[s][1], (unsigned long long)va, (unsigned long long)sl.offset,
			       (unsigned long long)sl.rowPitch);
			print_dw(d, (unsigned)(g_dbp.sampledImageDescriptorSize / 4), 8);
		}
	}
}

/* --depth (Phase 3 step 4c): the sampled-image descriptor of a depth target, as a game reads its
 * depth buffer back in a shader. OPTIMAL tiling (GFX10 has no linear depth: 64KB_Z_X), usage
 * DEPTH_STENCIL_ATTACHMENT | SAMPLED, view aspect DEPTH. Run with RADV_DEBUG=nohiz for the SDK's
 * depth target (no HTILE); without it RADV adds TC-compatible HTILE and the descriptor points
 * at its metadata too. */
static void depth_images(void)
{
	static const struct {
		VkFormat f;
		const char *name;
	} fmts[] = {
		{ VK_FORMAT_D32_SFLOAT, "D32_SFLOAT" },
		{ VK_FORMAT_D16_UNORM, "D16_UNORM" },
	};
	static const unsigned sizes[][2] = { { 2560, 1080 }, { 1000, 600 }, { 1, 1 } };
	for (unsigned f = 0; f < sizeof fmts / sizeof fmts[0]; f++)
		for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
			VkImageCreateInfo ici = {
				.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
				.format = fmts[f].f, .extent = { sizes[s][0], sizes[s][1], 1 }, .mipLevels = 1,
				.arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
				.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
				.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			};
			VkImage img;
			CHECK(vkCreateImage(g_dev, &ici, NULL, &img));
			VkMemoryRequirements mr;
			vkGetImageMemoryRequirements(g_dev, img, &mr);
			VkDeviceMemory mem = alloc(mr.size, mr.memoryTypeBits);
			CHECK(vkBindImageMemory(g_dev, img, mem, 0));
			VkBuffer alias;
			uint64_t va = buffer_at(&mem, mr.size, &alias);
			VkImageViewCreateInfo ivci = {
				.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
				.viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmts[f].f,
				.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 },
			};
			VkImageView view;
			CHECK(vkCreateImageView(g_dev, &ivci, NULL, &view));
			VkDescriptorImageInfo ii = { .imageView = view,
						     .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL };
			VkDescriptorGetInfoEXT gi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
						      .type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
						      .data.pSampledImage = &ii };
			uint32_t d[32] = { 0 };
			g_get_desc(g_dev, &gi, g_dbp.sampledImageDescriptorSize, d);
			printf("depth    %s %ux%u va=0x%llx size=%llu align=%llu ", fmts[f].name, sizes[s][0], sizes[s][1],
			       (unsigned long long)va, (unsigned long long)mr.size, (unsigned long long)mr.alignment);
			print_dw(d, (unsigned)(g_dbp.sampledImageDescriptorSize / 4), 8);
		}
}

/* --tex (sdk/PROPOSAL-mips-tiling.md, step 1): sampled-image descriptors of mip chains, linear and
 * tiled (OPTIMAL), in the SDK's six formats. Run with RADV_EXPERIMENTAL=hic: the tiled images get
 * VK_IMAGE_USAGE_HOST_TRANSFER_BIT, for which RADV leaves the per-image tile swizzle at 0
 * (ac_surface.c use_tile_swizzle(): RADEON_SURF_HOST_TRANSFER; on GFX10 the flag changes nothing
 * else: DCC, FMASK and HTILE are already off for these images). Each tiled image is also made
 * without that usage ("texplain"), where RADV's counter may put a tile swizzle in word 0's low
 * bits: the record that this is the only difference.
 *   tex   <linear|tiled|plain> <fmt> <w>x<h> levels=<n> view=<base>+<count> va=0x.. size=.. align=..
 *         [L<i>=<offset>/<pitch> ...] : <8 dwords> [<8 dwords>]
 * Linear lines carry each level's offset and row pitch (vkGetImageSubresourceLayout). The views:
 * the whole chain, its last level alone, and levels 1..2 when the chain has three or more. */
static void tex_images(void)
{
	static const struct {
		VkFormat f;
		const char *name;
	} fmts[] = {
		{ VK_FORMAT_R8G8B8A8_UNORM, "R8G8B8A8_UNORM" }, { VK_FORMAT_B8G8R8A8_UNORM, "B8G8R8A8_UNORM" },
		{ VK_FORMAT_R8G8B8A8_SRGB, "R8G8B8A8_SRGB" },   { VK_FORMAT_R32_SFLOAT, "R32_SFLOAT" },
		{ VK_FORMAT_R8_UNORM, "R8_UNORM" },             { VK_FORMAT_R8G8_UNORM, "R8G8_UNORM" },
	};
	/* the tenth chain (250x150 / 8, odd sizes whose levels are big enough for the board's level tests,
	 * mips step 4) was added after the first nine: it runs in a second pass, so the first pass prints
	 * what it printed before (the same VAs) */
	static const unsigned cases[][3] = { { 256, 256, 9 }, { 256, 256, 1 }, { 1000, 600, 10 }, { 2560, 1080, 1 },
					     { 64, 64, 7 },   { 16, 16, 5 },   { 1, 1, 1 },     { 4096, 2, 13 },
					     { 300, 7, 4 },   { 250, 150, 8 } };
	static const char *kinds[] = { "linear", "tiled", "plain" };
	for (unsigned pass = 0; pass < 2; pass++)
	for (unsigned k = 0; k < 3; k++)
		for (unsigned f = 0; f < sizeof fmts / sizeof fmts[0]; f++)
			for (unsigned s = pass ? 9 : 0; s < (pass ? 10u : 9u); s++) {
				const unsigned w = cases[s][0], h = cases[s][1], levels = cases[s][2];
				VkImageCreateInfo ici = {
					.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
					.format = fmts[f].f, .extent = { w, h, 1 }, .mipLevels = levels, .arrayLayers = 1,
					.samples = VK_SAMPLE_COUNT_1_BIT,
					.tiling = k == 0 ? VK_IMAGE_TILING_LINEAR : VK_IMAGE_TILING_OPTIMAL,
					.usage = VK_IMAGE_USAGE_SAMPLED_BIT |
						 (k == 0 ? 0 : VK_IMAGE_USAGE_TRANSFER_DST_BIT) |
						 (k == 1 ? VK_IMAGE_USAGE_HOST_TRANSFER_BIT_EXT : 0),
					.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
				};
				VkImage img;
				VkResult r = vkCreateImage(g_dev, &ici, NULL, &img);
				if (r != VK_SUCCESS) {
					printf("tex      %s %s %ux%u levels=%u: vkCreateImage %d\n", kinds[k], fmts[f].name, w,
					       h, levels, (int)r);
					continue;
				}
				VkMemoryRequirements mr;
				vkGetImageMemoryRequirements(g_dev, img, &mr);
				VkDeviceSize bytes = mr.size < 4096 ? 4096 : mr.size;
				VkDeviceMemory mem = alloc(bytes, mr.memoryTypeBits);
				CHECK(vkBindImageMemory(g_dev, img, mem, 0));
				VkBuffer alias;
				uint64_t va = buffer_at(&mem, bytes, &alias);
				unsigned views[3][2] = { { 0, levels } };
				unsigned nv = 1;
				if (levels > 1)
					views[nv][0] = levels - 1, views[nv++][1] = 1;
				if (levels > 2)
					views[nv][0] = 1, views[nv++][1] = 2;
				for (unsigned v = 0; v < nv; v++) {
					VkImageViewCreateInfo ivci = {
						.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
						.viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmts[f].f,
						.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, views[v][0], views[v][1], 0, 1 },
					};
					VkImageView view;
					CHECK(vkCreateImageView(g_dev, &ivci, NULL, &view));
					VkDescriptorImageInfo ii = { .imageView = view,
								     .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
					VkDescriptorGetInfoEXT gi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
								      .type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
								      .data.pSampledImage = &ii };
					uint32_t d[32] = { 0 };
					g_get_desc(g_dev, &gi, g_dbp.sampledImageDescriptorSize, d);
					printf("tex      %s %s %ux%u levels=%u view=%u+%u va=0x%llx size=%llu align=%llu", kinds[k],
					       fmts[f].name, w, h, levels, views[v][0], views[v][1], (unsigned long long)va,
					       (unsigned long long)mr.size, (unsigned long long)mr.alignment);
					if (k == 0 && v == 0)
						for (unsigned l = 0; l < levels; l++) {
							VkSubresourceLayout sl;
							VkImageSubresource sub = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
										   .mipLevel = l };
							vkGetImageSubresourceLayout(g_dev, img, &sub, &sl);
							printf(" L%u=%llu/%llu", l, (unsigned long long)sl.offset,
							       (unsigned long long)sl.rowPitch);
						}
					printf(" ");
					print_dw(d, (unsigned)(g_dbp.sampledImageDescriptorSize / 4), 8);
				}
			}
}

/* --hic (sdk/PROPOSAL-mips-tiling.md, step 2): the bytes RADV's host image copy writes. Each tiled
 * image of --tex (OPTIMAL, sampled + transfer dst + host transfer, so tile swizzle 0) in the five
 * formats tools/texc writes is bound to zeroed host-visible memory, every level gets the known
 * pattern (tools/texc/tex_pattern.h, the level's logical extent, tightly packed) through
 * vkCopyMemoryToImageEXT (radv_host_image_copy.c: ac_surface_copy_mem_to_surface(), addrlib
 * CopyMemToSurface), and the CRC-32 (zlib) of the image's bytes [0, size) is printed:
 *   hic   <fmt> <w>x<h> levels=<n> sw=<SW_MODE> size=<bytes> align=<a> crc=<crc32>
 * SW_MODE is read back from the descriptor (word 3 [24:20]). With ARIEL_HIC_DUMP=<dir> each
 * image's bytes are also written to <dir>/<fmt>_<w>x<h>_<n>.bin, to find where a difference is.
 * Host image copy is experimental on GFX10 (radv_host_image_copy_enabled()): this is a second
 * path, not an authority (the proposal: a difference is investigated, the board decides). */
static void hic_images(void)
{
	static const struct {
		VkFormat f;
		const char *name;
		unsigned bpp;
	} fmts[] = {
		{ VK_FORMAT_R8G8B8A8_UNORM, "R8G8B8A8_UNORM", 4 }, { VK_FORMAT_B8G8R8A8_UNORM, "B8G8R8A8_UNORM", 4 },
		{ VK_FORMAT_R8G8B8A8_SRGB, "R8G8B8A8_SRGB", 4 },   { VK_FORMAT_R8_UNORM, "R8_UNORM", 1 },
		{ VK_FORMAT_R8G8_UNORM, "R8G8_UNORM", 2 },
	};
	/* the tenth chain (250x150 / 8, odd sizes whose levels are big enough for the board's level tests,
	 * mips step 4) was added after the first nine: it runs in a second pass, so the first pass prints
	 * what it printed before (the same VAs) */
	static const unsigned cases[][3] = { { 256, 256, 9 }, { 256, 256, 1 }, { 1000, 600, 10 }, { 2560, 1080, 1 },
					     { 64, 64, 7 },   { 16, 16, 5 },   { 1, 1, 1 },     { 4096, 2, 13 },
					     { 300, 7, 4 },   { 250, 150, 8 } };
	PFN_vkCopyMemoryToImageEXT copy =
		(PFN_vkCopyMemoryToImageEXT)vkGetDeviceProcAddr(g_dev, "vkCopyMemoryToImageEXT");
	if (!copy) {
		fprintf(stderr, "[error] vkCopyMemoryToImageEXT not found\n");
		exit(4);
	}
	VkPhysicalDeviceMemoryProperties mp;
	vkGetPhysicalDeviceMemoryProperties(g_pd, &mp);
	const char *dump = getenv("ARIEL_HIC_DUMP");
	for (unsigned pass = 0; pass < 2; pass++)
	for (unsigned f = 0; f < sizeof fmts / sizeof fmts[0]; f++)
		for (unsigned s = pass ? 9 : 0; s < (pass ? 10u : 9u); s++) {
			const unsigned w = cases[s][0], h = cases[s][1], levels = cases[s][2], bpp = fmts[f].bpp;
			VkImageCreateInfo ici = {
				.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
				.format = fmts[f].f, .extent = { w, h, 1 }, .mipLevels = levels, .arrayLayers = 1,
				.samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
				.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
					 VK_IMAGE_USAGE_HOST_TRANSFER_BIT_EXT,
				.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			};
			VkImage img;
			CHECK(vkCreateImage(g_dev, &ici, NULL, &img));
			VkMemoryRequirements mr;
			vkGetImageMemoryRequirements(g_dev, img, &mr);
			uint32_t ti = UINT32_MAX;
			for (uint32_t i = 0; i < mp.memoryTypeCount && ti == UINT32_MAX; i++)
				if ((mr.memoryTypeBits & (1u << i)) &&
				    (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
					ti = i;
			if (ti == UINT32_MAX) {
				fprintf(stderr, "[error] no host-visible memory type for a host-transfer image\n");
				exit(1);
			}
			VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
						    .allocationSize = mr.size, .memoryTypeIndex = ti };
			VkDeviceMemory mem;
			CHECK(vkAllocateMemory(g_dev, &ai, NULL, &mem));
			uint8_t *map;
			CHECK(vkMapMemory(g_dev, mem, 0, VK_WHOLE_SIZE, 0, (void **)&map));
			memset(map, 0, mr.size);
			CHECK(vkBindImageMemory(g_dev, img, mem, 0));
			for (unsigned l = 0; l < levels; l++) {
				const unsigned mw = ariel_tex_level_dim(w, l), mh = ariel_tex_level_dim(h, l);
				uint8_t *src = malloc((size_t)mw * mh * bpp);
				if (!src)
					exit(1);
				for (unsigned y = 0; y < mh; y++)
					for (unsigned x = 0; x < mw; x++)
						for (unsigned c = 0; c < bpp; c++)
							src[((size_t)y * mw + x) * bpp + c] = ariel_tex_pattern_byte(l, x, y, c);
				VkMemoryToImageCopyEXT region = {
					.sType = VK_STRUCTURE_TYPE_MEMORY_TO_IMAGE_COPY_EXT, .pHostPointer = src,
					.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, l, 0, 1 },
					.imageExtent = { mw, mh, 1 },
				};
				VkCopyMemoryToImageInfoEXT ci = { .sType = VK_STRUCTURE_TYPE_COPY_MEMORY_TO_IMAGE_INFO_EXT,
								  .dstImage = img,
								  .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL,
								  .regionCount = 1, .pRegions = &region };
				CHECK(copy(g_dev, &ci));
				free(src);
			}
			/* SW_MODE as RADV put it in the image's descriptor */
			VkImageViewCreateInfo ivci = {
				.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
				.viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmts[f].f,
				.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1 },
			};
			VkImageView view;
			CHECK(vkCreateImageView(g_dev, &ivci, NULL, &view));
			VkDescriptorImageInfo dii = { .imageView = view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL };
			VkDescriptorGetInfoEXT gi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
						      .type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
						      .data.pSampledImage = &dii };
			uint32_t d[32] = { 0 };
			g_get_desc(g_dev, &gi, g_dbp.sampledImageDescriptorSize, d);
			const unsigned long crc = crc32(crc32(0L, Z_NULL, 0), map, (uInt)mr.size);
			printf("hic      %s %ux%u levels=%u sw=%u size=%llu align=%llu crc=%08lx\n", fmts[f].name, w, h,
			       levels, (d[3] >> 20) & 31u, (unsigned long long)mr.size, (unsigned long long)mr.alignment,
			       crc);
			if (dump) {
				char path[512];
				snprintf(path, sizeof path, "%s/%s_%ux%u_%u.bin", dump, fmts[f].name, w, h, levels);
				FILE *fh = fopen(path, "wb");
				if (!fh || fwrite(map, 1, mr.size, fh) != mr.size) {
					fprintf(stderr, "[error] cannot write %s\n", path);
					exit(1);
				}
				fclose(fh);
			}
			vkUnmapMemory(g_dev, mem);
		}
}

static const char *filt(VkFilter f) { return f == VK_FILTER_NEAREST ? "nearest" : "linear"; }
static const char *mipm(VkSamplerMipmapMode m) { return m == VK_SAMPLER_MIPMAP_MODE_NEAREST ? "nearest" : "linear"; }
static const char *addr(VkSamplerAddressMode a)
{
	switch (a) {
	case VK_SAMPLER_ADDRESS_MODE_REPEAT: return "repeat";
	case VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT: return "mirror";
	case VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE: return "edge";
	case VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER: return "border";
	default: return "?";
	}
}

static void samplers(void)
{
	static const struct {
		VkFilter mag, min;
		VkSamplerMipmapMode mip;
		VkSamplerAddressMode u, v, w;
		float max_lod;
	} cases[] = {
		{ VK_FILTER_NEAREST, VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		  VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0.0f },
		{ VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_REPEAT,
		  VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_REPEAT, 0.0f },
		{ VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
		  VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_LOD_CLAMP_NONE },
		{ VK_FILTER_NEAREST, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_REPEAT,
		  VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT, 4.5f },
		{ VK_FILTER_LINEAR, VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
		  VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, 0.0f },
	};
	for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
		VkSamplerCreateInfo sci = {
			.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = cases[i].mag, .minFilter = cases[i].min,
			.mipmapMode = cases[i].mip, .addressModeU = cases[i].u, .addressModeV = cases[i].v,
			.addressModeW = cases[i].w, .minLod = 0.0f, .maxLod = cases[i].max_lod,
			.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK,
			.flags = VK_SAMPLER_CREATE_DESCRIPTOR_BUFFER_CAPTURE_REPLAY_BIT_EXT * 0,
		};
		VkSampler smp;
		CHECK(vkCreateSampler(g_dev, &sci, NULL, &smp));
		VkDescriptorGetInfoEXT gi = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
					      .type = VK_DESCRIPTOR_TYPE_SAMPLER, .data.pSampler = &smp };
		uint32_t d[16] = { 0 };
		g_get_desc(g_dev, &gi, g_dbp.samplerDescriptorSize, d);
		printf("sampler  mag=%s min=%s mip=%s u=%s v=%s w=%s maxlod=%g ", filt(cases[i].mag), filt(cases[i].min),
		       mipm(cases[i].mip), addr(cases[i].u), addr(cases[i].v), addr(cases[i].w), cases[i].max_lod);
		print_dw(d, (unsigned)(g_dbp.samplerDescriptorSize / 4), 4);
	}
}

int main(int argc, char **argv)
{
	VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "ariel-radv-desc-ref",
				  .apiVersion = VK_API_VERSION_1_3 };
	VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app };
	VkInstance inst;
	CHECK(vkCreateInstance(&ici, NULL, &inst));
	uint32_t n = 8;
	VkPhysicalDevice pds[8];
	CHECK(vkEnumeratePhysicalDevices(inst, &n, pds));
	for (uint32_t i = 0; i < n && !g_pd; i++) {
		VkPhysicalDeviceProperties p;
		vkGetPhysicalDeviceProperties(pds[i], &p);
		if (strstr(p.deviceName, "RADV"))
			g_pd = pds[i];
	}
	if (!g_pd) {
		fprintf(stderr, "[error] no RADV device\n");
		return 2;
	}
	VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &g_dbp };
	vkGetPhysicalDeviceProperties2(g_pd, &p2);
	VkPhysicalDeviceDescriptorBufferFeaturesEXT dbf = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_FEATURES_EXT };
	VkPhysicalDeviceVulkan12Features v12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
						 .pNext = &dbf };
	VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &v12 };
	vkGetPhysicalDeviceFeatures2(g_pd, &f2);
	if (!dbf.descriptorBuffer || !v12.bufferDeviceAddress) {
		fprintf(stderr, "[error] descriptorBuffer %u, bufferDeviceAddress %u\n", dbf.descriptorBuffer,
			v12.bufferDeviceAddress);
		return 4;
	}
	VkPhysicalDeviceDescriptorBufferFeaturesEXT dbf_on = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_FEATURES_EXT, .descriptorBuffer = VK_TRUE };
	VkPhysicalDeviceVulkan12Features v12_on = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
						    .pNext = &dbf_on, .bufferDeviceAddress = VK_TRUE };
	VkPhysicalDeviceFeatures2 f2_on = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &v12_on };
	float prio = 1.0f;
	VkDeviceQueueCreateInfo qci = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = 0,
					.queueCount = 1, .pQueuePriorities = &prio };
	const bool hicm = argc > 1 && !strcmp(argv[1], "--hic");
	const bool tex = hicm || (argc > 1 && !strcmp(argv[1], "--tex"));
	VkPhysicalDeviceHostImageCopyFeaturesEXT hic = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_IMAGE_COPY_FEATURES_EXT };
	if (tex) {
		/* host image copy is off by default on GFX10: RADV_EXPERIMENTAL=hic
		 * (radv_physical_device.c radv_host_image_copy_enabled()) */
		VkPhysicalDeviceFeatures2 q = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &hic };
		vkGetPhysicalDeviceFeatures2(g_pd, &q);
		if (!hic.hostImageCopy) {
			fprintf(stderr, "[error] hostImageCopy not offered: run with RADV_EXPERIMENTAL=hic\n");
			return 4;
		}
		hic.pNext = NULL;
		dbf_on.pNext = &hic;
	}
	const char *ext[] = { VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME, VK_EXT_HOST_IMAGE_COPY_EXTENSION_NAME };
	VkDeviceCreateInfo dci = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f2_on,
				   .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
				   .enabledExtensionCount = tex ? 2 : 1, .ppEnabledExtensionNames = ext };
	CHECK(vkCreateDevice(g_pd, &dci, NULL, &g_dev));
	g_get_desc = (PFN_vkGetDescriptorEXT)vkGetDeviceProcAddr(g_dev, "vkGetDescriptorEXT");
	if (!g_get_desc) {
		fprintf(stderr, "[error] vkGetDescriptorEXT not found\n");
		return 4;
	}
	printf("[sizes] storage buffer %zu, uniform buffer %zu, sampled image %zu, sampler %zu bytes\n",
	       g_dbp.storageBufferDescriptorSize, g_dbp.uniformBufferDescriptorSize,
	       g_dbp.sampledImageDescriptorSize, g_dbp.samplerDescriptorSize);
	if (hicm) {
		hic_images();
	} else if (tex) {
		tex_images();
	} else if (argc > 1 && !strcmp(argv[1], "--depth")) {
		depth_images();
	} else {
		buffers();
		images();
		samplers();
	}
	printf("[end] ok\n");
	/* objects are not destroyed: the process ends here */
	return 0;
}
