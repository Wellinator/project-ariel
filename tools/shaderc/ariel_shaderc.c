// SPDX-License-Identifier: MIT
/*
 * Project Ariel - ariel-shaderc: SPIR-V compute, vertex or fragment shader -> GFX10 code with
 * ACO, in the SDK's own user-SGPR ABI. Offline: no GPU, no Vulkan, no drm-shim. The stage comes
 * from the SPIR-V entry point's execution model.
 *
 * Graphics (see "Graphics" below): the vertex shader and the PS. A vertex shader is compiled for
 * the NGG path by default, the PS5's geometry path (RADV with RADV_DEBUG=nonggc); --legacy-vs
 * compiles it for the legacy hardware VS (RADV_DEBUG=nongg), the bring-up path of Phase 3.
 *
 *   ariel_shaderc in.spv --out-bin X.bin --out-json X.json [--target gfx1013|navi10]
 *                        [--cu | --wgp] [--name NAME] [--entry main] [--print-nir]
 *                        [--legacy-vs | --ngg-subgroup 64|128 | --ngg-radv]
 *   then: tools/asb_pack.py --code X.bin --meta X.json --out X.asb
 *
 * Built against the pinned Mesa in ariel-mesa (docker/mesa/), linking Mesa's own static
 * libraries (vtn, nir, aco, amd_common). Parts are Mesa's code, copied or reduced (the notice: this
 * file's end). The NIR passes are a faithful subset of RADV's for compute, Mesa 26.2.6, order and options kept:
 *   [R-S2N]  radv_shader.c  radv_shader_spirv_to_nir()
 *   [R-CS]   radv_pipeline_compute.c radv_compile_cs() (indirect derefs, second optimize)
 *   [R-OPT]  radv_shader.c  radv_optimize_nir(), radv_optimize_nir_algebraic()
 *   [R-PP]   radv_pipeline.c radv_postprocess_nir()
 *   [R-ARGS] radv_shader_args.c (compute: inline push constants, workgroup ids, local ids)
 *   [R-ASM]  radv_shader.c  radv_shader_nir_to_asm(), radv_aco_fill_compiler_options()
 *   [R-CFG]  radv_shader.c  radv_postprocess_binary_config() (compute RSRC1/2)
 *   [R-WGP]  radv_shader.c  radv_should_use_wgp_mode(): compute without LDS uses WGP mode
 *
 * The only part that is ours is the ABI (tests/compute/README.md, .asb v2):
 *   - the push-constant block IS the argument block; push dword i -> user SGPR s<i>
 *     (RADV's inline push constants, without RADV's ring_offsets pair in s[0:1]);
 *   - then the workgroup ids that are used (TGID_X/Y/Z), then v0..v2 = local ids.
 * The target's compiler info comes from ac_fill_compiler_info() with the chip's family and
 * gfx level, plus the board's num_shader_visible_vgprs (1024, from amdgpu_dump_states; the
 * only kernel field it reads for compute, and equal to the GFX10 default). Fields for
 * graphics stages (hs_offchip_workgroup_dw_size) come with Phase 3.
 *
 * Shared memory (LDS): up to 64 KiB per workgroup; CU mode then, as RADV; the byte count
 * goes into the .json ("lds") and asb_pack.py encodes RSRC2.LDS_SIZE.
 *
 * Not supported yet (refused, with a message): descriptors (UBO/SSBO/images/samplers),
 * scratch, push constants with a dynamic offset, constant data
 * appended to the code, TG_SIZE (local_invocation_index lowered to it), num_workgroups,
 * variable workgroup size, wave32.
 *
 * Graphics, the RADV sources mirrored (Mesa 26.2.6):
 *   [R-GFE]  radv_shader.c radv_shader_spirv_to_nir(): sysvals to varyings, input attachments
 *            (FS), clip/cull merge, io vars to temporaries (VS/FS)
 *   [R-GIO]  radv_pipeline_graphics.c + nir/radv_nir_lower_io.c radv_nir_lower_io(), then I/O
 *            scalarized; FS: cse / copy_prop / dce
 *   [R-GPP]  radv_pipeline.c radv_postprocess_nir(): ac_nir_lower_legacy_vs (VS, parameters at
 *            [R-PARAM], no clip distances, no prim id), ac_nir_lower_ps_late (FS)
 *   [R-PARAM] radv_shader_info.c radv_set_vs_output_param(): parameter i = the i-th written
 *            generic location
 *   [R-FSLOC] radv_pipeline_graphics.c radv_fill_shader_info() -> ac_nir_assign_io_locations.c
 *            ac_nir_assign_fs_input_locations(): FS input i = the i-th read location
 *   [R-GARG] radv_shader_args.c: VS v0 = VertexID, v1 unused, v2 PrimID, v3 InstanceID (GFX10
 *            legacy VS); FS: prim_mask SGPR after the user SGPRs, then the PS input VGPRs
 *            compacted to SPI_PS_INPUT_ENA (ac_compact_ps_vgpr_args)
 *   [R-SPI]  radv_shader.c radv_compute_spi_ps_input(): PERSP_CENTER_ENA for smooth inputs; with
 *            none, LINE_STIPPLE_TEX_ENA (at least one PERSP/LINEAR/LINE_STIPPLE input must be enabled)
 *   [R-COL]  ac_shader_util.c ac_choose_spi_color_formats(): COLOR_8_8_8_8 UNORM -> FP16_ABGR
 *   [R-GCFG] radv_shader.c radv_postprocess_binary_config(): VS/PS RSRC1/2, VGPR_COMP_CNT
 *   [R-VSIN] nir/radv_nir_lower_vs_inputs.c (static vertex input, no prolog, no robustness):
 *            radv_nir_optimize_vs_inputs_to_const() before radv_nir_lower_io, radv_nir_lower_vs_inputs()
 *            after the VS sink; radv_pipeline_graphics.c radv_generate_graphics_state_key()
 *            vertex_binding_align; radv_shader_info.c gather_load_vs_input_info() vb_desc_usage_mask
 *   [R-VSARG] radv_shader_args.c declare_vs_specific_input_sgprs(): the vertex buffer table (only
 *            when attributes are fetched), then the base vertex, both before the descriptor set
 *   [R-LINK] radv_pipeline_graphics.c radv_graphics_shaders_link_varyings(), per stage only
 *            (nir_opt_undef, alignments; VS: nir_opt_vectorize_io of the inputs, holes allowed);
 *            nir_opt_varyings links two stages and is not run (one blob per stage)
 * Our ABI differences from RADV: no ring_offsets pair; the base vertex SGPR only when the VS reads
 * gl_VertexIndex or fetches attributes (RADV declares it for every legacy VS: sdk/PROPOSAL-cube.md 3A).
 *
 * Vertex input (Phase 3 step 5): --vertex-binding B:STRIDE and --vertex-attrib LOC:B:FORMAT:OFFSET,
 * the fields of VkVertexInputBindingDescription / VkVertexInputAttributeDescription, fixed at compile
 * time (the PS5 model: the fetch is part of the vertex shader). Formats with 32-bit channels only
 * (R32 .. R32G32B32A32, SFLOAT / UINT / SINT: RADV's untyped loads); bindings dense from 0, each read
 * by at least one attribute; every attribute read by the shader. The layout goes to the .json
 * ("vertex_input") and the .asb v5 section.
 * Instanced draws (sdk/PROPOSAL-instancing.md): an attribute with ":instance" is fetched at index
 * start instance + instance id (RADV's calc_vs_input_index_instance_rate(), divisor 1), per
 * attribute (the PS5 dword's flag, bit 26 in the .asb); gl_InstanceIndex is allowed. Either adds
 * the start-instance SGPR after the base vertex (kind start_instance, RADV's order) and loads the
 * instance id VGPR (ES_VGPR_COMP_CNT 3 / VGPR_COMP_CNT 3, RADV's values).
 *
 * The NGG vertex shader (the default for a VS; sdk/PROPOSAL-ngg.md): the PS5's geometry path. RADV
 * sources mirrored:
 *   [R-NGG]     radv_shader.c radv_lower_ngg() -> ac_nir_lower_ngg_nogs(): passthrough (no culling in
 *               the shader, no LDS), early primitive export; radv_shader_info.c
 *               radv_determine_ngg_settings()
 *   [R-NGGARG]  radv_shader_args.c declare_shader_args() (the NGG VS is declared as a merged GS: 8
 *               system SGPRs, user SGPRs from s8), declare_ngg_sgprs(), declare_vs_input_vgprs()
 *   [R-NGGINFO] radv_shader_info.c gfx10_get_ngg_info() -> ac_ngg_compute_subgroup_info(); RADV
 *               passes target_workgroup_size 128, the default here is 64 (--ngg-subgroup)
 *   [R-NGGCFG]  radv_shader.c radv_postprocess_binary_config(): RSRC1_GS / RSRC2_GS
 *   [R-NGGREG]  radv_shader.c radv_precompute_registers_hw_ngg(), radv_cmd_buffer.c
 *               radv_emit_hw_ngg() and radv_emit_vgt_shader_config_gfx6()
 * An NGG VS has RADV's argument layout exactly (the ring offsets are two of the system SGPRs), so its
 * code is compared with RADV's in order with no control layout. It is compiled for CU mode
 * (sdk/PROPOSAL-wgp-mode.md "Decision"); --wgp compiles it for WGP mode, RADV's rule.
 *
 * Exit codes: 0 ok, 1 usage / input, 2 the shader uses something not supported, 3 ACO failed.
 */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nir.h"
#include "nir_builder.h"
#include "nir_deref.h"
#include "nir_spirv.h"
#include "spirv_info.h"         /* struct spirv_capabilities (generated, build/src/compiler/spirv) */
#include "compiler/glsl_types.h"
#include "ac_binary.h"
#include "drm-uapi/amdgpu_drm.h"  /* struct drm_amdgpu_info_device (Mesa's copy of the uAPI) */
#include "ac_gpu_info.h"
#include "ac_shader_args.h"
#include "ac_shader_util.h"
#include "nir/ac_nir.h"
#include "sid.h"                /* S_0286CC_*, V_028714_* (register fields, Mesa's gfx headers) */
#include "util/format/u_format.h"
#include "aco_interface.h"

#define WAVE 64
#define NGG_SYSTEM_SGPRS 8u     /* radv_shader_args.c: "for merged shaders the user SGPRs start at 8" */

static const char *g_err;

static void die(int code, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	fprintf(stderr, "ariel_shaderc: ");
	vfprintf(stderr, fmt, ap);
	fprintf(stderr, "\n");
	va_end(ap);
	exit(code);
}

/* ---------------------------------------------------------------- [R-OPT] */
static void optimize_nir(nir_shader *shader)
{
	bool progress;
	NIR_PASS(_, shader, nir_lower_alu_width, NULL, NULL);       /* RADV: vectorize_vec2_16bit (no 16-bit here) */
	NIR_PASS(_, shader, nir_opt_fp_math_ctrl);
	struct set *skip = _mesa_pointer_set_create(NULL);
	do {
		progress = false;
		NIR_LOOP_PASS(progress, skip, shader, nir_split_array_vars, nir_var_function_temp);
		NIR_LOOP_PASS(progress, skip, shader, nir_shrink_vec_array_vars, nir_var_function_temp | nir_var_mem_shared);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_copy_prop_vars);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_dead_write_vars);
		NIR_LOOP_PASS(_, skip, shader, nir_lower_phis_to_scalar, ac_nir_lower_phis_to_scalar_cb, NULL);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_copy_prop);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_remove_phis);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_dce);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_dead_cf);
		bool opt_loop_progress = false;
		NIR_LOOP_PASS_NOT_IDEMPOTENT(opt_loop_progress, skip, shader, nir_opt_loop);
		if (opt_loop_progress) {
			progress = true;
			NIR_LOOP_PASS(progress, skip, shader, nir_opt_copy_prop);
			NIR_LOOP_PASS(progress, skip, shader, nir_opt_remove_phis);
			NIR_LOOP_PASS(progress, skip, shader, nir_opt_dce);
		}
		NIR_LOOP_PASS_NOT_IDEMPOTENT(progress, skip, shader, nir_opt_if, nir_opt_if_optimize_phi_true_false);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_cse);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_uub, &(nir_opt_uub_options){0});
		nir_opt_peephole_select_options psel = {
			.limit = 8, .indirect_load_ok = true, .expensive_alu_ok = true, .discard_ok = true,
		};
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_peephole_select, &psel);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_constant_folding);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_intrinsics);
		NIR_LOOP_PASS_NOT_IDEMPOTENT(progress, skip, shader, nir_opt_algebraic);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_phi_to_bool);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_phi_precision);
		NIR_LOOP_PASS(progress, skip, shader, nir_opt_undef);
		if (shader->options->max_unroll_iterations) {
			bool unroll = false;
			NIR_LOOP_PASS_NOT_IDEMPOTENT(unroll, skip, shader, nir_opt_loop_unroll);
			if (unroll) {
				progress = true;
				NIR_LOOP_PASS(progress, skip, shader, nir_opt_remove_phis);
			}
		}
	} while (progress);
	_mesa_set_destroy(skip, NULL);
	NIR_PASS(progress, shader, nir_opt_shrink_vectors, true);
	NIR_PASS(progress, shader, nir_remove_dead_variables,
		 nir_var_function_temp | nir_var_shader_in | nir_var_shader_out | nir_var_mem_shared, NULL);
	NIR_PASS(progress, shader, nir_opt_move, nir_move_load_ubo);
	nir_shader_gather_info(shader, nir_shader_get_entrypoint(shader));
}

static void optimize_algebraic(nir_shader *nir, enum amd_gfx_level gfx_level)
{
	/* radv_optimize_nir_algebraic_early */
	bool progress = true, had_fp_math_ctrl = false;
	while (progress) {
		progress = false;
		NIR_PASS(_, nir, nir_opt_copy_prop);
		NIR_PASS(_, nir, nir_opt_dce);
		NIR_PASS(_, nir, nir_opt_constant_folding);
		NIR_PASS(_, nir, nir_opt_cse);
		nir_opt_peephole_select_options psel = {
			.limit = 8, .indirect_load_ok = true, .expensive_alu_ok = true, .discard_ok = true,
		};
		NIR_PASS(progress, nir, nir_opt_peephole_select, &psel);
		NIR_PASS(_, nir, nir_opt_undef);
		NIR_PASS(_, nir, nir_opt_phi_to_bool);
		NIR_PASS(_, nir, nir_opt_generate_bfi);
		NIR_PASS(progress, nir, nir_opt_remove_phis);
		NIR_PASS(progress, nir, nir_opt_dead_cf);
		NIR_PASS(progress, nir, nir_opt_algebraic);
		if (!had_fp_math_ctrl) {
			NIR_PASS(progress, nir, nir_opt_fp_math_ctrl);
			had_fp_math_ctrl = true;
		}
	}
	/* opt_offsets: compute always passes true [R-PP] */
	const nir_opt_offsets_options offset_options = {
		.uniform_max = 0, .buffer_max = ~0, .shared_max = UINT16_MAX, .shared_atomic_max = UINT16_MAX,
		.allow_offset_wrap_cb = ac_nir_allow_offset_wrap_cb, .cb_data = &gfx_level,
	};
	NIR_PASS(_, nir, nir_opt_offsets, &offset_options);
	NIR_PASS(_, nir, nir_opt_mqsad);                 /* opt_mqsad = gfx_level >= GFX8 */
	/* radv_optimize_nir_algebraic_late */
	NIR_PASS(_, nir, nir_opt_reassociate_for_fma);
	bool more = true;
	struct set *skip = _mesa_pointer_set_create(NULL);
	while (more) {
		more = false;
		NIR_LOOP_PASS_NOT_IDEMPOTENT(more, skip, nir, nir_opt_algebraic_late);
		NIR_LOOP_PASS(_, skip, nir, nir_opt_constant_folding);
		NIR_LOOP_PASS(_, skip, nir, nir_opt_copy_prop);
		NIR_LOOP_PASS(_, skip, nir, nir_opt_dce);
		NIR_LOOP_PASS(_, skip, nir, nir_opt_cse);
	}
	_mesa_set_destroy(skip, NULL);
}

/* radv_shader.c shared_var_info(): layout of shared variables (scalars/vectors only, after splitting) */
static void shared_var_info(const struct glsl_type *type, unsigned *size, unsigned *align)
{
	assert(glsl_type_is_vector_or_scalar(type));
	uint32_t comp_size = glsl_type_is_boolean(type) ? 4 : glsl_get_bit_size(type) / 8;
	unsigned length = glsl_get_vector_elements(type);
	*size = comp_size * length, *align = comp_size;
}

/* ACO's instruction selection expects every variable access lowered (RADV guarantees it).
 * If one is left, ACO reports an isel error through program->debug.output, which nothing sets
 * outside RADV's tests (aco_interface.cpp): a crash, not a message. So refuse it here: a deref
 * reaching this point means a RADV pass is missing from this tool. */
