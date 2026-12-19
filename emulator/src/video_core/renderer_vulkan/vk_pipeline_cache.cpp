// SPDX-FileCopyrightText: Copyright 2024-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <numeric>
#include <ranges>
#include <thread>
#include <unordered_set>
#include <xxhash.h>

#include "common/assert_scope.h"
#include "common/elf_info.h"
#include "common/frame_costs.h"
#include "common/hash.h"
#include "common/io_file.h"
#include "common/path_util.h"
#include "common/thread.h"
#include "core/debug_state.h"
#include "core/emulator_settings.h"
#include "core/vr/picture_probe.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/backend/spirv/fma_split_diag.h"
#include "shader_recompiler/info.h"
#include "shader_recompiler/recompiler.h"
#include "shader_recompiler/runtime_info.h"
#include "video_core/amdgpu/liverpool.h"
#include "video_core/cache_storage.h"
#include "video_core/game_shader_index.h"
#include "video_core/renderer_vulkan/legacy_vertex_attributes.h"
#include "video_core/renderer_vulkan/liverpool_to_vk.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"

namespace Vulkan {

using Shader::LogicalStage;
using Shader::Output;
using Shader::Stage;

constexpr static auto SpirvVersion1_6 = 0x00010600U;

constexpr static std::array DescriptorHeapSizes = {
    vk::DescriptorPoolSize{vk::DescriptorType::eUniformBuffer, 512},
    vk::DescriptorPoolSize{vk::DescriptorType::eStorageBuffer, 8192},
    vk::DescriptorPoolSize{vk::DescriptorType::eSampledImage, 8192},
    vk::DescriptorPoolSize{vk::DescriptorType::eStorageImage, 1024},
    vk::DescriptorPoolSize{vk::DescriptorType::eSampler, 1024},
};

// Packed exports skip targets with a zero CB_SHADER_MASK nibble (upstream PR #5279).
static bool IsDualSourceBlending(const AmdGpu::BlendControl& blend) {
    return blend.enable &&
           (LiverpoolToVK::IsDualSourceBlendFactor(blend.color_dst_factor) ||
            LiverpoolToVK::IsDualSourceBlendFactor(blend.color_src_factor) ||
            (blend.separate_alpha_blend &&
             (LiverpoolToVK::IsDualSourceBlendFactor(blend.alpha_dst_factor) ||
              LiverpoolToVK::IsDualSourceBlendFactor(blend.alpha_src_factor))));
}

u32 MapOutputs(std::span<Shader::OutputMap, 3> outputs, const AmdGpu::VsOutputControl& ctl) {
    u32 num_outputs = 0;

    if (ctl.vs_out_misc_enable) {
        auto& misc_vec = outputs[num_outputs++];
        misc_vec[0] = ctl.use_vtx_point_size ? Output::PointSize : Output::None;
        misc_vec[1] = ctl.use_vtx_edge_flag
                          ? Output::EdgeFlag
                          : (ctl.use_vtx_gs_cut_flag ? Output::GsCutFlag : Output::None);
        misc_vec[2] =
            ctl.use_vtx_kill_flag
                ? Output::KillFlag
                : (ctl.use_vtx_render_target_idx ? Output::RenderTargetIndex : Output::None);
        misc_vec[3] = ctl.use_vtx_viewport_idx ? Output::ViewportIndex : Output::None;
    }

    if (ctl.vs_out_ccdist0_enable) {
        auto& ccdist0 = outputs[num_outputs++];
        ccdist0[0] = ctl.IsClipDistEnabled(0)
                         ? Output::ClipDist0
                         : (ctl.IsCullDistEnabled(0) ? Output::CullDist0 : Output::None);
        ccdist0[1] = ctl.IsClipDistEnabled(1)
                         ? Output::ClipDist1
                         : (ctl.IsCullDistEnabled(1) ? Output::CullDist1 : Output::None);
        ccdist0[2] = ctl.IsClipDistEnabled(2)
                         ? Output::ClipDist2
                         : (ctl.IsCullDistEnabled(2) ? Output::CullDist2 : Output::None);
        ccdist0[3] = ctl.IsClipDistEnabled(3)
                         ? Output::ClipDist3
                         : (ctl.IsCullDistEnabled(3) ? Output::CullDist3 : Output::None);
    }

    if (ctl.vs_out_ccdist1_enable) {
        auto& ccdist1 = outputs[num_outputs++];
        ccdist1[0] = ctl.IsClipDistEnabled(4)
                         ? Output::ClipDist4
                         : (ctl.IsCullDistEnabled(4) ? Output::CullDist4 : Output::None);
        ccdist1[1] = ctl.IsClipDistEnabled(5)
                         ? Output::ClipDist5
                         : (ctl.IsCullDistEnabled(5) ? Output::CullDist5 : Output::None);
        ccdist1[2] = ctl.IsClipDistEnabled(6)
                         ? Output::ClipDist6
                         : (ctl.IsCullDistEnabled(6) ? Output::CullDist6 : Output::None);
        ccdist1[3] = ctl.IsClipDistEnabled(7)
                         ? Output::ClipDist7
                         : (ctl.IsCullDistEnabled(7) ? Output::CullDist7 : Output::None);
    }

    return num_outputs;
}

const Shader::RuntimeInfo& PipelineCache::BuildRuntimeInfo(Stage stage, LogicalStage l_stage) {
    auto& info = runtime_infos[u32(l_stage)];
    const auto& regs = liverpool->regs;
    const auto BuildCommon = [&](const auto& program) {
        info.num_user_data = program.settings.num_user_regs;
        info.num_input_vgprs = program.settings.vgpr_comp_cnt;
        info.num_allocated_vgprs = program.NumVgprs();
        info.fp_denorm_mode32 = program.settings.fp_denorm_mode32;
        info.fp_denorm_mode16_64 = program.settings.fp_denorm_mode64;
        info.fp_round_mode32 = program.settings.fp_round_mode32;
        info.fp_round_mode16_64 = program.settings.fp_round_mode64;
    };
    info.Initialize(stage);
    switch (stage) {
    case Stage::Local: {
        BuildCommon(regs.ls_program);
        Shader::TessellationDataConstantBuffer tess_constants{};
        const auto* hull_info = infos[u32(Shader::LogicalStage::TessellationControl)];
        hull_info->ReadTessConstantBuffer(tess_constants);
        info.ls_info.ls_stride = tess_constants.ls_stride;
        break;
    }
    case Stage::Hull: {
        BuildCommon(regs.hs_program);
        info.hs_info.num_input_control_points = regs.ls_hs_config.hs_input_control_points;
        info.hs_info.num_threads = regs.ls_hs_config.hs_output_control_points;
        info.hs_info.tess_type = regs.tess_config.type;
        info.hs_info.offchip_lds_enable = regs.hs_program.settings.oc_lds_en;

        // We need to initialize most hs_info fields after finding the V# with tess constants
        break;
    }
    case Stage::Export: {
        BuildCommon(regs.es_program);
        info.es_info.vertex_data_size = regs.vgt_esgs_ring_itemsize;
        if (l_stage == LogicalStage::TessellationEval) {
            info.es_vs_info.tess_type = regs.tess_config.type;
            info.es_vs_info.tess_topology = regs.tess_config.topology;
            info.es_vs_info.tess_partitioning = regs.tess_config.partitioning;
        }
        break;
    }
    case Stage::Vertex: {
        BuildCommon(regs.vs_program);
        info.vs_info.step_rate_0 = regs.vgt_instance_step_rate_0;
        info.vs_info.step_rate_1 = regs.vgt_instance_step_rate_1;
        info.vs_info.num_outputs = MapOutputs(info.vs_info.outputs, regs.vs_output_control);
        info.vs_info.emulate_depth_negative_one_to_one =
            !instance.IsDepthClipControlSupported() &&
            regs.clipper_control.clip_space == AmdGpu::ClipSpace::MinusWToW;
        info.vs_info.tess_emulated_primitive =
            regs.primitive_type == AmdGpu::PrimitiveType::RectList ||
            regs.primitive_type == AmdGpu::PrimitiveType::QuadList;
        info.vs_info.clip_disable = regs.IsClipDisabled();
        if (l_stage == LogicalStage::TessellationEval) {
            info.es_vs_info.tess_type = regs.tess_config.type;
            info.es_vs_info.tess_topology = regs.tess_config.topology;
            info.es_vs_info.tess_partitioning = regs.tess_config.partitioning;
        }
        break;
    }
    case Stage::Geometry: {
        BuildCommon(regs.gs_program);
        auto& gs_info = info.gs_info;
        gs_info.num_outputs = MapOutputs(gs_info.outputs, regs.vs_output_control);
        gs_info.output_vertices = regs.vgt_gs_max_vert_out;
        gs_info.num_invocations =
            regs.vgt_gs_instance_cnt.IsEnabled() ? regs.vgt_gs_instance_cnt.count : 1;
        if (regs.stage_enable.raw == AmdGpu::ShaderStageEnable::LsHsEsGs) {
            gs_info.in_primitive = [&]() {
                switch (regs.tess_config.topology) {
                case AmdGpu::TessellationTopology::Point:
                    return AmdGpu::PrimitiveType::PointList;
                case AmdGpu::TessellationTopology::Line:
                    return AmdGpu::PrimitiveType::LineList;
                case AmdGpu::TessellationTopology::TriangleCw:
                case AmdGpu::TessellationTopology::TriangleCcw:
                    return AmdGpu::PrimitiveType::TriangleList;
                default:
                    UNREACHABLE();
                }
            }();
        } else {
            gs_info.in_primitive = regs.primitive_type;
        }
        for (u32 stream_id = 0; stream_id < Shader::GsMaxOutputStreams; ++stream_id) {
            gs_info.out_primitive[stream_id] =
                regs.vgt_gs_out_prim_type.GetPrimitiveType(stream_id);
        }
        gs_info.in_vertex_data_size = regs.vgt_esgs_ring_itemsize;
        gs_info.out_vertex_data_size = regs.vgt_gs_vert_itemsize[0];
        gs_info.mode = regs.vgt_gs_mode.mode;
        const auto params_vc = AmdGpu::GetParams(regs.vs_program);
        gs_info.vs_copy = params_vc.code;
        gs_info.vs_copy_hash = params_vc.hash;
        DumpShader(gs_info.vs_copy, gs_info.vs_copy_hash, Shader::Stage::Vertex, 0, "copy.bin");
        break;
    }
    case Stage::Fragment: {
        BuildCommon(regs.ps_program);
        info.fs_info.en_flags = regs.ps_input_ena;
        info.fs_info.addr_flags = regs.ps_input_addr;
        info.fs_info.num_inputs = regs.num_interp;
        info.fs_info.z_export_format = regs.z_export_format;
        u8 stencil_ref_export_enable = regs.depth_shader_control.stencil_op_val_export_enable |
                                       regs.depth_shader_control.stencil_test_val_export_enable;
        info.fs_info.mrtz_mask = regs.depth_shader_control.z_export_enable |
                                 (stencil_ref_export_enable << 1) |
                                 (regs.depth_shader_control.mask_export_enable << 2) |
                                 (regs.depth_shader_control.coverage_to_mask_enable << 3);
        info.fs_info.dual_source_blending = IsDualSourceBlending(regs.blend_control[0]);
        info.fs_info.cb_shader_mask =
            !info.fs_info.dual_source_blending && regs.color_shader_mask.HasExportHoles()
                ? regs.color_shader_mask.raw : 0;
        const auto& ps_inputs = regs.ps_inputs;
        for (u32 i = 0; i < regs.num_interp; i++) {
            info.fs_info.inputs[i] = {
                .param_index = u8(ps_inputs[i].input_offset),
                .is_default = bool(ps_inputs[i].use_default),
                .is_flat = bool(ps_inputs[i].flat_shade),
                .default_value = u8(ps_inputs[i].default_value),
            };
        }
        for (u32 i = 0; i < Shader::MaxColorBuffers; i++) {
            info.fs_info.color_buffers[i] = graphics_key.color_buffers[i];
            Shader::NormalizeColorBuffer(info.fs_info.color_buffers[i], profile.needs_unorm_fixup);
        }
        info.fs_info.clip_distance_emulation =
            regs.vs_output_control.clip_distance_enable &&
            !regs.stage_enable.IsStageEnabled(static_cast<u32>(Stage::Local)) &&
            profile.needs_clip_distance_emulation;
        break;
    }
    case Stage::Compute: {
        const auto& cs_pgm = liverpool->GetCsRegs();
        info.num_user_data = cs_pgm.settings.num_user_regs;
        info.num_allocated_vgprs = cs_pgm.settings.num_vgprs * 4;
        info.cs_info.workgroup_size = {cs_pgm.num_thread_x.full, cs_pgm.num_thread_y.full,
                                       cs_pgm.num_thread_z.full};
        info.cs_info.tgid_enable = {cs_pgm.IsTgidEnabled(0), cs_pgm.IsTgidEnabled(1),
                                    cs_pgm.IsTgidEnabled(2)};
        info.cs_info.shared_memory_size = cs_pgm.SharedMemSize();
        break;
    }
    default:
        break;
    }
    return info;
}

PipelineCache::PipelineCache(const Instance& instance_, Scheduler& scheduler_,
                             AmdGpu::Liverpool* liverpool_)
    : instance{instance_}, scheduler{scheduler_}, liverpool{liverpool_},
      desc_heap{instance, scheduler.GetMasterSemaphore(), DescriptorHeapSizes} {
    if (DrawReuseEnabled()) {
        desc_heap.RecycleSets();
    }
    const auto& vk12_props = instance.GetVk12Properties();
    profile = Shader::Profile{
        // When binding a UBO, we calculate its size considering the offset in the larger buffer
        // cache underlying resource. In some cases, it may produce sizes exceeding the system
        // maximum allowed UBO range, so we need to reduce the threshold to prevent issues.
        .max_ubo_size = instance.UniformMaxSize() - instance.UniformMinAlignment(),
        .max_viewport_width = instance.GetMaxViewportWidth(),
        .max_viewport_height = instance.GetMaxViewportHeight(),
        .max_shared_memory_size = instance.MaxComputeSharedMemorySize(),
        .supported_spirv = SpirvVersion1_6,
        .subgroup_size = instance.SubgroupSize(),
        .support_int8 = instance.IsShaderInt8Supported(),
        .support_int16 = instance.IsShaderInt16Supported(),
        .support_int64 = instance.IsShaderInt64Supported(),
        .support_float16 = instance.IsShaderFloat16Supported(),
        .support_float64 = instance.IsShaderFloat64Supported(),
        .supports_denorm_behavior_independence =
            vk12_props.denormBehaviorIndependence != vk::ShaderFloatControlsIndependence::eNone,
        .supports_rounding_mode_independence =
            vk12_props.roundingModeIndependence != vk::ShaderFloatControlsIndependence::eNone,
        .support_fp16_denorm_preserve = bool(vk12_props.shaderDenormPreserveFloat16),
        .support_fp16_denorm_flush = bool(vk12_props.shaderDenormFlushToZeroFloat16),
        .support_fp16_round_to_zero = bool(vk12_props.shaderRoundingModeRTZFloat16),
        .support_fp32_denorm_preserve = bool(vk12_props.shaderDenormPreserveFloat32),
        .support_fp32_denorm_flush = bool(vk12_props.shaderDenormFlushToZeroFloat32),
        .support_fp32_round_to_zero = bool(vk12_props.shaderRoundingModeRTZFloat32),
        .support_fp64_denorm_preserve = bool(vk12_props.shaderDenormPreserveFloat64),
        .support_fp64_denorm_flush = bool(vk12_props.shaderDenormFlushToZeroFloat64),
        .support_fp64_round_to_zero = bool(vk12_props.shaderRoundingModeRTZFloat64),
        .support_fp16_signed_zero_inf_nan_preserve =
            bool(vk12_props.shaderSignedZeroInfNanPreserveFloat16),
        .support_fp32_signed_zero_inf_nan_preserve =
            bool(vk12_props.shaderSignedZeroInfNanPreserveFloat32),
        .support_fp64_signed_zero_inf_nan_preserve =
            bool(vk12_props.shaderSignedZeroInfNanPreserveFloat64),
        .support_legacy_vertex_attributes = instance_.IsLegacyVertexAttributesSupported(),
        .supports_image_load_store_lod = instance_.IsImageLoadStoreLodSupported(),
        .supports_native_cube_calc = instance_.IsAmdGcnShaderSupported(),
        .supports_trinary_minmax = instance_.IsAmdShaderTrinaryMinMaxSupported(),
        .supports_buffer_fp32_atomic_min_max =
            instance_.IsShaderAtomicFloatBuffer32MinMaxSupported(),
        .supports_image_fp32_atomic_min_max = instance_.IsShaderAtomicFloatImage32MinMaxSupported(),
        .supports_buffer_int64_atomics = instance_.IsBufferInt64AtomicsSupported(),
        .supports_shared_int64_atomics = instance_.IsSharedInt64AtomicsSupported(),
        .supports_workgroup_explicit_memory_layout =
            instance_.IsWorkgroupMemoryExplicitLayoutSupported(),
        .supports_amd_shader_explicit_vertex_parameter =
            instance_.IsAmdShaderExplicitVertexParameterSupported(),
        .supports_fragment_shader_barycentric = instance_.IsFragmentShaderBarycentricSupported(),
        .needs_manual_interpolation = instance.IsFragmentShaderBarycentricSupported() &&
                                      instance.GetDriverID() == vk::DriverId::eNvidiaProprietary,
        .needs_lds_barriers = instance.GetDriverID() == vk::DriverId::eNvidiaProprietary ||
                              instance.GetDriverID() == vk::DriverId::eMesaKosmickrisp,
        .needs_buffer_offsets = instance.StorageMinAlignment() > 4,
        .needs_unorm_fixup = instance.GetDriverID() == vk::DriverId::eMesaKosmickrisp,
        // SHADPS4_NATIVE_CLIP_DISTANCE=1: let the GPU clip. The emulation discards in the
        // fragment shader, so depth-only passes are not clipped at all, and a title that draws
        // both eyes with one instanced call relies on that clipping to keep each eye in its half.
        .needs_clip_distance_emulation = instance.GetDriverID() == vk::DriverId::eNvidiaProprietary &&
                                         std::getenv("SHADPS4_NATIVE_CLIP_DISTANCE") == nullptr,
        .needs_bit_preserving_buffer0_loads =
            ShouldForceBitPreservingBuffer0Loads(instance_.GetModelName()),
        .supports_shader_stencil_export = instance_.IsShaderStencilExportSupported(),
        .supports_shader_cull_distance = instance_.IsShaderCullDistanceSupported(),
        .max_clip_distances = instance_.GetMaxClipDistances(),
        .max_cull_distances = instance_.GetMaxCullDistances(),
        .max_combined_clip_and_cull_distances = instance_.GetMaxCombinedClipAndCullDistances(),
    };
    if (profile.needs_bit_preserving_buffer0_loads) {
        LOG_WARNING(Render_Vulkan,
                    "Forcing buffer #0 F32 loads as U32 bitcast on {} (IEEE-bit preserving)",
                    instance_.GetModelName());
    }
    // Before the preload, which builds the pipelines of the player's cache with it.
    CreateVulkanPipelineCache();
    WarmUp();

    // SHADPS4_PREPARE_SHADERS=1: only load the cache (and import a shader pack into it), then
    // exit before the title runs.
    if (const char* prepare = std::getenv("SHADPS4_PREPARE_SHADERS");
        prepare != nullptr && std::string_view{prepare} == "1") {
        if (const char* score = std::getenv("SHADPS4_SCORE_PREBUILT"); score && *score) {
            ScorePrebuild(score);
        } else if (const char* prebuild = std::getenv("SHADPS4_PREBUILD_SHADERS");
                   prebuild == nullptr || std::string_view{prebuild} != "0") {
            PrebuildShaders();
        }
        Storage::DataBase::Instance().Close();
        LOG_INFO(Render, "Shaders prepared");
        std::quick_exit(0);
    }
    OpenPrebuiltStore();
    ReportCoverage();
    if (const char* verify = std::getenv("SHADPS4_VERIFY_PREBUILT");
        verify != nullptr && std::string_view{verify} == "1") {
        verify_stored = true;
        LOG_INFO(Render_Vulkan, "Stored shaders are translated too and compared");
    }

    if (!vk_cache_path.empty()) {
        vk_cache_new += coverage.keys.loaded;
        vk_cache_saver = std::jthread([this](std::stop_token stop) { VulkanCacheSaveThread(stop); });
    }

    const char* async_setting = std::getenv("SHADPS4_ASYNC_PIPELINES");
    async_pipelines = instance.IsVertexInputDynamicState() && !EmulatorSettings.IsShaderCollect() &&
                      !(async_setting != nullptr && async_setting[0] == '0');
    if (async_pipelines) {
        const char* gate_setting = std::getenv("SHADPS4_PIPELINE_DEPTH_GATE");
        depth_gate = gate_setting != nullptr && gate_setting[0] == '1';
        if (const char* at = std::getenv("SHADPS4_DBG_DROP_BASE_PASS_AT")) {
            dbg_drop_base_passes = std::chrono::milliseconds{
                static_cast<s64>(std::max(std::atof(at), 0.0) * 1000.0)};
            dbg_drop_time = std::chrono::steady_clock::now() + dbg_drop_base_passes;
        }
        if (const char* delay = std::getenv("SHADPS4_DBG_BASE_PASS_DELAY_MS")) {
            dbg_base_pass_delay = std::chrono::milliseconds{std::max(std::atoi(delay), 0)};
        }
        hole_wait_budget = DefaultHoleWait;
        if (const char* wait = std::getenv("SHADPS4_PIPELINE_WAIT_MS")) {
            hole_wait_budget = std::chrono::microseconds{
                static_cast<s64>(std::clamp(std::atof(wait), 0.0, 1000.0) * 1000.0)};
        }
        u32 threads = std::clamp(std::thread::hardware_concurrency() / 4, 2u, 6u);
        if (const char* setting = std::getenv("SHADPS4_PIPELINE_THREADS")) {
            threads = static_cast<u32>(std::clamp(std::atoi(setting), 1, 32));
        }
        for (u32 i = 0; i < threads; ++i) {
            build_threads.emplace_back([this](std::stop_token stop) { BuildThread(stop); });
        }
        LOG_INFO(Render_Vulkan, "Graphics pipelines are built on {} threads of their own",
                 threads);
    }
}

PipelineCache::~PipelineCache() {
    ReportMisses(true);
    SaveVulkanPipelineCache();
}

namespace {

/// In front of the data vkGetPipelineCacheData gives: what it was made on, and a hash of it.
struct VulkanCacheFile {
    std::array<char, 8> magic;
    u32 vendor_id;
    u32 device_id;
    u32 driver_version;
    std::array<u8, VK_UUID_SIZE> uuid;
    u32 pad;
    u64 size;
    u64 hash;
};
static_assert(sizeof(VulkanCacheFile) == 56);
constexpr std::array<char, 8> VulkanCacheMagic = {'F', 'Z', 'H', 'V', 'K', 'P', 'C', '1'};

} // namespace

void PipelineCache::CreateVulkanPipelineCache() {
    const auto device = instance.GetDevice();
    std::vector<u8> data;
    const auto uuid = instance.GetPipelineCacheUUID();
    if (EmulatorSettings.IsPipelineCacheEnabled()) {
        const auto& elf = Common::ElfInfo::Instance();
        vk_cache_path = Common::FS::GetUserPath(Common::FS::PathType::CacheDir) /
                        fmt::format("{}.vkcache-{:04x}-{:04x}-{:08x}.bin", elf.GameSerial(),
                                    instance.GetVendorID(), instance.GetDeviceID(),
                                    instance.GetDriverVersion());
        std::ifstream file{vk_cache_path, std::ios::binary};
        VulkanCacheFile header{};
        if (file && file.read(reinterpret_cast<char*>(&header), sizeof(header))) {
            vk_cache_state = "stale";
            // The driver's own header: its size and version (one), the vendor, the device and
            // the cache's UUID.
            struct {
                u32 size;
                u32 version;
                u32 vendor_id;
                u32 device_id;
                std::array<u8, VK_UUID_SIZE> uuid;
            } vulkan{};
            if (header.magic == VulkanCacheMagic && header.vendor_id == instance.GetVendorID() &&
                header.device_id == instance.GetDeviceID() &&
                header.driver_version == instance.GetDriverVersion() &&
                std::ranges::equal(header.uuid, uuid) && header.size >= sizeof(vulkan) &&
                header.size <= 1_GB) {
                data.resize(header.size);
                if (!file.read(reinterpret_cast<char*>(data.data()), data.size()) ||
                    XXH3_64bits(data.data(), data.size()) != header.hash) {
                    data.clear();
                } else {
                    std::memcpy(&vulkan, data.data(), sizeof(vulkan));
                    if (vulkan.size < sizeof(vulkan) || vulkan.version != 1 ||
                        vulkan.vendor_id != header.vendor_id ||
                        vulkan.device_id != header.device_id || vulkan.uuid != header.uuid) {
                        data.clear();
                    }
                }
            }
            if (!data.empty()) {
                vk_cache_state = "loaded";
            }
        }
    }
    vk::PipelineCacheCreateInfo info{};
    info.initialDataSize = data.size();
    info.pInitialData = data.data();
    auto [result, cache] = device.createPipelineCacheUnique(info);
    if (result != vk::Result::eSuccess && !data.empty()) {
        LOG_WARNING(Render_Vulkan, "Saved Vulkan pipeline cache not taken: {}",
                    vk::to_string(result));
        data.clear();
        vk_cache_state = "stale";
        auto empty = device.createPipelineCacheUnique({});
        result = empty.result;
        cache = std::move(empty.value);
    }
    ASSERT_MSG(result == vk::Result::eSuccess, "Failed to create pipeline cache: {}",
               vk::to_string(result));
    pipeline_cache = std::move(cache);
    vk_cache_loaded = data.size();
    if (!vk_cache_path.empty()) {
        LOG_INFO(Render_Vulkan, "Vulkan pipeline cache: {} ({:.1f} MiB) from {}", vk_cache_state,
                 vk_cache_loaded / 1048576.0, vk_cache_path.filename().string());
    }
}

void PipelineCache::SaveVulkanPipelineCache() {
    if (vk_cache_path.empty() || !pipeline_cache || vk_cache_new.exchange(0) == 0) {
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    const auto [result, data] = instance.GetDevice().getPipelineCacheData(*pipeline_cache);
    if (result != vk::Result::eSuccess || data.empty()) {
        LOG_WARNING(Render_Vulkan, "Vulkan pipeline cache not saved: {}", vk::to_string(result));
        return;
    }
    VulkanCacheFile header{};
    header.magic = VulkanCacheMagic;
    header.vendor_id = instance.GetVendorID();
    header.device_id = instance.GetDeviceID();
    header.driver_version = instance.GetDriverVersion();
    const auto uuid = instance.GetPipelineCacheUUID();
    std::ranges::copy(uuid, header.uuid.begin());
    header.size = data.size();
    header.hash = XXH3_64bits(data.data(), data.size());
    // Written whole beside it, then put in its place: a start never reads half a file.
    auto temp = vk_cache_path;
    temp += ".tmp";
    {
        std::ofstream file{temp, std::ios::binary | std::ios::trunc};
        file.write(reinterpret_cast<const char*>(&header), sizeof(header));
        file.write(reinterpret_cast<const char*>(data.data()), data.size());
        if (!file.flush()) {
            LOG_WARNING(Render_Vulkan, "Vulkan pipeline cache not saved: cannot write {}",
                        temp.string());
            return;
        }
    }
    std::error_code ec;
    std::filesystem::rename(temp, vk_cache_path, ec);
    if (ec) {
        LOG_WARNING(Render_Vulkan, "Vulkan pipeline cache not saved: {}", ec.message());
        std::filesystem::remove(temp, ec);
        return;
    }
    LOG_INFO(Render_Vulkan, "Vulkan pipeline cache saved: {:.1f} MiB in {:.1f} ms",
             data.size() / 1048576.0,
             std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                 .count());
}

void PipelineCache::VulkanCacheSaveThread(std::stop_token stop) {
    Common::SetCurrentThreadName("shadPS4:VkCacheSaver");
    std::mutex mutex;
    std::condition_variable_any cv;
    std::unique_lock lk{mutex};
    while (!cv.wait_for(lk, stop, VulkanCacheSaveInterval, [] { return false; })) {
        if (stop.stop_requested()) {
            return;
        }
        SaveVulkanPipelineCache();
    }
}

void SpecializationDifferences(const Shader::StageSpecialization& a,
                               const Shader::StageSpecialization& b,
                               boost::container::small_vector<std::string_view, 8>& out) {
    const auto add = [&out](std::string_view field) {
        if (std::ranges::find(out, field) == out.end()) {
            out.push_back(field);
        }
    };
    if (a.start != b.start) {
        add("start");
    }
    const auto& ra = a.runtime_info;
    const auto& rb = b.runtime_info;
    if (ra.stage != rb.stage || ra.num_user_data != rb.num_user_data ||
        ra.num_input_vgprs != rb.num_input_vgprs ||
        ra.num_allocated_vgprs != rb.num_allocated_vgprs ||
        ra.fp_denorm_mode32 != rb.fp_denorm_mode32 ||
        ra.fp_denorm_mode16_64 != rb.fp_denorm_mode16_64 ||
        ra.fp_round_mode32 != rb.fp_round_mode32 ||
        ra.fp_round_mode16_64 != rb.fp_round_mode16_64) {
        add("runtime_info");
    } else if (ra.stage == Shader::Stage::Fragment) {
        const auto& fa = ra.fs_info;
        const auto& fb = rb.fs_info;
        if (!std::ranges::equal(fa.color_buffers, fb.color_buffers)) {
            add("runtime_info.color_buffers");
        }
        if (fa.num_inputs != fb.num_inputs || fa.inputs != fb.inputs) {
            add("runtime_info.ps_inputs");
        }
        if (fa.en_flags != fb.en_flags || fa.addr_flags != fb.addr_flags ||
            fa.cb_shader_mask != fb.cb_shader_mask || fa.z_export_format != fb.z_export_format ||
            fa.mrtz_mask != fb.mrtz_mask || fa.dual_source_blending != fb.dual_source_blending ||
            fa.clip_distance_emulation != fb.clip_distance_emulation) {
            add("runtime_info.fs_other");
        }
    } else if (!(ra == rb)) {
        add("runtime_info");
    }
    if (a.bitset != b.bitset) {
        add("bound_resources");
    }
    if (a.fetch_shader_data != b.fetch_shader_data) {
        add("fetch_shader");
    }
    if (a.vs_attribs.size() != b.vs_attribs.size()) {
        add("vs_attribs");
    } else {
        for (size_t i = 0; i < a.vs_attribs.size(); ++i) {
            if (a.vs_attribs[i].divisor != b.vs_attribs[i].divisor) {
                add("vs_attribs.divisor");
            }
            if (a.vs_attribs[i].num_class != b.vs_attribs[i].num_class) {
                add("vs_attribs.num_class");
            }
            if (a.vs_attribs[i].dst_select != b.vs_attribs[i].dst_select) {
                add("vs_attribs.dst_select");
            }
            if (a.vs_attribs[i].num_conversion != b.vs_attribs[i].num_conversion) {
                add("vs_attribs.num_conversion");
            }
        }
    }
    if (a.buffers.size() != b.buffers.size()) {
        add("buffers");
    } else {
        for (size_t i = 0; i < a.buffers.size(); ++i) {
            const auto& x = a.buffers[i];
            const auto& y = b.buffers[i];
            if (!b.bitset[i] || x == y) {
                continue;
            }
            if (x.stride != y.stride) {
                add("buffers.stride");
            }
            if (x.is_storage != y.is_storage || x.is_formatted != y.is_formatted ||
                x.swizzle_enable != y.swizzle_enable) {
                add("buffers.kind");
            }
            if (x.data_format != y.data_format || x.num_format != y.num_format ||
                x.dst_select != y.dst_select || x.num_conversion != y.num_conversion) {
                add("buffers.format");
            }
            if (x.index_stride != y.index_stride || x.element_size != y.element_size) {
                add("buffers.swizzle");
            }
        }
    }
    if (a.images.size() != b.images.size()) {
        add("images");
    } else {
        for (size_t i = 0; i < a.images.size(); ++i) {
            const auto& x = a.images[i];
            const auto& y = b.images[i];
            if (!b.bitset[a.buffers.size() + i] || x == y) {
                continue;
            }
            if (x.type != y.type || x.is_1d_hosted_as_2d != y.is_1d_hosted_as_2d ||
                x.is_cube != y.is_cube) {
                add("images.type");
            }
            if (x.is_integer != y.is_integer) {
                add("images.is_integer");
            }
            if (x.is_storage != y.is_storage) {
                add("images.is_storage");
            }
            if (x.is_srgb != y.is_srgb) {
                add("images.is_srgb");
            }
            if (x.dst_select != y.dst_select) {
                add("images.dst_select");
            }
            if (x.num_conversion != y.num_conversion) {
                add("images.num_conversion");
            }
            if (x.num_bindings != y.num_bindings) {
                add("images.num_bindings");
            }
        }
    }
    if (a.fmasks != b.fmasks) {
        add("fmasks");
    }
    if (a.samplers.size() != b.samplers.size()) {
        add("samplers");
    } else {
        for (size_t i = 0; i < a.samplers.size(); ++i) {
            if (a.samplers[i].force_unnormalized != b.samplers[i].force_unnormalized) {
                add("samplers.force_unnormalized");
            }
            if (a.samplers[i].force_degamma != b.samplers[i].force_degamma) {
                add("samplers.force_degamma");
            }
        }
    }
}

void PipelineCache::CountMiss(const Program* program, const Shader::StageSpecialization& spec) {
    if (program == nullptr || program->modules.empty()) {
        ++misses.programs;
    } else {
        ++misses.permutations;
        boost::container::small_vector<std::string_view, 8> nearest;
        bool first = true;
        for (const auto& m : program->modules) {
            if (!m.spec.Valid()) {
                continue;
            }
            boost::container::small_vector<std::string_view, 8> fields;
            SpecializationDifferences(m.spec, spec, fields);
            if (first || fields.size() < nearest.size()) {
                nearest = std::move(fields);
                first = false;
            }
        }
        if (nearest.empty()) {
            ++misses.same_specialization;
        }
        std::string fields;
        for (const auto field : nearest) {
            ++misses.fields[field];
            fmt::format_to(std::back_inserter(fields), "{}{}", fields.empty() ? "" : ", ", field);
        }
        LOG_INFO(Render_Vulkan, "Shader miss: permutation {} of {} shader {:#x}, differing in: {}",
                 program->modules.size(), program->info.stage, program->info.pgm_hash,
                 fields.empty() ? "-" : fields);
    }
    ReportMisses(false);
}

void PipelineCache::ReportMisses(bool force) {
    const u32 total = misses.programs + misses.permutations;
    const u32 events = total + std::accumulate(coverage.new_ready.begin(),
                                               coverage.new_ready.end(), u32{0}) +
                       std::accumulate(coverage.new_translated.begin(),
                                       coverage.new_translated.end(), u32{0}) +
                       std::accumulate(store_counts.store_hits.begin(),
                                       store_counts.store_hits.end(), u32{0}) +
                       std::accumulate(store_counts.cache_hits.begin(),
                                       store_counts.cache_hits.end(), u32{0}) +
                       [this] {
                           std::scoped_lock lk{builds_mutex};
                           return builds.graphics[0].count + builds.graphics[1].count;
                       }();
    const auto now = std::chrono::steady_clock::now();
    if (events == misses.reported_total ||
        (!force && now - misses.reported < MissReportInterval)) {
        return;
    }
    misses.reported = now;
    misses.reported_total = events;
    std::string fields;
    for (const auto& [field, count] : misses.fields) {
        fmt::format_to(std::back_inserter(fields), "{}{} {}", fields.empty() ? "" : ", ", field,
                       count);
    }
    LOG_INFO(Render_Vulkan,
             "Shader misses: {} translated while the game runs, {} new programs, {} new "
             "permutations ({} of a list's specialization not taken; differing from the nearest "
             "permutation in: {})",
             total, misses.programs, misses.permutations, misses.same_specialization,
             fields.empty() ? "-" : fields);

    const auto& counts = store_counts;
    const auto by_stage = [](const std::array<u32, 7>& values) {
        return fmt::format("fs {}, vs {}, cs {}, other {}",
                           values[static_cast<size_t>(Stage::Fragment)],
                           values[static_cast<size_t>(Stage::Vertex)],
                           values[static_cast<size_t>(Stage::Compute)],
                           values[static_cast<size_t>(Stage::Geometry)] +
                               values[static_cast<size_t>(Stage::Export)] +
                               values[static_cast<size_t>(Stage::Hull)] +
                               values[static_cast<size_t>(Stage::Local)]);
    };
    const auto sum = [](const std::array<u32, 7>& values) {
        return std::accumulate(values.begin(), values.end(), u32{0});
    };
    const u32 hits = sum(counts.store_hits) + sum(counts.cache_hits);
    std::string store_fields;
    for (const auto& [field, count] : counts.fields) {
        fmt::format_to(std::back_inserter(store_fields), "{}{} {}",
                       store_fields.empty() ? "" : ", ", field, count);
    }
    LOG_INFO(Render_Vulkan,
             "Stored shaders: {} taken from the prebuilt store ({}), {} from the player's cache "
             "({}), {} translated ({}): {} not stored, {} stored for other draws (differing in: "
             "{}); a stored shader took {:.3f} ms on average, {:.3f} ms at most; {} verified, {} "
             "not what the draw translates to",
             sum(counts.store_hits), by_stage(counts.store_hits), sum(counts.cache_hits),
             by_stage(counts.cache_hits), sum(counts.translated), by_stage(counts.translated),
             counts.not_stored, counts.other_specialization,
             store_fields.empty() ? "-" : store_fields,
             hits ? std::chrono::duration<double, std::milli>(counts.hit_total).count() / hits
                  : 0.0,
             std::chrono::duration<double, std::milli>(counts.hit_max).count(), counts.verified,
             counts.verify_mismatches);
    ReportCoverage();
}

void PipelineCache::CountNewPipeline(bool compute) {
    const size_t kind = compute ? 1 : 0;
    ++(coverage.lookup_translations != 0 ? coverage.new_translated : coverage.new_ready)[kind];
    ReportMisses(false);
}

// One block of lines, each "Coverage <n> <section>: key=value ...", the same at every report:
// tools/shader-coverage.py makes a table of the last one in a log.
void PipelineCache::ReportCoverage() {
    static u32 report_number = 0;
    const u32 n = ++report_number;
    const auto stages = [](const std::array<u32, 7>& values) {
        const u32 other = values[static_cast<size_t>(Stage::Geometry)] +
                          values[static_cast<size_t>(Stage::Export)] +
                          values[static_cast<size_t>(Stage::Hull)] +
                          values[static_cast<size_t>(Stage::Local)];
        return fmt::format("fs={} vs={} cs={} other={}", values[static_cast<size_t>(Stage::Fragment)],
                           values[static_cast<size_t>(Stage::Vertex)],
                           values[static_cast<size_t>(Stage::Compute)], other);
    };
    const auto& c = coverage;
    const auto& s = store_counts;
    LOG_INFO(Render_Vulkan, "Coverage {} found: {}", n, stages(c.found));
    std::string excluded;
    for (const auto& [reason, count] : c.excluded) {
        fmt::format_to(std::back_inserter(excluded), " excluded[{}]={}", reason, count);
    }
    LOG_INFO(Render_Vulkan, "Coverage {} prebuilt: programs {} variants {}{}", n,
             stages(c.prebuilt), stages(c.variants), excluded);
    LOG_INFO(Render_Vulkan,
             "Coverage {} candidate_pipelines: keys={} not_created={} other_version={} "
             "invalid={} skipped={}",
             n, c.keys.total, c.keys.total - c.keys.loaded, c.keys.other_version, c.keys.invalid,
             c.keys.skipped);
    LOG_INFO(Render_Vulkan, "Coverage {} preloaded_pipelines: created={}", n, c.keys.loaded);
    std::string fields;
    for (const auto& [field, count] : s.fields) {
        fmt::format_to(std::back_inserter(fields), " differs[{}]={}", field, count);
    }
    LOG_INFO(Render_Vulkan,
             "Coverage {} play_translations: total={} {} not_stored={} other_specialization={}{}", n,
             misses.programs + misses.permutations, stages(s.translated), s.not_stored,
             s.other_specialization, fields);
    LOG_INFO(Render_Vulkan, "Coverage {} play_store_hits: prebuilt={} cache={} {}", n,
             std::accumulate(s.store_hits.begin(), s.store_hits.end(), u32{0}),
             std::accumulate(s.cache_hits.begin(), s.cache_hits.end(), u32{0}),
             [&] {
                 std::array<u32, 7> all{};
                 for (size_t i = 0; i < all.size(); ++i) {
                     all[i] = s.store_hits[i] + s.cache_hits[i];
                 }
                 return stages(all);
             }());
    LOG_INFO(Render_Vulkan,
             "Coverage {} play_pipelines: graphics_shaders_ready={} graphics_translated={} "
             "compute_shaders_ready={} compute_translated={}",
             n, c.new_ready[0], c.new_translated[0], c.new_ready[1], c.new_translated[1]);
    const auto ms = [](std::chrono::steady_clock::duration d) {
        return static_cast<u64>(std::chrono::duration<double, std::milli>(d).count() + 0.5);
    };
    const auto times = [&ms](const char* name, const BuildTimes& t) {
        return fmt::format("{}={} {}_ms={} {}_max_ms={}", name, t.count, name, ms(t.total), name,
                           ms(t.max));
    };
    PipelineBuilds b;
    {
        std::scoped_lock lk{builds_mutex};
        b = builds;
    }
    LOG_INFO(Render_Vulkan,
             "Coverage {} play_pipeline_builds: {} {} {} {} built_on_draw={} draw_wait_ms={} "
             "draws_left_out={} vulkan_cache_loaded_kib={}",
             n, times("ready", b.graphics[0]), times("translated", b.graphics[1]),
             times("compute", b.compute), times("queued", b.queued), b.on_draw, ms(c.draw_wait),
             c.draws_left_out, vk_cache_loaded / 1024);
}

void PipelineCache::BuildThread(std::stop_token stop) {
    Common::SetCurrentThreadName("shadPS4:PipelineBuilder");
    while (true) {
        std::function<void()> job;
        {
            std::unique_lock lk{build_mutex};
            if (!build_cv.wait(lk, stop, [this] {
                    return !build_queue_first.empty() || !build_queue.empty();
                })) {
                return;
            }
            auto& queue = build_queue_first.empty() ? build_queue : build_queue_first;
            job = std::move(queue.front());
            queue.pop_front();
        }
        job();
    }
}

namespace {

/// The fetch shader data a permutation keeps, for PipelineCache::Result.
const Shader::Gcn::FetchShaderData* FetchShaderOf(const Shader::StageSpecialization& spec) {
    return spec.fetch_shader_data ? &*spec.fetch_shader_data : nullptr;
}

/// A copy of it for a pipeline to keep.
std::optional<const Shader::Gcn::FetchShaderData> OwnFetchShader(
    const Shader::Gcn::FetchShaderData* fetch_shader) {
    if (fetch_shader == nullptr) {
        return std::nullopt;
    }
    return *fetch_shader;
}

} // namespace

PipelineCache::DrawRole PipelineCache::RoleOfDraw() const {
    const auto& regs = liverpool->regs;
    const auto& depth = regs.depth_control;
    if (!depth.depth_enable || regs.depth_buffer.DepthAddress() == 0) {
        return DrawRole::Other;
    }
    bool colour = false;
    bool blended = false;
    for (u32 cb = 0; cb < graphics_key.num_color_attachments; ++cb) {
        if (graphics_key.write_masks[cb]) {
            colour = true;
            blended |= graphics_key.blend_controls[cb].enable != 0;
        }
    }
    if (depth.depth_write_enable) {
        return colour ? DrawRole::Other : DrawRole::DepthOnly;
    }
    const auto func = depth.depth_func;
    const bool over_drawn = func == AmdGpu::CompareFunc::Equal ||
                            func == AmdGpu::CompareFunc::LessEqual ||
                            func == AmdGpu::CompareFunc::GreaterEqual;
    return colour && !blended && over_drawn ? DrawRole::OverDepth : DrawRole::Other;
}

namespace {
// Long enough for the base pass of the same object (asked for in the same frame) to be built;
// not so long that a pipeline that never comes keeps it away.
constexpr auto SameTime = std::chrono::milliseconds{100};
} // namespace

bool PipelineCache::DepthPrepassLeftOut(const PendingGraphics& pending) const {
    for (const auto& [key, other] : pending_graphics) {
        if (other->role == DrawRole::DepthOnly && other->depth_address == pending.depth_address &&
            other->asked + SameTime >= pending.asked && other->asked <= pending.asked + SameTime) {
            return true;
        }
    }
    return false;
}

bool PipelineCache::LeaveOutForHole(u64 shape, bool has_pipeline) {
    // Some frames of a hole left between frames, in case a frame skips the object.
    static constexpr auto Keep = std::chrono::milliseconds{50};
    if (!depth_gate) {
        return false;
    }
    if (!has_pipeline) {
        if (last_left_out_hole) {
            last_left_out_hole = false;
            const auto now = std::chrono::steady_clock::now();
            if (hole_shapes.size() >= 1024) {
                for (auto it = hole_shapes.begin(); it != hole_shapes.end();) {
                    it = now - it->second > Keep ? hole_shapes.erase(it) : std::next(it);
                }
            }
            hole_shapes[shape] = now;
        }
        return false;
    }
    if (hole_shapes.empty()) {
        return false;
    }
    const auto it = hole_shapes.find(shape);
    if (it == hole_shapes.end()) {
        return false;
    }
    const auto role = RoleOfDraw();
    if (role == DrawRole::OverDepth || std::chrono::steady_clock::now() - it->second > Keep) {
        hole_shapes.erase(it);
        return false;
    }
    if (role != DrawRole::DepthOnly) {
        return false;
    }
    ++depth_left_out_for_holes;
    return true;
}

bool PipelineCache::WaitForHole(PendingGraphics& pending) {
    using Clock = std::chrono::steady_clock;
    static constexpr auto Window = std::chrono::seconds{1};
    const auto now = Clock::now();
    if (now - hole_wait_window >= Window) {
        hole_wait_window = now;
        hole_wait_used = {};
    }
    if (hole_wait_used >= hole_wait_budget) {
        return false;
    }
    const auto deadline =
        std::min(now + (hole_wait_budget - hole_wait_used), pending.asked + hole_wait_budget);
    while (!pending.done.load(std::memory_order_acquire)) {
        const auto t = Clock::now();
        if (t >= deadline) {
            break;
        }
        if (t - now < std::chrono::milliseconds{1}) {
            std::this_thread::yield();
        } else {
            std::this_thread::sleep_for(std::chrono::microseconds{200});
        }
    }
    const auto waited = std::chrono::steady_clock::now() - now;
    hole_wait_used += waited;
    compile_wait += waited;
    return pending.done.load(std::memory_order_acquire);
}

bool PipelineCache::HoldDepthPrepass(PendingGraphics& pending) {
    static constexpr auto MaxHold = std::chrono::milliseconds{1500};
    const auto now = std::chrono::steady_clock::now();
    if (pending.held_since == std::chrono::steady_clock::time_point{}) {
        pending.held_since = now;
    }
    if (now - pending.held_since >= MaxHold) {
        return false;
    }
    for (const auto& [key, other] : pending_graphics) {
        if (other->role == DrawRole::OverDepth && other->depth_address == pending.depth_address &&
            !other->done.load(std::memory_order_acquire) &&
            other->asked + SameTime >= pending.asked && other->asked <= pending.asked + SameTime) {
            return true;
        }
    }
    return false;
}

void PipelineCache::LogLeftOut(const PendingGraphics& pending, u64 pipeline_hash) const {
    const auto ms = [](auto time) {
        return std::chrono::duration<double, std::milli>(time).count();
    };
    const auto now = std::chrono::steady_clock::now();
    const char* role = pending.role == DrawRole::DepthOnly   ? "depth prepass"
                       : pending.role == DrawRole::OverDepth ? "base pass"
                                                             : "other";
    LOG_INFO(Render_Vulkan,
             "draws left out: pipeline {:#x} ({}) vs {:#x} [{}] ps {:#x} [{}] depth {:#x}: {} "
             "draws ({} over depth drawn) over {:.0f} ms; queued {:.1f} ms, built {:.1f} ms, "
             "held {:.0f} ms{}; depth prepass draws left out for holes so far {}",
             pipeline_hash, role, pending.vs_hash, PassOf(pending.vs_hash), pending.ps_hash,
             PassOf(pending.ps_hash), pending.depth_address, pending.draws_left_out,
             pending.holes,
             ms(now - pending.asked), ms(pending.queued), ms(pending.built),
             pending.held_since == std::chrono::steady_clock::time_point{}
                 ? 0.0
                 : ms(now - pending.held_since),
             pending.failed ? " (failed)" : "", depth_left_out_for_holes);
}

void PipelineCache::DescribeNewPipeline(u64 pipeline_hash) const {
    const auto& key = graphics_key;
    std::string text;
    const GraphicsPipelineKey* same_shaders = nullptr;
    for (const auto& [other, pipeline] : graphics_pipelines) {
        if (pipeline && other.stage_hashes == key.stage_hashes) {
            same_shaders = &other;
            break;
        }
    }
    if (same_shaders != nullptr) {
        const auto& o = *same_shaders;
        const auto field = [&](bool differs, std::string_view name) {
            if (differs) {
                fmt::format_to(std::back_inserter(text), " {}", name);
            }
        };
        text = "same shaders as a built pipeline, state differing in:";
        field(o.vertex_buffer_formats != key.vertex_buffer_formats, "vertex_buffer_formats");
        field(o.patch_control_points != key.patch_control_points, "patch_control_points");
        field(o.num_color_attachments != key.num_color_attachments, "num_color_attachments");
        field(o.color_buffers != key.color_buffers, "color_buffers");
        field(std::memcmp(o.blend_controls.data(), key.blend_controls.data(),
                          sizeof(key.blend_controls)) != 0,
              "blend_controls");
        field(o.write_masks != key.write_masks, "write_masks");
        field(std::memcmp(&o.cb_shader_mask, &key.cb_shader_mask, sizeof(key.cb_shader_mask)) != 0,
              "cb_shader_mask");
        field(o.logic_op != key.logic_op, "logic_op");
        field(o.num_samples != key.num_samples || o.depth_samples != key.depth_samples ||
                  o.color_samples != key.color_samples,
              "samples");
        field(o.mrt_mask != key.mrt_mask, "mrt_mask");
        field(o.z_format != key.z_format || o.stencil_format != key.stencil_format ||
                  o.depth_clamp_enable != key.depth_clamp_enable,
              "depth");
        field(o.prim_type != key.prim_type || o.polygon_mode != key.polygon_mode ||
                  o.clip_space != key.clip_space || o.provoking_vtx_last != key.provoking_vtx_last ||
                  o.depth_clip_enable != key.depth_clip_enable,
              "primitive");
    } else {
        for (const auto stage : {Shader::LogicalStage::Vertex, Shader::LogicalStage::Fragment}) {
            const auto* info = infos[u32(stage)];
            if (info == nullptr) {
                continue;
            }
            const u64 hash = key.stage_hashes[u32(stage)];
            const auto it = program_cache.find(info->pgm_hash);
            if (it == program_cache.end() || !it->second) {
                continue;
            }
            const auto& program = *it->second;
            size_t index = program.modules.size();
            for (size_t i = 0; i < program.modules.size(); ++i) {
                if (program.PermHash(i) == hash) {
                    index = i;
                }
            }
            u32 with_program = 0;
            u32 with_permutation = 0;
            for (const auto& [other, pipeline] : graphics_pipelines) {
                if (!pipeline) {
                    continue;
                }
                const u64 other_hash = other.stage_hashes[u32(stage)];
                with_permutation += other_hash == hash;
                for (size_t i = 0; i < program.modules.size(); ++i) {
                    if (program.PermHash(i) == other_hash) {
                        ++with_program;
                        break;
                    }
                }
            }
            fmt::format_to(std::back_inserter(text),
                           "{}{} {:#x} [{}]: permutation {} of {}, in {} built pipelines ({} with "
                           "this permutation)",
                           text.empty() ? "" : "; ",
                           stage == Shader::LogicalStage::Vertex ? "vs" : "ps", info->pgm_hash,
                           PassOf(info->pgm_hash), index, program.modules.size(), with_program,
                           with_permutation);
            if (index < program.modules.size() && program.modules.size() > 1) {
                boost::container::small_vector<std::string_view, 8> nearest;
                bool first = true;
                for (size_t i = 0; i < program.modules.size(); ++i) {
                    if (i == index || !program.modules[i].spec.Valid() ||
                        !program.modules[index].spec.Valid()) {
                        continue;
                    }
                    boost::container::small_vector<std::string_view, 8> fields;
                    SpecializationDifferences(program.modules[i].spec,
                                              program.modules[index].spec, fields);
                    if (first || fields.size() < nearest.size()) {
                        nearest = std::move(fields);
                        first = false;
                    }
                }
                text += ", nearest other differing in:";
                for (const auto f : nearest) {
                    fmt::format_to(std::back_inserter(text), " {}", f);
                }
            }
        }
    }
    LOG_INFO(Render_Vulkan, "New pipeline {:#x}: {}", pipeline_hash, text);
}

void PipelineCache::DebugDropBasePasses() {
    if (std::chrono::steady_clock::now() < dbg_drop_time) {
        return;
    }
    dbg_drop_base_passes = {};
    std::unordered_set<u64> base_pass;
    for (const auto& [hash, program] : program_cache) {
        if (program && PassOf(hash).find("BasePassPS") != std::string::npos) {
            for (size_t i = 0; i < program->modules.size(); ++i) {
                base_pass.insert(program->PermHash(i));
            }
        }
    }
    std::vector<GraphicsPipelineKey> drop;
    for (const auto& [key, pipeline] : graphics_pipelines) {
        if (pipeline &&
            base_pass.contains(key.stage_hashes[u32(Shader::LogicalStage::Fragment)])) {
            drop.push_back(key);
        }
    }
    for (const auto& key : drop) {
        scheduler.DeferOperation([p = std::move(graphics_pipelines[key])]() mutable { p.reset(); });
        graphics_pipelines.erase(key);
    }
    last_graphics_pipeline = nullptr;
    LOG_INFO(Render_Vulkan, "Debug: {} base pass pipelines dropped, to be built again", drop.size());
}

const GraphicsPipeline* PipelineCache::GetGraphicsPipeline() {
    // How long the title's draw waits here: the shaders of a pipeline never seen are translated
    // in RefreshGraphicsKey, and the pipeline is built below. Both hold up the frame. (Timed
    // where they are done: nearly every draw does neither, and read the clock twice for it.)
    compile_wait = {};
    last_left_out_hole = false;
    coverage.lookup_translations = 0;
    const auto report_wait = [&](bool compiled) {
        coverage.draw_wait += compile_wait;
        if (compile_wait.count() != 0 && Common::FrameCosts::Enabled()) {
            Common::FrameCosts::Add(Common::FrameCosts::Cost::PipelineWait, compile_wait);
        }
        const auto waited = std::chrono::duration<double, std::milli>(compile_wait).count();
        if (waited >= 4.0) {
            LOG_INFO(Render_Vulkan, "Pipeline wait {:.1f} ms ({})", waited,
                     compiled ? "new pipeline" : "shaders only");
        }
    };
    if (dbg_drop_base_passes.count() != 0) [[unlikely]] {
        DebugDropBasePasses();
    }
    if (!RefreshGraphicsKey()) {
        report_wait(false);
        return nullptr;
    }
    if (last_graphics_pipeline != nullptr && graphics_key == last_graphics_key &&
        DrawReuseEnabled()) {
        return last_graphics_pipeline;
    }
    const auto [it, is_new] = graphics_pipelines.try_emplace(graphics_key);
    struct ReportOnExit {
        const decltype(report_wait)& report;
        bool compiled;
        ~ReportOnExit() {
            report(compiled);
        }
    } report_on_exit{report_wait, is_new};
    // Being built on another thread (or it failed, and there is nothing to wait for).
    const auto take_pending = [&]() -> const GraphicsPipeline* {
        const auto pending_it = pending_graphics.find(graphics_key);
        if (pending_it == pending_graphics.end()) {
            return nullptr;
        }
        const auto pending = pending_it->second;
        if (hole_wait_budget.count() != 0 && pending->role == DrawRole::OverDepth &&
            !pending->done.load(std::memory_order_acquire) && !DepthPrepassLeftOut(*pending)) {
            WaitForHole(*pending);
        }
        if (!pending->done.load(std::memory_order_acquire) ||
            (depth_gate && pending->role == DrawRole::DepthOnly && !pending->failed &&
             HoldDepthPrepass(*pending))) {
            ++coverage.draws_left_out;
            ++pending->draws_left_out;
            if (pending->role == DrawRole::OverDepth && !DepthPrepassLeftOut(*pending)) {
                ++pending->holes;
                last_left_out_hole = true;
            }
            return nullptr;
        }
        pending_graphics.erase(pending_it);
        if (Vulkan::FrameStats::Enabled()) {
            LogLeftOut(*pending, std::hash<GraphicsPipelineKey>{}(graphics_key));
        }
        if (pending->failed) {
            return nullptr;
        }
        it.value() = std::move(pending->pipeline);
        RegisterPipelineData(graphics_key, std::hash<GraphicsPipelineKey>{}(graphics_key),
                             pending->sdata);
        ++num_new_pipelines;
        ReportMisses(false);
        return it->second.get();
    };
    if (!is_new && !it->second) {
        return take_pending();
    }
    if (is_new) {
        CountNewPipeline(false);
    }
    if (is_new && async_pipelines) {
        const auto pipeline_hash = std::hash<GraphicsPipelineKey>{}(graphics_key);
        LOG_INFO(Render_Vulkan, "Compiling graphics pipeline {:#x} (off the draw)", pipeline_hash);
        if (Vulkan::FrameStats::Enabled()) {
            DescribeNewPipeline(pipeline_hash);
        }
        auto pending = std::make_shared<PendingGraphics>();
        pending->role = RoleOfDraw();
        pending->depth_address = liverpool->regs.depth_buffer.DepthAddress();
        pending->asked = std::chrono::steady_clock::now();
        for (const auto stage : {Shader::LogicalStage::Vertex, Shader::LogicalStage::Fragment}) {
            if (const auto* info = infos[u32(stage)]) {
                (stage == Shader::LogicalStage::Vertex ? pending->vs_hash : pending->ps_hash) =
                    info->pgm_hash;
            }
        }
        pending_graphics.emplace(graphics_key, pending);
        // What the layout needs from the title's memory is read here, where it may be read.
        auto job = [this, pending, pipeline_hash, key = graphics_key, stage_infos = infos,
                    stage_runtime = runtime_infos, stage_modules = modules,
                    fetch = OwnFetchShader(fetch_shader),
                    hints = GraphicsPipeline::ReadLayoutHints(infos),
                    translated = coverage.lookup_translations != 0,
                    queued = std::chrono::steady_clock::now()]() mutable {
            const auto began = std::chrono::steady_clock::now();
            try {
                // A pipeline the driver cannot make fails its assertion on this thread.
                const Common::ThrowOnAssert throw_on_assert;
                pending->pipeline = std::make_unique<GraphicsPipeline>(
                    instance, scheduler, desc_heap, profile, key, *pipeline_cache, stage_infos,
                    stage_runtime, fetch, stage_modules, pending->sdata, false, &hints);
            } catch (const std::exception& ex) {
                LOG_ERROR(Render_Vulkan, "Graphics pipeline {:#x} compile failed: {}",
                          pipeline_hash, ex.what());
                pending->failed = true;
            }
            {
                std::scoped_lock lk{builds_mutex};
                builds.graphics[translated ? 1 : 0].Add(std::chrono::steady_clock::now() - began);
                builds.queued.Add(began - queued);
            }
            pending->queued = began - queued;
            pending->built = std::chrono::steady_clock::now() - began;
            ++vk_cache_new;
            if (pending->role == DrawRole::OverDepth) {
                std::this_thread::sleep_for(dbg_base_pass_delay);
            }
            pending->done.store(true, std::memory_order_release);
        };
        {
            std::scoped_lock lk{build_mutex};
            (pending->role == DrawRole::OverDepth ? build_queue_first : build_queue)
                .emplace_back(std::move(job));
        }
        build_cv.notify_one();
        fetch_shader = nullptr;
        return take_pending();
    }
    if (is_new) {
        const auto pipeline_hash = std::hash<GraphicsPipelineKey>{}(graphics_key);
        LOG_INFO(Render_Vulkan, "Compiling graphics pipeline {:#x}", pipeline_hash);

        GraphicsPipeline::SerializationSupport sdata{};
        const struct AddOnExit {
            PipelineCache& cache;
            std::chrono::steady_clock::time_point start;
            bool translated;
            ~AddOnExit() {
                const auto took = std::chrono::steady_clock::now() - start;
                cache.compile_wait += took;
                std::scoped_lock lk{cache.builds_mutex};
                cache.builds.graphics[translated ? 1 : 0].Add(took);
                ++cache.builds.on_draw;
                ++cache.vk_cache_new;
            }
        } add_on_exit{*this, std::chrono::steady_clock::now(),
                      coverage.lookup_translations != 0};
        try {
            const Common::ThrowOnAssert throw_on_assert;
            if (const auto* vs = infos[u32(Shader::LogicalStage::Vertex)]) {
                LOG_INFO(Render_Vulkan,
                         "Pipeline {:#x} resources vs buf={} img={} samp={} fetch={}",
                         pipeline_hash, vs->buffers.size(), vs->images.size(), vs->samplers.size(),
                         fetch_shader ? fetch_shader->attributes.size() : 0);
            }
            if (const auto* fs = infos[u32(Shader::LogicalStage::Fragment)]) {
                LOG_INFO(Render_Vulkan, "Pipeline {:#x} resources fs buf={} img={} samp={}",
                         pipeline_hash, fs->buffers.size(), fs->images.size(),
                         fs->samplers.size());
            }
            it.value() = std::make_unique<GraphicsPipeline>(
                instance, scheduler, desc_heap, profile, graphics_key, *pipeline_cache, infos,
                runtime_infos, OwnFetchShader(fetch_shader), modules, sdata, false);
        } catch (const std::exception& ex) {
            LOG_ERROR(Render_Vulkan, "Graphics pipeline {:#x} compile failed: {}", pipeline_hash,
                      ex.what());
            it.value().reset();
            fetch_shader = nullptr;
            return nullptr;
        }

        RegisterPipelineData(graphics_key, pipeline_hash, sdata);
        ++num_new_pipelines;

        if (EmulatorSettings.IsShaderCollect()) {
            for (auto stage = 0; stage < MaxShaderStages; ++stage) {
                if (infos[stage]) {
                    auto& m = modules[stage];
                    module_related_pipelines[m].emplace_back(graphics_key);
                }
            }
        }
        fetch_shader = nullptr;
    }
    last_graphics_key = graphics_key;
    last_graphics_pipeline = it->second.get();
    return it->second.get();
}

const ComputePipeline* PipelineCache::GetComputePipeline() {
    coverage.lookup_translations = 0;
    if (!RefreshComputeKey()) {
        return nullptr;
    }
    const auto [it, is_new] = compute_pipelines.try_emplace(compute_key);
    if (is_new) {
        CountNewPipeline(true);
        const auto pipeline_hash = std::hash<ComputePipelineKey>{}(compute_key);
        LOG_INFO(Render_Vulkan, "Compiling compute pipeline {:#x}", pipeline_hash);

        ComputePipeline::SerializationSupport sdata{};
        const auto began = std::chrono::steady_clock::now();
        it.value() = std::make_unique<ComputePipeline>(instance, scheduler, desc_heap, profile,
                                                       *pipeline_cache, compute_key, *infos[0],
                                                       modules[0], sdata, false);
        {
            std::scoped_lock lk{builds_mutex};
            builds.compute.Add(std::chrono::steady_clock::now() - began);
        }
        ++vk_cache_new;
        RegisterPipelineData(compute_key, sdata);
        ++num_new_pipelines;

        if (EmulatorSettings.IsShaderCollect()) {
            auto& m = modules[0];
            module_related_pipelines[m].emplace_back(compute_key);
        }
    }
    return it->second.get();
}

bool PipelineCache::RefreshGraphicsKey() {
    std::memset(&graphics_key, 0, sizeof(GraphicsPipelineKey));
    const auto& regs = liverpool->regs;
    auto& key = graphics_key;

    const bool db_enabled = regs.depth_buffer.DepthValid() || regs.depth_buffer.StencilValid();

    key.z_format = regs.depth_buffer.DepthValid() ? regs.depth_buffer.z_info.format
                                                  : AmdGpu::DepthBuffer::ZFormat::Invalid;
    key.stencil_format = regs.depth_buffer.StencilValid()
                             ? regs.depth_buffer.stencil_info.format
                             : AmdGpu::DepthBuffer::StencilFormat::Invalid;
    key.depth_clamp_enable = !regs.depth_render_override.disable_viewport_clamp;
    key.depth_clip_enable = regs.clipper_control.ZclipEnable();
    key.clip_space = regs.clipper_control.clip_space;
    key.provoking_vtx_last = regs.polygon_control.provoking_vtx_last;
    key.prim_type = regs.primitive_type;
    key.polygon_mode = regs.polygon_control.PolyMode();
    key.patch_control_points =
        regs.stage_enable.hs_en ? regs.ls_hs_config.hs_input_control_points : 0;
    key.logic_op = regs.color_control.rop3;
    key.depth_samples = db_enabled ? regs.depth_buffer.NumSamples() : 1;
    key.num_samples = key.depth_samples;
    key.cb_shader_mask = regs.color_shader_mask;
    if (regs.color_shader_mask.HasExportHoles()) {
        static u32 reported = 0;
        if (reported++ < 8) {
            LOG_INFO(Render_Vulkan, "Packed color export: shader mask {:#x}, export formats {:#x}",
                     regs.color_shader_mask.raw, regs.color_export_format.raw);
        }
    }

    const bool skip_cb_binding =
        regs.color_control.mode == AmdGpu::ColorControl::OperationMode::Disable;

    // First pass to fill render target information needed by shader recompiler
    for (s32 cb = 0; cb < AmdGpu::NUM_COLOR_BUFFERS && !skip_cb_binding; ++cb) {
        const auto& col_buf = regs.color_buffers[cb];
        if (!col_buf || !regs.color_target_mask.GetMask(cb)) {
            // No attachment bound or writing to it is disabled.
            continue;
        }

        // Fill color target information
        auto& color_buffer = key.color_buffers[cb];
        color_buffer.data_format = col_buf.GetDataFmt();
        color_buffer.num_format = col_buf.GetNumberFmt();
        color_buffer.num_conversion = col_buf.GetNumberConversion();
        const auto& shader_mask = regs.color_shader_mask;
        if (IsDualSourceBlending(regs.blend_control[0]) || !shader_mask.HasExportHoles()) {
            color_buffer.export_format = regs.color_export_format.GetFormat(cb);
        } else if (shader_mask.GetMask(cb) != 0) {
            color_buffer.export_format =
                regs.color_export_format.GetFormat(shader_mask.ExportIndex(cb));
        } else {
            color_buffer.export_format = AmdGpu::ShaderExportFormat::Zero;
        }
        color_buffer.swizzle = col_buf.Swizzle();
    }

    // Compile and bind shader stages
    if (!RefreshGraphicsStages()) {
        return false;
    }

    // Targets this pass of a draw leaves out (LeaveTargetsOut): the shaders are the ones of
    // the whole draw, what they write there goes nowhere.
    if (targets_left_out != 0) {
        key.mrt_mask &= ~targets_left_out;
        key.num_color_attachments = std::bit_width(key.mrt_mask);
        for (s32 cb = 0; cb < AmdGpu::NUM_COLOR_BUFFERS; ++cb) {
            if ((targets_left_out & (1u << cb)) != 0) {
                std::memset(&key.color_buffers[cb], 0, sizeof(Shader::PsColorBuffer));
            }
        }
    }

    // Second pass to mask out render targets not written by shader and fill remaining info
    u8 color_samples = 0;
    bool all_color_samples_same = true;
    for (s32 cb = 0; cb < key.num_color_attachments && !skip_cb_binding; ++cb) {
        const auto& col_buf = regs.color_buffers[cb];
        const u32 target_mask = regs.color_target_mask.GetMask(cb);
        if (!col_buf || !target_mask) {
            continue;
        }
        if ((key.mrt_mask & (1u << cb)) == 0) {
            std::memset(&key.color_buffers[cb], 0, sizeof(Shader::PsColorBuffer));
            continue;
        }

        // Fill color blending information
        if (regs.blend_control[cb].enable && !col_buf.info.blend_bypass) {
            key.blend_controls[cb] = regs.blend_control[cb];
        }

        // Apply swizzle to target mask
        key.write_masks[cb] =
            vk::ColorComponentFlags{key.color_buffers[cb].swizzle.ApplyMask(target_mask)};

        // Fill color samples
        const u8 prev_color_samples = std::exchange(color_samples, col_buf.NumSamples());
        all_color_samples_same &= color_samples == prev_color_samples || prev_color_samples == 0;
        key.color_samples[cb] = color_samples;
        key.num_samples = std::max(key.num_samples, color_samples);
    }

    // Force all color samples to match depth samples to avoid unsupported MSAA configuration
    if (color_samples != 0) {
        const bool depth_mismatch = db_enabled && color_samples != key.depth_samples;
        if (!all_color_samples_same && !instance.IsMixedAnySamplesSupported() ||
            all_color_samples_same && depth_mismatch && !instance.IsMixedDepthSamplesSupported()) {
            key.color_samples.fill(key.depth_samples);
            key.num_samples = key.depth_samples;
        }
    }

    return true;
}

bool PipelineCache::RefreshGraphicsStages() {
    const auto& regs = liverpool->regs;
    auto& key = graphics_key;
    fetch_shader = nullptr;
    ApplyVerifications();
    program_pending = false;

    Shader::Backend::Bindings binding{};
    const auto bind_stage = [&](Shader::Stage stage_in, Shader::LogicalStage stage_out) -> bool {
        const auto stage_in_idx = static_cast<u32>(stage_in);
        const auto stage_out_idx = static_cast<u32>(stage_out);
        if (!regs.stage_enable.IsStageEnabled(stage_in_idx)) {
            key.stage_hashes[stage_out_idx] = 0;
            infos[stage_out_idx] = nullptr;
            return false;
        }

        const auto* pgm = regs.ProgramForStage(stage_in_idx);
        if (!pgm || !pgm->Address<u32*>()) {
            key.stage_hashes[stage_out_idx] = 0;
            infos[stage_out_idx] = nullptr;
            return false;
        }

        const auto params = AmdGpu::GetParams(*pgm);
        const Shader::Gcn::FetchShaderData* stage_fetch_shader{};
        std::tie(infos[stage_out_idx], modules[stage_out_idx], stage_fetch_shader,
                 key.stage_hashes[stage_out_idx]) =
            GetProgram(stage_in, stage_out, params, binding);
        if (stage_fetch_shader != nullptr) {
            fetch_shader = stage_fetch_shader;
        }
        return true;
    };

    infos.fill(nullptr);
    modules.fill(nullptr);
    const auto result = bind_stage(Stage::Fragment, LogicalStage::Fragment);
    if (!result && regs.vs_output_control.clip_distance_enable &&
        profile.needs_clip_distance_emulation) {
        // TODO: need to implement a discard only fallback shader
        LOG_WARNING(Render_Vulkan,
                    "Clip distance emulation is ineffective due to absense of fragment shader");
    }

    const auto* fs_info = infos[static_cast<u32>(LogicalStage::Fragment)];
    key.mrt_mask = fs_info ? fs_info->mrt_mask : 0u;
    key.num_color_attachments = std::bit_width(key.mrt_mask);

    switch (regs.stage_enable.raw) {
    case AmdGpu::ShaderStageEnable::VgtStages::EsGs:
        if (!instance.IsGeometryStageSupported()) {
            LOG_WARNING(Render_Vulkan, "Geometry shader stage unsupported, skipping");
            return false;
        }
        if (regs.vgt_gs_mode.onchip || regs.vgt_strmout_config.raw) {
            LOG_WARNING(Render_Vulkan, "Geometry shader features unsupported, skipping");
            return false;
        }
        if (!bind_stage(Stage::Export, LogicalStage::Vertex)) {
            return false;
        }
        if (!bind_stage(Stage::Geometry, LogicalStage::Geometry)) {
            return false;
        }
        break;
    case AmdGpu::ShaderStageEnable::VgtStages::LsHs:
        if (!instance.IsTessellationSupported()) {
            return false;
        }
        if (!bind_stage(Stage::Hull, LogicalStage::TessellationControl)) {
            return false;
        }
        if (!bind_stage(Stage::Vertex, LogicalStage::TessellationEval)) {
            return false;
        }
        if (!bind_stage(Stage::Local, LogicalStage::Vertex)) {
            return false;
        }
        break;
    case AmdGpu::ShaderStageEnable::VgtStages::LsHsEsGs:
        if (!instance.IsTessellationSupported()) {
            return false;
        }
        if (!instance.IsGeometryStageSupported()) {
            LOG_WARNING(Render_Vulkan, "Geometry shader stage unsupported, skipping");
            return false;
        }
        if (regs.vgt_gs_mode.onchip || regs.vgt_strmout_config.raw) {
            LOG_WARNING(Render_Vulkan, "Geometry shader features unsupported, skipping");
            return false;
        }
        if (!bind_stage(Stage::Hull, LogicalStage::TessellationControl)) {
            return false;
        }
        if (!bind_stage(Stage::Export, LogicalStage::TessellationEval)) {
            return false;
        }
        if (!bind_stage(Stage::Local, LogicalStage::Vertex)) {
            return false;
        }
        if (!bind_stage(Stage::Geometry, LogicalStage::Geometry)) {
            return false;
        }
        break;
    case AmdGpu::ShaderStageEnable::VgtStages::Vs:
        bind_stage(Stage::Vertex, LogicalStage::Vertex);
        break;
    default:
        UNREACHABLE_MSG("unhandled stage_en: {}", (u32)regs.stage_enable.raw);
    }

    const auto* vs_info = infos[static_cast<u32>(Shader::LogicalStage::Vertex)];
    if (vs_info && fetch_shader && !instance.IsVertexInputDynamicState()) {
        // Without vertex input dynamic state, the pipeline needs to specialize on format.
        // Stride will still be handled outside the pipeline using dynamic state.
        u32 vertex_binding = 0;
        for (const auto& attrib : fetch_shader->attributes) {
            const auto& buffer = attrib.GetSharp(*vs_info);
            ASSERT_MSG(vertex_binding < MaxVertexBufferCount,
                       "Vertex attribute binding count exceeded limit: {} >= {}", vertex_binding,
                       MaxVertexBufferCount);
            key.vertex_buffer_formats[vertex_binding++] =
                Vulkan::LiverpoolToVK::SurfaceFormat(buffer.GetDataFmt(), buffer.GetNumberFmt());
        }
    }

    return !program_pending;
}

bool PipelineCache::RefreshComputeKey() {
    Shader::Backend::Bindings binding{};
    const auto& cs_pgm = liverpool->GetCsRegs();
    const auto cs_params = AmdGpu::GetParams(cs_pgm);
    ApplyVerifications();
    program_pending = false;
    std::tie(infos[0], modules[0], fetch_shader, compute_key.value) =
        GetProgram(Shader::Stage::Compute, LogicalStage::Compute, cs_params, binding);
    return !program_pending;
}

vk::ShaderModule PipelineCache::CompileModule(Shader::Info& info, Shader::RuntimeInfo& runtime_info,
                                              const std::span<const u32>& code, size_t perm_idx,
                                              Shader::Backend::Bindings& binding,
                                              Shader::Backend::Bindings& start,
                                              std::vector<u32>& spv) {
    LOG_INFO(Render_Vulkan, "Compiling {} shader {:#x} {}", info.stage, info.pgm_hash,
             perm_idx != 0 ? "(permutation)" : "");
    const struct AddOnExit {
        std::chrono::steady_clock::time_point start;
        std::chrono::steady_clock::duration& total;
        ~AddOnExit() {
            total += std::chrono::steady_clock::now() - start;
        }
    } add_on_exit{std::chrono::steady_clock::now(), compile_wait};
    ++coverage.lookup_translations;
    DumpShader(code, info.pgm_hash, info.stage, perm_idx, "bin");

    const auto ir_program = Shader::TranslateProgram(code, pools, info, runtime_info, profile);
    // Only now are the program's resources known, which its start may go by.
    info.StartBindings(binding);
    start = binding;
    spv = Shader::Backend::SPIRV::EmitSPIRV(profile, runtime_info, ir_program, binding);
    if (binding.unified - start.unified > Shader::Info::StageBindingSpacing) {
        LOG_WARNING(Render_Vulkan,
                    "{} shader {:#x} has {} bindings, more than a stage has set apart: the "
                    "stages after it follow on",
                    info.stage, info.pgm_hash, binding.unified - start.unified);
    }
    DumpShader(spv, info.pgm_hash, info.stage, perm_idx, "spv");
    if (Shader::Backend::SPIRV::ShouldSplitFmaNoContraction(info.pgm_hash, info.stage) &&
        EmulatorSettings.IsDumpShaders()) {
        const auto scan = Shader::Backend::SPIRV::ScanSpirvFmaOps(spv);
        const bool survived = Shader::Backend::SPIRV::SplitFmaSurvivedBackend(scan) &&
                              scan.contraction_off > 0;
        using namespace Common::FS;
        const auto dump_dir = GetUserPath(PathType::ShaderDir) / "dumps";
        if (!std::filesystem::exists(dump_dir)) {
            std::filesystem::create_directories(dump_dir);
        }
        const auto filename =
            fmt::format("{}.fmasplit.txt", GetShaderName(info.stage, info.pgm_hash, perm_idx));
        const auto file = IOFile{dump_dir / filename, FileAccessMode::Create};
        const auto text = fmt::format(
            "A830_FMA_SPLIT spirv scan\nshader={:#x}\nOpFMul={}\nOpFAdd={}\nGLSLstd450Fma={}\n"
            "OpFmaKHR={}\nNoContraction={}\nContractionOff={}\nsurvived={}\n",
            info.pgm_hash, scan.op_fmul, scan.op_fadd, scan.glsl_fma, scan.op_fma_khr,
            scan.no_contraction, scan.contraction_off, survived ? "YES" : "NO");
        file.WriteString(std::span<const char>{text.data(), text.size()});
    }

    vk::ShaderModule module;

    auto patch = GetShaderPatch(info.pgm_hash, info.stage, perm_idx, "spv");
    const bool is_patched = patch && EmulatorSettings.IsPatchShaders();
    if (is_patched) {
        LOG_INFO(Loader, "Loaded patch for {} shader {:#x}", info.stage, info.pgm_hash);
        module = CompileSPV(*patch, instance.GetDevice());
    } else {
        module = CompileSPV(spv, instance.GetDevice());
    }

    const auto name = GetShaderName(info.stage, info.pgm_hash, perm_idx);
    Vulkan::SetObjectName(instance.GetDevice(), module, name);
    if (EmulatorSettings.IsShaderCollect()) {
        DebugState.CollectShader(name, info.l_stage, module, spv, code,
                                 patch ? *patch : std::span<const u32>{}, is_patched);
    }
    return module;
}

PipelineCache::Result PipelineCache::GetProgram(Stage stage, LogicalStage l_stage,
                                                const Shader::ShaderParams& params,
                                                Shader::Backend::Bindings& binding) {
    const auto& built_runtime_info = BuildRuntimeInfo(stage, l_stage);
    auto [it_pgm, new_program] = program_cache.try_emplace(params.hash);
    if (new_program) {
        if (TakeStoredProgram(it_pgm.value(), stage, l_stage, params, binding,
                              built_runtime_info)) {
            auto& program = it_pgm.value();
            return std::make_tuple(&program->info, program->modules[0].module,
                                   FetchShaderOf(program->modules[0].spec), program->PermHash(0));
        }
        auto runtime_info = built_runtime_info;
        it_pgm.value() = std::make_unique<Program>(stage, l_stage, params);
        auto& program = it_pgm.value();
        Shader::Backend::Bindings start{};
        std::vector<u32> spv;
        const auto module =
            CompileModule(program->info, runtime_info, params.code, 0, binding, start, spv);
        auto spec = Shader::StageSpecialization(program->info, runtime_info, profile, start);
        const u64 variant = PermutationVariant(spec, spv);
        CountMiss(nullptr, spec);

        // The .spv first: a meta is never saved without the SPIR-V it names.
        RegisterShaderBinary(std::move(spv), params.hash, variant);
        RegisterShaderMeta(program->info, spec.fetch_shader_data, spec, variant, true);
        program->AddPermut(module, std::move(spec), variant);
        return std::make_tuple(&program->info, module, FetchShaderOf(program->modules[0].spec),
                               program->PermHash(0));
    }

    auto& program = it_pgm.value();
    auto& info = program->info;
    info.pgm_base = params.Base(); // Needs to be actualized for inline cbuffer address fixup
    info.user_data = params.user_data;
    info.RefreshFlatBuf();
    info.StartBindings(binding);

    // Made from the same as for the last draw with the program: the same permutation.
    const auto is_tessellation = [](LogicalStage logical) {
        return logical == LogicalStage::TessellationControl ||
               logical == LogicalStage::TessellationEval;
    };
    const bool reuse =
        !is_tessellation(l_stage) && !is_tessellation(info.l_stage) && DrawReuseEnabled();
    auto& last_use = program->last_use;
    // SHADPS4_FRAME_STATS: for the pixel shaders of the 300 ms after the session's first decal,
    // which permutation a draw is given and how its specialization differs from the draw's.
    const auto note_choice = [&](std::string_view path, size_t idx) {
        const s64 event = Core::Vr::PictureProbe::g_event_ns.load(std::memory_order_relaxed);
        if (event == 0 || stage != Stage::Fragment || !Vulkan::FrameStats::Enabled()) {
            return;
        }
        const s64 now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
        if (now - event > 300'000'000) {
            return;
        }
        static u32 lines = 0;
        if (++lines > 400) {
            return;
        }
        const Shader::StageSpecialization drawn(info, built_runtime_info, profile, binding);
        boost::container::small_vector<std::string_view, 8> fields;
        if (idx < program->modules.size() && program->modules[idx].spec.Valid()) {
            SpecializationDifferences(program->modules[idx].spec, drawn, fields);
        }
        std::string text;
        for (const auto f : fields) {
            fmt::format_to(std::back_inserter(text), " {}", f);
        }
        LOG_INFO(Render_Vulkan,
                 "First decal: ps {:#x} [{}] given permutation {} of {} by {}{}; differing from the "
                 "draw in:{}",
                 info.pgm_hash, PassOf(info.pgm_hash), idx, program->modules.size(), path,
                 idx < program->modules.size() && program->modules[idx].pinned ? " (pinned)" : "",
                 text.empty() ? " nothing" : text);
    };
    if (reuse) {
        Shader::CollectSpecializationSource(info, built_runtime_info, specialization_source);
        if (last_use.valid && last_use.start == binding &&
            std::ranges::equal(last_use.source, specialization_source) &&
            last_use.runtime_info == built_runtime_info) {
            note_choice("the last draw's", last_use.perm_idx);
            info.AddBindings(binding);
            const size_t last_idx = last_use.perm_idx;
            if (program->modules[last_idx].backfill) [[unlikely]] {
                Backfill(*program, last_idx);
            }
            return std::make_tuple(&program->info, program->modules[last_idx].module,
                                   FetchShaderOf(program->modules[last_idx].spec),
                                   program->PermHash(last_idx));
        }
        last_use.valid = false;
    }
    const auto start = binding;
    auto runtime_info = built_runtime_info;
    auto spec = Shader::StageSpecialization(info, runtime_info, profile, binding);

    size_t perm_idx = program->modules.size();
    vk::ShaderModule module{};

    // A permutation merged from a shader list is taken only for a draw that gives all it was
    // translated from; another draw makes its own.
    bool pinned_made = false;
    auto it = program->modules.end();
    for (auto m = program->modules.begin(); m != program->modules.end(); ++m) {
        if (!(m->spec == spec)) {
            continue;
        }
        if (!m->pinned) {
            it = m;
            break;
        }
        if (is_tessellation(l_stage)) {
            continue;
        }
        if (!pinned_made) {
            Shader::CollectSpecializationSource(info, built_runtime_info, pinned_source, true);
            pinned_made = true;
        }
        const auto same = [this](const auto& source) {
            return std::ranges::equal(source, pinned_source);
        };
        if (std::ranges::any_of(m->accepted, same)) {
            it = m;
            break;
        }
        if (std::ranges::any_of(m->refused, same)) {
            continue;
        }
        // Not yet checked for this draw's data: the draw takes it while the check runs. (Left
        // out, the draws of every base pass went missing for frames at a map's first decal.)
        const size_t idx = static_cast<size_t>(std::distance(program->modules.begin(), m));
        if (!std::ranges::any_of(m->pending, same)) {
            m->pending.push_back(pinned_source);
            Verify(*program, idx, pinned_source);
        }
        it = m;
        break;
    }
    if (it == program->modules.end() &&
        TakeStored(*program, spec, params, built_runtime_info)) {
        it = std::prev(program->modules.end());
    }
    if (it == program->modules.end()) {
        CountMiss(program.get(), spec);
        auto new_info = Shader::Info(stage, l_stage, params);
        Shader::Backend::Bindings new_start{};
        std::vector<u32> spv;
        module = CompileModule(new_info, runtime_info, params.code, perm_idx, binding, new_start,
                               spv);
        if (new_start != start) {
            LOG_ERROR(Render_Vulkan,
                      "Permutation of {} shader {:#x} translated with other resources than the "
                      "program's",
                      info.stage, info.pgm_hash);
        }
        const u64 variant = PermutationVariant(spec, spv);
        RegisterShaderBinary(std::move(spv), params.hash, variant);
        RegisterShaderMeta(info, spec.fetch_shader_data, spec, variant, false);
        program->AddPermut(module, std::move(spec), variant);
    } else {
        note_choice("its specialization", std::distance(program->modules.begin(), it));
        info.AddBindings(binding);
        module = it->module;
        perm_idx = std::distance(program->modules.begin(), it);
        if (it->backfill) [[unlikely]] {
            Backfill(*program, perm_idx);
        }
        if (reuse && !it->pinned) {
            last_use.runtime_info = runtime_info;
            last_use.start = start;
            last_use.source.assign(specialization_source.begin(), specialization_source.end());
            last_use.perm_idx = perm_idx;
            last_use.valid = true;
        }
    }
    return std::make_tuple(&program->info, module, FetchShaderOf(program->modules[perm_idx].spec),
                           program->PermHash(perm_idx));
}

std::optional<vk::ShaderModule> PipelineCache::ReplaceShader(vk::ShaderModule module,
                                                             std::span<const u32> spv_code) {
    std::optional<vk::ShaderModule> new_module{};
    for (const auto& [_, program] : program_cache) {
        for (auto& m : program->modules) {
            if (m.module == module) {
                const auto& d = instance.GetDevice();
                d.destroyShaderModule(m.module);
                m.module = CompileSPV(spv_code, d);
                new_module = m.module;
            }
        }
    }
    if (module_related_pipelines.contains(module)) {
        auto& pipeline_keys = module_related_pipelines[module];
        for (auto& key : pipeline_keys) {
            if (std::holds_alternative<GraphicsPipelineKey>(key)) {
                auto& graphics_key = std::get<GraphicsPipelineKey>(key);
                graphics_pipelines.erase(graphics_key);
                last_graphics_pipeline = nullptr;
            } else if (std::holds_alternative<ComputePipelineKey>(key)) {
                auto& compute_key = std::get<ComputePipelineKey>(key);
                compute_pipelines.erase(compute_key);
            }
        }
    }
    return new_module;
}

bool PipelineCache::ReplaceDiagnosticGroundShader(std::span<const u32> spv_code) {
    const auto it = program_cache.find(0x17153927d25e6e32ULL);
    if (it == program_cache.end() || it.value()->modules.size() != 1) return false;
    // The debug module-to-pipeline index is populated only when shader collection
    // is enabled. Find matching keys directly, including preloaded pipelines.
    std::vector<GraphicsPipelineKey> invalidate;
    const auto stage_hash = it.value()->PermHash(0);
    for (const auto& [key, pipeline] : graphics_pipelines) {
        if (key.stage_hashes[static_cast<u32>(Shader::LogicalStage::Fragment)] == stage_hash) {
            invalidate.push_back(key);
        }
    }
    for (const auto& key : invalidate) graphics_pipelines.erase(key);
    last_graphics_pipeline = nullptr;
    LOG_INFO(Render_Vulkan, "Ground diagnostic invalidated {} cached pipelines", invalidate.size());
    return ReplaceShader(it.value()->modules[0].module, spv_code).has_value();
}

std::string PipelineCache::GetShaderName(Shader::Stage stage, u64 hash,
                                         std::optional<size_t> perm) {
    if (perm) {
        return fmt::format("{}_{:#018x}_{}", stage, hash, *perm);
    }
    return fmt::format("{}_{:#018x}", stage, hash);
}

void PipelineCache::DumpShader(std::span<const u32> code, u64 hash, Shader::Stage stage,
                               size_t perm_idx, std::string_view ext) {
    if (!EmulatorSettings.IsDumpShaders()) {
        return;
    }

    using namespace Common::FS;
    const auto dump_dir = GetUserPath(PathType::ShaderDir) / "dumps";
    if (!std::filesystem::exists(dump_dir)) {
        std::filesystem::create_directories(dump_dir);
    }
    const auto filename = fmt::format("{}.{}", GetShaderName(stage, hash, perm_idx), ext);
    const auto file = IOFile{dump_dir / filename, FileAccessMode::Create};
    file.WriteSpan(code);
}

std::optional<std::vector<u32>> PipelineCache::GetShaderPatch(u64 hash, Shader::Stage stage,
                                                              size_t perm_idx,
                                                              std::string_view ext) {

    using namespace Common::FS;
    const auto patch_dir = GetUserPath(PathType::ShaderDir) / "patch";
    if (!std::filesystem::exists(patch_dir)) {
        std::filesystem::create_directories(patch_dir);
    }
    const auto filename = fmt::format("{}.{}", GetShaderName(stage, hash, perm_idx), ext);
    const auto filepath = patch_dir / filename;
    if (!std::filesystem::exists(filepath)) {
        return {};
    }
    const auto file = IOFile{patch_dir / filename, FileAccessMode::Read};
    std::vector<u32> code(file.GetSize() / sizeof(u32));
    file.Read(code);
    return code;
}
} // namespace Vulkan
