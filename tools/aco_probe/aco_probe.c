// SPDX-License-Identifier: MIT
/*
 * Project Ariel - ACO probe: what RADV's compiler (ACO) makes of a compute shader, or of a
 * vertex + fragment pair.
 *
 *   aco_probe shader.spv [--device SUBSTRING] [--ir NAME]           compute pipeline
 *   aco_probe vs.spv fs.spv [--device SUBSTRING] [--ir NAME]        graphics pipeline
 *   ... [--set0 SPEC]   descriptor set 0 with these bindings, e.g. 0:ssbo,1:texture,2:sampler,3:ubo
 *                       (kinds ssbo, ubo, texture = SAMPLED_IMAGE, sampler; "x4" after a kind = an
 *                       array of 4), for comparing ariel-shaderc's descriptor lowering with RADV's
 *   ... [--vertex-binding B:STRIDE ...] [--vertex-attrib LOC:B:FORMAT:OFFSET[:instance] ...]
 *                       a static vertex input state (VkVertexInputBindingDescription, vertex rate,
 *                       or instance rate for a binding whose attributes say ":instance";
 *                       VkVertexInputAttributeDescription with the VK_FORMAT_ name minus the
 *                       prefix), the same options as ariel_shaderc (Phase 3 step 5)
 *
 * Creates ONE pipeline from SPIR-V and prints, through
 * VK_KHR_pipeline_executable_properties, the statistics RADV reports (SGPRs,
 * VGPRs, code size, ...) and its internal representations (ACO IR, disassembly).
 * Nothing is ever submitted: no queue, no command buffer, no memory allocation.
 *
 * Runs on the board's real RADV (Phase 4 plan: "pipeline creation only, no
 * submission") or offline on a fake GPU, with the pinned Mesa of
 * docker/mesa/Dockerfile and the AMDGPU drm-shim:
 *
 *   LD_PRELOAD=$ARIEL_DRM_SHIM AMDGPU_GPU_ID=navi10 aco_probe fill.spv --device RADV
 *
 * Sources: Vulkan spec, VK_KHR_pipeline_executable_properties (vkGetPipelineExecutable
 * PropertiesKHR / StatisticsKHR / InternalRepresentationsKHR, two-call idiom for the
 * IR text); push constants: one 16-byte range (fill.comp: uint64 dst, uint value).
 * Graphics: Vulkan 1.3 dynamic rendering, one R8G8B8A8_UNORM color attachment, the vertex
 * input given (none by default), triangle list, no culling, blending off, 1 sample, dynamic viewport/scissor; one
 * 32-byte push-constant range for both stages (tests/graphics/tri.vert: 24 bytes, tri.frag: 16).
 * RADV_DEBUG=nongg selects RADV's legacy VS path (radv_physical_device.c use_ngg).
 *
 * Exit codes: 0 ok, 1 setup error, 2 no matching device, 3 pipeline creation failed.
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

static void print_stat(const VkPipelineExecutableStatisticKHR *s)
{
	printf("[stat] %-28s ", s->name);
	switch (s->format) {
	case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_BOOL32_KHR:  printf("%s", s->value.b32 ? "true" : "false"); break;
	case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_INT64_KHR:   printf("%lld", (long long)s->value.i64); break;
	case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_UINT64_KHR:  printf("%llu", (unsigned long long)s->value.u64); break;
	case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_FLOAT64_KHR: printf("%g", s->value.f64); break;
	default: printf("?"); break;
	}
	printf("   (%s)\n", s->description);
}

/* The formats ariel_shaderc accepts for vertex attributes (32-bit channels). */
static const struct { const char *name; VkFormat f; } vtx_formats[] = {
	{ "R32_SFLOAT", VK_FORMAT_R32_SFLOAT }, { "R32G32_SFLOAT", VK_FORMAT_R32G32_SFLOAT },
	{ "R32G32B32_SFLOAT", VK_FORMAT_R32G32B32_SFLOAT }, { "R32G32B32A32_SFLOAT", VK_FORMAT_R32G32B32A32_SFLOAT },
	{ "R32_UINT", VK_FORMAT_R32_UINT }, { "R32G32_UINT", VK_FORMAT_R32G32_UINT },
	{ "R32G32B32_UINT", VK_FORMAT_R32G32B32_UINT }, { "R32G32B32A32_UINT", VK_FORMAT_R32G32B32A32_UINT },
	{ "R32_SINT", VK_FORMAT_R32_SINT }, { "R32G32_SINT", VK_FORMAT_R32G32_SINT },
	{ "R32G32B32_SINT", VK_FORMAT_R32G32B32_SINT }, { "R32G32B32A32_SINT", VK_FORMAT_R32G32B32A32_SINT },
};