static bool find_deref(nir_builder *b, nir_instr *instr, void *data)
{
	if (instr->type == nir_instr_type_deref) {
		*(nir_variable_mode *)data |= nir_instr_as_deref(instr)->modes;
		return false;
	}
	return false;
}

/* ---------------------------------------------------------------- what the shader uses */
struct usage {
	unsigned push_bytes;            /* end of the highest push-constant load */
	unsigned wg_id_mask;            /* workgroup id components read */
	unsigned local_id_mask;         /* local invocation id components read */
};

static bool scan_usage(nir_builder *b, nir_intrinsic_instr *in, void *data)
{
	struct usage *u = data;
	switch (in->intrinsic) {
	case nir_intrinsic_load_push_constant: {
		if (!nir_src_is_const(in->src[0])) {
			g_err = "push constant loaded with a dynamic offset (not supported yet)";
			return false;
		}
		unsigned off = nir_intrinsic_base(in) + nir_src_as_uint(in->src[0]);
		unsigned end = off + in->def.num_components * in->def.bit_size / 8;
		if (off % 4 || in->def.bit_size < 32)
			g_err = "push constant load not dword aligned or smaller than 32 bits (not supported yet)";
		if (end > u->push_bytes)
			u->push_bytes = end;
		return false;
	}
	case nir_intrinsic_load_workgroup_id:
		u->wg_id_mask |= nir_def_components_read(&in->def);
		return false;
	case nir_intrinsic_load_local_invocation_id:
		u->local_id_mask |= nir_def_components_read(&in->def);
		return false;
	case nir_intrinsic_load_num_workgroups:
		g_err = "gl_NumWorkGroups (not supported yet)";
		return false;
	case nir_intrinsic_load_local_invocation_index:
	case nir_intrinsic_load_subgroup_id:
	case nir_intrinsic_load_num_subgroups:
		/* compute only: the NGG lowering reads the subgroup id and the invocation index itself
		 * (wave 0 sends gs_alloc_req), from merged_wave_info (ac_nir_lower_intrinsics_to_args) */
		if (b->shader->info.stage == MESA_SHADER_COMPUTE)
			g_err = "local invocation index / subgroup id (needs TG_SIZE; not supported yet)";
		return false;
	case nir_intrinsic_vulkan_resource_index:
	case nir_intrinsic_load_vulkan_descriptor:
		g_err = "internal: a descriptor access was not lowered";
		return false;
	default:
		return false;
	}
}

/* ---------------------------------------------------------------- our ABI */
struct abi_state {
	const struct ac_shader_args *args;
	unsigned push_dw;
};

/* load_push_constant (constant offset) -> the user SGPRs holding those dwords.
 * Same idea as RADV's inline push constants (radv_nir_lower_descriptors.c load_push_constant). */
static bool lower_push_constants(nir_builder *b, nir_intrinsic_instr *in, void *data)
{
	struct abi_state *st = data;
	if (in->intrinsic != nir_intrinsic_load_push_constant)
		return false;
	unsigned off = nir_intrinsic_base(in) + nir_src_as_uint(in->src[0]);
	unsigned n = in->def.num_components, bits = in->def.bit_size, dw = n * bits / 32;
	b->cursor = nir_before_instr(&in->instr);
	nir_def *d[NIR_MAX_VEC_COMPONENTS * 2];
	for (unsigned i = 0; i < dw; i++)
		d[i] = ac_nir_load_arg(b, st->args, st->args->inline_push_consts[off / 4 + i]);
	nir_def_replace(&in->def, nir_extract_bits(b, d, dw, 0, n, bits));
	return true;
}

/* ---------------------------------------------------------------- resource table (set 0) */
/* sdk/PROPOSAL-descriptors.md option A + addendum: one table per shader, reached through one
 * 32-bit user SGPR (s0) plus the constant address32_hi, laid out as RADV lays out descriptor set 0,
 * so the code equals RADV's for one set. Kinds and slot sizes = sdk/include/ariel/desc.h. */
#define BOARD_ADDRESS32_HI      0xffff8000u     /* [R-HI] */
enum { RES_BUFFER = 1, RES_IMAGE = 2, RES_SAMPLER = 3 };
static const char *const res_kind_name[] = { "", "buffer", "image", "sampler" };

struct res_binding {
	unsigned binding, kind, count, offset, size;    /* size = slot bytes per element */
};
struct res_layout {
	unsigned num, table_bytes;
	struct res_binding b[16];
};

static const struct res_binding *res_find(const struct res_layout *l, unsigned binding)
{
	for (unsigned i = 0; i < l->num; i++)
		if (l->b[i].binding == binding)
			return &l->b[i];
	return NULL;
}

/* Every resource variable of the shader -> one binding (set 0 only). Separate textures and
 * samplers as PSSL declares them (Texture2D + SamplerState); combined samplers, storage images
 * and texel buffers are refused for now. */
static void collect_resources(nir_shader *nir, struct res_layout *l)
{
	nir_foreach_variable_with_modes(var, nir, nir_var_mem_ssbo | nir_var_mem_ubo | nir_var_uniform | nir_var_image) {
		const struct glsl_type *t = glsl_without_array(var->type);
		unsigned kind;
		if (var->data.mode & (nir_var_mem_ssbo | nir_var_mem_ubo)) {
			kind = RES_BUFFER;
		} else if (glsl_type_is_image(t)) {
			die(2, "storage image '%s' (not supported yet: textures are read through a sampler)", var->name);
		} else if (glsl_type_is_texture(t)) {
			if (glsl_get_sampler_dim(t) != GLSL_SAMPLER_DIM_2D || glsl_sampler_type_is_array(t))
				die(2, "texture '%s': only non-array 2D textures are supported yet", var->name);
			kind = RES_IMAGE;
		} else if (glsl_type_is_bare_sampler(t)) {
			kind = RES_SAMPLER;
		} else if (glsl_type_is_sampler(t)) {
			die(2, "combined image sampler '%s' (sampler2D): declare a texture2D and a sampler, as PSSL does",
			    var->name);
		} else if (var->data.mode == nir_var_uniform) {
			continue;       /* not a resource */
		} else {
			die(2, "resource '%s' of an unsupported type", var->name);
		}
		if (var->data.descriptor_set != 0)
			die(2, "'%s' is in descriptor set %u: one resource table per shader (set 0)", var->name,
			    var->data.descriptor_set);
		if (res_find(l, var->data.binding))
			die(2, "binding %u used by two variables", var->data.binding);
		if (l->num == 16 || var->data.binding > 255)
			die(2, "more than 16 resource bindings, or binding %u > 255", var->data.binding);
		unsigned count = glsl_type_is_array(var->type) ? glsl_get_aoa_size(var->type) : 1;
		if (!count)
			die(2, "'%s': runtime-sized resource arrays are not supported", var->name);
		l->b[l->num++] = (struct res_binding){ var->data.binding, kind, count, 0,
						       kind == RES_IMAGE ? 64u : 16u };
	}
}

/* [R-SETL] radv_CreateDescriptorSetLayout(): bindings in binding order; two passes, the first
 * placing the bindings whose alignment is first_alignment (16 if the last binding's alignment is
 * 32, else 32), each at the running size aligned to its alignment; then size += count * size. */
static void layout_resources(struct res_layout *l)
{
	for (unsigned i = 1; i < l->num; i++)           /* sort by binding */
		for (unsigned j = i; j && l->b[j - 1].binding > l->b[j].binding; j--) {
			struct res_binding t = l->b[j];
			l->b[j] = l->b[j - 1];
			l->b[j - 1] = t;
		}
	if (!l->num)
		return;
	unsigned align_of[4] = { 0, 16, 32, 16 };       /* radv_descriptor_alignment() */
	unsigned first = align_of[l->b[l->num - 1].kind] == 32 ? 16 : 32;
	unsigned size = 0;
	for (unsigned pass = 0; pass < 2; pass++)
		for (unsigned i = 0; i < l->num; i++) {
			unsigned a = align_of[l->b[i].kind];
			if ((pass == 0 && a != first) || (pass == 1 && a == first))
				continue;
			size = (size + a - 1) & ~(a - 1);
			l->b[i].offset = size;
			size += l->b[i].count * l->b[i].size;
		}
	l->table_bytes = size;
	if (size > 65536)
		die(2, "resource table of %u bytes (at most 65536)", size);
}

/* [R-DESC] radv_nir_lower_descriptors.c, for one set held in one SGPR (no indirect sets, no dynamic
 * buffers, no inline uniform blocks, no descriptor heaps, no non-uniform access, no YCbCr). */
struct desc_state {
	const struct res_layout *l;
	struct ac_arg table;
	bool disable_tg4_trunc_coord;
};

static nir_def *convert_pointer_to_64_bit(nir_builder *b, nir_def *ptr)
{
	return nir_pack_64_2x32_split(b, ptr, nir_imm_int(b, BOARD_ADDRESS32_HI));
}

static nir_def *load_desc_ptr(nir_builder *b, struct desc_state *st)
{
	nir_def *res = nir_load_scalar_arg_amd(b, 1, .base = st->table.arg_index);
	nir_intrinsic_set_arg_num_lsb_zero(nir_def_as_intrinsic(res), 2);
	return res;
}

static void visit_vulkan_resource_index(nir_builder *b, struct desc_state *st, nir_intrinsic_instr *in)
{
	const struct res_binding *rb = res_find(st->l, nir_intrinsic_binding(in));
	if (nir_intrinsic_desc_set(in) != 0 || !rb || rb->kind != RES_BUFFER)
		die(3, "internal: resource index for set %u binding %u has no buffer binding", nir_intrinsic_desc_set(in),
		    nir_intrinsic_binding(in));
	nir_def *set_ptr = load_desc_ptr(b, st);
	nir_def *binding_ptr = nir_imul_imm_nuw(b, in->src[0].ssa, rb->size);
	binding_ptr = nir_iadd_nuw(b, binding_ptr, nir_imm_int(b, rb->offset));
	nir_def_replace(&in->def, nir_vec3(b, set_ptr, binding_ptr, nir_imm_int(b, rb->size)));
}

static void visit_vulkan_resource_reindex(nir_builder *b, nir_intrinsic_instr *in)
{
	nir_def *binding_ptr = nir_channel(b, in->src[0].ssa, 1);
	nir_def *stride = nir_channel(b, in->src[0].ssa, 2);
	nir_def *index = nir_imul_nuw(b, in->src[1].ssa, stride);
	binding_ptr = nir_iadd_nuw(b, binding_ptr, index);
	nir_def_replace(&in->def, nir_vector_insert_imm(b, in->src[0].ssa, binding_ptr, 1));
}

static nir_def *load_buffer_descriptor(nir_builder *b, nir_def *rsrc, unsigned access)
{
	if (access & ACCESS_NON_UNIFORM)
		die(2, "non-uniform buffer access (nonuniformEXT) is not supported yet");
	nir_def *desc_set = convert_pointer_to_64_bit(b, nir_channel(b, rsrc, 0));
	return ac_nir_load_smem(b, 4, desc_set, nir_channel(b, rsrc, 1), 4, 0);
}

static bool lower_descriptors_early_intrin(nir_builder *b, nir_intrinsic_instr *in, void *data)
{
	b->cursor = nir_before_instr(&in->instr);
	if (in->intrinsic != nir_intrinsic_load_ubo)
		return false;
	/* no inline uniform blocks: always a buffer descriptor */
	nir_src_rewrite(&in->src[0], load_buffer_descriptor(b, in->src[0].ssa, nir_intrinsic_access(in)));
	return true;
}

static nir_def *get_sampler_desc(nir_builder *b, struct desc_state *st, nir_deref_instr *deref, bool sampler,
				 bool non_uniform, nir_tex_instr *tex)
{
	if (non_uniform)
		die(2, "non-uniform texture / sampler access (nonuniformEXT) is not supported yet");
	nir_variable *var = nir_deref_instr_get_variable(deref);
	const struct res_binding *rb = var ? res_find(st->l, var->data.binding) : NULL;
	if (!var || var->data.descriptor_set != 0 || !rb || rb->kind != (sampler ? RES_SAMPLER : RES_IMAGE))
		die(3, "internal: %s deref without a matching binding", sampler ? "sampler" : "texture");
	nir_def *index = NULL;
	while (deref->deref_type != nir_deref_type_var) {
		unsigned array_size = MAX2(glsl_get_aoa_size(deref->type), 1) * rb->size;
		nir_def *tmp = nir_imul_imm_nuw(b, deref->arr.index.ssa, array_size);
		index = index ? nir_iadd_nuw(b, tmp, index) : tmp;
		deref = nir_deref_instr_parent(deref);
	}
	unsigned size = sampler ? 4 : 8;                /* AC_DESC_SAMPLER / AC_DESC_IMAGE, in dwords */
	nir_def *index_offset = index ? nir_iadd_imm_nuw(b, index, rb->offset) : nir_imm_int(b, rb->offset);
	nir_def *addr = convert_pointer_to_64_bit(b, load_desc_ptr(b, st));
	nir_def *desc = ac_nir_load_smem(b, size, addr, index_offset, size * 4u, 0);
	if (sampler && tex->op == nir_texop_tg4 && st->disable_tg4_trunc_coord) {
		/* tg4 always uses the linear-filtering truncation, even with a nearest sampler */
		nir_def *comp[4];
		for (unsigned i = 0; i < 4; i++)
			comp[i] = nir_channel(b, desc, i);
		comp[0] = nir_iand_imm(b, comp[0], C_008F30_TRUNC_COORD);
		return nir_vec(b, comp, 4);
	}
	return desc;
}

static bool lower_descriptors_tex(nir_builder *b, struct desc_state *st, nir_tex_instr *tex)
{
	b->cursor = nir_before_instr(&tex->instr);
	nir_deref_instr *texture_deref = NULL, *sampler_deref = NULL;
	for (unsigned i = 0; i < tex->num_srcs; i++) {
		switch (tex->src[i].src_type) {
		case nir_tex_src_texture_deref: texture_deref = nir_src_as_deref(tex->src[i].src); break;
		case nir_tex_src_sampler_deref: sampler_deref = nir_src_as_deref(tex->src[i].src); break;
		case nir_tex_src_plane:
		case nir_tex_src_sampler_handle:
		case nir_tex_src_texture_heap_offset:
		case nir_tex_src_sampler_heap_offset:
			die(2, "texture planes / bindless handles / descriptor heaps are not supported");
		default: break;
		}
	}
	if (!texture_deref || tex->sampler_dim == GLSL_SAMPLER_DIM_BUF || tex->op == nir_texop_fragment_mask_fetch_amd)
		die(2, "texel buffers / multisampled fetches are not supported yet");
	nir_def *image = get_sampler_desc(b, st, texture_deref, false, tex->texture_non_uniform, tex);
	nir_def *sampler = sampler_deref ? get_sampler_desc(b, st, sampler_deref, true, tex->sampler_non_uniform, tex)
					 : NULL;
	/* disable_aniso_single_level: only below GFX8 [R-DESC] */
	if (tex->op == nir_texop_descriptor_amd) {
		nir_def_replace(&tex->def, image);
		return true;
	}
	for (unsigned i = 0; i < tex->num_srcs; i++) {
		if (tex->src[i].src_type == nir_tex_src_texture_deref) {
			tex->src[i].src_type = nir_tex_src_texture_handle;
			nir_src_rewrite(&tex->src[i].src, image);
		} else if (tex->src[i].src_type == nir_tex_src_sampler_deref) {
			tex->src[i].src_type = nir_tex_src_sampler_handle;
			nir_src_rewrite(&tex->src[i].src, sampler);
		}
	}
	return true;
}

static bool lower_descriptors_instr(nir_builder *b, nir_instr *instr, void *data)
{
	struct desc_state *st = data;
	if (instr->type == nir_instr_type_tex)
		return lower_descriptors_tex(b, st, nir_instr_as_tex(instr));
	if (instr->type != nir_instr_type_intrinsic)
		return false;
	nir_intrinsic_instr *in = nir_instr_as_intrinsic(instr);
	b->cursor = nir_before_instr(&in->instr);
	switch (in->intrinsic) {
	case nir_intrinsic_vulkan_resource_index:
		visit_vulkan_resource_index(b, st, in);
		return true;
	case nir_intrinsic_vulkan_resource_reindex:
		visit_vulkan_resource_reindex(b, in);
		return true;
	case nir_intrinsic_load_vulkan_descriptor:
		if (nir_intrinsic_desc_type(in) == nir_descriptor_type_acceleration_structure)
			die(2, "acceleration structures are not supported");
		nir_def_rewrite_uses(&in->def, nir_vector_insert_imm(b, in->src[0].ssa, nir_imm_int(b, 0), 2));
		nir_instr_remove(&in->instr);
		return true;
	case nir_intrinsic_load_ssbo:
	case nir_intrinsic_ssbo_atomic:
	case nir_intrinsic_ssbo_atomic_swap:
		nir_src_rewrite(&in->src[0], load_buffer_descriptor(b, in->src[0].ssa, nir_intrinsic_access(in)));
		return true;
	case nir_intrinsic_store_ssbo:
		nir_src_rewrite(&in->src[1], load_buffer_descriptor(b, in->src[1].ssa, nir_intrinsic_access(in)));
		return true;
	case nir_intrinsic_ssbo_descriptor_amd: {
		if (nir_intrinsic_access(in) & ACCESS_NON_UNIFORM)
			die(2, "non-uniform buffer access (nonuniformEXT) is not supported yet");
		nir_def *ptr = convert_pointer_to_64_bit(b, nir_channel(b, in->src[0].ssa, 0));
		nir_def_replace(&in->def, ac_nir_load_smem(b, 4, ptr, nir_channel(b, in->src[0].ssa, 1), 4, 0));
		return true;
	}
	/* get_ssbo_size keeps the (set pointer, offset) pair, as in RADV: ACO loads the descriptor
	 * itself (aco_isel_helpers.cpp, with aco_compiler_options.address32_hi) */
	case nir_intrinsic_image_deref_load:
	case nir_intrinsic_image_deref_sparse_load:
	case nir_intrinsic_image_deref_store:
	case nir_intrinsic_image_deref_atomic:
	case nir_intrinsic_image_deref_atomic_swap:
	case nir_intrinsic_image_deref_size:
	case nir_intrinsic_image_deref_samples:
	case nir_intrinsic_image_deref_descriptor_amd:
		die(2, "storage images are not supported yet");
	default:
		return false;
	}
}

/* The .json user table and argument block for asb_pack.py, in SGPR order (RADV's [R-VSARG]):
 *   VS with attributes: the vertex buffer table's 64-bit address at argument offset 0 (one SGPR =
 *     its low half, kind vb_table32; the high half must be address32_hi);
 *   VS reading gl_VertexIndex or attributes: the base vertex (kind vertex_offset, one SGPR, not in
 *     the argument block: ariel_cmd_set_vertex_offset() writes it);
 *   a resource table: its 64-bit address at the next 8-byte offset (kind table32);
 *   then the push constants, one u32 each;
 *   NGG VS: ngg_lds_layout last (kind ngg_lds_layout, one SGPR, not in the argument block).
 * For an NGG VS the entries count from s8 (SPI_SHADER_USER_DATA_GS_0), else from s0.
 * Ends after "arg_align" (no trailing comma or newline). */
static void write_user(FILE *f, const struct res_layout *res, unsigned push_dw, bool uses_vb, bool uses_bv,
		       bool uses_si, bool ngg_lds_layout)
{
	unsigned base = 0, n = 0;
	if (uses_vb) {
		fprintf(f, "\n    { \"kind\": \"vb_table32\", \"arg\": 0 }");
		base += 8, n++;
	}
	if (uses_bv)
		fprintf(f, "%s\n    { \"kind\": \"vertex_offset\" }", n++ ? "," : "");
	if (uses_si)    /* not in the argument block: ariel_cmd_set_start_instance() writes it */
		fprintf(f, "%s\n    { \"kind\": \"start_instance\" }", n++ ? "," : "");
	if (res->num) {
		fprintf(f, "%s\n    { \"kind\": \"table32\", \"arg\": %u }", n++ ? "," : "", base);
		base += 8;
	}
	for (unsigned i = 0; i < push_dw; i++)
		fprintf(f, "%s\n    { \"kind\": \"u32\", \"arg\": %u }", n++ ? "," : "", base + i * 4);
	if (ngg_lds_layout)     /* not in the argument block: ariel_cmd_set_vs() writes it 0 [R-NGGARG] */
		fprintf(f, "%s\n    { \"kind\": \"ngg_lds_layout\" }", n++ ? "," : "");
	fprintf(f, "\n  ],\n  \"args\": %u,\n  \"arg_align\": %u", base + push_dw * 4,
		res->num || uses_vb ? 8 : 4);
	if (!res->num)
		return;
	fprintf(f, ",\n  \"resources\": {\n    \"address32_hi\": \"0x%08x\",\n    \"table_bytes\": %u,\n"
		   "    \"bindings\": [", BOARD_ADDRESS32_HI, res->table_bytes);
	for (unsigned i = 0; i < res->num; i++)
		fprintf(f, "%s\n      { \"binding\": %u, \"kind\": \"%s\", \"count\": %u, \"offset\": %u }", i ? "," : "",
			res->b[i].binding, res_kind_name[res->b[i].kind], res->b[i].count, res->b[i].offset);
	fprintf(f, "\n    ]\n  }");
}

/* ---------------------------------------------------------------- graphics helpers */
/* The stage of the entry point named `entry`: OpEntryPoint (opcode 15) = ExecutionModel, id,
 * literal name (SPIR-V spec 3.32.6; models: 0 Vertex, 4 Fragment, 5 GLCompute). */
static mesa_shader_stage spirv_stage(const uint32_t *w, size_t nw, const char *entry)
{
	for (size_t i = 5; i < nw;) {
		unsigned op = w[i] & 0xffff, len = w[i] >> 16;
		if (!len || i + len > nw)
			break;
		if (op == 15 && len >= 4 && !strncmp((const char *)&w[i + 3], entry, (len - 3) * 4)) {
			switch (w[i + 1]) {
			case 0: return MESA_SHADER_VERTEX;
			case 4: return MESA_SHADER_FRAGMENT;
			case 5: return MESA_SHADER_COMPUTE;
			default: die(2, "execution model %u (only vertex, fragment and compute)", w[i + 1]);
			}
		}
		i += len;
	}
	die(1, "no entry point named \"%s\"", entry);
	return MESA_SHADER_NONE;
}

/* radv_nir_lower_io.c type_size_vec4() */
static unsigned type_size_vec4(const struct glsl_type *type, bool bindless)
{
	return glsl_count_attribute_slots(type, false);
}

/* gl_VertexIndex = load_first_vertex + load_vertex_id_zero_base (nir_lower_system_values with
 * vertex_id_zero_based, ac_nir_set_options); load_first_vertex becomes the base vertex SGPR
 * (ac_nir_lower_intrinsics_to_args, args.base_vertex), as in RADV (sdk/PROPOSAL-cube.md 3A).
 * gl_InstanceIndex = load_instance_id + load_base_instance (nir_lower_system_values, no
 * instance_id_includes_base_index): the instance id VGPR (v8 on NGG) and the start instance SGPR
 * (args.start_instance), as RADV (sdk/PROPOSAL-instancing.md). Draw ids, primitive ids and
 * gl_BaseVertex are refused (gl_BaseInstance before the lowering, where it is still told apart).
 * This pass only looks: it records which of the three is read. */
struct vs_sysvals {
	bool first_vertex, instance_id, base_instance;
};
static bool scan_vs_sysvals(nir_builder *b, nir_intrinsic_instr *in, void *data)
{
	struct vs_sysvals *sv = data;
	switch (in->intrinsic) {
	case nir_intrinsic_load_first_vertex:
		sv->first_vertex = true;
		return false;
	case nir_intrinsic_load_instance_id:
		sv->instance_id = true;
		return false;
	case nir_intrinsic_load_base_instance:
		sv->base_instance = true;
		return false;
	case nir_intrinsic_load_base_vertex:
	case nir_intrinsic_load_draw_id:
	case nir_intrinsic_load_primitive_id:
	case nir_intrinsic_load_is_indexed_draw:
		g_err = "draw / primitive ids or gl_BaseVertex in the vertex shader (not supported yet)";
		return false;
	default:
		return false;
	}
}

/* ---------------------------------------------------------------- vertex input [R-VSIN] */
/* The formats of this step: 32-bit channels, untyped loads (can_use_untyped_load()). Names are
 * VkFormat's; values are the pipe formats RADV converts them to (radv_format_to_pipe_format). */
static const struct { const char *name; enum pipe_format pf; } vtx_formats[] = {
	{ "R32_SFLOAT", PIPE_FORMAT_R32_FLOAT }, { "R32G32_SFLOAT", PIPE_FORMAT_R32G32_FLOAT },
	{ "R32G32B32_SFLOAT", PIPE_FORMAT_R32G32B32_FLOAT }, { "R32G32B32A32_SFLOAT", PIPE_FORMAT_R32G32B32A32_FLOAT },
	{ "R32_UINT", PIPE_FORMAT_R32_UINT }, { "R32G32_UINT", PIPE_FORMAT_R32G32_UINT },
	{ "R32G32B32_UINT", PIPE_FORMAT_R32G32B32_UINT }, { "R32G32B32A32_UINT", PIPE_FORMAT_R32G32B32A32_UINT },
	{ "R32_SINT", PIPE_FORMAT_R32_SINT }, { "R32G32_SINT", PIPE_FORMAT_R32G32_SINT },
	{ "R32G32B32_SINT", PIPE_FORMAT_R32G32B32_SINT }, { "R32G32B32A32_SINT", PIPE_FORMAT_R32G32B32A32_SINT },
};
#define VI_MAX_BINDINGS 16u     /* sdk ARIEL_VS_MAX_BINDINGS; RADV MAX_VBS is 32 */
#define VI_MAX_ATTRIBS  16u     /* sdk ARIEL_VS_MAX_ATTRIBS */
#define VI_MAX_STRIDE   2048u   /* radv_physical_device.c maxVertexInputBindingStride */
#define VI_MAX_OFFSET   4095u   /* the PS5 attribute dword's offset field [25:14] (docs/PS5-ALIGNMENT.md) */
#define VI_MAX_LOCATION 31u     /* its location field [31:27]; RADV MAX_VERTEX_ATTRIBS 32 */

struct vi_attrib {
	unsigned location, binding, offset, fmt;        /* fmt = index into vtx_formats */
	bool instance;                                  /* fetched by instance index (":instance") */
};
struct vi_state {
	unsigned num_bindings, num_attribs;
	int stride[VI_MAX_BINDINGS];                    /* -1: not declared */
	struct vi_attrib a[VI_MAX_ATTRIBS];             /* sorted by location once parsed */
	/* the radv_graphics_state_key.vi fields, by location / binding */
	uint32_t attributes_valid;
	uint32_t instance_rate_inputs;                  /* by location, divisor 1 (sdk/PROPOSAL-instancing.md 3A) */
	unsigned binding_of[32], offset_of[32];
	enum pipe_format format_of[32];
	unsigned vertex_binding_align[VI_MAX_BINDINGS];
	uint32_t vb_desc_usage_mask;                    /* bindings the shader reads */
	unsigned vb_arg;                                /* ac_arg index of the vertex buffer table */
	enum amd_gfx_level gfx_level;
};

static unsigned vi_format_bytes(unsigned fmt)
{
	return util_format_get_blocksize(vtx_formats[fmt].pf);
}

static void parse_vertex_binding(struct vi_state *vi, const char *s)
{
	unsigned b, stride;
	char end;
	if (sscanf(s, "%u:%u%c", &b, &stride, &end) != 2)
		die(1, "--vertex-binding %s: expected B:STRIDE", s);
	if (b >= VI_MAX_BINDINGS || vi->stride[b] >= 0)
		die(1, "--vertex-binding %s: binding 0..%u, each declared once", s, VI_MAX_BINDINGS - 1);
	if (stride > VI_MAX_STRIDE || stride % 4)
		die(2, "--vertex-binding %s: stride %u (a multiple of 4, at most %u: dword-aligned fetches only)", s,
		    stride, VI_MAX_STRIDE);
	vi->stride[b] = (int)stride;
	vi->num_bindings++;
}

static void parse_vertex_attrib(struct vi_state *vi, const char *s)
{
	unsigned loc, b, off;
	char name[32];
	int used = -1;
	if (sscanf(s, "%u:%u:%31[A-Z0-9_]:%u%n", &loc, &b, name, &off, &used) != 4 || used < 0 ||
	    (s[used] && strcmp(s + used, ":instance") && strcmp(s + used, ":vertex")))
		die(1, "--vertex-attrib %s: expected LOC:BINDING:FORMAT:OFFSET[:vertex|:instance]", s);
	const bool instance = !strcmp(s + used, ":instance");
	unsigned fmt = 0;
	while (fmt < ARRAY_SIZE(vtx_formats) && strcmp(vtx_formats[fmt].name, name))
		fmt++;
	if (fmt == ARRAY_SIZE(vtx_formats))
		die(2, "vertex format %s: only formats with 32-bit channels (R32 .. R32G32B32A32, SFLOAT / UINT / SINT: "
		       "untyped loads); 8 / 16-bit and packed formats need typed loads (not supported yet)", name);
	if (vi->num_attribs == VI_MAX_ATTRIBS || loc > VI_MAX_LOCATION)
		die(1, "--vertex-attrib %s: at most %u attributes, location 0..%u", s, VI_MAX_ATTRIBS, VI_MAX_LOCATION);
	for (unsigned i = 0; i < vi->num_attribs; i++)
		if (vi->a[i].location == loc)
			die(1, "--vertex-attrib %s: location %u given twice", s, loc);
	if (off % 4 || off > VI_MAX_OFFSET)
		die(2, "--vertex-attrib %s: offset %u (a multiple of 4, at most %u: dword-aligned fetches only)", s, off,
		    VI_MAX_OFFSET);
	vi->a[vi->num_attribs++] = (struct vi_attrib){ loc, b, off, fmt, instance };
}

/* After parsing: bindings dense from 0, each read by an attribute, attributes inside their stride
 * (stride 0: every vertex reads the same element); then the state key RADV would build. */
static void vi_finish(struct vi_state *vi)
{
	for (unsigned i = 1; i < vi->num_attribs; i++)  /* sort by location */
		for (unsigned j = i; j && vi->a[j - 1].location > vi->a[j].location; j--) {
			struct vi_attrib t = vi->a[j];
			vi->a[j] = vi->a[j - 1];
			vi->a[j - 1] = t;
		}
	for (unsigned b = 0; b < VI_MAX_BINDINGS; b++) {
		if ((b < vi->num_bindings) != (vi->stride[b] >= 0))
			die(1, "vertex bindings must be dense from 0 (binding %u %s)", b,
			    vi->stride[b] >= 0 ? "declared after a gap" : "missing");
		bool used = false;
		for (unsigned i = 0; i < vi->num_attribs; i++)
			used |= vi->a[i].binding == b;
		if (b < vi->num_bindings && !used)
			die(1, "vertex binding %u has no attribute", b);
	}
	for (unsigned i = 0; i < vi->num_attribs; i++) {
		const struct vi_attrib *a = &vi->a[i];
		if (a->binding >= vi->num_bindings)
			die(1, "vertex attribute %u: binding %u not declared (--vertex-binding)", a->location, a->binding);
		unsigned stride = (unsigned)vi->stride[a->binding];
		if (stride && a->offset + vi_format_bytes(a->fmt) > stride)
			die(1, "vertex attribute %u: [%u, +%u) outside the %u-byte stride of binding %u", a->location,
			    a->offset, vi_format_bytes(a->fmt), stride, a->binding);
		/* radv_generate_graphics_state_key(): attrib_align = chan_byte_size (element_size for
		 * packed formats); the binding's alignment grows to it when the offset is aligned */
		const struct ac_vtx_format_info *vtx = ac_get_vtx_format_info(vi->gfx_level, false, vtx_formats[a->fmt].pf);
		unsigned attrib_align = vtx->chan_byte_size ? vtx->chan_byte_size : vtx->element_size;
		vi->attributes_valid |= 1u << a->location;
		if (a->instance)
			vi->instance_rate_inputs |= 1u << a->location;
		vi->binding_of[a->location] = a->binding;
		vi->offset_of[a->location] = a->offset;
		vi->format_of[a->location] = vtx_formats[a->fmt].pf;
		if (a->offset % attrib_align == 0)
			vi->vertex_binding_align[a->binding] = MAX2(vi->vertex_binding_align[a->binding], attrib_align);
	}
}

/* GFX10 buffer format of an attribute (gfx10-rsrc.json GFX10_FORMAT_*), for the .asb dword:
 * ac_vtx_format_info.hw_format[num_channels - 1]. */
static unsigned vi_hw_format(const struct vi_state *vi, const struct vi_attrib *a)
{
	const struct ac_vtx_format_info *vtx = ac_get_vtx_format_info(vi->gfx_level, false, vtx_formats[a->fmt].pf);
	if (!vtx->has_hw_format || !vtx->num_channels)
		die(3, "internal: no GFX10 buffer format for %s", vtx_formats[a->fmt].name);
	return vtx->hw_format[vtx->num_channels - 1];
}

/* radv_nir_lower_vs_inputs.c type_size_vec4() (size, align form) */
static void vi_type_size_vec4(const struct glsl_type *type, unsigned *size, unsigned *align)
{
	*size = glsl_count_attribute_slots(type, false);
	*align = 1;
}

/* radv_nir_lower_vs_inputs.c oob_input_load_value() */
static nir_def *oob_input_load_value(nir_builder *b, const unsigned channel_idx, const unsigned bit_size,
				     const bool is_float)
{
	if (bit_size == 64)
		return nir_undef(b, 1, bit_size);
	if (channel_idx == 3) {
		if (is_float)
			return nir_imm_floatN_t(b, 1.0, bit_size);
		else
			return nir_imm_intN_t(b, 1, bit_size);
	}
	return nir_imm_intN_t(b, 0, bit_size);
}