int main(int argc, char **argv)
{
	const char *spv_path = NULL, *fs_path = NULL, *want_dev = "RADV", *want_ir = NULL, *set0 = NULL;
	bool bad = false;
	VkVertexInputBindingDescription vb[16];
	VkVertexInputAttributeDescription va[16];
	uint32_t nvb = 0, nva = 0, inst_bindings = 0, inst_locs = 0;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--vertex-binding") && i + 1 < argc) {
			unsigned b, stride;
			if (nvb == 16 || sscanf(argv[++i], "%u:%u", &b, &stride) != 2) {
				fprintf(stderr, "[error] --vertex-binding %s: B:STRIDE, at most 16\n", argv[i]);
				return 1;
			}
			vb[nvb++] = (VkVertexInputBindingDescription){ .binding = b, .stride = stride,
								       .inputRate = VK_VERTEX_INPUT_RATE_VERTEX };
		} else if (!strcmp(argv[i], "--vertex-attrib") && i + 1 < argc) {
			unsigned loc, b, off, k = 0;
			char name[32];
			int used = -1;
			if (nva == 16 || sscanf(argv[++i], "%u:%u:%31[A-Z0-9_]:%u%n", &loc, &b, name, &off, &used) != 4 ||
			    used < 0 || (argv[i][used] && strcmp(argv[i] + used, ":instance") && strcmp(argv[i] + used, ":vertex"))) {
				fprintf(stderr, "[error] --vertex-attrib %s: LOC:B:FORMAT:OFFSET[:vertex|:instance], at most 16\n",
					argv[i]);
				return 1;
			}
			/* ":instance": the attribute's binding at VK_VERTEX_INPUT_RATE_INSTANCE (Vulkan's rate is
			 * per binding: every attribute of that binding then needs it; checked below) */
			if (!strcmp(argv[i] + used, ":instance"))
				inst_bindings |= 1u << (b & 31), inst_locs |= 1u << (loc & 31);
			while (k < sizeof vtx_formats / sizeof vtx_formats[0] && strcmp(vtx_formats[k].name, name))
				k++;
			if (k == sizeof vtx_formats / sizeof vtx_formats[0]) {
				fprintf(stderr, "[error] --vertex-attrib: format %s not in the list\n", name);
				return 1;
			}
			va[nva++] = (VkVertexInputAttributeDescription){ .location = loc, .binding = b,
									 .format = vtx_formats[k].f, .offset = off };
		} else if (!strcmp(argv[i], "--device") && i + 1 < argc)
			want_dev = argv[++i];
		else if (!strcmp(argv[i], "--ir") && i + 1 < argc)
			want_ir = argv[++i];
		else if (!strcmp(argv[i], "--set0") && i + 1 < argc)
			set0 = argv[++i];
		else if (!spv_path && argv[i][0] != '-')
			spv_path = argv[i];
		else if (!fs_path && argv[i][0] != '-')
			fs_path = argv[i];
		else
			bad = true;
	}
	if (!spv_path || bad) {
		printf("usage: %s shader.spv | vs.spv fs.spv [--device SUBSTRING] [--ir NAME] [--set0 SPEC] "
		       "[--vertex-binding B:STRIDE] [--vertex-attrib LOC:B:FORMAT:OFFSET[:instance]]\n", argv[0]);
		return 1;
	}
	for (uint32_t j = 0; j < nvb; j++)
		if (inst_bindings & (1u << (vb[j].binding & 31)))
			vb[j].inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;
	for (uint32_t j = 0; j < nva; j++)
		if (!!(inst_bindings & (1u << (va[j].binding & 31))) != !!(inst_locs & (1u << (va[j].location & 31)))) {
			fprintf(stderr, "[error] binding %u mixes vertex and instance rates: Vulkan's rate is per binding "
				"(use two bindings on one buffer)\n", va[j].binding);
			return 1;
		}
	size_t spv_size = 0, fs_size = 0;
	uint32_t *spv = read_file(spv_path, &spv_size), *fs_spv = fs_path ? read_file(fs_path, &fs_size) : NULL;
	if (!spv || (fs_path && !fs_spv)) {
		fprintf(stderr, "[error] cannot read %s (or size not a multiple of 4)\n", spv ? fs_path : spv_path);
		return 1;
	}

	int rc = 1;
	VkInstance inst = VK_NULL_HANDLE;
	VkDevice dev = VK_NULL_HANDLE;
	VkShaderModule mod = VK_NULL_HANDLE, fs_mod = VK_NULL_HANDLE;
	VkPipelineLayout layout = VK_NULL_HANDLE;
	VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
	VkPipeline pipe = VK_NULL_HANDLE;
	VkPhysicalDevice *pds = NULL;

	VkApplicationInfo app = {
		.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
		.pApplicationName = "ariel-aco-probe",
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
		printf("[dev] %u: %s (driver version 0x%x)%s\n", i, p.deviceName, p.driverVersion,
		       match && !pd ? "  <- selected" : "");
		if (match && !pd)
			pd = pds[i];
	}
	if (!pd) {
		fprintf(stderr, "[error] no device whose name contains \"%s\"\n", want_dev);
		rc = 2;
		goto out;
	}
	VkPhysicalDeviceDriverProperties drv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
	VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drv };
	vkGetPhysicalDeviceProperties2(pd, &p2);
	printf("[dev] driver: %s %s\n", drv.driverName, drv.driverInfo);

	/* A compute-capable queue family is required to create a device, even if never used. */
	uint32_t nqf = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(pd, &nqf, NULL);
	VkQueueFamilyProperties qf[16];
	if (nqf > 16)
		nqf = 16;
	vkGetPhysicalDeviceQueueFamilyProperties(pd, &nqf, qf);
	uint32_t qfi = UINT32_MAX;
	for (uint32_t i = 0; i < nqf && qfi == UINT32_MAX; i++)
		if (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT)
			qfi = i;
	if (qfi == UINT32_MAX) {
		fprintf(stderr, "[error] no compute queue family\n");
		goto out;
	}
	float prio = 1.0f;
	VkDeviceQueueCreateInfo qci = {
		.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
		.queueFamilyIndex = qfi, .queueCount = 1, .pQueuePriorities = &prio,
	};
	VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR pep = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR,
		.pipelineExecutableInfo = VK_TRUE,
	};
	VkPhysicalDeviceVulkan13Features v13 = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
		.pNext = &pep, .dynamicRendering = VK_TRUE,
	};
	VkPhysicalDeviceVulkan12Features v12 = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
		.pNext = &v13, .bufferDeviceAddress = VK_TRUE,
	};
	VkPhysicalDeviceFeatures2 f2 = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
		.pNext = &v12, .features = { .shaderInt64 = VK_TRUE },
	};
	const char *exts[] = { VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME };
	VkDeviceCreateInfo dci = {
		.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f2,
		.queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
		.enabledExtensionCount = 1, .ppEnabledExtensionNames = exts,
	};
	CHECK(vkCreateDevice(pd, &dci, NULL, &dev), 1);

	PFN_vkGetPipelineExecutablePropertiesKHR get_props =
		(PFN_vkGetPipelineExecutablePropertiesKHR)vkGetDeviceProcAddr(dev, "vkGetPipelineExecutablePropertiesKHR");
	PFN_vkGetPipelineExecutableStatisticsKHR get_stats =
		(PFN_vkGetPipelineExecutableStatisticsKHR)vkGetDeviceProcAddr(dev, "vkGetPipelineExecutableStatisticsKHR");
	PFN_vkGetPipelineExecutableInternalRepresentationsKHR get_irs =
		(PFN_vkGetPipelineExecutableInternalRepresentationsKHR)vkGetDeviceProcAddr(
			dev, "vkGetPipelineExecutableInternalRepresentationsKHR");
	if (!get_props || !get_stats || !get_irs) {
		fprintf(stderr, "[error] VK_KHR_pipeline_executable_properties entry points missing\n");
		goto out;
	}

	VkShaderModuleCreateInfo smci = {
		.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = spv_size, .pCode = spv,
	};
	CHECK(vkCreateShaderModule(dev, &smci, NULL, &mod), 3);
	if (fs_spv) {
		VkShaderModuleCreateInfo fci = {
			.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = fs_size, .pCode = fs_spv,
		};
		CHECK(vkCreateShaderModule(dev, &fci, NULL, &fs_mod), 3);
	}
	VkPushConstantRange pcr = {
		.stageFlags = fs_spv ? VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_COMPUTE_BIT,
		.offset = 0, .size = fs_spv ? 32 : 16,
	};
	VkPipelineLayoutCreateInfo plci = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.pushConstantRangeCount = 1, .pPushConstantRanges = &pcr,
	};
	if (set0) {
		VkDescriptorSetLayoutBinding b[16];
		unsigned nb = 0;
		const char *q = set0;
		while (*q && nb < 16) {
			unsigned bi = 0, cnt = 1;
			char kind[16] = "";
			int used = 0;
			if (sscanf(q, "%u:%15[a-z]%n", &bi, kind, &used) != 2) {
				fprintf(stderr, "[error] --set0: cannot parse '%s'\n", q);
				goto out;
			}
			q += used;
			/* "texturex2": %[a-z] also takes the 'x' of the count, so split it off here
			 * (no kind name ends in 'x'). */
			size_t kl = strlen(kind);
			if (kl > 1 && kind[kl - 1] == 'x' && *q >= '0' && *q <= '9') {
				kind[kl - 1] = '\0';
				cnt = (unsigned)strtoul(q, (char **)&q, 10);
			}
			if (*q && *q != ',') {
				fprintf(stderr, "[error] --set0: unexpected '%s'\n", q);
				goto out;
			}
			VkDescriptorType t = !strcmp(kind, "ssbo") ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER :
					     !strcmp(kind, "ubo") ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER :
					     !strcmp(kind, "texture") ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE :
					     !strcmp(kind, "sampler") ? VK_DESCRIPTOR_TYPE_SAMPLER : VK_DESCRIPTOR_TYPE_MAX_ENUM;
			if (t == VK_DESCRIPTOR_TYPE_MAX_ENUM || !cnt) {
				fprintf(stderr, "[error] --set0: kind '%s' (ssbo, ubo, texture, sampler), count %u\n", kind, cnt);
				goto out;
			}
			b[nb++] = (VkDescriptorSetLayoutBinding){ .binding = bi, .descriptorType = t, .descriptorCount = cnt,
								  .stageFlags = pcr.stageFlags };
			if (*q == ',')
				q++;
		}
		VkDescriptorSetLayoutCreateInfo dslci = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = nb, .pBindings = b,
		};
		CHECK(vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl), 1);
		plci.setLayoutCount = 1;
		plci.pSetLayouts = &dsl;
		printf("[set0] %u bindings: %s\n", nb, set0);
	}
	CHECK(vkCreatePipelineLayout(dev, &plci, NULL, &layout), 1);
	VkComputePipelineCreateInfo cpci = {
		.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
		.flags = VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR |
			 VK_PIPELINE_CREATE_CAPTURE_INTERNAL_REPRESENTATIONS_BIT_KHR,
		.stage = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = mod, .pName = "main",
		},
		.layout = layout,
	};
	if (!fs_spv) {
		CHECK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe), 3);
	} else {
		VkPipelineShaderStageCreateInfo stages[2] = {
			{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			  .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = mod, .pName = "main" },
			{ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			  .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs_mod, .pName = "main" },
		};
		VkPipelineVertexInputStateCreateInfo vi = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
			.vertexBindingDescriptionCount = nvb, .pVertexBindingDescriptions = vb,
			.vertexAttributeDescriptionCount = nva, .pVertexAttributeDescriptions = va,
		};
		if (nvb || nva)
			printf("[vi] %u bindings, %u attributes\n", nvb, nva);
		VkPipelineInputAssemblyStateCreateInfo ia = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
			.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
		};
		VkPipelineViewportStateCreateInfo vp = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1,
		};
		VkPipelineRasterizationStateCreateInfo rs = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
			.polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE,
			.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f,
		};
		VkPipelineMultisampleStateCreateInfo ms = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
			.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
		};
		VkPipelineColorBlendAttachmentState att = { .colorWriteMask = 0xF };
		VkPipelineColorBlendStateCreateInfo cb = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
			.attachmentCount = 1, .pAttachments = &att,
		};
		VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
		VkPipelineDynamicStateCreateInfo ds = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn,
		};
		VkFormat color_fmt = VK_FORMAT_R8G8B8A8_UNORM;
		VkPipelineRenderingCreateInfo ri = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
			.colorAttachmentCount = 1, .pColorAttachmentFormats = &color_fmt,
		};
		VkGraphicsPipelineCreateInfo gpci = {
			.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri,
			.flags = cpci.flags, .stageCount = 2, .pStages = stages,
			.pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp,
			.pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb,
			.pDynamicState = &ds, .layout = layout,
		};
		CHECK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe), 3);
	}

	VkPipelineInfoKHR pinfo = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR, .pipeline = pipe };
	uint32_t nexe = 0;
	CHECK(get_props(dev, &pinfo, &nexe, NULL), 1);
	VkPipelineExecutablePropertiesKHR exe[8];
	if (nexe > 8)
		nexe = 8;
	for (uint32_t i = 0; i < nexe; i++)
		exe[i] = (VkPipelineExecutablePropertiesKHR){ .sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR };
	CHECK(get_props(dev, &pinfo, &nexe, exe), 1);
	for (uint32_t e = 0; e < nexe; e++) {
		printf("[exe] %u: %s - %s (subgroup size %u)\n", e, exe[e].name, exe[e].description, exe[e].subgroupSize);
		VkPipelineExecutableInfoKHR einfo = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR, .pipeline = pipe, .executableIndex = e,
		};
		uint32_t nst = 0;
		CHECK(get_stats(dev, &einfo, &nst, NULL), 1);
		VkPipelineExecutableStatisticKHR st[64];
		if (nst > 64)
			nst = 64;
		for (uint32_t i = 0; i < nst; i++)
			st[i] = (VkPipelineExecutableStatisticKHR){ .sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR };
		CHECK(get_stats(dev, &einfo, &nst, st), 1);
		for (uint32_t i = 0; i < nst; i++)
			print_stat(&st[i]);

		uint32_t nir = 0;
		CHECK(get_irs(dev, &einfo, &nir, NULL), 1);
		VkPipelineExecutableInternalRepresentationKHR ir[16];
		if (nir > 16)
			nir = 16;
		for (uint32_t i = 0; i < nir; i++)
			ir[i] = (VkPipelineExecutableInternalRepresentationKHR){
				.sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INTERNAL_REPRESENTATION_KHR };
		CHECK(get_irs(dev, &einfo, &nir, ir), 1);          /* first call: names and sizes */
		for (uint32_t i = 0; i < nir; i++) {
			ir[i].pData = calloc(1, ir[i].dataSize + 1);
			if (!ir[i].pData)
				goto out;
		}
		VkResult r = get_irs(dev, &einfo, &nir, ir);       /* second call: the text */
		for (uint32_t i = 0; i < nir; i++) {
			bool show = !want_ir || strstr(ir[i].name, want_ir);
			printf("[ir] %u: %s - %s (%zu bytes)%s\n", i, ir[i].name, ir[i].description, ir[i].dataSize,
			       show ? "" : " (not shown)");
			if (show && ir[i].isText)
				printf("%s\n[ir] end of %s\n", (const char *)ir[i].pData, ir[i].name);
			free(ir[i].pData);
		}
		if (r != VK_SUCCESS) {
			fprintf(stderr, "[error] reading internal representations = %d\n", (int)r);
			goto out;
		}
	}
	printf("[ok] pipeline created and inspected; nothing submitted\n");
	rc = 0;

out:
	if (pipe)
		vkDestroyPipeline(dev, pipe, NULL);
	if (layout)
		vkDestroyPipelineLayout(dev, layout, NULL);
	if (dsl)
		vkDestroyDescriptorSetLayout(dev, dsl, NULL);
	if (mod)
		vkDestroyShaderModule(dev, mod, NULL);
	if (fs_mod)
		vkDestroyShaderModule(dev, fs_mod, NULL);
	if (dev)
		vkDestroyDevice(dev, NULL);
	if (inst)
		vkDestroyInstance(inst, NULL);
	free(pds);
	free(spv);
	free(fs_spv);
	printf("[end] exit code %d\n", rc);
	return rc;
}