/* radv_nir_lower_vs_inputs.c opt_vs_input_to_const() (radv_nir_optimize_vs_inputs_to_const) */
static bool opt_vs_input_to_const(nir_builder *b, nir_intrinsic_instr *intrin, void *state)
{
	const struct vi_state *vi = state;
	if (intrin->intrinsic != nir_intrinsic_load_deref)
		return false;
	nir_deref_instr *deref = nir_src_as_deref(intrin->src[0]);
	if (!nir_deref_mode_is(deref, nir_var_shader_in) || nir_deref_instr_has_indirect(deref))
		return false;
	const nir_variable *var = nir_deref_instr_get_variable(deref);
	const unsigned location =
		var->data.location + nir_deref_instr_get_const_offset(deref, &vi_type_size_vec4) - VERT_ATTRIB_GENERIC0;
	const bool is_integer = glsl_base_type_is_integer(glsl_get_base_type(deref->type));
	const unsigned bit_size = intrin->def.bit_size;
	const unsigned component = var->data.location_frac >> (bit_size == 64 ? 1 : 0);
	b->cursor = nir_after_instr(&intrin->instr);
	nir_def *res = &intrin->def;
	if (vi->attributes_valid & (1u << location)) {
		const struct util_format_description *f = util_format_description(vi->format_of[location]);
		for (unsigned i = 0; i < intrin->def.num_components; i++) {
			const unsigned c = i + component;
			if (f->swizzle[c] >= f->nr_channels) {
				nir_def *channel = oob_input_load_value(b, c, bit_size, !is_integer);
				res = nir_vector_insert_imm(b, res, channel, i);
			}
		}
	} else {
		res = nir_imm_zero(b, intrin->def.num_components, intrin->def.bit_size);
	}
	if (res != &intrin->def) {
		nir_def_rewrite_uses_after(&intrin->def, res);
		return true;
	}
	return false;
}

/* radv_nir_lower_vs_inputs.c helpers, verbatim */
static bool can_use_untyped_load(const struct util_format_description *f, const unsigned bit_size)
{
	if (!f->is_array)
		return false;
	const struct util_format_channel_description *c = &f->channel[0];
	return c->size == bit_size && bit_size >= 32;
}

static unsigned count_format_bytes(const struct util_format_description *f, const unsigned first_channel,
				   const unsigned num_channels)
{
	if (!num_channels)
		return 0;
	const unsigned last_channel = first_channel + num_channels - 1;
	assert(last_channel < f->nr_channels);
	unsigned bits = 0;
	for (unsigned i = first_channel; i <= last_channel; ++i)
		bits += f->channel[i].size;
	assert(bits % 8 == 0);
	return bits / 8;
}

static bool format_needs_swizzle(const struct util_format_description *f)
{
	for (unsigned i = 0; i < f->nr_channels; ++i)
		if (f->swizzle[i] != PIPE_SWIZZLE_X + i)
			return true;
	return false;
}

static unsigned first_used_swizzled_channel(const struct util_format_description *f, const unsigned mask,
					    const bool backwards)
{
	unsigned first_used = backwards ? 0 : f->nr_channels;
	const unsigned it_mask = mask & BITFIELD_MASK(f->nr_channels);
	u_foreach_bit (b, it_mask) {
		assert(f->swizzle[b] != PIPE_SWIZZLE_0 && f->swizzle[b] != PIPE_SWIZZLE_1);
		const unsigned c = f->swizzle[b] - PIPE_SWIZZLE_X;
		first_used = backwards ? MAX2(first_used, c) : MIN2(first_used, c);
	}
	return first_used;
}

/* radv_nir_lower_vs_inputs.c lower_load_vs_input(), for a static vertex input state on GFX10:
 * no prolog, no per-attribute descriptors (no robustness), no 64-bit inputs (refused before), no
 * instance-rate inputs (refused); the format adjustment is the identity for 32-bit channels and the
 * alpha adjustment is NONE (it exists for GFX6-8 packed formats). Only the untyped load is reached:
 * the formats of this step all pass can_use_untyped_load(). */
static nir_def *lower_load_vs_input(nir_builder *b, nir_intrinsic_instr *intrin, struct vi_state *s)
{
	nir_src *offset_src = nir_get_io_offset_src(intrin);
	assert(nir_src_is_const(*offset_src));
	const nir_io_semantics io_sem = nir_intrinsic_io_semantics(intrin);
	const unsigned location = io_sem.location + nir_src_as_uint(*offset_src) - VERT_ATTRIB_GENERIC0;
	const unsigned bit_size = intrin->def.bit_size;
	assert(bit_size <= 32);
	const unsigned dest_num_components = intrin->def.num_components;
	if (!(s->attributes_valid & (1u << location)))
		return nir_imm_zero(b, intrin->def.num_components, intrin->def.bit_size);
	const unsigned component = nir_intrinsic_component(intrin);
	const unsigned dest_use_mask = nir_def_components_read(&intrin->def) << component;
	if (!dest_use_mask)
		return nir_undef(b, dest_num_components, bit_size);

	const uint32_t attrib_binding = s->binding_of[location];
	const uint32_t attrib_offset = s->offset_of[location];
	const enum pipe_format attrib_format = s->format_of[location];        /* adjust_format(): <= 32 bits */
	const struct util_format_description *f = util_format_description(attrib_format);
	const struct ac_vtx_format_info *vtx_info = ac_get_vtx_format_info(s->gfx_level, false, attrib_format);
	const unsigned binding_index = attrib_binding;
	const unsigned desc_index = util_bitcount(s->vb_desc_usage_mask & BITFIELD_MASK(binding_index));

	nir_def *vertex_buffers_arg = nir_load_scalar_arg_amd(b, 1, .base = s->vb_arg);
	nir_def *vertex_buffers = nir_pack_64_2x32_split(b, vertex_buffers_arg, nir_imm_int(b, BOARD_ADDRESS32_HI));
	nir_def *descriptor = ac_nir_load_smem(b, 4, vertex_buffers, nir_imm_int(b, desc_index * 16), 4,
					       ACCESS_CAN_SPECULATE);
	/* calc_vs_input_index(); calc_vs_input_index_instance_rate() with divisor 1: nir_udiv_imm by 1
	 * is the instance id itself */
	nir_def *base_index;
	if (s->instance_rate_inputs & (1u << location)) {
		nir_def *start_instance = nir_load_base_instance(b);
		nir_def *instance_id = nir_udiv_imm(b, nir_load_instance_id(b), 1);
		base_index = nir_iadd(b, start_instance, instance_id);
	} else {
		base_index = nir_iadd(b, nir_load_first_vertex(b), nir_load_vertex_id_zero_base(b));
	}
	nir_def *zero = nir_imm_int(b, 0);

	const bool needs_swizzle = format_needs_swizzle(f);
	const enum ac_vs_input_alpha_adjust alpha_adjust = vtx_info->alpha_adjust;
	const unsigned first_used_channel =
		needs_swizzle ? first_used_swizzled_channel(f, dest_use_mask, false) : (ffs(dest_use_mask) - 1);
	const unsigned skipped_start = f->is_array ? first_used_channel : 0;
	const unsigned first_trailing_unused_channel =
		needs_swizzle ? (first_used_swizzled_channel(f, dest_use_mask, true) + 1) : util_last_bit(dest_use_mask);
	const unsigned max_loaded_channels = MIN2(first_trailing_unused_channel, f->nr_channels);
	const unsigned fetch_num_channels =
		first_used_channel >= max_loaded_channels ? 0 : max_loaded_channels - skipped_start;

	nir_def *load = NULL;
	const unsigned base_offset = attrib_offset;                             /* + high_dvec2 * 16: no 64-bit */
	const unsigned skipped_elements = MIN2(skipped_start, f->nr_channels - 1);
	const unsigned offset_within_element = count_format_bytes(f, 0, skipped_elements);
	/* GFX8+: the attribute offset goes into the instruction (OOB_SELECT_STRUCTURED) */
	unsigned inst_offset = base_offset + offset_within_element;
	nir_def *sgpr_offset = zero;
	unsigned align_mul = MAX2(1, s->vertex_binding_align[attrib_binding]);
	unsigned align_offset = (base_offset + offset_within_element) % align_mul;
	const unsigned min_channel_align = vtx_info->chan_byte_size ? vtx_info->chan_byte_size : vtx_info->element_size;
	if (nir_combined_align(align_mul, align_offset) < min_channel_align) {
		align_mul = min_channel_align;
		align_offset = 0;
	}
	if (fetch_num_channels) {
		if (!can_use_untyped_load(f, bit_size))
			die(2, "vertex attribute %u: a %u-bit read of a 32-bit format needs a typed load (not supported yet)",
			    location, bit_size);
		load = nir_load_buffer_amd(b, fetch_num_channels, bit_size, descriptor, zero, sgpr_offset, base_index,
					   .base = inst_offset, .memory_modes = nir_var_shader_in, .align_mul = align_mul,
					   .align_offset = align_offset, .access = ACCESS_CAN_REORDER | ACCESS_CAN_SPECULATE);
	}
	if (load && (first_used_channel > skipped_start))
		load = nir_extract_bits(b, &load, 1, (first_used_channel - skipped_start) * bit_size,
					max_loaded_channels - first_used_channel, bit_size);
	if (load && first_used_channel == component && load->num_components == dest_num_components && !needs_swizzle &&
	    alpha_adjust == AC_ALPHA_ADJUST_NONE)
		return load;

	const nir_alu_type dst_type = nir_alu_type_get_base_type(nir_intrinsic_dest_type(intrin));
	nir_def *channels[NIR_MAX_VEC_COMPONENTS] = { 0 };
	for (unsigned i = 0; i < dest_num_components; ++i) {
		const unsigned c = i + component;
		if (!(dest_use_mask & BITFIELD_BIT(c))) {
			channels[i] = nir_imm_zero(b, 1, bit_size);
			continue;
		}
		const unsigned sw = f->swizzle[c];
		assert(sw >= first_used_channel);
		const unsigned loaded_channel = sw - first_used_channel;
		if (load && loaded_channel < load->num_components) {
			channels[i] = nir_channel(b, load, loaded_channel);
			if (alpha_adjust != AC_ALPHA_ADJUST_NONE && c == 3)
				die(3, "internal: alpha adjustment for a 32-bit format");
		} else {
			channels[i] = oob_input_load_value(b, c, bit_size, dst_type == nir_type_float);
		}
	}
	return nir_vec(b, channels, dest_num_components);
}

static bool lower_vs_input_instr(nir_builder *b, nir_intrinsic_instr *intrin, void *state)
{
	if (intrin->intrinsic != nir_intrinsic_load_input)
		return false;
	b->cursor = nir_before_instr(&intrin->instr);
	nir_def *replacement = lower_load_vs_input(b, intrin, state);
	nir_def_replace(&intrin->def, replacement);
	nir_instr_free(&intrin->instr);
	return true;
}

/* radv_shader_info.c gather_load_vs_input_info(): the bindings the loads read (vertex rate, one
 * descriptor per binding) */
static bool gather_vs_inputs(nir_builder *b, nir_intrinsic_instr *in, void *state)
{
	struct vi_state *vi = state;
	if (in->intrinsic != nir_intrinsic_load_input)
		return false;
	const unsigned loc = nir_intrinsic_io_semantics(in).location;
	if (loc >= VERT_ATTRIB_GENERIC0 && (vi->attributes_valid & (1u << (loc - VERT_ATTRIB_GENERIC0))))
		vi->vb_desc_usage_mask |= 1u << vi->binding_of[loc - VERT_ATTRIB_GENERIC0];
	return false;
}

/* ---------------------------------------------------------------- ACO callback */
struct result {
	struct ac_shader_config config;
	uint32_t exec_size, code_dw;
	uint32_t *code;
	char *disasm;
	bool done;
};

/* FS inputs after nir_lower_io (use_interpolated_input_intrinsics): a smooth input is a
 * load_interpolated_input of load_barycentric_pixel (INTERP_MODE_SMOOTH / NONE), a flat one a
 * load_input (radv_shader_info.c gather_load_fs_input_info(): float32_shaded_mask vs the flat
 * default). Masks are by generic location (bit L = VAR0 + L). Anything else is refused. */
struct fs_inputs {
	uint32_t smooth, flat;
};

static bool scan_fs_inputs(nir_builder *b, nir_intrinsic_instr *in, void *data)
{
	struct fs_inputs *s = data;
	if (in->intrinsic != nir_intrinsic_load_interpolated_input && in->intrinsic != nir_intrinsic_load_input &&
	    in->intrinsic != nir_intrinsic_load_input_vertex)
		return false;
	nir_io_semantics sem = nir_intrinsic_io_semantics(in);
	if (sem.location < VARYING_SLOT_VAR0 || sem.location + sem.num_slots > VARYING_SLOT_VAR0 + 32) {
		g_err = "fragment shader input outside generic locations 0..31";
		return false;
	}
	uint32_t bits = BITFIELD_RANGE(sem.location - VARYING_SLOT_VAR0, sem.num_slots);
	if (in->def.bit_size != 32) {
		g_err = "16-bit fragment shader input (not supported yet)";
		return false;
	}
	if (in->intrinsic == nir_intrinsic_load_input_vertex) {
		g_err = "per-vertex (explicit) fragment shader input (not supported yet)";
		return false;
	}
	if (in->intrinsic == nir_intrinsic_load_input) {
		s->flat |= bits;
		return false;
	}
	nir_intrinsic_instr *bary = nir_def_as_intrinsic(in->src[0].ssa);
	if (bary->intrinsic != nir_intrinsic_load_barycentric_pixel) {
		g_err = "centroid / sample / offset interpolation (not supported yet: center only)";
		return false;
	}
	enum glsl_interp_mode mode = nir_intrinsic_interp_mode(bary);
	if (mode != INTERP_MODE_SMOOTH && mode != INTERP_MODE_NONE) {
		g_err = "noperspective interpolation (not supported yet: smooth or flat)";
		return false;
	}
	s->smooth |= bits;
	return false;
}

static void build_binary(void **priv, const struct ac_shader_config *config, const char *llvm_ir_str,
			 unsigned llvm_ir_size, const char *disasm_str, unsigned disasm_size,
			 struct amd_stats *stats, uint32_t exec_size, const uint32_t *code, uint32_t code_dw,
			 const struct aco_symbol *symbols, unsigned num_symbols,
			 const struct ac_shader_debug_info *debug_info, unsigned debug_info_count)
{
	struct result *r = *priv;
	r->config = *config;
	r->exec_size = exec_size;
	r->code_dw = code_dw;
	r->code = malloc(code_dw * 4u);
	memcpy(r->code, code, code_dw * 4u);
	if (disasm_size) {
		r->disasm = calloc(1, disasm_size + 1);
		memcpy(r->disasm, disasm_str, disasm_size);
	}
	r->done = true;
}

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

int main(int argc, char **argv)
{
	const char *in_path = NULL, *out_bin = NULL, *out_json = NULL, *target = "gfx1013";
	const char *name = NULL, *entry = "main";
	bool cu_mode = false, force_wgp = false, print_nir = false;
	bool control_skip_shared = false;       /* test control only: the pre-ACO guard must catch it */
	/* test control only (radv_cmp.py): RADV's VS argument layout, ring offsets in s[0:1] and the
	 * scratch offset after the user SGPRs, to show that what remains between RADV's VS and ours is
	 * that 2-SGPR shift. The .json then does not describe the code: never packed. */
	bool control_ring = false;
	/* The hardware stage of a vertex shader: NGG, the PS5's geometry path [R-NGG] (the default;
	 * --ngg says it explicitly), or the legacy VS (--legacy-vs). --ngg-radv = RADV's configuration,
	 * --ngg-subgroup 128 --wgp. --ngg-subgroup: vertices and primitives per subgroup, the target_workgroup_size
	 * input of ac_ngg_compute_subgroup_info(): 64 = one wave per subgroup, what PS5 binaries carry
	 * (sdk/PROPOSAL-ngg.md "Decision"); 128 = RADV's literal (radv_shader_info.c gfx10_get_ngg_info()). */
	bool ngg = true;
	unsigned ngg_subgroup = 0;
	struct vi_state vi;
	memset(&vi, 0, sizeof vi);
	for (unsigned b = 0; b < VI_MAX_BINDINGS; b++)
		vi.stride[b] = -1;
	vi.gfx_level = GFX10;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--vertex-binding") && i + 1 < argc) { parse_vertex_binding(&vi, argv[++i]); continue; }
		if (!strcmp(argv[i], "--vertex-attrib") && i + 1 < argc) { parse_vertex_attrib(&vi, argv[++i]); continue; }
		if (!strcmp(argv[i], "--out-bin") && i + 1 < argc) out_bin = argv[++i];
		else if (!strcmp(argv[i], "--out-json") && i + 1 < argc) out_json = argv[++i];
		else if (!strcmp(argv[i], "--target") && i + 1 < argc) target = argv[++i];
		else if (!strcmp(argv[i], "--name") && i + 1 < argc) name = argv[++i];
		else if (!strcmp(argv[i], "--entry") && i + 1 < argc) entry = argv[++i];
		else if (!strcmp(argv[i], "--cu")) cu_mode = true;
		else if (!strcmp(argv[i], "--wgp")) force_wgp = true;  /* WGP mode even with LDS (tests) */
		else if (!strcmp(argv[i], "--print-nir")) print_nir = true;
		else if (!strcmp(argv[i], "--control-skip-shared-lowering")) control_skip_shared = true;
		else if (!strcmp(argv[i], "--control-radv-ring-offsets")) control_ring = true;
		else if (!strcmp(argv[i], "--ngg")) ngg = true;
		else if (!strcmp(argv[i], "--legacy-vs")) ngg = false;
		else if (!strcmp(argv[i], "--ngg-radv")) ngg = true, ngg_subgroup = 128, force_wgp = true;
		else if (!strcmp(argv[i], "--ngg-subgroup") && i + 1 < argc) ngg_subgroup = (unsigned)atoi(argv[++i]);
		else if (!in_path && argv[i][0] != '-') in_path = argv[i];
		else die(1, "unknown argument %s", argv[i]);
	}
	if (!in_path || !out_bin || !out_json)
		die(1, "usage: ariel_shaderc in.spv --out-bin X.bin --out-json X.json [--target gfx1013|navi10] "
		       "[--cu | --wgp] [--name NAME] [--entry main] [--print-nir] "
		       "[--vertex-binding B:STRIDE ...] [--vertex-attrib LOC:B:FORMAT:OFFSET[:instance] ...] "
		       "[--legacy-vs | --ngg-subgroup 64|128 | --ngg-radv]");
	vi_finish(&vi);
	if (cu_mode && force_wgp)
		die(1, "--cu and --wgp exclude each other");
	if (!name)
		name = "shader";
	if (strlen(name) > 27)
		die(1, "--name longer than 27 bytes (.asb limit)");

	/* ---- target ---- */
	struct radeon_info info;
	memset(&info, 0, sizeof info);
	const char *target_id;
	if (!strcmp(target, "gfx1013")) {
		info.family = CHIP_GFX1013;     /* amd_family.h: "AMD BC-250" */
		target_id = "gfx1013";
	} else if (!strcmp(target, "navi10")) {
		info.family = CHIP_NAVI10;      /* to compare with RADV through the drm-shim (tools/aco_probe) */
		target_id = "gfx1010";
	} else {
		die(1, "--target gfx1013 or navi10");
	}
	info.gfx_level = GFX10;
	/* The one kernel field ac_fill_compiler_info() reads for compute: the board reports
	 * num_shader_visible_vgprs 1024 (amdgpu_dump_states, run 20261104-185938-tools-mesa;
	 * docker/mesa/gfx1013_device.inc) = 512 wave64 VGPRs per SIMD, equal to the GFX10
	 * default used without kernel info. navi10 keeps the default (NULL), as before. */
	struct drm_amdgpu_info_device board_dev;
	memset(&board_dev, 0, sizeof board_dev);
	board_dev.num_shader_visible_vgprs = 1024;
	ac_fill_compiler_info(&info, info.family == CHIP_GFX1013 ? &board_dev : NULL, false);
	if (info.compiler_info.num_physical_wave64_vgprs_per_simd != 512)
		die(1, "compiler info: %u wave64 VGPRs per SIMD, expected 512 (board dump)",
		    info.compiler_info.num_physical_wave64_vgprs_per_simd);
	const struct ac_compiler_info *ci = &info.compiler_info;
	/* The device values the NGG registers depend on (radv_precompute_registers_hw_ngg(),
	 * ac_compute_late_alloc()). ac_query_gpu_info() derives them from the kernel's device info; here
	 * they are the board's, as RADV prints them on the gfx1013 drm-shim built from the board's
	 * amdgpu_dump_states (RADV_DEBUG=info: min_good_cu_per_sa = 6, pc_lines = 1024,
	 * has_ngg_passthru_no_msg = 0; docker/mesa/gfx1013_device.inc). */
	if (info.family == CHIP_GFX1013) {
		info.min_good_cu_per_sa = 6;
		info.pc_lines = 1024;
		info.spi_cu_en = ~0u;   /* ac_gpu_info.c: every CU, no AMD_CU_MASK (spi_cu_en_has_effect = 0) */
		if (ci->has_ngg_passthru_no_msg)
			die(1, "compiler info: has_ngg_passthru_no_msg set, the board's RADV has it 0");
	}

	/* ---- SPIR-V -> NIR [R-S2N] ---- */
	size_t spv_size = 0;
	uint32_t *spv = read_file(in_path, &spv_size);
	if (!spv)
		die(1, "cannot read %s (or size not a multiple of 4)", in_path);
	const mesa_shader_stage stage = spirv_stage(spv, spv_size / 4, entry);
	const bool gfx = stage != MESA_SHADER_COMPUTE;
	const bool ngg_vs = ngg && stage == MESA_SHADER_VERTEX;
	if (gfx && (cu_mode || force_wgp) && !ngg_vs)
		die(1, "--cu / --wgp are for compute shaders and the NGG vertex shader");
	if (ngg_subgroup && !ngg_vs)
		die(1, "--ngg-subgroup / --ngg-radv are for an NGG vertex shader");
	if (!ngg_subgroup)
		ngg_subgroup = 64;
	if (ngg_subgroup != 64 && ngg_subgroup != 128)
		die(1, "--ngg-subgroup %u: 64 (one wave per subgroup) or 128 (RADV's)", ngg_subgroup);
	if (ngg_vs && info.family != CHIP_GFX1013)
		die(1, "--ngg needs --target gfx1013 (the NGG registers use the board's device values)");
	if (ngg_vs && control_ring)
		die(1, "--control-radv-ring-offsets is for the legacy VS (an NGG VS has RADV's layout)");
	if (stage != MESA_SHADER_VERTEX && (vi.num_bindings || vi.num_attribs))
		die(1, "--vertex-binding / --vertex-attrib are for vertex shaders");
	glsl_type_singleton_init_or_ref();

	nir_shader_compiler_options nopts;
	ac_nir_set_options(ci, false, &nopts);          /* get_nir_options_for_stage() */
	nopts.max_unroll_iterations = 32;
	nopts.max_unroll_iterations_aggressive = 128;
	nopts.lower_doubles_options = nir_lower_drcp | nir_lower_dsqrt | nir_lower_drsq | nir_lower_ddiv;

	/* Capabilities this version accepts; anything else makes spirv_to_nir fail. */
	struct spirv_capabilities caps = {
		.Shader = true, .Int64 = true, .Int16 = true, .Int8 = true, .Float64 = true, .Float16 = true,
		.PhysicalStorageBufferAddresses = true, .StorageBuffer8BitAccess = true,
		.StorageBuffer16BitAccess = true, .StoragePushConstant8 = true, .StoragePushConstant16 = true,
		.VulkanMemoryModel = true, .VulkanMemoryModelDeviceScope = true,
		.FMAKHR = true,         /* SPV_KHR_fma (RADV: VK_KHR_shader_fma): OpFmaKHR -> strict nir ffma */
		.DenormPreserve = true, /* SPV_KHR_float_controls: ACO then sets FLOAT_MODE denorm32 = keep */
	};
	const struct spirv_to_nir_options sopts = {
		.amd_gcn_shader = true, .amd_shader_ballot = true, .amd_trinary_minmax = true,
		.capabilities = &caps,
		.ubo_addr_format = nir_address_format_vec2_index_32bit_offset,
		.ssbo_addr_format = nir_address_format_vec2_index_32bit_offset,
		.phys_ssbo_addr_format = nir_address_format_64bit_global,
		.push_const_addr_format = nir_address_format_logical,
		.shared_addr_format = nir_address_format_32bit_offset,
		.constant_addr_format = nir_address_format_64bit_global,
	};
	nir_shader *nir = spirv_to_nir(spv, spv_size / 4, NULL, stage, entry, &sopts, &nopts);
	if (!nir)
		die(1, "spirv_to_nir failed (entry point \"%s\")", entry);
	nir_validate_shader(nir, "after spirv_to_nir");
	if (gfx) {      /* [R-GFE] */
		const struct nir_lower_sysvals_to_varyings_options s2v = {
			.point_coord = true, .primitive_id = stage == MESA_SHADER_FRAGMENT,
		};
		NIR_PASS(_, nir, nir_lower_sysvals_to_varyings, &s2v);
	}

	NIR_PASS(_, nir, nir_lower_variable_initializers, nir_var_function_temp);
	NIR_PASS(_, nir, nir_lower_returns);
	bool progress = false;
	NIR_PASS(progress, nir, nir_inline_functions);
	if (progress) {
		NIR_PASS(_, nir, nir_opt_copy_prop_vars);
		NIR_PASS(_, nir, nir_opt_copy_prop);
	}
	NIR_PASS(_, nir, nir_opt_deref);
	nir_remove_non_entrypoints(nir);
	NIR_PASS(_, nir, nir_lower_variable_initializers, ~0);

	/* radv_shader_choose_subgroup_size(): wave64 compute */
	nir->info.api_subgroup_size = WAVE;
	nir->info.max_subgroup_size = WAVE;
	nir->info.min_subgroup_size = WAVE;

	NIR_PASS(_, nir, nir_lower_disordered_control_barriers);
	NIR_PASS(_, nir, nir_split_var_copies);
	NIR_PASS(_, nir, nir_split_per_member_structs);
	if (stage == MESA_SHADER_FRAGMENT)      /* [R-GFE] */
		NIR_PASS(_, nir, nir_lower_input_attachments,
			 &(nir_input_attachment_options){ .use_ia_coord_intrin = true });
	NIR_PASS(_, nir, nir_remove_dead_variables, nir_var_shader_in | nir_var_shader_out | nir_var_system_value |
		 nir_var_mem_shared, NULL);
	NIR_PASS(_, nir, nir_lower_global_vars_to_local);
	NIR_PASS(_, nir, nir_lower_vars_to_ssa);
	NIR_PASS(_, nir, nir_propagate_invariant, true);
	if (gfx) {      /* [R-GFE] */
		nir_gather_clip_cull_distance_sizes_from_vars(nir);
		NIR_PASS(_, nir, nir_merge_clip_cull_distance_vars);
	}
	NIR_PASS(_, nir, nir_lower_doubles, NULL, nir->options->lower_doubles_options);
	NIR_PASS(_, nir, nir_normalize_sin_cos);
	/* gl_BaseInstance becomes the same load_base_instance as gl_InstanceIndex's start instance:
	 * refused here, while it is still its own system value (sdk/PROPOSAL-instancing.md) */
	nir_foreach_variable_with_modes(var, nir, nir_var_system_value)
		if (var->data.location == SYSTEM_VALUE_BASE_INSTANCE)
			die(2, "gl_BaseInstance in the vertex shader (not supported yet; gl_InstanceIndex is)");
	NIR_PASS(_, nir, nir_lower_system_values);
	if (!gfx) {
		bool lower_lii = ((nir->info.workgroup_size[0] == 1) + (nir->info.workgroup_size[1] == 1) +
				  (nir->info.workgroup_size[2] == 1)) == 2;
		nir_lower_compute_system_values_options csv = { .lower_local_invocation_index = lower_lii };
		NIR_PASS(_, nir, nir_lower_compute_system_values, &csv);
	}
	nir->info.separate_shader = true;
	nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));

	/* [R-TEX] radv_shader_spirv_to_nir(): texture and image lowering (use_fmask is true on GFX10) */
	nir_lower_tex_options tex_options = {
		.lower_txp = ~0,
		.lower_txf_offset = true,
		.lower_tg4_offsets = true,
		.lower_txs_cube_array = true,
		.lower_to_fragment_fetch_amd = true,
		.lower_lod_zero_width = true,
		.lower_invalid_implicit_lod = true,
		.lower_1d = false,              /* GFX9 only */
		.optimize_txd = true,
		.lower_tg4_shadow_to_16bit = ci->has_fma_mix,
	};
	NIR_PASS(_, nir, nir_lower_tex, &tex_options);
	static const nir_lower_image_options image_options = { .lower_cube_size = true };
	NIR_PASS(_, nir, nir_lower_image, &image_options);

	if (gfx)        /* [R-GFE] VS and FS: in and out */
		NIR_PASS(_, nir, nir_lower_io_vars_to_temporaries, nir_shader_get_entrypoint(nir),
			 nir_var_shader_in | nir_var_shader_out);
	NIR_PASS(_, nir, nir_split_var_copies);
	NIR_PASS(_, nir, nir_lower_global_vars_to_local);
	NIR_PASS(_, nir, nir_remove_dead_variables, nir_var_function_temp, NULL);
	NIR_PASS(_, nir, nir_lower_subgroups,
		 &(struct nir_lower_subgroups_options){
			 .subgroup_size = WAVE, .ballot_bit_size = WAVE, .ballot_components = 1,
			 .lower_to_scalar = 1, .lower_subgroup_masks = 1, .lower_relative_shuffle = 1,
			 .lower_shuffle_to_32bit = 1, .lower_vote_feq = 1, .lower_vote_ieq = 1,
			 .lower_vote_bool_eq = 1, .lower_quad_broadcast_dynamic = 1,
			 .lower_shuffle_to_swizzle_amd = 1, .lower_ballot_bit_count_to_mbcnt_amd = 1,
			 .lower_inverse_ballot = false, .lower_boolean_reduce = 1, .lower_boolean_shuffle = true,
		 });
	NIR_PASS(_, nir, nir_lower_load_const_to_scalar);
	NIR_PASS(_, nir, nir_opt_shrink_stores, true);
	NIR_PASS(_, nir, nir_opt_access, &(nir_opt_access_options){ .is_vulkan = true });
	NIR_PASS(_, nir, nir_opt_find_array_copies);
	NIR_PASS(_, nir, nir_lower_vars_to_ssa);
	optimize_nir(nir);
	NIR_PASS(_, nir, nir_opt_memcpy);
	NIR_PASS(_, nir, nir_opt_deref);
	NIR_PASS(_, nir, nir_lower_var_copies);
	NIR_PASS(_, nir, nir_lower_memcpy);
	unsigned lower_flrp = (nir->options->lower_flrp16 ? 16 : 0) | (nir->options->lower_flrp32 ? 32 : 0) |
			      (nir->options->lower_flrp64 ? 64 : 0);
	if (lower_flrp)
		NIR_PASS(_, nir, nir_lower_flrp, lower_flrp, false);
	NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_push_const, nir_address_format_32bit_offset);
	NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_ubo | nir_var_mem_ssbo,
		 nir_address_format_vec2_index_32bit_offset);
	/* compute shared memory: derefs -> explicit 32-bit offsets (sets info.shared_size) */
	if (!control_skip_shared) {
		NIR_PASS(_, nir, nir_opt_shared_vars_to_subgroup, 1, nir->info.max_subgroup_size);
		NIR_PASS(_, nir, nir_lower_vars_to_explicit_types, nir_var_mem_shared, shared_var_info);
		NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_shared, nir_address_format_32bit_offset);
	}
	if (nir->info.zero_initialize_shared_memory && nir->info.shared_size > 0)
		NIR_PASS(_, nir, nir_zero_initialize_shared_memory, align(nir->info.shared_size, 16), 16);
	NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_global | nir_var_mem_constant,
		 nir_address_format_64bit_global);
	NIR_PASS(_, nir, nir_opt_large_constants, glsl_get_natural_size_align_bytes, 16);

	/* ---- [R-CS] radv_compile_cs(): no indirect derefs left, then optimize again ---- */
	NIR_PASS(_, nir, ac_nir_lower_indirect_derefs);  /* large arrays -> scratch, small -> if-else */
	NIR_PASS(_, nir, nir_lower_vars_to_ssa);
	optimize_nir(nir);
	nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));

	struct fs_inputs fs_in = { 0 };
	if (gfx) {
		/* ---- what graphics supports (Phase 3 step 4a, sdk/PROPOSAL-texture.md): VS position +
		 * 32-bit generic varyings (locations 0..31) out; FS generic varyings in (smooth or flat,
		 * checked after I/O lowering below), color 0 out ---- */
		const uint64_t generic = BITFIELD64_RANGE(VARYING_SLOT_VAR0, 32);
		if (stage == MESA_SHADER_VERTEX) {
			/* step 5: every location read has a --vertex-attrib and every --vertex-attrib is read */
			if (nir->info.inputs_read & ~BITFIELD64_RANGE(VERT_ATTRIB_GENERIC0, 32))
				die(2, "vertex shader inputs other than generic attributes");
			uint32_t read = (uint32_t)(nir->info.inputs_read >> VERT_ATTRIB_GENERIC0);
			if (read & ~vi.attributes_valid)
				die(2, "vertex attribute at location %u is read but has no --vertex-attrib",
				    ffs(read & ~vi.attributes_valid) - 1);
			if (vi.attributes_valid & ~read)
				die(1, "--vertex-attrib for location %u, which the shader does not read",
				    ffs(vi.attributes_valid & ~read) - 1);
		}
		if (stage == MESA_SHADER_FRAGMENT && (nir->info.inputs_read & ~generic))
			die(2, "fragment shader inputs other than generic varyings (point coord, primitive id, clip "
			       "distances, layer, viewport: not supported yet)");
		if (stage == MESA_SHADER_VERTEX && (nir->info.outputs_written & ~(VARYING_BIT_POS | generic)))
			die(2, "vertex shader outputs other than gl_Position and generic varyings (clip distances, "
			       "point size, layer, viewport: not supported yet)");
		if (nir->info.inputs_read_16bit || nir->info.outputs_written_16bit)
			die(2, "16-bit varyings (not supported yet)");
		nir_foreach_variable_with_modes(var, nir, nir_var_shader_in | nir_var_shader_out) {
			if (glsl_type_is_64bit(glsl_without_array(var->type)) ||
			    glsl_type_is_dual_slot(glsl_without_array(var->type)))
				die(2, "64-bit varying '%s' (not supported yet)", var->name);
			if (var->data.mode == nir_var_shader_in && var->data.per_vertex)
				die(2, "per-vertex (explicit) input '%s' (not supported yet)", var->name);
		}
		if (stage == MESA_SHADER_VERTEX && !(nir->info.outputs_written & VARYING_BIT_POS))
			die(2, "the vertex shader does not write gl_Position");
		if (stage == MESA_SHADER_FRAGMENT && nir->info.outputs_written != BITFIELD64_BIT(FRAG_RESULT_DATA0))
			die(2, "fragment shader outputs other than one color at location 0 (not supported yet)");
		if (stage == MESA_SHADER_FRAGMENT &&
		    (nir->info.fs.uses_discard || !BITSET_IS_EMPTY(nir->info.system_values_read)))
			die(2, "discard / fragment system values (gl_FragCoord, ...) (not supported yet)");
		if (stage == MESA_SHADER_VERTEX) {
			struct vs_sysvals sv0 = { 0 };
			nir_shader_intrinsics_pass(nir, scan_vs_sysvals, nir_metadata_all, &sv0);
			if (g_err)
				die(2, "%s", g_err);
			/* [R-VSIN] radv_graphics_shaders_compile(): before radv_nir_lower_io */
			NIR_PASS(_, nir, nir_shader_intrinsics_pass, opt_vs_input_to_const, nir_metadata_control_flow, &vi);
		}
		/* ---- [R-GIO] radv_nir_lower_io + scalarize ---- */
		NIR_PASS(_, nir, nir_lower_array_deref_of_vec, nir_var_shader_in | nir_var_shader_out, NULL,
			 nir_lower_direct_array_deref_of_vec_load | nir_lower_indirect_array_deref_of_vec_load |
			 nir_lower_direct_array_deref_of_vec_store | nir_lower_indirect_array_deref_of_vec_store);
		NIR_PASS(_, nir, nir_lower_io, nir_var_shader_in | nir_var_shader_out, type_size_vec4,
			 nir_lower_io_lower_64bit_to_32 | nir_lower_io_use_interpolated_input_intrinsics);
		NIR_PASS(_, nir, nir_opt_constant_folding);
		if (stage == MESA_SHADER_FRAGMENT)
			NIR_PASS(_, nir, nir_lower_system_values);
		NIR_PASS(_, nir, nir_opt_dce);
		NIR_PASS(_, nir, nir_remove_dead_variables, nir_var_shader_in | nir_var_shader_out, NULL);
		NIR_PASS(_, nir, nir_lower_io_to_scalar, nir_var_shader_in | nir_var_shader_out, NULL, NULL);
		NIR_PASS(_, nir, nir_opt_copy_prop);
		NIR_PASS(_, nir, nir_opt_constant_folding);
		if (stage == MESA_SHADER_FRAGMENT) {
			NIR_PASS(_, nir, nir_opt_cse);
			NIR_PASS(_, nir, nir_opt_copy_prop);
			NIR_PASS(_, nir, nir_opt_dce);
		}
		optimize_nir(nir);
		nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));
		/* [R-LINK] radv_graphics_shaders_link_varyings(), the per-stage part: nir_opt_varyings
		 * links two stages and is not run (each stage is its own blob, as on the PS5). The VS
		 * inputs are revectorized (holes allowed) so that each attribute is one load. */
		NIR_PASS(_, nir, nir_opt_undef);
		NIR_PASS(_, nir, nir_opt_load_store_update_alignments);
		if (stage == MESA_SHADER_VERTEX) {
			NIR_PASS(_, nir, nir_opt_dce);
			NIR_PASS(_, nir, nir_opt_vectorize_io, nir_var_shader_in, true);
		}
		nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));
		if (stage == MESA_SHADER_FRAGMENT) {
			nir_shader_intrinsics_pass(nir, scan_fs_inputs, nir_metadata_all, &fs_in);
			if (g_err)
				die(2, "%s", g_err);
			if (fs_in.smooth & fs_in.flat)
				die(3, "internal: a location both smooth and flat (0x%08x)", fs_in.smooth & fs_in.flat);
			if ((uint64_t)(fs_in.smooth | fs_in.flat) << VARYING_SLOT_VAR0 != nir->info.inputs_read)
				die(3, "internal: input loads 0x%08x vs inputs_read 0x%llx", fs_in.smooth | fs_in.flat,
				    (unsigned long long)nir->info.inputs_read);
			/* [R-FSLOC] radv_fill_shader_info(): input bases = their rank (SPI_PS_INPUT_CNTL_n) */
			NIR_PASS(_, nir, ac_nir_assign_fs_input_locations);
		}
	}

	/* ---- refuse what this version does not support ---- */
	if (!gfx && nir->info.workgroup_size_variable)
		die(2, "variable workgroup size (needs local_size_x/y/z in the shader)");
	if (nir->info.shared_size > 65536)      /* ac_gpu_info.c lds_size_per_workgroup (GFX7+) */
		die(2, "shared memory (%u bytes) > 65536 per workgroup", nir->info.shared_size);
	if (nir->scratch_size)
		die(2, "the shader needs scratch (%u bytes per lane, private array indexed at run time): "
		       "not supported yet", nir->scratch_size);
	/* resources: set 0 only, laid out as RADV lays out the set [R-SETL] */
	struct res_layout rlay = { 0 };
	collect_resources(nir, &rlay);
	layout_resources(&rlay);
	if (nir->constant_data_size)
		die(2, "constant data (%u bytes) next to the code is not supported yet", nir->constant_data_size);
	/* graphics: RADV's info->workgroup_size = wave_size for a legacy VS and for the PS
	 * (radv_shader_info.c) */
	unsigned wg_size = gfx ? WAVE :
		nir->info.workgroup_size[0] * nir->info.workgroup_size[1] * nir->info.workgroup_size[2];
	if (!wg_size || wg_size > 1024)
		die(2, "workgroup of %u threads (1..1024)", wg_size);

	/* ---- [R-PP] radv_postprocess_nir, compute subset ---- */
	const enum amd_gfx_level gfx_level = info.gfx_level;
	NIR_PASS(_, nir, ac_nir_flag_smem_for_loads, gfx_level, false);
	NIR_PASS(_, nir, nir_lower_memory_model);
	nir_load_store_vectorize_options vec = {
		.modes = nir_var_mem_ssbo | nir_var_mem_ubo | nir_var_mem_push_const | nir_var_mem_shared |
			 nir_var_mem_global | nir_var_shader_temp,
		.callback = ac_nir_mem_vectorize_callback,
		.cb_data = &(struct ac_nir_config){ gfx_level, true },
		.robust_modes = 0,
		.bounds_checked_modes = nir_var_mem_ssbo | nir_var_mem_ubo | nir_var_mem_shared,
		.has_shared2_amd = false,
	};
	progress = false;
	NIR_PASS(progress, nir, nir_opt_load_store_vectorize, &vec);
	if (progress) {
		NIR_PASS(_, nir, nir_opt_copy_prop);
		NIR_PASS(_, nir, nir_opt_shrink_stores, true);
	}
	NIR_PASS(_, nir, ac_nir_lower_mem_access_bit_sizes, gfx_level, false);
	/* [R-PP] texture coordinates and image ops, then the descriptors */
	NIR_PASS(_, nir, ac_nir_lower_tex_coords,
		 &(ac_nir_lower_tex_coords_options){
			 .gfx_level = gfx_level,
			 .lower_array_layer_round_even = !ci->conformant_trunc_coord,
			 .fix_derivs_in_divergent_cf = stage == MESA_SHADER_FRAGMENT,
			 .max_wqm_vgprs = 64,
		 });
	NIR_PASS(_, nir, ac_nir_lower_image_tex, &(ac_nir_lower_image_tex_options){ .gfx_level = gfx_level });
	if (nir->info.uses_resource_info_query)
		NIR_PASS(_, nir, ac_nir_lower_resinfo, gfx_level);
	NIR_PASS(_, nir, nir_opt_constant_folding);      /* keep split push-constant offsets constant */
	/* [R-VSARG] the VS-specific SGPRs come first: the vertex buffer table when attributes are
	 * fetched, then the base vertex when gl_VertexIndex is read or attributes are fetched (the fetch
	 * index is VertexID + base vertex, calc_vs_input_index()). Known here, before the lowering that
	 * needs the argument indices. */
	/* [R-VSARG] the start instance (args.start_instance) after the base vertex when
	 * gl_InstanceIndex is read or an attribute is fetched per instance (radv_shader_info.c
	 * gather_load_vs_input_info(): needs_instance_id and needs_base_instance); the base vertex is
	 * then declared too (RADV declares it for every VS), so the start instance lands where RADV's
	 * does. uses_iid: the instance id VGPR is read (ES_VGPR_COMP_CNT / VGPR_COMP_CNT 3). */
	bool uses_vb = false, uses_bv = false, uses_si = false, uses_iid = false;
	if (stage == MESA_SHADER_VERTEX) {
		nir_shader_intrinsics_pass(nir, gather_vs_inputs, nir_metadata_all, &vi);
		if (vi.vb_desc_usage_mask != BITFIELD_MASK(vi.num_bindings))
			die(3, "internal: bindings read 0x%x, declared 0x%x", vi.vb_desc_usage_mask,
			    BITFIELD_MASK(vi.num_bindings));
		uses_vb = vi.num_attribs > 0;
		struct vs_sysvals sv = { 0 };
		nir_shader_intrinsics_pass(nir, scan_vs_sysvals, nir_metadata_all, &sv);
		uses_si = sv.base_instance || vi.instance_rate_inputs;
		uses_iid = sv.instance_id || vi.instance_rate_inputs;
		uses_bv = sv.first_vertex || uses_vb || uses_si;
	}
	const unsigned ring = control_ring && stage == MESA_SHADER_VERTEX;
	/* [R-NGGARG] an NGG VS has the merged stage's 8 system SGPRs first, in 7 arguments (below) */
	const unsigned arg_base = ngg_vs ? 7 : ring;
	vi.vb_arg = arg_base;
	/* [R-DESC] the resource table is the next argument after those: its ac_arg index, declared below */
	struct desc_state dst = {
		.l = &rlay, .table = { .arg_index = arg_base + uses_vb + uses_bv + uses_si, .used = true },
		.disable_tg4_trunc_coord = !ci->conformant_trunc_coord,
	};
	if (rlay.num) {
		NIR_PASS(_, nir, nir_shader_intrinsics_pass, lower_descriptors_early_intrin, nir_metadata_control_flow,
			 &dst);
		NIR_PASS(_, nir, nir_shader_instructions_pass, lower_descriptors_instr, nir_metadata_control_flow, &dst);
	}
	NIR_PASS(_, nir, nir_lower_alu_width, ac_nir_opt_vectorize_cb, (void *)&gfx_level);
	nir_move_options sink = nir_move_const_undef | nir_move_copies | nir_dont_move_byte_word_vecs |
				nir_move_load_input | nir_move_load_frag_coord;
	NIR_PASS(_, nir, nir_opt_licm, NULL);
	if (stage == MESA_SHADER_VERTEX) {
		/* RADV: all VS input loads at the top; sink/move without load_input */
		nir_move_options vs_sink = nir_move_const_undef | nir_move_copies | nir_dont_move_byte_word_vecs;
		NIR_PASS(_, nir, nir_opt_move_to_top, nir_move_to_top_input_loads_simple);
		NIR_PASS(_, nir, nir_opt_sink, vs_sink);
		NIR_PASS(_, nir, nir_opt_move, vs_sink);
		/* [R-VSIN] radv_postprocess_nir(): after the sink (load_input can be reordered, buffer
		 * loads cannot), before the exports */
		if (uses_vb)
			NIR_PASS(_, nir, nir_shader_intrinsics_pass, lower_vs_input_instr, nir_metadata_control_flow, &vi);
	} else {
		NIR_PASS(_, nir, nir_opt_sink, sink);
		NIR_PASS(_, nir, nir_opt_move, sink | nir_move_load_input | nir_move_load_frag_coord);
	}
	/* ---- [R-GPP] exports ---- */
	uint32_t spi_ps_input = 0, col_format = 0, param_mask = 0;
	uint32_t ngg_lds_vertex_size = 0;
	uint8_t ngg_lds_scratch_size = 0;
	bool ngg_early_prim = false;
	if (stage == MESA_SHADER_VERTEX) {
		/* [R-PARAM] radv_set_vs_output_param(): parameter i = the i-th written generic location
		 * (slot order); no layer / viewport / primitive id / clip distance exports here */
		nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));
		param_mask = (uint32_t)(nir->info.outputs_written >> VARYING_SLOT_VAR0);
		uint8_t param_offsets[NUM_TOTAL_VARYING_SLOTS];
		memset(param_offsets, AC_EXP_PARAM_UNDEFINED, sizeof param_offsets);
		unsigned np = 0;
		u_foreach_bit (l, param_mask)
			param_offsets[VARYING_SLOT_VAR0 + l] = np++;
		if (ngg_vs) {
			/* [R-NGG] radv_shader.c radv_lower_ngg() with what radv_determine_ngg_settings()
			 * gives a VS that does not cull (sdk/PROPOSAL-ngg.md 2A) and exports no primitive id:
			 * passthrough; early primitive export when the body is one block (GFX10). The workgroup
			 * size is still the maximum here, as in RADV (set after the lowering, below). */
			ngg_early_prim = exec_list_is_singular(&nir_shader_get_entrypoint(nir)->body);
			ac_nir_lower_ngg_options ngg_opts = {
				.compiler_info = ci, .max_workgroup_size = 256, .wave_size = WAVE,
				.vs_output_param_offset = param_offsets, .has_param_exports = np > 0,
				.can_cull = false, .disable_streamout = true /* gfx_level < GFX11 */,
				.has_gs_primitives_query = true /* gfx_level < GFX11 */,
				.num_vertices_per_primitive = 3, .early_prim_export = ngg_early_prim, .passthrough = true,
				.instance_rate_inputs = vi.instance_rate_inputs << VERT_ATTRIB_GENERIC0,
			};
			NIR_PASS(_, nir, ac_nir_lower_ngg_nogs, &ngg_opts, &ngg_lds_vertex_size, &ngg_lds_scratch_size);
		} else {
			NIR_PASS(_, nir, ac_nir_lower_legacy_vs, gfx_level, 0, false, param_offsets, np > 0, false, false,
				 false);
		}
	} else if (stage == MESA_SHADER_FRAGMENT) {
		/* [R-SPI] radv_compute_spi_ps_input(): PERSP_CENTER for smooth inputs; with none of
		 * PERSP_* / LINEAR_*, LINE_STIPPLE_TEX. [R-COL] mrt0 is an 8_8_8_8 UNORM target. */
		spi_ps_input = fs_in.smooth ? S_0286CC_PERSP_CENTER_ENA(1) : S_0286CC_LINE_STIPPLE_TEX_ENA(1);
		col_format = V_028714_SPI_SHADER_FP16_ABGR;
		ac_nir_lower_ps_late_options late_ps = {
			.gfx_level = gfx_level, .use_aco = true, .spi_shader_col_format = col_format,
		};
		NIR_PASS(_, nir, ac_nir_lower_ps_late, &late_ps);
	}
	ac_nir_optimize_uniform_atomics(nir);
	NIR_PASS(_, nir, nir_opt_uniform_subgroup,
		 &(struct nir_lower_subgroups_options){
			 .subgroup_size = WAVE, .ballot_bit_size = WAVE, .ballot_components = 1,
			 .lower_ballot_bit_count_to_mbcnt_amd = true,
		 });
	NIR_PASS(_, nir, nir_opt_idiv_const, 8);
	NIR_PASS(_, nir, nir_lower_idiv, &(nir_lower_idiv_options){ .allow_fp16 = true });

	/* ---- our ABI [R-ARGS] ---- */
	struct usage use = { 0 };
	nir_shader_intrinsics_pass(nir, scan_usage, nir_metadata_all, &use);
	if (g_err)
		die(2, "%s", g_err);
	unsigned push_dw = (use.push_bytes + 3) / 4;
	if (push_dw > 16)
		die(2, "push constants use %u dwords: at most 16 user SGPRs", push_dw);
	struct ac_shader_args args;
	memset(&args, 0, sizeof args);
	if (stage == MESA_SHADER_VERTEX) {
		/* the base vertex must still be read exactly when it was declared above */
		/* the SGPRs and the instance id must still be read as declared above (the base vertex
		 * may be declared without being read: RADV's slot before the start instance) */
		struct vs_sysvals now = { 0 };
		nir_shader_intrinsics_pass(nir, scan_vs_sysvals, nir_metadata_all, &now);
		if ((now.first_vertex && !uses_bv) || (!now.first_vertex && uses_bv && !uses_si))
			die(3, "internal: the base vertex is %s read after lowering", now.first_vertex ? "now" : "no longer");
		if (now.base_instance != uses_si || now.instance_id != uses_iid)
			die(3, "internal: start instance %d / instance id %d read after lowering, %d / %d declared",
			    now.base_instance, now.instance_id, uses_si, uses_iid);
		if (ring)
			ac_add_arg(&args, AC_ARG_SGPR, 2, AC_ARG_CONST_ADDR, &args.ring_offsets);
		if (ngg_vs) {
			/* [R-NGGARG] radv_shader_args.c declare_shader_args(): an NGG VS is declared as a
			 * merged GS. s[0:1] ring offsets, then the "first 6 system regs": s2 gs_tg_info, s3
			 * merged_wave_info, s4 offchip offset, s5 scratch offset, s6 / s7 unused. The user
			 * SGPRs start at s8 = SPI_SHADER_USER_DATA_GS_0 ("for merged shaders the user SGPRs
			 * start at 8"), so the layout is RADV's with no shift. */
			ac_add_arg(&args, AC_ARG_SGPR, 2, AC_ARG_CONST_ADDR, &args.ring_offsets);
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.gs_tg_info);
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.merged_wave_info);
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.tess_offchip_offset);
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.scratch_offset);
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, NULL);
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, NULL);
			if (args.num_sgprs_used != NGG_SYSTEM_SGPRS || args.arg_count != arg_base)
				die(3, "internal: %u system SGPRs in %u arguments", args.num_sgprs_used, args.arg_count);
		}
		/* [R-VSARG] declare_vs_specific_input_sgprs() */
		if (uses_vb) {
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_CONST_ADDR, &args.vertex_buffers);
			if (args.vertex_buffers.arg_index != vi.vb_arg)
				die(3, "internal: the vertex buffer table is not argument %u", vi.vb_arg);
		}
		if (uses_bv)
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.base_vertex);
		if (uses_si)
			ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.start_instance);
	}
	if (rlay.num) {
		/* [R-ARGS] add_descriptor_set(): one SGPR, AC_ARG_CONST_ADDR, before the push constants */
		struct ac_arg table;
		ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_CONST_ADDR, &table);
		if (table.arg_index != dst.table.arg_index)
			die(3, "internal: the table argument is not argument %u", dst.table.arg_index);
	}
	const unsigned sys_sgprs = ngg_vs ? NGG_SYSTEM_SGPRS : 2 * ring;
	unsigned fixed_sgprs = args.num_sgprs_used - sys_sgprs + ngg_vs;        /* + ngg_lds_layout */
	if (push_dw > 16u - fixed_sgprs)
		die(2, "push constants use %u dwords: at most %u next to the table / vertex SGPRs", push_dw,
		    16u - fixed_sgprs);
	for (unsigned i = 0; i < push_dw; i++)
		ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.inline_push_consts[i]);
	args.inline_push_const_mask = push_dw ? (1ull << push_dw) - 1 : 0;
	if (ngg_vs) {
		/* [R-NGGARG] declare_ngg_sgprs(): ngg_lds_layout (AC_UD_NGG_LDS_LAYOUT) after the global
		 * SGPRs; no ngg_state (no provoking-vertex mode, no queries), no culling settings. The
		 * draw writes it 0 (radv_cmd_buffer.c: the ESGS ring size, 0 without a GS). */
		struct ac_arg ngg_lds_layout;
		ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &ngg_lds_layout);
	}
	unsigned num_user_sgprs = args.num_sgprs_used - (ngg_vs ? NGG_SYSTEM_SGPRS : 0);
	if (ring)       /* RADV: explicit scratch args, after the user SGPRs (declare_shader_args, VS) */
		ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.scratch_offset);
	unsigned tidig = 0;
	enum ac_hw_stage hw_stage = AC_HW_COMPUTE_SHADER;
	if (stage == MESA_SHADER_COMPUTE) {
		for (unsigned i = 0; i < 3; i++)
			if (use.wg_id_mask & (1u << i))
				ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.workgroup_ids[i]);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.local_invocation_id_x);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.local_invocation_id_y);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.local_invocation_id_z);
		tidig = (use.local_id_mask & 4) ? 2 : (use.local_id_mask & 2) ? 1 : 0;
	} else if (ngg_vs) {
		/* [R-NGGARG] the GS VGPRs (below GFX12): v0 / v1 vertex offsets (v0 = the packed
		 * passthrough primitive), v2 PrimID, v3 InvocationID, v4 vertex offset 2; then
		 * declare_vs_input_vgprs() for NGG on GFX10: v5 VertexID, v6 / v7 user VGPRs, v8 InstanceID */
		hw_stage = AC_HW_NEXT_GEN_GEOMETRY_SHADER;
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.gs_vtx_offset[0]);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.gs_vtx_offset[1]);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.gs_prim_id);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.gs_invocation_id);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.gs_vtx_offset[2]);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.vertex_id);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, NULL);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, NULL);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.instance_id);
	} else if (stage == MESA_SHADER_VERTEX) {
		/* [R-GARG] declare_vs_input_vgprs(), GFX10, legacy VS: VertexID, unused, PrimID, InstanceID */
		hw_stage = AC_HW_VERTEX_SHADER;
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.vertex_id);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, NULL);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.vs_prim_id);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.instance_id);
	} else {
		/* [R-GARG] FS: prim_mask, then declare_ps_input_vgprs(), compacted to SPI_PS_INPUT_ENA */
		hw_stage = AC_HW_PIXEL_SHADER;
		ac_add_arg(&args, AC_ARG_SGPR, 1, AC_ARG_VALUE, &args.prim_mask);
		ac_add_arg(&args, AC_ARG_VGPR, 2, AC_ARG_VALUE, &args.persp_sample);
		ac_add_arg(&args, AC_ARG_VGPR, 2, AC_ARG_VALUE, &args.persp_center);
		ac_add_arg(&args, AC_ARG_VGPR, 2, AC_ARG_VALUE, &args.persp_centroid);
		ac_add_arg(&args, AC_ARG_VGPR, 3, AC_ARG_VALUE, &args.pull_model);
		ac_add_arg(&args, AC_ARG_VGPR, 2, AC_ARG_VALUE, &args.linear_sample);
		ac_add_arg(&args, AC_ARG_VGPR, 2, AC_ARG_VALUE, &args.linear_center);
		ac_add_arg(&args, AC_ARG_VGPR, 2, AC_ARG_VALUE, &args.linear_centroid);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.line_stipple_tex_ena);
		for (unsigned i = 0; i < 4; i++)
			ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.frag_pos[i]);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.front_face);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.ancillary);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.sample_coverage);
		ac_add_arg(&args, AC_ARG_VGPR, 1, AC_ARG_VALUE, &args.pos_fixed_pt);
		ac_compact_ps_vgpr_args(&args, spi_ps_input);
	}

	struct abi_state abi = { .args = &args, .push_dw = push_dw };
	NIR_PASS(_, nir, nir_shader_intrinsics_pass, lower_push_constants, nir_metadata_control_flow, &abi);
	NIR_PASS(_, nir, ac_nir_lower_intrinsics_to_args, &args,
		 &(ac_nir_lower_intrinsics_to_args_options){
			 .gfx_level = gfx_level, .has_ls_vgpr_init_bug = false, .hw_stage = hw_stage,
			 .wave_size = WAVE, .workgroup_size = ngg_vs ? 256 : wg_size, .use_llvm = false,
			 .load_grid_size_from_user_sgpr = false,
		 });

	NIR_PASS(_, nir, nir_opt_dce);
	NIR_PASS(_, nir, nir_opt_copy_prop);
	NIR_PASS(_, nir, nir_opt_constant_folding);
	NIR_PASS(_, nir, nir_opt_cse);
	NIR_PASS(_, nir, nir_opt_if, nir_opt_if_optimize_phi_true_false);
	NIR_PASS(_, nir, nir_opt_shrink_vectors, true);
	NIR_PASS(_, nir, ac_nir_flag_smem_for_loads, gfx_level, false);
	NIR_PASS(_, nir, ac_nir_lower_mem_access_bit_sizes, gfx_level, false);
	nir_load_store_vectorize_options late = {
		.modes = nir_var_mem_global | nir_var_mem_shared | nir_var_shader_out | nir_var_mem_task_payload |
			 nir_var_shader_in,
		.callback = ac_nir_mem_vectorize_callback,
		.cb_data = &(struct ac_nir_config){ gfx_level, true },
		.robust_modes = 0,
		.bounds_checked_modes = nir_var_mem_ssbo | nir_var_mem_ubo | nir_var_mem_shared,
		.has_shared2_amd = true,
	};
	NIR_PASS(_, nir, nir_opt_load_store_vectorize, &late);
	NIR_PASS(_, nir, ac_nir_lower_mem_access_bit_sizes, gfx_level, false);
	NIR_PASS(_, nir, ac_nir_lower_global_access, gfx_level);
	NIR_PASS(_, nir, nir_lower_int64);
	NIR_PASS(_, nir, nir_opt_uub, &(nir_opt_uub_options){0});
	optimize_algebraic(nir, gfx_level);
	NIR_PASS(_, nir, nir_lower_fp16_casts, nir_lower_fp16_split_fp64);
	if (ac_nir_might_lower_bit_size(nir)) {
		nir_divergence_analysis(nir);
		NIR_PASS(_, nir, nir_lower_bit_size, ac_nir_lower_bit_size_callback, (void *)&gfx_level);
	}
	{
		/* RADV (radv_pipeline.c, radv_postprocess_nir, gfx_level >= GFX9): fold texture/image
		 * sources and results to 16 bit where that is exact (e.g. constant coordinates -> A16).
		 * GFX10: separate_g16 = true, so the derivatives get their own option set. */
		struct nir_opt_tex_srcs_options opt_srcs_options[] = {
			{
				.sampler_dims = ~(BITFIELD_BIT(GLSL_SAMPLER_DIM_CUBE) | BITFIELD_BIT(GLSL_SAMPLER_DIM_BUF)),
				.src_types = (1 << nir_tex_src_coord) | (1 << nir_tex_src_lod) | (1 << nir_tex_src_bias) |
					     (1 << nir_tex_src_min_lod) | (1 << nir_tex_src_ms_index),
			},
			{
				.sampler_dims = ~BITFIELD_BIT(GLSL_SAMPLER_DIM_CUBE),
				.src_types = (1 << nir_tex_src_ddx) | (1 << nir_tex_src_ddy),
			},
		};
		struct nir_opt_16bit_tex_image_options opt_16bit_options = {
			.rounding_mode = nir_rounding_mode_undef,
			.opt_tex_dest_types = nir_type_float | nir_type_int | nir_type_uint,
			.opt_image_dest_types = nir_type_float | nir_type_int | nir_type_uint,
			.integer_dest_saturates = true,
			.opt_image_store_data = true,
			.opt_image_srcs = true,
			.opt_srcs_options_count = 2,
			.opt_srcs_options = opt_srcs_options,
		};
		bool run_copy_prop = false;
		NIR_PASS(run_copy_prop, nir, nir_opt_16bit_tex_image, &opt_16bit_options);
		if (run_copy_prop) {
			NIR_PASS(_, nir, nir_opt_copy_prop);
			NIR_PASS(_, nir, nir_opt_dce);
		}
	}
	NIR_PASS(_, nir, nir_opt_vectorize, ac_nir_opt_vectorize_cb, (void *)&gfx_level);
	NIR_PASS(_, nir, nir_lower_alu_width, ac_nir_opt_vectorize_cb, (void *)&gfx_level);
	NIR_PASS(_, nir, nir_lower_load_const_to_scalar);
	NIR_PASS(_, nir, nir_opt_copy_prop);
	NIR_PASS(_, nir, nir_opt_dce);
	sink |= nir_move_comparisons | nir_move_load_ubo | nir_move_load_ssbo | nir_move_alu;
	NIR_PASS(_, nir, nir_opt_sink, sink);
	NIR_PASS(_, nir, nir_opt_move, nir_move_const_undef | nir_move_load_ubo | nir_move_load_input |
		 nir_move_load_frag_coord | nir_move_comparisons | nir_move_copies | nir_dont_move_byte_word_vecs |
		 nir_move_alu);
	NIR_PASS(_, nir, nir_opt_move, nir_move_comparisons);
	if (print_nir)
		nir_print_shader(nir, stdout);
	nir_variable_mode left = 0;
	nir_shader_instructions_pass(nir, find_deref, nir_metadata_all, &left);
	if (left)
		die(3, "internal: variable access (modes 0x%x) not lowered before ACO; a RADV pass is missing", left);

	/* ---- ACO [R-ASM] ---- */
	/* [R-WGP] radv_should_use_wgp_mode(): WGP mode unless the shader uses LDS ("LDS is faster
	 * with CU mode"); --cu forces CU mode, --wgp forces WGP mode (ACO then compiles for it). */
	bool wgp_mode = force_wgp || (!cu_mode && !nir->info.shared_size);
	if (stage == MESA_SHADER_FRAGMENT)
		wgp_mode = false;       /* radv_should_use_wgp_mode(): never for the FS */
	/* The NGG VS is compiled for CU mode, as PS5 vertex shaders run (sdk/PROPOSAL-wgp-mode.md
	 * "Decision"); --wgp gives RADV's rule for a GFX10 NGG shader without LDS (tests, radv_cmp). */
	if (ngg_vs)
		wgp_mode = force_wgp;
	/* [R-NGGINFO] radv_shader_info.c gfx10_get_ngg_info(), after the lowering as in
	 * radv_graphics_shaders_compile(): the subgroup sizes, then the workgroup size ACO sees and
	 * the LDS the NGG code needs (none without culling: refused otherwise). */
	ac_ngg_subgroup_info sg = { 0 };
	unsigned aco_lds = nir->info.shared_size;
	if (ngg_vs) {
		if (!ac_ngg_compute_subgroup_info(gfx_level, MESA_SHADER_VERTEX, false, MESA_PRIM_TRIANGLES, 0, 1,
						  ngg_subgroup, 256, WAVE, 0, ngg_lds_vertex_size, ngg_lds_scratch_size,
						  false, 0, &sg))
			die(3, "ac_ngg_compute_subgroup_info failed");
		wg_size = ac_compute_ngg_workgroup_size(sg.hw_max_esverts, sg.max_gsprims, sg.max_out_verts, 1);
		aco_lds = ngg_lds_scratch_size + ngg_lds_vertex_size * sg.hw_max_esverts;
		if (aco_lds || sg.esgs_lds_size || sg.ngg_out_lds_size || nir->info.shared_size)
			die(2, "the NGG vertex shader needs LDS (%u bytes): only the passthrough shader is supported",
			    aco_lds);
		if (sg.hw_max_esverts != ngg_subgroup || sg.max_gsprims != ngg_subgroup ||
		    sg.max_out_verts != ngg_subgroup || sg.max_vert_out_per_gs_instance || wg_size != ngg_subgroup)
			die(3, "internal: subgroup %u verts / %u prims / %u out, workgroup %u for --ngg-subgroup %u",
			    sg.hw_max_esverts, sg.max_gsprims, sg.max_out_verts, wg_size, ngg_subgroup);
	}
	struct aco_compiler_options aopts = {
		.compiler_info = ci, .record_asm = true, .wgp_mode = wgp_mode, .is_opengl = false,
		/* RADV passes pdev->info.address32_hi; only a shader with a table (resources or vertex
		 * buffers) depends on it */
		.family = info.family, .gfx_level = gfx_level,
		.address32_hi = rlay.num || uses_vb ? BOARD_ADDRESS32_HI : 0,
	};
	/* lds_size in bytes = the NIR shared size, as radv_calculate_lds_size() for compute
	 * (radv_aco_shader_info.h); ACO copies it into config->lds_size (aco_isel_setup.cpp)
	 * and may grow it (VGPR spilling to LDS, aco_spill.cpp), so the final value is read back. */
	struct aco_shader_info ainfo = {
		.hw_stage = hw_stage, .wave_size = WAVE, .workgroup_size = wg_size,
		.lds_size = aco_lds,
		.ps = { .num_inputs = util_bitcount(fs_in.smooth | fs_in.flat),
			.spi_ps_input_ena = spi_ps_input, .spi_ps_input_addr = spi_ps_input },
		/* [R-FULL] radv_shader_info.c: compute with a workgroup size that is a multiple of the
		 * wave size always runs full subgroups, so ACO may assume EXEC = -1 at entry
		 * (aco_insert_exec_mask.cpp). True for the SDK: ariel_cmd_dispatch() launches whole
		 * workgroups only. */
		.cs = { .uses_full_subgroups = stage == MESA_SHADER_COMPUTE && wg_size % WAVE == 0 },
	};
	struct result res = { 0 };
	void *priv = &res;
	aco_compile_shader(&aopts, &ainfo, 1, &nir, &args, build_binary, &priv);
	if (!res.done)
		die(3, "ACO produced no binary");

	/* ---- checks on what ACO produced ---- */
	const struct ac_shader_config *cfg = &res.config;
	if (cfg->scratch_bytes_per_wave)
		die(2, "the shader needs scratch (%u bytes per wave): not supported yet", cfg->scratch_bytes_per_wave);
	if (cfg->num_shared_vgprs)
		die(2, "shared VGPRs in the binary: not supported yet");
	/* radv_postprocess_binary_config() asserts lds_size <= lds_size_per_workgroup (64 KiB) */
	if (cfg->lds_size > 65536)
		die(2, "LDS %u bytes after ACO > 65536 per workgroup", cfg->lds_size);
	/* After the executable part ACO may append its s_code_end padding (0xbf9f0000, the
	 * end marker of aco_assembler.cpp; the SDK loader pads with the same word). Only that is
	 * dropped; anything else (constant data addressed by the code) is refused. */
	if (res.exec_size % 4 || res.exec_size > res.code_dw * 4)
		die(3, "exec_size %u inconsistent with %u code dwords", res.exec_size, res.code_dw);
	for (unsigned i = res.exec_size / 4; i < res.code_dw; i++)
		if (res.code[i] != 0xbf9f0000u)
			die(2, "binary has data after the code (dword %u = 0x%08x of %u): constant data is not "
			       "supported yet", i, res.code[i], res.code_dw);
	unsigned pad_dw = res.code_dw - res.exec_size / 4;
	unsigned vgprs = cfg->num_vgprs > 3 ? cfg->num_vgprs : 3;  /* MAX2(config, input VGPRs) [R-CFG] */
	if (gfx && vgprs < args.num_vgprs_used)                     /* [R-GCFG] the same MAX2 */
		vgprs = args.num_vgprs_used;

	FILE *f = fopen(out_bin, "wb");
	if (!f || fwrite(res.code, 1, res.exec_size, f) != res.exec_size || fclose(f))
		die(1, "cannot write %s", out_bin);

	if (gfx) {
		/* Graphics metadata for asb_pack.py (.asb v3 / v4). What the SDK will program besides the
		 * code: RSRC1 mode bits as RADV [R-GCFG] (DX10_CLAMP, FLOAT_MODE, MEM_ORDERED; no WGP_MODE
		 * field in the legacy VS / PS RSRC1), the user SGPRs, and:
		 *   VS: VGPR_COMP_CNT 0 (VertexID only), 1 position export (POS0 4COMP), the parameter
		 *       exports and their location mask [R-PARAM]
		 *   PS: SPI_PS_INPUT_ENA = ADDR [R-SPI], SPI_SHADER_COL_FORMAT [R-COL], NUM_INTERP and the
		 *       input / flat location masks [R-FSLOC] */
		f = fopen(out_json, "w");
		if (!f)
			die(1, "cannot write %s", out_json);
		/* An NGG VS adds "hw_stage": "ngg" (absent = the legacy VS) and, in RSRC1_GS, WGP_MODE
		 * [R-NGGCFG]: the mode the code was compiled for. */
		fprintf(f, "{\n  \"name\": \"%s\",\n  \"target\": \"%s\",\n  \"stage\": \"%s\",\n%s  \"wave\": %u,\n"
			   "  \"vgprs\": %u,\n  \"sgprs\": %u,\n"
			   "  \"mode\": [\"float_mode=0x%02x\", \"dx10_clamp\", \"mem_ordered\"%s],\n  \"user\": [",
			name, target_id, stage == MESA_SHADER_VERTEX ? "vs" : "ps", ngg_vs ? "  \"hw_stage\": \"ngg\",\n" : "",
			WAVE, vgprs, cfg->num_sgprs, cfg->float_mode, ngg_vs && wgp_mode ? ", \"wgp_mode\"" : "");
		write_user(f, &rlay, push_dw, uses_vb, uses_bv, uses_si, ngg_vs);
		fprintf(f, ",\n");
		if (uses_vb) {
			/* the layout the code was compiled for (.asb v5): strides per binding; per attribute
			 * its location, binding, GFX10 buffer format and offset */
			fprintf(f, "  \"vertex_input\": {\n    \"address32_hi\": \"0x%08x\",\n    \"bindings\": [",
				BOARD_ADDRESS32_HI);
			for (unsigned i = 0; i < vi.num_bindings; i++)
				fprintf(f, "%s\n      { \"binding\": %u, \"stride\": %d }", i ? "," : "", i, vi.stride[i]);
			fprintf(f, "\n    ],\n    \"attribs\": [");
			for (unsigned i = 0; i < vi.num_attribs; i++)
				fprintf(f, "%s\n      { \"location\": %u, \"binding\": %u, \"format\": \"%s\", "
					   "\"hw_format\": %u, \"offset\": %u%s }", i ? "," : "", vi.a[i].location,
					vi.a[i].binding, vtx_formats[vi.a[i].fmt].name, vi_hw_format(&vi, &vi.a[i]),
					vi.a[i].offset, vi.a[i].instance ? ", \"rate\": \"instance\"" : "");
			fprintf(f, "\n    ]\n  },\n");
		}
		if (ngg_vs) {
			/* [R-NGGCFG] radv_postprocess_binary_config(), NGG on GFX10: ES_VGPR_COMP_CNT 3 when the
			 * instance id is read (v8), else 0; GS_VGPR_COMP_CNT 0 (passthrough: only v0, the packed primitive).
			 * [R-NGGREG] the registers RADV precomputes per NGG shader, with RADV's formulas:
			 *   radv_precompute_registers_hw_ngg(): VGT_GS_ONCHIP_CNTL, GE_MAX_OUTPUT_PER_SUBGROUP,
			 *     GE_NGG_SUBGRP_CNTL (PRIM_AMP_FACTOR 1), VGT_GS_INSTANCE_CNT (CNT 1, ENABLE 0),
			 *     SPI_SHADER_IDX_FORMAT (1COMP), VGT_PRIMITIVEID_EN, RSRC4_GS (ac_compute_late_alloc),
			 *     GE_PC_ALLOC (pc_lines / 4 oversubscription with late alloc), GE_CNTL;
			 *   radv_cmd_buffer.c radv_emit_hw_ngg(): the GFX10 workaround, GE_CNTL.VERT_GRP_SIZE =
			 *     ES_VERTS_PER_SUBGRP - 5 ("a possible hang with non-tessellation cases");
			 *   radv_emit_vgt_shader_config_gfx6(): VGT_SHADER_STAGES_EN for an NGG passthrough VS. */
			unsigned late_alloc_wave64, cu_mask;
			ac_compute_late_alloc(&info, true, false, false, &late_alloc_wave64, &cu_mask);
			const uint32_t rsrc4 = ac_apply_cu_en(S_00B204_CU_EN_GFX10(0xffff) |
							      S_00B204_SPI_SHADER_LATE_ALLOC_GS_GFX10(late_alloc_wave64),
							      C_00B204_CU_EN_GFX10, 16, &info);
			const uint32_t oversub_pc_lines = late_alloc_wave64 ? info.pc_lines / 4 : 0;
			const uint32_t ge_pc_alloc = S_030980_OVERSUB_EN(oversub_pc_lines > 0) |
						     S_030980_NUM_PC_LINES(oversub_pc_lines - 1);
			uint32_t ge_cntl = S_03096C_PRIM_GRP_SIZE_GFX10(sg.max_gsprims) | S_03096C_VERT_GRP_SIZE(sg.hw_max_esverts);
			if (sg.hw_max_esverts != 256) {
				ge_cntl &= C_03096C_VERT_GRP_SIZE;
				if (sg.hw_max_esverts > 5)
					ge_cntl |= S_03096C_VERT_GRP_SIZE(sg.hw_max_esverts - 5);
			}
			const uint32_t onchip = S_028A44_ES_VERTS_PER_SUBGRP(sg.hw_max_esverts) |
						S_028A44_GS_PRIMS_PER_SUBGRP(sg.max_gsprims) |
						S_028A44_GS_INST_PRIMS_IN_SUBGRP(sg.max_gsprims * 1);
			const uint32_t stages_en = S_028B54_ES_EN(V_028B54_ES_STAGE_REAL) | S_028B54_PRIMGEN_EN(1) |
						   S_028B54_NGG_WAVE_ID_EN(0) | S_028B54_PRIMGEN_PASSTHRU_EN(1) |
						   S_028B54_PRIMGEN_PASSTHRU_NO_MSG(ci->has_ngg_passthru_no_msg) |
						   S_028B54_MAX_PRIMGRP_IN_WAVE(2);
			fprintf(f, "  \"gs_vgpr_comp_cnt\": 0,\n  \"es_vgpr_comp_cnt\": %u,\n  \"pos_exports\": 1,\n"
				   "  \"param_exports\": %u,\n  \"param_mask\": \"0x%08x\",\n"
				   "  \"ngg\": {\n    \"subgroup\": %u,\n    \"user_sgpr_base\": %u,\n"
				   "    \"vgt_shader_stages_en\": \"0x%08x\",\n    \"ge_cntl\": \"0x%08x\",\n"
				   "    \"vgt_gs_onchip_cntl\": \"0x%08x\",\n    \"ge_max_output_per_subgroup\": \"0x%08x\",\n"
				   "    \"ge_ngg_subgrp_cntl\": \"0x%08x\",\n    \"vgt_gs_instance_cnt\": \"0x%08x\",\n"
				   "    \"spi_shader_idx_format\": \"0x%08x\",\n    \"vgt_primitiveid_en\": \"0x%08x\",\n"
				   "    \"ge_pc_alloc\": \"0x%08x\",\n    \"spi_shader_pgm_rsrc4_gs\": \"0x%08x\"\n  }\n}\n",
				uses_iid ? 3u : 0u, util_bitcount(param_mask), param_mask, ngg_subgroup, NGG_SYSTEM_SGPRS,
				stages_en, ge_cntl, onchip,
				S_0287FC_MAX_VERTS_PER_SUBGROUP(sg.max_out_verts),
				S_028B4C_PRIM_AMP_FACTOR(1) | S_028B4C_THDS_PER_SUBGRP(0),
				S_028B90_CNT(1) | S_028B90_ENABLE(0) | S_028B90_EN_MAX_VERT_OUT_PER_GS_INSTANCE(0),
				S_028708_IDX0_EXPORT_FORMAT(V_028708_SPI_SHADER_1COMP), S_028A84_NGG_DISABLE_PROVOK_REUSE(0),
				ge_pc_alloc, rsrc4);
		} else if (stage == MESA_SHADER_VERTEX)
			fprintf(f, "  \"vgpr_comp_cnt\": %u,\n  \"pos_exports\": 1,\n  \"param_exports\": %u,\n"
				   "  \"param_mask\": \"0x%08x\"\n}\n", uses_iid ? 3u : 0u, util_bitcount(param_mask), param_mask);
		else
			fprintf(f, "  \"spi_ps_input_ena\": \"0x%08x\",\n  \"spi_ps_input_addr\": \"0x%08x\",\n"
				   "  \"col_format\": \"0x%08x\",\n  \"num_interp\": %u,\n  \"input_mask\": \"0x%08x\",\n"
				   "  \"flat_mask\": \"0x%08x\"\n}\n",
				spi_ps_input, spi_ps_input, col_format, util_bitcount(fs_in.smooth | fs_in.flat),
				fs_in.smooth | fs_in.flat, fs_in.flat);
		if (fclose(f))
			die(1, "cannot write %s", out_json);
		printf("ariel_shaderc: %s -> %s: %s %s, %u bytes of code (+%u s_code_end dropped), %u VGPRs, "
		       "%u SGPRs, %u user SGPRs, float_mode 0x%02x\n",
		       in_path, out_bin, target_id,
		       ngg_vs ? (ngg_subgroup == 64 ? (wgp_mode ? "VS (NGG, subgroup 64, WGP mode)" : "VS (NGG, subgroup 64, CU mode)")
						    : (wgp_mode ? "VS (NGG, subgroup 128, WGP mode)" : "VS (NGG, subgroup 128, CU mode)"))
			      : stage == MESA_SHADER_VERTEX ? "VS (legacy)" : "PS",
		       res.exec_size, pad_dw, vgprs, cfg->num_sgprs, num_user_sgprs, cfg->float_mode);
		if (res.disasm)
			printf("%s", res.disasm);
		ralloc_free(nir);
		glsl_type_singleton_decref();
		free(spv);
		return 0;
	}

	/* Metadata for asb_pack.py (.asb v2). The mode bits are RADV's for compute [R-CFG]:
	 * DX10_CLAMP (below GFX11.7), FLOAT_MODE from ACO, MEM_ORDERED (GFX10..11.7), WGP_MODE. */
	f = fopen(out_json, "w");
	if (!f)
		die(1, "cannot write %s", out_json);
	char tgid[4] = "";
	for (unsigned i = 0, k = 0; i < 3; i++)
		if (use.wg_id_mask & (1u << i))
			tgid[k++] = "xyz"[i];
	fprintf(f, "{\n  \"name\": \"%s\",\n  \"target\": \"%s\",\n  \"wave\": %u,\n  \"vgprs\": %u,\n"
		   "  \"sgprs\": %u,\n  \"tgid\": \"%s\",\n  \"tidig_comp_cnt\": %u,\n  \"block\": [%u, %u, %u],\n"
		   "  \"mode\": [\"float_mode=0x%02x\", \"dx10_clamp\", \"mem_ordered\"%s],\n  \"user\": [",
		name, target_id, WAVE, vgprs, cfg->num_sgprs, tgid, tidig, nir->info.workgroup_size[0],
		nir->info.workgroup_size[1], nir->info.workgroup_size[2], cfg->float_mode,
		wgp_mode ? ", \"wgp_mode\"" : "");
	write_user(f, &rlay, push_dw, false, false, false, false);
	if (cfg->lds_size)              /* bytes; asb_pack.py encodes RSRC2.LDS_SIZE (512-byte granules) */
		fprintf(f, ",\n  \"lds\": %u", cfg->lds_size);
	fprintf(f, "\n}\n");
	if (fclose(f))
		die(1, "cannot write %s", out_json);

	printf("ariel_shaderc: %s -> %s: %s, %u bytes of code (+%u s_code_end dropped), %u VGPRs, %u SGPRs, "
	       "%u user SGPRs (push constants), TGID %s, TIDIG %u, workgroup %ux%ux%u, float_mode 0x%02x, %s mode%s",
	       in_path, out_bin, target_id, res.exec_size, pad_dw, vgprs, cfg->num_sgprs, num_user_sgprs,
	       tgid[0] ? tgid : "-", tidig, nir->info.workgroup_size[0], nir->info.workgroup_size[1],
	       nir->info.workgroup_size[2], cfg->float_mode, wgp_mode ? "WGP" : "CU", cfg->lds_size ? "" : "\n");
	if (cfg->lds_size)
		printf(", LDS %u bytes\n", cfg->lds_size);
	if (res.disasm)
		printf("%s", res.disasm);
	ralloc_free(nir);
	glsl_type_singleton_decref();
	free(spv);
	return 0;
}

/*
 * Parts of this file are copied or reduced from Mesa 26.2.6's RADV, src/amd/vulkan/ (radv_shader.c,
 * radv_shader_args.c, radv_shader_info.c, radv_descriptor_set.c, radv_pipeline.c,
 * radv_pipeline_compute.c, radv_pipeline_graphics.c, radv_cmd_buffer.c, nir/radv_nir_lower_descriptors.c,
 * nir/radv_nir_lower_io.c, nir/radv_nir_lower_vs_inputs.c; the [R-...] marks above say where), changed
 * for Ariel's ABI. Mesa's notices in those files, all MIT:
 *
 * Copyright © 2016 Red Hat.
 * Copyright © 2016 Bas Nieuwenhuizen
 * Copyright © 2017 Red Hat
 * Copyright © 2019 Valve Corporation.
 * Copyright © 2020 Valve Corporation
 * Copyright © 2023 Valve Corporation
 * based in part on anv driver which is:
 * Copyright © 2015 Intel Corporation
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */
