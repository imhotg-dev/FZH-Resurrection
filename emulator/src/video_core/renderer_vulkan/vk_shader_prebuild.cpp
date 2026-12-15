// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <numeric>
#include <ranges>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <xxhash.h>

#include "common/assert_scope.h"
#include "common/elf_info.h"
#include "common/hash.h"
#include "common/path_util.h"
#include "common/scm_rev.h"
#include "common/thread.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "shader_recompiler/ir/program.h"
#include "shader_recompiler/recompiler.h"
#include "video_core/amdgpu/pixel_format.h"
#include "video_core/amdgpu/regs_depth.h"
#include "video_core/amdgpu/regs_primitive.h"
#include "video_core/amdgpu/regs_vertex.h"
#include "video_core/cache_storage.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace Vulkan {

u32 MapOutputs(std::span<Shader::OutputMap, 3> outputs, const AmdGpu::VsOutputControl& ctl);

namespace {

using IndexType = VideoCore::GameShaderIndex::Type;

/// Changes whenever what PrebuildProgram predicts changes.
constexpr u64 PredictionVersion = 6;
/// At most this many images of a program are taken as both integer and not.
constexpr u32 MaxIntegerCandidates = 3;
/// At most this many variants of a program are prebuilt.
constexpr size_t MaxVariantsPerProgram = 16;

template <typename T>
T ReadAt(const std::vector<u8>& bytes, size_t offset) {
    T value{};
    if (offset + sizeof(T) <= bytes.size()) {
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
    }
    return value;
}

/// What the Gnm shader struct in front of a program's code holds, as the title's engine cooked
/// it: the registers the title's draws set from it, and the inputs it declares.
struct GnmProgram {
    Shader::Stage stage{};
    u32 rsrc1{};
    u32 rsrc2{};
    u32 z_format{};
    u32 col_format{};
    u32 input_ena{};
    u32 input_addr{};
    u32 in_control{};
    u32 db_shader_control{};
    u32 vs_out_cntl{};
    std::array<u32, 3> num_threads{};
    /// Of an export stage, the size of the vertex it writes to the ES-GS ring, in dwords.
    u32 es_vertex_size{};
    /// Of a geometry stage: VGT_GS_OUT_PRIM_TYPE, VGT_GS_INSTANCE_CNT, the size of the vertex
    /// of each stream in the GS-VS ring (dwords), the most vertices it emits; and of its copy
    /// shader, PA_CL_VS_OUT_CNTL.
    u32 gs_out_prim_type{};
    u32 gs_instance_cnt{};
    std::array<u32, 4> gs_vertex_sizes{};
    u32 gs_max_vertices{};
    u32 gs_input_size{};
    struct Usage {
        u8 type;
        u8 api;
        u8 reg;
        u8 flags;
    };
    std::vector<Usage> usage;
    struct VsInput {
        u8 semantic;
        u8 vgpr;
        u8 size;
    };
    std::vector<VsInput> vs_inputs;
    /// Of each vertex input, in the same order, the name and type kind the PSSL reflection
    /// gives it (empty when the reflection does not list them).
    struct InputName {
        std::string name;
        u8 kind;
    };
    std::vector<InputName> vs_input_names;
    std::vector<u16> ps_inputs;
    /// The pixel shader's outputs its reflection gives an integer type.
    u8 int_targets{};
};

/// PSSL reflection type kinds: a float3, and an unsigned integer vector (uint4 and narrower).
constexpr u8 ReflectionKindFloat3 = 2;
constexpr u8 ReflectionKindUint = 15;

constexpr u8 UsageVertexBufferTable = 0x17;

std::string_view CString(const std::vector<u8>& bytes, size_t offset) {
    if (offset >= bytes.size()) {
        return {};
    }
    const auto* begin = reinterpret_cast<const char*>(bytes.data() + offset);
    const size_t max = std::min<size_t>(bytes.size() - offset, 200);
    const size_t length = strnlen(begin, max);
    return length == max ? std::string_view{} : std::string_view{begin, length};
}

const char* ParseGnmProgram(const VideoCore::GameShaderIndex::Stream& stream, GnmProgram& out) {
    const auto& bytes = stream.bytes;
    const std::string_view before{reinterpret_cast<const char*>(bytes.data()), stream.code_offset};
    const size_t header = before.rfind("Shdr");
    if (header == std::string_view::npos || header + 16 > stream.code_offset) {
        return "it has no register struct";
    }
    const u8 sb_type = bytes[header + 8];
    const u32 struct_dwords = bytes[header + 9];
    const size_t gnm = header + 16;
    if (gnm + struct_dwords * 4 != stream.code_offset) {
        return "its register struct does not reach its code";
    }
    const u32 common0 = ReadAt<u32>(bytes, gnm);
    const u32 common1 = ReadAt<u32>(bytes, gnm + 4);
    const u32 num_usage = common0 >> 24;
    const u32 embedded_cb_dqw = common1 & 0xFFFF;
    size_t q = gnm + 8;
    const auto reg = [&](u32 index) { return ReadAt<u32>(bytes, q + 4 * index); };
    u32 num_inputs{};
    u32 num_exports{};
    switch (sb_type) {
    case 2:
        out.stage = Shader::Stage::Fragment;
        out.rsrc1 = reg(2);
        out.rsrc2 = reg(3);
        out.z_format = reg(4);
        out.col_format = reg(5);
        out.input_ena = reg(6);
        out.input_addr = reg(7);
        out.in_control = reg(8);
        out.db_shader_control = reg(10);
        q += 4 * 12;
        num_inputs = bytes[q];
        q += 4;
        break;
    case 1:
        out.stage = Shader::Stage::Vertex;
        out.rsrc1 = reg(2);
        out.rsrc2 = reg(3);
        out.vs_out_cntl = reg(6);
        q += 4 * 7;
        num_inputs = bytes[q];
        num_exports = bytes[q + 1];
        q += 4;
        break;
    case 4:
        out.stage = Shader::Stage::Compute;
        out.rsrc1 = reg(2);
        out.rsrc2 = reg(3);
        out.num_threads = {reg(4) & 0xFFFF, reg(5) & 0xFFFF, reg(6) & 0xFFFF};
        q += 4 * 8;
        break;
    case 5:
        // EsShader: the registers, the number of inputs (and on chip, unused), the vertex size.
        out.stage = Shader::Stage::Export;
        out.rsrc1 = reg(2);
        out.rsrc2 = reg(3);
        q += 4 * 4;
        num_inputs = bytes[q];
        out.es_vertex_size = ReadAt<u32>(bytes, q + 4);
        q += 8;
        break;
    case 3:
        // GsShader: the registers, the vertex size of each stream, then the most vertices
        // emitted and the input vertex size; its copy shader's VsShader follows the usage slots.
        out.stage = Shader::Stage::Geometry;
        out.rsrc1 = reg(2);
        out.rsrc2 = reg(3);
        out.gs_out_prim_type = reg(5);
        out.gs_instance_cnt = reg(6);
        out.gs_vertex_sizes = {reg(7), reg(8), reg(9), reg(10)};
        out.gs_max_vertices = reg(11) & 0xFF;
        out.gs_input_size = (reg(11) >> 8) & 0xFF;
        q += 4 * 12;
        break;
    default:
        return "its register struct is of a stage that is not prebuilt";
    }
    for (u32 i = 0; i < num_usage; ++i, q += 4) {
        out.usage.push_back({ReadAt<u8>(bytes, q), ReadAt<u8>(bytes, q + 1),
                             ReadAt<u8>(bytes, q + 2), ReadAt<u8>(bytes, q + 3)});
    }
    if (out.stage == Shader::Stage::Vertex || out.stage == Shader::Stage::Export) {
        for (u32 i = 0; i < num_inputs; ++i, q += 4) {
            out.vs_inputs.push_back(
                {ReadAt<u8>(bytes, q), ReadAt<u8>(bytes, q + 1), ReadAt<u8>(bytes, q + 2)});
        }
        q += 2 * num_exports;
    } else if (out.stage == Shader::Stage::Geometry) {
        // The copy shader's ShaderCommonData, then its registers to PA_CL_VS_OUT_CNTL.
        out.vs_out_cntl = ReadAt<u32>(bytes, q + 8 + 4 * 6);
        if (q + 8 + 4 * 7 > stream.code_offset) {
            return "its register struct is cut short";
        }
    } else if (out.stage == Shader::Stage::Fragment) {
        for (u32 i = 0; i < num_inputs; ++i, q += 2) {
            out.ps_inputs.push_back(ReadAt<u16>(bytes, q));
        }
    }
    if (q > stream.code_offset) {
        return "its register struct is cut short";
    }

    // The PSSL reflection after the binary info lists the stage's inputs and outputs, with the
    // type of each: of a pixel shader's, those of the integer render targets.
    const size_t code = stream.code_offset;
    const size_t info = code + (u64{ReadAt<u32>(bytes, code + 4)} + 1) * 8;
    const size_t reflection = info + 28 + 16 + 16 * size_t{embedded_cb_dqw};
    if ((out.stage == Shader::Stage::Vertex || out.stage == Shader::Stage::Export) &&
        reflection + 12 <= bytes.size()) {
        // The inputs, less the system values (the vertex and instance index).
        const u32 reflection_inputs = bytes[reflection];
        for (u32 k = 0; k < reflection_inputs; ++k) {
            const size_t record = reflection + 12 + 16 * size_t{k};
            if (record + 16 > bytes.size()) {
                break;
            }
            const auto name = CString(bytes, record + 8 + ReadAt<u32>(bytes, record + 8));
            const auto semantic = CString(bytes, record + 12 + ReadAt<u32>(bytes, record + 12));
            if (!semantic.starts_with("S_")) {
                out.vs_input_names.push_back({std::string{name}, bytes[record]});
            }
        }
        if (out.vs_input_names.size() != out.vs_inputs.size()) {
            out.vs_input_names.clear();
        }
    }
    if (out.stage == Shader::Stage::Fragment && reflection + 12 <= bytes.size()) {
        const u32 reflection_inputs = bytes[reflection];
        const u32 reflection_outputs = bytes[reflection + 1];
        for (u32 k = reflection_inputs; k < reflection_inputs + reflection_outputs; ++k) {
            const size_t record = reflection + 12 + 16 * size_t{k};
            if (record + 16 > bytes.size()) {
                break;
            }
            const u8 kind = bytes[record];
            const u8 slot = bytes[record + 3];
            const auto semantic =
                CString(bytes, record + 12 + ReadAt<u32>(bytes, record + 12));
            if (semantic == "S_TARGET_OUTPUT" && kind >= 12 && slot < 8) {
                out.int_targets |= 1u << slot;
            }
        }
    }
    return nullptr;
}

/// The runtime information the title's draws give the program, as far as its struct tells
/// (and as the draws of the title were seen to give the rest).
Shader::RuntimeInfo PredictRuntimeInfo(const GnmProgram& gnm, bool has_fetch) {
    Shader::RuntimeInfo info{};
    info.Initialize(gnm.stage);
    if (gnm.stage == Shader::Stage::Compute) {
        AmdGpu::ComputeProgram cs{};
        const u64 settings = u64{gnm.rsrc2} << 32 | gnm.rsrc1;
        std::memcpy(&cs.settings, &settings, sizeof(settings));
        cs.num_thread_x.full = static_cast<u16>(gnm.num_threads[0]);
        cs.num_thread_y.full = static_cast<u16>(gnm.num_threads[1]);
        cs.num_thread_z.full = static_cast<u16>(gnm.num_threads[2]);
        info.num_user_data = cs.settings.num_user_regs;
        info.num_allocated_vgprs = cs.settings.num_vgprs * 4;
        info.cs_info.workgroup_size = {cs.num_thread_x.full, cs.num_thread_y.full,
                                       cs.num_thread_z.full};
        info.cs_info.tgid_enable = {cs.IsTgidEnabled(0), cs.IsTgidEnabled(1),
                                    cs.IsTgidEnabled(2)};
        info.cs_info.shared_memory_size = cs.SharedMemSize();
        return info;
    }
    AmdGpu::ShaderProgram program{};
    const std::array<u32, 2> settings{gnm.rsrc1, gnm.rsrc2};
    std::memcpy(&program.settings, settings.data(), sizeof(settings));
    info.num_user_data = program.settings.num_user_regs;
    info.num_input_vgprs = program.settings.vgpr_comp_cnt;
    info.num_allocated_vgprs = program.NumVgprs();
    info.fp_denorm_mode32 = program.settings.fp_denorm_mode32;
    info.fp_denorm_mode16_64 = program.settings.fp_denorm_mode64;
    info.fp_round_mode32 = program.settings.fp_round_mode32;
    info.fp_round_mode16_64 = program.settings.fp_round_mode64;
    if (gnm.stage == Shader::Stage::Vertex) {
        AmdGpu::VsOutputControl control{};
        std::memcpy(&control, &gnm.vs_out_cntl, sizeof(u32));
        info.vs_info.num_outputs = MapOutputs(info.vs_info.outputs, control);
        info.vs_info.step_rate_0 = 1;
        info.vs_info.step_rate_1 = 1;
        // The title's draws with vertex buffers give the instance index too.
        if (has_fetch) {
            info.num_input_vgprs = 3;
        }
        return info;
    }
    if (gnm.stage == Shader::Stage::Export) {
        info.es_info.vertex_data_size = gnm.es_vertex_size;
        return info;
    }
    if (gnm.stage == Shader::Stage::Geometry) {
        // The ring item sizes, out primitive types and instance count are what Gnm sets the
        // registers from; the input primitive is the draw's (the title's layered draws are
        // triangle lists) and the mode is scenario G, as every draw with a GS sets them.
        auto& gs = info.gs_info;
        AmdGpu::VsOutputControl control{};
        std::memcpy(&control, &gnm.vs_out_cntl, sizeof(u32));
        gs.num_outputs = MapOutputs(gs.outputs, control);
        gs.output_vertices = gnm.gs_max_vertices;
        AmdGpu::GsInstances instances{};
        std::memcpy(&instances, &gnm.gs_instance_cnt, sizeof(u32));
        gs.num_invocations = instances.IsEnabled() ? instances.count : 1;
        gs.in_primitive = AmdGpu::PrimitiveType::TriangleList;
        AmdGpu::GsOutPrimitiveType out_type{};
        std::memcpy(&out_type, &gnm.gs_out_prim_type, sizeof(u32));
        for (u32 stream = 0; stream < Shader::GsMaxOutputStreams; ++stream) {
            gs.out_primitive[stream] = out_type.GetPrimitiveType(stream);
        }
        gs.in_vertex_data_size = gnm.gs_input_size;
        gs.out_vertex_data_size = gnm.gs_vertex_sizes[0];
        gs.mode = AmdGpu::GsScenario::ScenarioG;
        return info;
    }
    auto& fs = info.fs_info;
    const u32 ena = gnm.input_ena & 0xFFFF;
    const u32 addr = gnm.input_addr & 0xFFFF;
    std::memcpy(&fs.en_flags, &ena, sizeof(u32));
    std::memcpy(&fs.addr_flags, &addr, sizeof(u32));
    fs.num_inputs = gnm.in_control & 0x3F;
    for (u32 i = 0; i < fs.num_inputs && i < gnm.ps_inputs.size() && i < fs.inputs.size(); ++i) {
        // The vertex stage exports its outputs in semantic order, from semantic 15.
        const u32 value = gnm.ps_inputs[i];
        const u32 semantic = value & 0xFF;
        const bool flat = ((value >> 10) & 1) != 0;
        fs.inputs[i] = {
            .param_index = static_cast<u8>(semantic > 15 ? semantic - 15 : 0),
            .is_default = flat,
            .is_flat = flat,
            .default_value = static_cast<u8>((value >> 8) & 3),
        };
    }
    fs.z_export_format = static_cast<AmdGpu::ShaderExportFormat>(gnm.z_format & 0xF);
    AmdGpu::DepthShaderControl depth{};
    std::memcpy(&depth, &gnm.db_shader_control, sizeof(u32));
    const u8 stencil_export =
        depth.stencil_op_val_export_enable | depth.stencil_test_val_export_enable;
    fs.mrtz_mask = static_cast<u8>(depth.z_export_enable | (stencil_export << 1) |
                                   (depth.mask_export_enable << 2) |
                                   (depth.coverage_to_mask_enable << 3));
    return info;
}

/// The render targets the draws are predicted to give: of each the program exports to, with a
/// format in the struct, its number class (as the reflection types the output), else none.
/// Of the targets in bgra, the format's components are in the order blue, green, red, alpha
/// (a B8G8R8A8 surface, as the swap chain's and UI targets are).
void PredictColorBuffers(const GnmProgram& gnm, u8 exported, Shader::RuntimeInfo& info,
                         bool keep_format, u8 bgra = 0) {
    for (u32 cb = 0; cb < Shader::MaxColorBuffers; ++cb) {
        auto& buffer = info.fs_info.color_buffers[cb];
        buffer = {};
        const auto export_format =
            static_cast<AmdGpu::ShaderExportFormat>((gnm.col_format >> (4 * cb)) & 0xF);
        if (((exported >> cb) & 1) == 0 || export_format == AmdGpu::ShaderExportFormat::Zero) {
            continue;
        }
        buffer.export_format = export_format;
        if (((gnm.int_targets >> cb) & 1) != 0 ||
            export_format == AmdGpu::ShaderExportFormat::ABGR_UINT16) {
            buffer.num_format = AmdGpu::NumberFormat::Uint;
        } else if (export_format == AmdGpu::ShaderExportFormat::ABGR_SINT16) {
            buffer.num_format = AmdGpu::NumberFormat::Sint;
        } else {
            buffer.num_format = AmdGpu::NumberFormat::Unorm;
        }
        const bool reversed = ((bgra >> cb) & 1) != 0;
        buffer.swizzle = {.r = reversed ? AmdGpu::CompSwizzle::Blue : AmdGpu::CompSwizzle::Red,
                          .g = AmdGpu::CompSwizzle::Green,
                          .b = reversed ? AmdGpu::CompSwizzle::Red : AmdGpu::CompSwizzle::Blue,
                          .a = AmdGpu::CompSwizzle::Alpha};
        Shader::NormalizeColorBuffer(buffer, keep_format);
    }
}

/// A V# of this format, its components as the format has them (the rest 0, and 1 for alpha),
/// or in the order given.
AmdGpu::Buffer MakeBuffer(AmdGpu::DataFormat format, AmdGpu::NumberFormat number, u32 stride,
                          std::array<AmdGpu::CompSwizzle, 4> order = {}) {
    using AmdGpu::CompSwizzle;
    AmdGpu::Buffer buffer{};
    buffer.base_address = 0x100000;
    buffer.stride = stride;
    buffer.num_records = 0x100000;
    buffer.data_format = static_cast<u32>(format);
    buffer.num_format = static_cast<u32>(number);
    if (order[0] == CompSwizzle::Zero) {
        const u32 n = AmdGpu::NumComponents(format);
        order = {CompSwizzle::Red, n > 1 ? CompSwizzle::Green : CompSwizzle::Zero,
                 n > 2 ? CompSwizzle::Blue : CompSwizzle::Zero,
                 n > 3 ? CompSwizzle::Alpha : CompSwizzle::One};
    }
    buffer.dst_sel_x = static_cast<u32>(order[0]);
    buffer.dst_sel_y = static_cast<u32>(order[1]);
    buffer.dst_sel_z = static_cast<u32>(order[2]);
    buffer.dst_sel_w = static_cast<u32>(order[3]);
    return buffer;
}

AmdGpu::Buffer PlaceholderBuffer() {
    return MakeBuffer(AmdGpu::DataFormat::Format32_32_32_32, AmdGpu::NumberFormat::Float, 16);
}

constexpr AmdGpu::CompMapping Swizzle(AmdGpu::CompSwizzle r, AmdGpu::CompSwizzle g,
                                      AmdGpu::CompSwizzle b, AmdGpu::CompSwizzle a) {
    return {.r = r, .g = g, .b = b, .a = a};
}

/// What UE 4.19's renderer binds to some of its global compute shaders, as every recorded
/// dispatch of them had it (the player's cache and the shader pack of 7.7.4, Hangar on 9.10.7,
/// five maps on 1.83): engine code, the same in any UE 4.19 title, and not to be read from the
/// program (the format of a typed buffer or a storage image is the view's, which the C++ that
/// dispatches it creates). A hand-written rule for each shader type.
struct ServiceShader {
    std::string_view type;
    /// The buffers read or written with a format, in the order of their sharp index: one
    /// variant each list.
    std::vector<std::vector<AmdGpu::Buffer>> buffers;
    /// Whether the image is bound with an integer format.
    bool integer;
    /// The component orders of the storage image's format the engine dispatches it with: a
    /// variant each.
    std::vector<AmdGpu::CompMapping> swizzles;
    /// The stride of its structured buffers (the raw ones it indexes), when not 16.
    u32 structured_stride{};
};

const ServiceShader* FindServiceShader(std::string_view family) {
    using AmdGpu::CompSwizzle;
    using AmdGpu::DataFormat;
    using AmdGpu::NumberFormat;
    constexpr auto R = CompSwizzle::Red;
    constexpr auto G = CompSwizzle::Green;
    constexpr auto B = CompSwizzle::Blue;
    constexpr auto A = CompSwizzle::Alpha;
    constexpr auto O = CompSwizzle::Zero;
    constexpr auto I = CompSwizzle::One;
    // R32_UINT, R16_UINT and R8_UINT views (one component, read as uint), and float4 ones.
    const auto uint = [](DataFormat format, u32 stride) {
        return MakeBuffer(format, NumberFormat::Uint, stride, {R, O, O, O});
    };
    // RHIUpdateTexture2D/3D: the source bytes as a Buffer<uint> of 8-bit texels in the
    // component order of the texture's format (RGBA, BGRA), written through an integer view.
    static const std::vector<std::vector<AmdGpu::Buffer>> update_bytes = {
        {MakeBuffer(DataFormat::Format8, NumberFormat::Uint, 1, {R, G, B, A})},
        {MakeBuffer(DataFormat::Format8, NumberFormat::Uint, 1, {B, G, R, A})},
    };
    static const std::array<ServiceShader, 8> Shaders = {{
        // RWBuffer<uint> cleared to a value.
        {"FClearBufferReplacementCS", {{uint(DataFormat::Format32, 4)}}, false, {}},
        // The forward light grid: the culled light data (float4) and the grid's light counts,
        // then their compaction into start and count pairs and the 16-bit light index list;
        // the linked lists between them are RWStructuredBuffer<uint>.
        {"TLightGridInjectionCS",
         {{MakeBuffer(DataFormat::Format32_32_32_32, NumberFormat::Float, 16),
           uint(DataFormat::Format32, 4)}},
         false,
         {},
         4},
        {"FLightGridCompactCS",
         {{uint(DataFormat::Format32, 4), uint(DataFormat::Format32, 4),
           uint(DataFormat::Format32, 4), uint(DataFormat::Format16, 2)}},
         false,
         {},
         4},
        {"FUpdateTexture2DSubresouceCS", update_bytes, true, {Swizzle(R, G, B, A)}},
        {"FUpdateTexture3DSubresouceCS", update_bytes, true, {Swizzle(R, G, B, A)}},
        // The render target write mask decoded into an R8_UINT texture from three byte buffers.
        {"FRTWriteMaskDecodeCS",
         {{uint(DataFormat::Format8, 1), uint(DataFormat::Format8, 1),
           uint(DataFormat::Format8, 1)}},
         true,
         {Swizzle(R, O, O, O)}},
        // Clears of render targets in RGBA and BGRA order, and the fill of a single channel one.
        {"FClearTexture2DReplacementScissorCS", {}, false, {Swizzle(R, G, B, A), Swizzle(B, G, R, A)}},
        {"FFillTextureCS", {}, false, {Swizzle(R, O, O, I)}},
    }};
    const auto it = std::ranges::find(Shaders, family, &ServiceShader::type);
    return it == Shaders.end() ? nullptr : &*it;
}

/// The image types some of UE 4.19's global pixel shaders are drawn with, in the order of the
/// images' sharp index, where the reads do not tell them (as every recorded draw had them):
/// the reflection capture's passes read the faces of a cube without the array bit, the GPU
/// particle simulation samples its four vector field volumes (after its state textures and,
/// with depth buffer collision, the scene depth; before the scene normals). A hand-written rule
/// for each shader type.
std::span<const AmdGpu::ImageType> GlobalImageTypes(std::string_view type) {
    using enum AmdGpu::ImageType;
    static constexpr std::array CubeFaces = {Cube};
    static constexpr std::array Simulation = {Color2D, Color2D, Color2D, Color2D,
                                              Color3D, Color3D, Color3D, Color3D};
    static constexpr std::array SimulationDepth = {Color2D, Color2D, Color2D, Color2D, Color2D,
                                                   Color3D, Color3D, Color3D, Color3D, Color2D};
    if (type == "FComputeBrightnessPS" || type == "FAccumulateCubeFacesPS") {
        return CubeFaces;
    }
    if (type == "TParticleSimulationPS<PCM_None>") {
        return Simulation;
    }
    if (type == "TParticleSimulationPS<PCM_DepthBuffer>") {
        return SimulationDepth;
    }
    return {};
}

/// The vertex factory types of UE 4.19 whose vertex declarations the rules below follow.
enum class Factory {
    None,     ///< A global shader, or a factory with no rule.
    Mesh,     ///< Local, instanced static mesh, spline mesh, landscape: FStaticMeshDataType.
    Skin,     ///< GPU skin (with morph targets and cloth).
    Sprite,   ///< FParticleSpriteVertexFactory: FParticleSpriteVertex, one per particle.
    Particle, ///< Beam and trail, mesh particles: FParticle*Vertex, per vertex.
    GpuSprite,
};

Factory FactoryOf(std::string_view type) {
    if (type.starts_with("FLocalVertexFactory") || type.starts_with("FInstancedStaticMesh") ||
        type.starts_with("FSplineMesh") || type.starts_with("FLandscape")) {
        return Factory::Mesh;
    }
    if (type.starts_with("TGPUSkin")) {
        return Factory::Skin;
    }
    if (type.starts_with("FParticleSpriteVertexFactory")) {
        return Factory::Sprite;
    }
    if (type.starts_with("FParticleBeamTrail") || type.starts_with("FMeshParticle")) {
        return Factory::Particle;
    }
    if (type.starts_with("FGPUSprite")) {
        return Factory::GpuSprite;
    }
    return Factory::None;
}

/// The vertex declaration element types of UE 4.19 (EVertexElementType) as Gnm V#s: the format
/// for the number class, and the component order the input is read in.
enum class Element { Float1, Float2, Float3, Float4, PackedNormal, Color, UByte4, UByte4N };

AmdGpu::Buffer ElementBuffer(Element element) {
    using AmdGpu::CompSwizzle;
    using AmdGpu::DataFormat;
    using AmdGpu::NumberFormat;
    switch (element) {
    case Element::Float1:
        return MakeBuffer(DataFormat::Format32, NumberFormat::Float, 4);
    case Element::Float2:
        return MakeBuffer(DataFormat::Format32_32, NumberFormat::Float, 8);
    case Element::Float3:
        return MakeBuffer(DataFormat::Format32_32_32, NumberFormat::Float, 12);
    case Element::Float4:
        return MakeBuffer(DataFormat::Format32_32_32_32, NumberFormat::Float, 16);
    case Element::PackedNormal:
    case Element::UByte4N:
        return MakeBuffer(DataFormat::Format8_8_8_8, NumberFormat::Unorm, 4);
    case Element::Color:
        // FColor is B, G, R, A in memory.
        return MakeBuffer(DataFormat::Format8_8_8_8, NumberFormat::Unorm, 4,
                          {CompSwizzle::Blue, CompSwizzle::Green, CompSwizzle::Red,
                           CompSwizzle::Alpha});
    case Element::UByte4:
        return MakeBuffer(DataFormat::Format8_8_8_8, NumberFormat::Uint, 4);
    }
    return PlaceholderBuffer();
}

/// The elements a vertex input of this name may be declared with by the factory, most likely
/// first (from the vertex declarations of UE 4.19's factories: FStaticMeshDataType for meshes,
/// FGPUSkinDataType, FParticleSpriteVertex...). Only the number class and the component order
/// reach the translation, never the data format: Float2 stands for Half2 too, PackedNormal for
/// UByte4N.
boost::container::small_vector<Element, 3> InputElements(std::string_view name, u32 size,
                                                          u8 kind, Factory factory) {
    if (const auto dot = name.rfind('.'); dot != std::string_view::npos) {
        name.remove_prefix(dot + 1);
    }
    name = name.substr(0, name.find('['));
    const Element by_size = size <= 1   ? Element::Float1
                            : size == 2 ? Element::Float2
                            : size == 3 ? Element::Float3
                                        : Element::Float4;
    if (kind == ReflectionKindUint) {
        return {Element::UByte4};
    }
    const bool particle = factory == Factory::Sprite || factory == Factory::Particle ||
                          factory == Factory::GpuSprite;
    if (name == "Position") {
        return {particle ? Element::Float4 : Element::Float3};
    }
    if (name == "TangentX" || name == "TangentY" || name == "TangentZ") {
        return {Element::PackedNormal};
    }
    if (name == "Color" || name == "InColor" || name == "Sample") {
        // FColor, but FLinearColor in the particle vertices.
        return {particle ? Element::Float4 : Element::Color};
    }
    if (name == "BlendWeights" || name == "BlendWeightsExtra") {
        return {Element::UByte4N};
    }
    if (name == "DeltaPosition" || name == "DeltaTangentZ") {
        return {Element::Float3};
    }
    if (name == "PackedTexCoords4") {
        // Two texture coordinates a vertex, the last pair maybe one.
        return {Element::Float4, Element::Float2};
    }
    if (name.starts_with("TexCoord") || name == "LightMapCoordinate" ||
        name == "PackedTexCoords2") {
        return {size <= 2 ? Element::Float2 : Element::Float4};
    }
    if (name == "OldPosition") {
        // A float4 in FParticleSpriteVertex, a float3 (the reflection's kind 2) in the beam
        // and trail vertex.
        return {kind == ReflectionKindFloat3 ? Element::Float3 : Element::Float4};
    }
    if (name == "SizeRotSubImage" || name == "DynamicParameter") {
        return {Element::Float4};
    }
    if (by_size == Element::Float4) {
        return {by_size};
    }
    return {by_size, Element::Float4};
}

/// Whether the draws fetch the input once for each instance (instance data 3). A draw of
/// FParticleSpriteVertexFactory, and of the GPU particle simulation's injection shaders
/// (FParticleInjectionVS, FParticleCurveInjectionVS), is a quad per particle: the particle's
/// attributes are per instance, the quad corner's texture coordinate per vertex.
bool PerInstanceInput(std::string_view name, bool quad_per_particle) {
    if (!quad_per_particle) {
        return false;
    }
    if (const auto dot = name.rfind('.'); dot != std::string_view::npos) {
        name.remove_prefix(dot + 1);
    }
    return name != "TexCoord";
}

AmdGpu::Image PlaceholderImage(AmdGpu::ImageType type, bool integer, bool depth,
                               std::optional<AmdGpu::CompMapping> swizzle = std::nullopt) {
    auto image = AmdGpu::Image::Null(depth);
    image.base_address = 0x1000;
    image.type = static_cast<u64>(type);
    image.width = 255;
    image.height = 255;
    image.pitch = 255;
    if (integer) {
        // Of four components when the order is given: a single channel format reads its alpha
        // as red.
        image.data_format = static_cast<u64>(swizzle ? AmdGpu::DataFormat::Format8_8_8_8
                                                     : AmdGpu::DataFormat::Format8);
        image.num_format = static_cast<u64>(AmdGpu::NumberFormat::Uint);
    }
    if (swizzle) {
        image.dst_sel_x = static_cast<u64>(swizzle->r);
        image.dst_sel_y = static_cast<u64>(swizzle->g);
        image.dst_sel_z = static_cast<u64>(swizzle->b);
        image.dst_sel_w = static_cast<u64>(swizzle->a);
    }
    return image;
}

/// What the draws are predicted to bind as an image.
struct ImageGuess {
    AmdGpu::ImageType type = AmdGpu::ImageType::Color2D;
    bool integer{};
    /// Read as integers and as numbers both: bound with an integer format by some draws only.
    bool both{};
};

/// The user data with the V#s given for the buffers (a placeholder where none is) and the T#s
/// for the images.
void FillSharps(const Shader::Info& info, std::span<const AmdGpu::Buffer> buffers,
                std::span<const AmdGpu::Image> images, std::vector<u32>& flat) {
    flat.assign(std::max<u32>(info.srt_info.flattened_bufsize_dw, Shader::NUM_USER_DATA_REGS),
                0);
    const auto put = [&flat](u32 index, const void* data, size_t dwords) {
        if (index <= flat.size() && dwords <= flat.size() - index) {
            std::memcpy(flat.data() + index, data, dwords * sizeof(u32));
        }
    };
    const auto placeholder = PlaceholderBuffer();
    for (size_t i = 0; i < info.buffers.size(); ++i) {
        const auto& desc = info.buffers[i];
        if (!desc.inline_cbuf && desc.buffer_type == Shader::BufferType::Guest) {
            put(desc.sharp_idx, i < buffers.size() ? &buffers[i] : &placeholder, 4);
        }
    }
    for (size_t i = 0; i < info.images.size() && i < images.size(); ++i) {
        put(info.images[i].sharp_idx, &images[i], info.images[i].is_r128 ? 4 : 8);
    }
}

/// How many components the program's typed loads of each of its buffers read at most (0 for a
/// buffer it reads no other way).
std::vector<u8> BufferLoadWidths(const Shader::IR::Program& program, const Shader::Info& info) {
    std::vector<u8> out(info.buffers.size());
    for (const auto* block : program.blocks) {
        for (const auto& inst : block->Instructions()) {
            const auto name = Shader::IR::NameOf(inst.GetOpcode());
            if (!name.starts_with("LoadBuffer") || inst.NumArgs() == 0 ||
                !inst.Arg(0).IsImmediate() || inst.Arg(0).U32() >= out.size()) {
                continue;
            }
            const auto flags = inst.Flags<Shader::IR::BufferInstInfo>();
            auto& width = out[inst.Arg(0).U32()];
            width = std::max(width, static_cast<u8>(flags.typed_components.Value()));
        }
    }
    return out;
}
/// V#s for some of the program's buffers (by index in its info).
using BufferAssignment = boost::container::small_vector<std::pair<u32, AmdGpu::Buffer>, 4>;

/// The buffers the program reads with a format from the V#, as the draws are predicted to bind
/// them: dimensions of alternative assignments, the most likely first. The rest keep a
/// placeholder (32-bit float x4, stride 16), which is what the draws give the engine's other
/// typed buffers.
std::vector<std::vector<BufferAssignment>> PredictBuffers(Shader::Stage stage, Factory factory,
                                                          bool instanced_mesh,
                                                          const Shader::Info& info,
                                                          const std::vector<u8>& widths) {
    using AmdGpu::CompSwizzle;
    using AmdGpu::DataFormat;
    using AmdGpu::NumberFormat;
    std::vector<std::vector<BufferAssignment>> out;
    // In the order they lie in the tables the user data point to.
    std::array<std::vector<u32>, 5> by_width;
    for (u32 i = 0; i < info.buffers.size(); ++i) {
        const auto& desc = info.buffers[i];
        if (desc.buffer_type == Shader::BufferType::Guest && !desc.inline_cbuf &&
            desc.is_formatted && i < widths.size() && widths[i] != 0) {
            by_width[widths[i]].push_back(i);
        }
    }
    for (auto& list : by_width) {
        std::ranges::sort(list, {}, [&info](u32 i) { return info.buffers[i].sharp_idx; });
    }
    if (stage == Shader::Stage::Vertex && factory == Factory::Skin) {
        // FGPUSkinVertexFactory reads its bone matrices (float4 rows) the placeholder's way.
        return out;
    }
    if (stage == Shader::Stage::Vertex && factory == Factory::None) {
        // Global shaders read pairs of floats (the GPU particles' tile offsets, float2).
        for (const u32 i : by_width[2]) {
            out.push_back({{{i, MakeBuffer(DataFormat::Format32_32, NumberFormat::Float, 8)}},
                           {{i, MakeBuffer(DataFormat::Format16_16, NumberFormat::Float, 4)}}});
        }
        return out;
    }
    if (stage == Shader::Stage::Vertex && factory != Factory::None) {
        // Manual vertex fetch (FLocalVertexFactory and the factories built on it), in the order
        // the factory's buffers are bound: texture coordinates, read as two components, from
        // a buffer of half floats or, for full precision UVs, of floats; vertex colours
        // (FColor), read as three or four. An instanced static mesh binds after them its
        // instance data: origin (float4), transform (half4 rows) and, with static lighting,
        // the lightmap and shadow map UV bias (short4, normalized, read as two or four).
        std::vector<u32> all;
        for (u32 width = 1; width < by_width.size(); ++width) {
            all.insert(all.end(), by_width[width].begin(), by_width[width].end());
        }
        std::ranges::sort(all, {}, [&info](u32 i) { return info.buffers[i].sharp_idx; });
        const auto half_uv = MakeBuffer(DataFormat::Format16_16, NumberFormat::Float, 4);
        const auto full_uv = MakeBuffer(DataFormat::Format32_32, NumberFormat::Float, 8);
        const auto colour = MakeBuffer(DataFormat::Format8_8_8_8, NumberFormat::Unorm, 4);
        const std::array instance = {
            MakeBuffer(DataFormat::Format32_32_32_32, NumberFormat::Float, 16),
            MakeBuffer(DataFormat::Format16_16_16_16, NumberFormat::Float, 8),
            MakeBuffer(DataFormat::Format16_16_16_16, NumberFormat::Snorm, 8),
        };
        const auto vertex_data = [&](u32 i) { return widths[i] <= 2 ? half_uv : colour; };
        // The buffers that are instance data in every reading, and the one that may be.
        const size_t num_instance = instanced_mesh ? std::min<size_t>(2, all.size()) : 0;
        const size_t maybe_instance =
            instanced_mesh && all.size() >= 3 ? all.size() - 3 : all.size();
        BufferAssignment fixed;
        for (size_t k = 0; k < all.size() - num_instance; ++k) {
            const u32 i = all[k];
            if (k == maybe_instance) {
                continue;
            }
            if (widths[i] <= 2) {
                out.push_back({{{i, half_uv}}, {{i, full_uv}}});
            } else {
                fixed.emplace_back(i, colour);
            }
        }
        if (!fixed.empty()) {
            out.push_back({std::move(fixed)});
        }
        if (num_instance != 0) {
            const size_t first = all.size() - num_instance;
            BufferAssignment two;
            for (size_t k = 0; k < num_instance; ++k) {
                two.emplace_back(all[first + k], instance[k]);
            }
            std::vector<BufferAssignment> readings;
            if (maybe_instance < all.size()) {
                BufferAssignment three;
                for (size_t k = 0; k < 3; ++k) {
                    three.emplace_back(all[maybe_instance + k], instance[k]);
                }
                readings.push_back(std::move(three));
                two.emplace_back(all[maybe_instance], vertex_data(all[maybe_instance]));
            }
            readings.push_back(std::move(two));
            out.push_back(std::move(readings));
        }
        return out;
    }
    if (stage == Shader::Stage::Fragment && !by_width[1].empty()) {
        // The forward lighting data (FForwardLightData, and its instanced stereo copy): the
        // number of lights of each grid cell (32-bit uint) then the light indices (16-bit
        // uint), each read as one component.
        BufferAssignment assignment;
        for (size_t k = 0; k < by_width[1].size(); ++k) {
            const bool wide_index = k % 2 == 0;
            assignment.emplace_back(
                by_width[1][k],
                MakeBuffer(wide_index ? DataFormat::Format32 : DataFormat::Format16,
                           NumberFormat::Uint, wide_index ? 4 : 2,
                           {CompSwizzle::Red, CompSwizzle::Zero, CompSwizzle::Zero,
                            CompSwizzle::Zero}));
        }
        out.push_back({std::move(assignment)});
    }
    return out;
}

std::string_view PassFamily(std::string_view type);

/// The colour targets the draws of a pixel shader are predicted to give, the most likely first,
/// by the passes its shader maps compiled it for (as UE 4.19's renderer binds them; seen so in
/// the recorded draws of the title, as the comments say):
///  - the base pass, velocity, translucency shadows and the editor's passes draw to the scene's
///    own targets, in the component order of their formats (444 base pass draws recorded);
///  - the depth passes bind no colour target (46 of 46 depth only draws); a shadow depth pass
///    of a reflective shadow map writes colour;
///  - distortion accumulates into a B8G8R8A8 target (7 of 7);
///  - global shaders, decals, post process and UI materials draw to any of those: each
///    exported target in either component order, or none.
std::vector<Shader::RuntimeInfo> PredictTargets(
    const GnmProgram& gnm, const Shader::Info& probe, const Shader::RuntimeInfo& runtime_info,
    std::span<const VideoCore::GameShaderIndex::Attribution> attributions, bool keep_format) {
    std::vector<Shader::RuntimeInfo> out{runtime_info};
    const u8 exported = probe.exported_targets;
    if (exported == 0) {
        return out;
    }
    const auto with = [&](u8 targets, u8 bgra) {
        auto info = runtime_info;
        PredictColorBuffers(gnm, targets, info, keep_format, bgra);
        return info;
    };
    const auto all_in = [&](std::initializer_list<std::string_view> families) {
        return !attributions.empty() &&
               std::ranges::all_of(attributions, [&](const auto& a) {
                   return std::ranges::find(families, PassFamily(a.shader_type)) != families.end();
               });
    };
    // The targets a B8G8R8A8 surface can be: exported with four components.
    u8 four{};
    for (u32 cb = 0; cb < Shader::MaxColorBuffers; ++cb) {
        const auto& buffer = runtime_info.fs_info.color_buffers[cb];
        if (((exported >> cb) & 1) != 0 &&
            buffer.export_format != AmdGpu::ShaderExportFormat::Zero &&
            buffer.export_format != AmdGpu::ShaderExportFormat::R_32 &&
            buffer.export_format != AmdGpu::ShaderExportFormat::GR_32 &&
            buffer.export_format != AmdGpu::ShaderExportFormat::AR_32) {
            four |= u8(1u << cb);
        }
    }
    if (all_in({"BasePassPS", "VelocityPS", "TranslShadowPS", "LightMapDensityPS", "HitProxyPS"})) {
        return out;
    }
    if (all_in({"DepthOnlyPS"})) {
        return {with(0, 0)};
    }
    if (all_in({"ShadowDepthPS"})) {
        return {with(0, 0), runtime_info};
    }
    if (all_in({"DistortionPS"})) {
        return {with(exported, four), runtime_info};
    }
    if (four != 0) {
        // Every subset of the four component targets, all of them first.
        out.push_back(with(exported, four));
        if (std::popcount(four) <= 4) {
            for (u8 subset = (four - 1) & four; subset != 0; subset = (subset - 1) & four) {
                out.push_back(with(exported, subset));
            }
        }
    }
    out.push_back(with(0, 0));
    return out;
}
bool SameResourceList(const Shader::Info& a, const Shader::Info& b) {
    return std::ranges::equal(a.buffers, b.buffers,
                              [](const auto& x, const auto& y) {
                                  return x.sharp_idx == y.sharp_idx &&
                                         x.buffer_type == y.buffer_type;
                              }) &&
           std::ranges::equal(a.images, b.images,
                              [](const auto& x, const auto& y) {
                                  return x.sharp_idx == y.sharp_idx && x.is_array == y.is_array &&
                                         x.is_depth == y.is_depth;
                              }) &&
           a.samplers.size() == b.samplers.size() &&
           a.srt_info.flattened_bufsize_dw == b.srt_info.flattened_bufsize_dw;
}

bool IsImageOp(Shader::IR::Opcode opcode) {
    const auto name = Shader::IR::NameOf(opcode);
    return name.starts_with("Image") && opcode != Shader::IR::Opcode::ImageQueryDimensions;
}

bool IsComposite(const Shader::IR::Inst* inst) {
    return Shader::IR::NameOf(inst->GetOpcode()).starts_with("CompositeConstruct");
}

bool IsUndefined(Shader::IR::Value value) {
    using Shader::IR::Opcode;
    for (u32 depth = 0; depth < 4 && !value.IsImmediate(); ++depth) {
        const auto* inst = value.InstRecursive();
        const auto opcode = inst->GetOpcode();
        if (opcode == Opcode::UndefU32) {
            return true;
        }
        if (opcode != Opcode::BitCastF32U32 && opcode != Opcode::BitCastU32F32) {
            return false;
        }
        value = inst->Arg(0);
    }
    return false;
}

/// How the program addresses and reads its images, from a translation with every image bound
/// as a 3D one (but arrays and depth images): an image whose third coordinate was written for
/// it alone is a 3D one, or a cube when it is a cube face; one whose reads are taken as integer
/// bits is an integer one, or both when they are taken as numbers too.
void GuessImages(const Shader::IR::Program& program, const Shader::Info& info,
                 std::vector<ImageGuess>& guesses) {
    using Shader::IR::Opcode;
    std::unordered_map<const Shader::IR::Inst*, std::vector<const Shader::IR::Inst*>> users;
    for (const auto* block : program.blocks) {
        for (const auto& inst : block->Instructions()) {
            for (size_t i = 0; i < inst.NumArgs(); ++i) {
                const auto arg = inst.Arg(i);
                if (!arg.IsImmediate()) {
                    users[arg.InstRecursive()].push_back(&inst);
                }
            }
        }
    }
    const auto users_of = [&users](const Shader::IR::Inst* inst) {
        const auto it = users.find(inst);
        return it == users.end() ? std::span<const Shader::IR::Inst* const>{}
                                 : std::span<const Shader::IR::Inst* const>{it->second};
    };
    // Read only as the third coordinate of image reads (as the offline analysis: a register
    // after the address the instruction names, written for such reads alone; volume textures
    // sampled at the same place share it).
    const auto only_address = [&](const Shader::IR::Inst* value) {
        const auto direct = users_of(value);
        return !direct.empty() && std::ranges::all_of(direct, [&](const auto* user) {
            if (!IsComposite(user) || user->NumArgs() < 3) {
                return false;
            }
            for (size_t i = 0; i < user->NumArgs(); ++i) {
                const auto arg = user->Arg(i);
                if (i != 2 && !arg.IsImmediate() && arg.InstRecursive() == value) {
                    return false;
                }
            }
            return std::ranges::all_of(users_of(user), [](const auto* op) {
                return IsImageOp(op->GetOpcode());
            });
        });
    };
    const auto is_cube_face = [](Shader::IR::Value value) {
        for (u32 depth = 0; depth < 3 && !value.IsImmediate(); ++depth) {
            const auto* inst = value.InstRecursive();
            if (inst->GetOpcode() == Opcode::CubeFaceIndex) {
                return true;
            }
            if (inst->NumArgs() == 0) {
                return false;
            }
            value = inst->Arg(0);
        }
        return false;
    };

    struct Seen {
        bool cube{};
        bool third_used{};
        bool third_other{};
        std::unordered_set<Opcode> consumers;
    };
    std::vector<Seen> seen(info.images.size());
    for (const auto* block : program.blocks) {
        for (const auto& inst : block->Instructions()) {
            const auto opcode = inst.GetOpcode();
            if (!IsImageOp(opcode) || inst.NumArgs() < 2 || !inst.Arg(0).IsImmediate()) {
                continue;
            }
            const u32 index = inst.Arg(0).U32() & 0xFFFF;
            if (index >= seen.size()) {
                continue;
            }
            auto& image = seen[index];
            const auto coords = inst.Arg(1);
            if (!coords.IsImmediate()) {
                const auto* composite = coords.InstRecursive();
                if (IsComposite(composite) && composite->NumArgs() >= 3) {
                    const auto third = composite->Arg(2);
                    // An explicit level after the coordinates that was never written: the third
                    // was the level.
                    const auto flags = inst.Flags<Shader::IR::TextureInstInfo>();
                    const bool lod_after =
                        opcode == Opcode::ImageSampleExplicitLod ||
                        ((opcode == Opcode::ImageRead || opcode == Opcode::ImageWrite) &&
                         flags.has_lod);
                    const bool lod_undefined =
                        lod_after && inst.NumArgs() > 2 && IsUndefined(inst.Arg(2));
                    // A register the program last wrote as an integer, or never (an input, or
                    // one merged from where it was not written), holds no coordinate: one
                    // written for the read is a float.
                    const bool written_as_float =
                        !third.IsImmediate() &&
                        third.InstRecursive()->GetOpcode() != Opcode::BitCastF32U32;
                    if (is_cube_face(third)) {
                        image.cube = true;
                    } else if (IsUndefined(third) || lod_undefined || !written_as_float) {
                        image.third_other = true;
                    } else if (!third.IsImmediate() && only_address(third.InstRecursive())) {
                        image.third_used = true;
                    } else {
                        image.third_other = true;
                    }
                }
            }
            if (opcode != Opcode::ImageRead) {
                continue;
            }
            // What the texels read are taken as.
            std::vector<const Shader::IR::Inst*> pending{&inst};
            for (size_t i = 0; i < pending.size() && i < 64; ++i) {
                for (const auto* user : users_of(pending[i])) {
                    const auto user_opcode = user->GetOpcode();
                    const auto name = Shader::IR::NameOf(user_opcode);
                    if (name.starts_with("CompositeExtract") || user_opcode == Opcode::BitCastU32F32 ||
                        user_opcode == Opcode::BitCastF32U32) {
                        pending.push_back(user);
                    } else {
                        image.consumers.insert(user_opcode);
                    }
                }
            }
        }
    }

    static constexpr std::array IntegerOps = {
        Opcode::BitwiseAnd32,        Opcode::BitwiseOr32,           Opcode::BitwiseXor32,
        Opcode::ShiftLeftLogical32,  Opcode::ShiftRightLogical32,   Opcode::ShiftRightArithmetic32,
        Opcode::BitFieldUExtract,    Opcode::BitFieldSExtract,      Opcode::ConvertF32U32,
    };
    guesses.assign(info.images.size(), {});
    for (size_t i = 0; i < info.images.size(); ++i) {
        const auto& desc = info.images[i];
        auto& guess = guesses[i];
        const auto& image = seen[i];
        if (desc.is_array) {
            // Read as an array (the DA bit): a cube's faces. The title binds no 2D texture arrays
            // to the stages prebuilt (none among the 36,906 image slots of the recorded draws).
            guess.type = AmdGpu::ImageType::Cube;
        } else if (!desc.is_depth) {
            if (image.cube) {
                guess.type = AmdGpu::ImageType::Cube;
            } else if (image.third_used && !image.third_other) {
                guess.type = AmdGpu::ImageType::Color3D;
            }
        }
        const bool int_use = std::ranges::any_of(
            image.consumers, [](Opcode op) { return std::ranges::find(IntegerOps, op) != IntegerOps.end(); });
        const bool always_int =
            !image.consumers.empty() &&
            std::ranges::all_of(image.consumers, [](Opcode op) { return op == Opcode::ConvertF32U32; });
        guess.integer = int_use && always_int;
        guess.both = int_use && !always_int;
    }
}

/// Why a program of the title's files is not in the store, as the coverage report names it.
constexpr std::array<std::string_view, 6> ExclusionNames = {
    "other", "code_not_read", "struct_not_parsed", "stage_not_handled", "resources_not_mapped",
    "translation_failed",
};

u32 ExclusionOf(std::string_view error) {
    if (error.empty()) {
        return 0;
    }
    if (error.starts_with("its code could not")) {
        return 1;
    }
    if (error.find("register struct is of") != std::string_view::npos) {
        return 3;
    }
    if (error.find("register struct") != std::string_view::npos) {
        return 2;
    }
    if (error.starts_with("its resources change")) {
        return 4;
    }
    if (error.starts_with("its translation failed")) {
        return 5;
    }
    return 0;
}

Shader::Stage StageOfIndexType(IndexType type) {
    switch (type) {
    case IndexType::Pixel:
        return Shader::Stage::Fragment;
    case IndexType::Vertex:
        return Shader::Stage::Vertex;
    case IndexType::Export:
        return Shader::Stage::Export;
    case IndexType::Local:
        return Shader::Stage::Local;
    case IndexType::Geometry:
    case IndexType::VertexCopy:
        return Shader::Stage::Geometry;
    case IndexType::Hull:
        return Shader::Stage::Hull;
    default:
        return Shader::Stage::Compute;
    }
}

IndexType IndexTypeOf(Shader::Stage stage) {
    switch (stage) {
    case Shader::Stage::Fragment:
        return IndexType::Pixel;
    case Shader::Stage::Vertex:
        return IndexType::Vertex;
    case Shader::Stage::Export:
        return IndexType::Export;
    case Shader::Stage::Geometry:
        return IndexType::Geometry;
    default:
        return IndexType::Compute;
    }
}

/// As the title draws them: an export stage feeds a geometry stage (the title has no
/// tessellation).
Shader::LogicalStage LogicalStageOf(Shader::Stage stage) {
    switch (stage) {
    case Shader::Stage::Fragment:
        return Shader::LogicalStage::Fragment;
    case Shader::Stage::Vertex:
    case Shader::Stage::Export:
        return Shader::LogicalStage::Vertex;
    case Shader::Stage::Geometry:
        return Shader::LogicalStage::Geometry;
    default:
        return Shader::LogicalStage::Compute;
    }
}

/// The stages prebuilt: those of the index types PrebuildProgram handles.
bool IsPrebuiltType(IndexType type) {
    return type == IndexType::Pixel || type == IndexType::Vertex || type == IndexType::Compute ||
           type == IndexType::Export || type == IndexType::Geometry;
}

u64 PeakMemory() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
        return counters.PeakWorkingSetSize;
    }
#endif
    return 0;
}

std::string Mapping(AmdGpu::CompMapping m) {
    return fmt::format("{}{}{}{}", u32(m.r), u32(m.g), u32(m.b), u32(m.a));
}

/// What a specialization holds of the draw's state, in short: the vertex inputs' number class,
/// destination select and divisor (and instance data), the formatted buffers bound (sharp index
/// when the info is given: format, destination select, stride), the images bound (type, cube,
/// integer) and the colour targets (export format, number format, swizzle).
std::string DescribeDrawState(const Shader::StageSpecialization& spec, const Shader::Info* info) {
    std::string out;
    const auto add = [&out](std::string&& text) {
        if (!out.empty()) {
            out += ' ';
        }
        out += text;
    };
    for (size_t i = 0; i < spec.vs_attribs.size(); ++i) {
        const auto& a = spec.vs_attribs[i];
        u32 instance = 0;
        if (spec.fetch_shader_data && i < spec.fetch_shader_data->attributes.size()) {
            instance = spec.fetch_shader_data->attributes[i].instance_data;
        }
        add(fmt::format("in{}:c{}/{}/d{}i{}", i, u32(a.num_class), Mapping(a.dst_select), a.divisor,
                        instance));
    }
    for (size_t i = 0; i < spec.buffers.size(); ++i) {
        const auto& b = spec.buffers[i];
        const u32 sharp = info && i < info->buffers.size() ? info->buffers[i].sharp_idx : u32(i);
        if (spec.bitset[i] && !b.is_formatted && b.stride != 0) {
            add(fmt::format("b{}:s{}", sharp, u32(b.stride)));
        }
        if (!spec.bitset[i] || !b.is_formatted) {
            continue;
        }
        add(fmt::format("b{}:{}.{}/{}/s{}", sharp, u32(b.data_format), u32(b.num_format),
                        Mapping(b.dst_select), u32(b.stride)));
    }
    for (size_t i = 0; i < spec.images.size(); ++i) {
        const auto& t = spec.images[i];
        if (!spec.bitset[spec.buffers.size() + i]) {
            continue;
        }
        const u32 sharp = info && i < info->images.size() ? info->images[i].sharp_idx : u32(i);
        add(fmt::format("t{}:{}{}{}{}", sharp, u32(t.type), t.is_cube ? "c" : "",
                        t.is_integer ? "i" : "",
                        t.is_storage ? fmt::format("/w{}", Mapping(t.dst_select)) : ""));
    }
    if (spec.runtime_info.stage == Shader::Stage::Fragment) {
        const auto& buffers = spec.runtime_info.fs_info.color_buffers;
        for (size_t i = 0; i < buffers.size(); ++i) {
            const auto& c = buffers[i];
            if (c.export_format != AmdGpu::ShaderExportFormat::Zero) {
                add(fmt::format("cb{}:{}/{}/{}", i, u32(c.export_format), u32(c.num_format),
                                Mapping(c.swizzle)));
            }
        }
    }
    return out.empty() ? "-" : out;
}

/// The runtime information of a specialization, in short: the program's settings, and the
/// vertex stage's outputs and step rates or the pixel stage's inputs.
std::string DescribeRuntime(const Shader::RuntimeInfo& r) {
    auto out = fmt::format("ud{} iv{} av{} fp{}{}{}{}", r.num_user_data, r.num_input_vgprs,
                           r.num_allocated_vgprs, u32(r.fp_denorm_mode32),
                           u32(r.fp_denorm_mode16_64), u32(r.fp_round_mode32),
                           u32(r.fp_round_mode16_64));
    if (r.stage == Shader::Stage::Vertex) {
        const auto& vs = r.vs_info;
        fmt::format_to(std::back_inserter(out), " out{} step{}/{} rect{} neg{} noclip{}",
                       vs.num_outputs, vs.step_rate_0, vs.step_rate_1,
                       u32(vs.tess_emulated_primitive), u32(vs.emulate_depth_negative_one_to_one),
                       u32(vs.clip_disable));
        for (u32 i = 0; i < vs.num_outputs && i < vs.outputs.size(); ++i) {
            out += " o";
            for (const auto output : vs.outputs[i]) {
                fmt::format_to(std::back_inserter(out), "{},", u32(output));
            }
        }
    } else if (r.stage == Shader::Stage::Export) {
        fmt::format_to(std::back_inserter(out), " esgs{}", r.es_info.vertex_data_size);
    } else if (r.stage == Shader::Stage::Geometry) {
        const auto& gs = r.gs_info;
        fmt::format_to(std::back_inserter(out),
                       " out{} inv{} vert{} in{} gsvs{} prim{} outprim{},{},{},{} mode{} copy{:#x}",
                       gs.num_outputs, gs.num_invocations, gs.output_vertices,
                       gs.in_vertex_data_size, gs.out_vertex_data_size, u32(gs.in_primitive),
                       u32(gs.out_primitive[0]), u32(gs.out_primitive[1]),
                       u32(gs.out_primitive[2]), u32(gs.out_primitive[3]), u32(gs.mode),
                       gs.vs_copy_hash);
        for (u32 i = 0; i < gs.num_outputs && i < gs.outputs.size(); ++i) {
            out += " o";
            for (const auto output : gs.outputs[i]) {
                fmt::format_to(std::back_inserter(out), "{},", u32(output));
            }
        }
    } else if (r.stage == Shader::Stage::Fragment) {
        const auto& fs = r.fs_info;
        fmt::format_to(std::back_inserter(out), " in{}", fs.num_inputs);
        for (u32 i = 0; i < fs.num_inputs && i < fs.inputs.size(); ++i) {
            const auto& input = fs.inputs[i];
            fmt::format_to(std::back_inserter(out), " p{}{}{}{}", input.param_index,
                           input.is_default ? "d" : "", input.is_flat ? "f" : "",
                           input.default_value);
        }
    }
    return out;
}

/// The engine's pass a shader type belongs to: its name less the policy and template arguments
/// UE 4.19 appends to the type names of mesh material shaders.
std::string_view PassFamily(std::string_view type) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 31> Prefixes = {{
        {"TBasePassVS", "BasePassVS"},
        {"TBasePassPS", "BasePassPS"},
        {"TBasePassDS", "BasePassDS"},
        {"TBasePassHS", "BasePassHS"},
        {"TDepthOnlyVS", "DepthOnlyVS"},
        {"FDepthOnlyPS", "DepthOnlyPS"},
        {"TShadowDepthVS", "ShadowDepthVS"},
        {"TShadowDepthPS", "ShadowDepthPS"},
        {"FShadowDepthVS", "ShadowDepthVS"},
        {"FShadowDepthPS", "ShadowDepthPS"},
        {"FOnePassPointShadowDepthGS", "ShadowDepthGS"},
        {"TLightMapDensityVS", "LightMapDensityVS"},
        {"TLightMapDensityPS", "LightMapDensityPS"},
        {"FVelocityVS", "VelocityVS"},
        {"FVelocityPS", "VelocityPS"},
        {"THitProxyVS", "HitProxyVS"},
        {"FHitProxyVS", "HitProxyVS"},
        {"FHitProxyPS", "HitProxyPS"},
        {"TTranslucencyShadowDepthVS", "TranslShadowVS"},
        {"TTranslucencyShadowDepthPS", "TranslShadowPS"},
        {"TDistortionMeshVS", "DistortionVS"},
        {"TDistortionMeshPS", "DistortionPS"},
        {"FDistortion", "Distortion"},
        {"TMeshDecal", "MeshDecal"},
        {"FDeferredDecal", "DeferredDecal"},
        {"FPostProcessMaterial", "PostProcessMaterial"},
        {"TLightFunction", "LightFunction"},
        {"FLightFunction", "LightFunction"},
        {"FMaterialDomain", "MaterialDomain"},
        {"TCustomDepth", "CustomDepth"},
        {"FConvertToUniformMesh", "ConvertToUniformMesh"},
    }};
    for (const auto& [prefix, family] : Prefixes) {
        if (type.starts_with(prefix)) {
            return family;
        }
    }
    return type.substr(0, type.find('<'));
}

/// A vertex factory type in short: FLocalVertexFactory is Local, TGPUSkinVertexFactorytrue is
/// GPUSkin(true).
std::string ShortFactory(std::string_view type) {
    if (type == "None") {
        return "None";
    }
    if (!type.empty() && (type[0] == 'F' || type[0] == 'T')) {
        type.remove_prefix(1);
    }
    std::string out{type};
    constexpr std::string_view Suffix = "VertexFactory";
    if (const auto at = out.find(Suffix); at != std::string::npos) {
        const auto rest = out.substr(at + Suffix.size());
        out = out.substr(0, at) + (rest.empty() ? "" : "(" + rest + ")");
    }
    return out;
}

} // namespace

std::string PipelineCache::PassOf(u64 hash) const {
    if (!game_shaders) {
        return {};
    }
    std::vector<std::string> passes;
    for (const auto& a : game_shaders->Attributions(hash)) {
        auto pass = fmt::format("{} / {}", PassFamily(a.shader_type), ShortFactory(a.vertex_factory));
        if (std::ranges::find(passes, pass) == passes.end()) {
            passes.push_back(std::move(pass));
        }
    }
    std::string out;
    for (const auto& pass : passes) {
        fmt::format_to(std::back_inserter(out), "{}{}", out.empty() ? "" : ", ", pass);
    }
    return out;
}

void PipelineCache::ScorePrebuild(std::string_view dirs) {
    if (!OpenGameShaderIndex([](u64 done, u64 total) {
            LOG_INFO(Render, "Indexing game shaders {}/{}", done, total);
        })) {
        LOG_WARNING(Render, "Prebuild score: the game's files were not read");
        return;
    }
    struct Truth {
        u64 key;
        Shader::StageSpecialization spec;
        std::string text;
    };
    struct Job {
        u64 hash;
        Shader::Stage stage;
        std::vector<Truth> truths;
    };
    std::map<std::pair<u64, u32>, Job> by_program;
    std::vector<std::string> sources;
    for (size_t begin = 0; begin < dirs.size();) {
        const size_t end = std::min(dirs.find(';', begin), dirs.size());
        if (end > begin) {
            sources.emplace_back(dirs.substr(begin, end - begin));
        }
        begin = end + 1;
    }
    size_t num_metas{};
    for (const auto& dir : sources) {
        const auto name = std::filesystem::path{dir}.parent_path().filename().string() + "/" +
                          std::filesystem::path{dir}.filename().string();
        Storage::ForEachBlob(std::filesystem::path{dir}, Storage::BlobType::ShaderMeta,
                             [&](std::vector<u8>&& blob) {
                                 ShaderMeta meta{};
                                 if (!LoadShaderMeta(blob, meta)) {
                                     return;
                                 }
                                 auto& job = by_program[{meta.info.pgm_hash,
                                                         static_cast<u32>(meta.info.stage)}];
                                 job.hash = meta.info.pgm_hash;
                                 job.stage = meta.info.stage;
                                 const u64 key = SpecializationKey(meta.spec);
                                 if (std::ranges::any_of(job.truths, [key](const Truth& t) {
                                         return t.key == key;
                                     })) {
                                     return;
                                 }
                                 ++num_metas;
                                 job.truths.push_back({key, meta.spec,
                                                       DescribeDrawState(meta.spec, &meta.info)});
                             });
        LOG_INFO(Render, "Prebuild score: read {}", name);
    }
    std::vector<Job*> jobs;
    for (auto& [_, job] : by_program) {
        jobs.push_back(&job);
    }

    struct Tally {
        u32 metas{};
        u32 exact{};
    };
    std::mutex mutex;
    std::map<std::string, Tally> by_pass;
    std::array<Tally, 7> by_stage{};
    std::map<std::string, u32> fields;
    std::map<std::string, u32> not_predicted;
    size_t num_variants{};
    std::atomic<size_t> next{};
    const auto work = [&] {
        Shader::Pools pools;
        std::vector<PrebuiltVariant> variants;
        std::vector<Shader::StageSpecialization> specs;
        while (true) {
            const size_t index = next++;
            if (index >= jobs.size()) {
                break;
            }
            const auto& job = *jobs[index];
            variants.clear();
            specs.clear();
            std::string error = "its stage is not prebuilt";
            if (StageOfIndexType(IndexTypeOf(job.stage)) == job.stage) {
                error = PrebuildProgram(job.hash, IndexTypeOf(job.stage), pools, variants, &specs);
            }
            const auto pass = PassOf(job.hash);
            std::scoped_lock lk{mutex};
            num_variants += variants.size();
            auto& stage_tally = by_stage[static_cast<size_t>(job.stage)];
            auto& pass_tally = by_pass[fmt::format("{} {}", job.stage, pass.empty() ? "?" : pass)];
            for (const auto& truth : job.truths) {
                ++stage_tally.metas;
                ++pass_tally.metas;
                LOG_INFO(Render, "Score truth: {} {:#x} [{}] {}", job.stage, job.hash, pass,
                          truth.text);
                if (std::ranges::any_of(variants, [&](const auto& v) { return v.spec_key == truth.key; })) {
                    ++stage_tally.exact;
                    ++pass_tally.exact;
                    continue;
                }
                if (specs.empty()) {
                    ++not_predicted[error];
                    LOG_INFO(Render, "Score miss: {} {:#x} [{}] not predicted: {} | real {} | {}",
                             job.stage, job.hash, pass, error, truth.text,
                             DescribeRuntime(truth.spec.runtime_info));
                    continue;
                }
                boost::container::small_vector<std::string_view, 8> nearest;
                const Shader::StageSpecialization* nearest_spec{};
                for (const auto& spec : specs) {
                    boost::container::small_vector<std::string_view, 8> diff;
                    SpecializationDifferences(spec, truth.spec, diff);
                    if (!nearest_spec || diff.size() < nearest.size()) {
                        nearest = std::move(diff);
                        nearest_spec = &spec;
                    }
                }
                std::string text;
                bool runtime{};
                for (const auto field : nearest) {
                    ++fields[std::string{field}];
                    runtime |= field.starts_with("runtime_info");
                    fmt::format_to(std::back_inserter(text), "{}{}", text.empty() ? "" : ",", field);
                }
                LOG_INFO(Render,
                         "Score miss: {} {:#x} [{}] differing in {} | real {} | nearest of {} {}{}",
                         job.stage, job.hash, pass, text.empty() ? "-" : text, truth.text,
                         specs.size(), DescribeDrawState(*nearest_spec, nullptr),
                         runtime ? fmt::format(" | runtime real {} | nearest {}",
                                               DescribeRuntime(truth.spec.runtime_info),
                                               DescribeRuntime(nearest_spec->runtime_info))
                                 : "");
            }
        }
    };
    {
        std::vector<std::jthread> threads;
        for (u32 i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i) {
            threads.emplace_back(work);
        }
    }
    for (const auto& [pass, tally] : by_pass) {
        LOG_INFO(Render, "Score pass: {} exact {}/{}", pass, tally.exact, tally.metas);
    }
    for (const auto& [field, count] : fields) {
        LOG_INFO(Render, "Score field: {} {}", field, count);
    }
    for (const auto& [error, count] : not_predicted) {
        LOG_INFO(Render, "Score not predicted: {} {}", error, count);
    }
    const auto stage_text = [&](Shader::Stage stage) {
        const auto& t = by_stage[static_cast<size_t>(stage)];
        return fmt::format("{} {}/{}", stage, t.exact, t.metas);
    };
    LOG_INFO(Render,
             "Prebuild score: {} permutations of {} programs; exact: {}, {}, {}; {} variants "
             "predicted for these programs",
             num_metas, jobs.size(), stage_text(Shader::Stage::Fragment),
             stage_text(Shader::Stage::Vertex), stage_text(Shader::Stage::Compute), num_variants);
}

u64 PipelineCache::PrebuiltIdentity() const {
    u64 identity = HashCombine(CacheFormatIdentity(), PredictionVersion);
    identity = HashCombine(identity, XXH3_64bits(Common::g_scm_rev, std::strlen(Common::g_scm_rev)));
    // Field by field: the struct's padding is not set.
    for (const u64 field : {u64{profile.max_ubo_size},
                            u64{profile.max_viewport_width},
                            u64{profile.max_viewport_height},
                            u64{profile.max_shared_memory_size},
                            u64{profile.supported_spirv},
                            u64{profile.subgroup_size},
                            u64{profile.support_int8},
                            u64{profile.support_int16},
                            u64{profile.support_int64},
                            u64{profile.support_float16},
                            u64{profile.support_float64},
                            u64{profile.supports_denorm_behavior_independence},
                            u64{profile.supports_rounding_mode_independence},
                            u64{profile.support_fp16_denorm_preserve},
                            u64{profile.support_fp16_denorm_flush},
                            u64{profile.support_fp16_round_to_zero},
                            u64{profile.support_fp32_denorm_preserve},
                            u64{profile.support_fp32_denorm_flush},
                            u64{profile.support_fp32_round_to_zero},
                            u64{profile.support_fp64_denorm_preserve},
                            u64{profile.support_fp64_denorm_flush},
                            u64{profile.support_fp64_round_to_zero},
                            u64{profile.support_fp16_signed_zero_inf_nan_preserve},
                            u64{profile.support_fp32_signed_zero_inf_nan_preserve},
                            u64{profile.support_fp64_signed_zero_inf_nan_preserve},
                            u64{profile.support_legacy_vertex_attributes},
                            u64{profile.supports_image_load_store_lod},
                            u64{profile.supports_native_cube_calc},
                            u64{profile.supports_trinary_minmax},
                            u64{profile.supports_buffer_fp32_atomic_min_max},
                            u64{profile.supports_image_fp32_atomic_min_max},
                            u64{profile.supports_buffer_int64_atomics},
                            u64{profile.supports_shared_int64_atomics},
                            u64{profile.supports_workgroup_explicit_memory_layout},
                            u64{profile.supports_amd_shader_explicit_vertex_parameter},
                            u64{profile.supports_fragment_shader_barycentric},
                            u64{profile.has_broken_spirv_clamp},
                            u64{profile.lower_left_origin_mode},
                            u64{profile.needs_manual_interpolation},
                            u64{profile.needs_lds_barriers},
                            u64{profile.needs_buffer_offsets},
                            u64{profile.needs_unorm_fixup},
                            u64{profile.needs_clip_distance_emulation},
                            u64{profile.needs_bit_preserving_buffer0_loads},
                            u64{profile.supports_shader_stencil_export},
                            u64{profile.supports_shader_cull_distance},
                            u64{profile.max_clip_distances},
                            u64{profile.max_cull_distances},
                            u64{profile.max_combined_clip_and_cull_distances}}) {
        identity = HashCombine(identity, field);
    }
    identity = HashCombine(identity, game_shaders ? game_shaders->Identity() : 0);
    return identity;
}

std::string PipelineCache::PrebuildProgram(u64 hash, IndexType type, Shader::Pools& pools,
                                           std::vector<PrebuiltVariant>& out,
                                           std::vector<Shader::StageSpecialization>* specs,
                                           Shader::Backend::Bindings* after) const {
    const auto stream = game_shaders->FindStream(hash, type);
    if (!stream) {
        return "its code could not be read";
    }
    GnmProgram gnm{};
    if (const char* error = ParseGnmProgram(*stream, gnm)) {
        return error;
    }
    if (IndexTypeOf(gnm.stage) != type) {
        return "its register struct is of another stage";
    }
    const auto stage = gnm.stage;
    const auto l_stage = LogicalStageOf(stage);
    std::vector<u32> code(stream->code_length / sizeof(u32));
    std::memcpy(code.data(), stream->bytes.data() + stream->code_offset, code.size() * 4);

    // What the title's shader maps compiled the program for.
    const auto attributions = game_shaders->Attributions(hash);
    const auto factory_type =
        attributions.empty() ? std::string_view{"None"} : attributions.front().vertex_factory;
    const auto factory = FactoryOf(factory_type);
    const bool instanced_mesh = factory_type.starts_with("FInstancedStaticMesh");
    const bool quad_per_particle =
        factory == Factory::Sprite || std::ranges::any_of(attributions, [](const auto& a) {
            return a.shader_type == "FParticleInjectionVS" ||
                   a.shader_type == "FParticleCurveInjectionVS";
        });

    // The vertex inputs, read from the table in the user data the struct names, at their
    // semantic (as the title's fetch shaders read them).
    Shader::StoredSources sources{};
    sources.fit_flattened = true;
    Shader::Gcn::FetchShaderData fetch{};
    const auto table = std::ranges::find(gnm.usage, UsageVertexBufferTable, &GnmProgram::Usage::type);
    const bool may_fetch = (stage == Shader::Stage::Vertex || stage == Shader::Stage::Export) &&
                           table != gnm.usage.end() && !gnm.vs_inputs.empty();
    std::vector<boost::container::small_vector<Element, 3>> input_elements;
    if (may_fetch) {
        const size_t n = gnm.vs_inputs.size();
        fetch.size = static_cast<u32>(12 * n + 12 + (n >= 9 ? 4 : 0));
        for (size_t k = 0; k < n; ++k) {
            const auto& input = gnm.vs_inputs[k];
            const bool named = k < gnm.vs_input_names.size();
            const std::string_view name = named ? gnm.vs_input_names[k].name : std::string_view{};
            input_elements.push_back(
                InputElements(name, input.size, named ? gnm.vs_input_names[k].kind : 0, factory));
            fetch.attributes.push_back({
                .semantic = static_cast<u8>(k),
                .dest_vgpr = input.vgpr,
                .num_elements = input.size,
                .sgpr_base = table->reg,
                .dword_offset = static_cast<u8>(4 * input.semantic),
                .instance_data = static_cast<u8>(PerInstanceInput(name, quad_per_particle)
                                                     ? Shader::Gcn::VertexAttribute::Plain
                                                     : Shader::Gcn::VertexAttribute::None),
                .inst_offset = 0,
            });
            sources.sharps.push_back(
                {table->reg, 4u * input.semantic, ElementBuffer(input_elements.back().front())});
        }
        sources.fetch_shader = &fetch;
    }

    const Common::ThrowOnAssert throw_on_assert;
    auto analysis_profile = profile;
    analysis_profile.supports_native_cube_calc = true;
    auto runtime_info = PredictRuntimeInfo(gnm, may_fetch);
    // A geometry stage's copy shader, kept beside it in the title's files.
    std::optional<std::vector<u32>> copy_code;
    if (stage == Shader::Stage::Geometry) {
        copy_code = game_shaders->Find(hash, IndexType::VertexCopy, true);
        if (!copy_code) {
            return "its copy shader is not in the game's files";
        }
        runtime_info.gs_info.vs_copy = *copy_code;
        runtime_info.gs_info.vs_copy_hash = hash;
    }
    if (stage == Shader::Stage::Fragment) {
        PredictColorBuffers(gnm, 0xFF, runtime_info, profile.needs_unorm_fixup);
    }
    const auto translate = [&](const Shader::Profile& with, Shader::RuntimeInfo& given,
                               Shader::Info& info) {
        const Shader::ShaderParams params{
            .user_data = sources.user_data,
            .code = code,
            .hash = hash,
        };
        info = Shader::Info{stage, l_stage, params};
        info.stored = &sources;
        return Shader::TranslateProgram(code, pools, info, given, with);
    };
    const auto set_flat = [&sources](std::vector<u32>&& flat) {
        std::copy_n(flat.begin(), Shader::NUM_USER_DATA_REGS, sources.user_data.begin());
        sources.flattened_ud_buf = std::move(flat);
    };

    try {
        // The resources, with nothing bound.
        Shader::Info probe{};
        {
            auto given = runtime_info;
            translate(profile, given, probe);
        }
        if (may_fetch && !probe.has_fetch_shader) {
            runtime_info = PredictRuntimeInfo(gnm, false);
            auto given = runtime_info;
            translate(profile, given, probe);
        }
        const bool fetches = may_fetch && probe.has_fetch_shader;
        if (stage == Shader::Stage::Fragment) {
            PredictColorBuffers(gnm, probe.exported_targets, runtime_info,
                                profile.needs_unorm_fixup);
        }

        // How the images are addressed and read, and how the buffers.
        std::vector<AmdGpu::Image> images;
        for (const auto& desc : probe.images) {
            const bool flat = desc.is_array || desc.is_depth;
            images.push_back(PlaceholderImage(
                flat ? AmdGpu::ImageType::Color2D : AmdGpu::ImageType::Color3D, false,
                desc.is_depth));
        }
        std::vector<u32> flat;
        FillSharps(probe, {}, images, flat);
        set_flat(std::move(flat));
        // A program that cannot be translated so (its images are not 3D ones) is taken with
        // 2D images all.
        Shader::Info analysed{};
        std::vector<ImageGuess> guesses(probe.images.size());
        std::vector<u8> load_widths(probe.buffers.size());
        try {
            auto given = runtime_info;
            const auto program = translate(analysis_profile, given, analysed);
            if (SameResourceList(probe, analysed)) {
                GuessImages(program, analysed, guesses);
                load_widths = BufferLoadWidths(program, analysed);
            }
        } catch (const std::exception&) {
        }
        for (const auto& a : attributions) {
            const auto types = GlobalImageTypes(a.shader_type);
            if (types.size() != guesses.size()) {
                continue;
            }
            std::vector<size_t> order(guesses.size());
            std::iota(order.begin(), order.end(), size_t{0});
            std::ranges::sort(order, {}, [&probe](size_t i) { return probe.images[i].sharp_idx; });
            for (size_t k = 0; k < order.size(); ++k) {
                guesses[order[k]].type = types[k];
            }
            break;
        }

        // What each draw may bind, one dimension at a time: each choice of a dimension sets
        // some of the V#s, T#s and targets. The first choice of each is the most likely one.
        struct Draw {
            std::vector<AmdGpu::Buffer> buffers;
            std::vector<Element> inputs;
            std::vector<u8> instance;
            std::vector<bool> integer;
            std::vector<AmdGpu::ImageType> types;
            std::vector<std::optional<AmdGpu::CompMapping>> swizzles;
            Shader::RuntimeInfo target;
            /// The bindings of the stages bound before this one.
            Shader::Backend::Bindings before{};
        };
        using Choice = std::function<void(Draw&)>;
        std::vector<std::vector<Choice>> dimensions;
        Draw base{};
        base.buffers.assign(probe.buffers.size(), PlaceholderBuffer());
        for (size_t i = 0; i < guesses.size(); ++i) {
            base.integer.push_back(guesses[i].integer);
            base.types.push_back(guesses[i].type);
        }
        base.swizzles.resize(guesses.size());
        base.target = runtime_info;

        // The engine's global compute shaders whose views the rules above cannot tell.
        const auto* service = stage == Shader::Stage::Compute && !attributions.empty()
                                  ? FindServiceShader(PassFamily(attributions.front().shader_type))
                                  : nullptr;
        if (service) {
            std::vector<u32> formatted;
            for (u32 i = 0; i < probe.buffers.size(); ++i) {
                const auto& desc = probe.buffers[i];
                if (desc.buffer_type != Shader::BufferType::Guest || desc.inline_cbuf) {
                    continue;
                }
                if (desc.is_formatted) {
                    formatted.push_back(i);
                } else if (service->structured_stride != 0) {
                    base.buffers[i].stride = service->structured_stride;
                }
            }
            std::ranges::sort(formatted, {}, [&probe](u32 i) { return probe.buffers[i].sharp_idx; });
            std::vector<Choice> choices;
            for (const auto& list : service->buffers) {
                choices.push_back([formatted, list](Draw& draw) {
                    for (size_t k = 0; k < formatted.size() && k < list.size(); ++k) {
                        draw.buffers[formatted[k]] = list[k];
                    }
                });
            }
            if (!choices.empty()) {
                dimensions.push_back(std::move(choices));
            }
            for (size_t i = 0; i < probe.images.size(); ++i) {
                if (!probe.images[i].is_written || service->swizzles.empty()) {
                    continue;
                }
                base.integer[i] = service->integer;
                base.swizzles[i] = service->swizzles.front();
                if (service->swizzles.size() > 1) {
                    std::vector<Choice> choices;
                    for (const auto swizzle : service->swizzles) {
                        choices.push_back([i, swizzle](Draw& draw) { draw.swizzles[i] = swizzle; });
                    }
                    dimensions.push_back(std::move(choices));
                }
            }
        }
        if (fetches) {
            for (size_t k = 0; k < input_elements.size(); ++k) {
                base.inputs.push_back(input_elements[k].front());
                base.instance.push_back(fetch.attributes[k].instance_data);
            }
        }

        // Typed buffers, as the factory's and the engine's buffers are laid out.
        const auto buffers = PredictBuffers(stage, factory, instanced_mesh, probe, load_widths);
        for (const auto& dimension : buffers) {
            std::vector<Choice> choices;
            for (const auto& assignment : dimension) {
                choices.push_back([assignment](Draw& draw) {
                    for (const auto& [index, sharp] : assignment) {
                        draw.buffers[index] = sharp;
                    }
                });
            }
            dimensions.push_back(std::move(choices));
        }
        // Vertex inputs with more than one likely element.
        if (fetches) {
            for (size_t k = 0; k < input_elements.size(); ++k) {
                if (input_elements[k].size() < 2) {
                    continue;
                }
                std::vector<Choice> choices;
                for (const auto element : input_elements[k]) {
                    choices.push_back([k, element](Draw& draw) { draw.inputs[k] = element; });
                }
                dimensions.push_back(std::move(choices));
            }
        }
        // The colour targets.
        if (stage == Shader::Stage::Fragment) {
            const auto targets = PredictTargets(gnm, probe, runtime_info, attributions,
                                                profile.needs_unorm_fixup);
            base.target = targets.front();
            if (targets.size() > 1) {
                std::vector<Choice> choices;
                for (const auto& target : targets) {
                    choices.push_back([target](Draw& draw) { draw.target = target; });
                }
                dimensions.push_back(std::move(choices));
            }
        }
        const bool global = std::ranges::all_of(
            attributions, [](const auto& a) { return a.vertex_factory == "None"; });
        // A flat input of a global pixel shader is given by the vertex shader the engine pairs
        // it with (the bloom setup's eye adaptation exposure is) or, as the inputs of material
        // shaders the vertex factory does not write, left to its default.
        if (stage == Shader::Stage::Fragment && global) {
            const auto& fs = runtime_info.fs_info;
            const bool any_flat = std::ranges::any_of(
                fs.inputs.begin(), fs.inputs.begin() + std::min<size_t>(fs.num_inputs, fs.inputs.size()),
                [](const auto& input) { return input.is_flat; });
            if (any_flat) {
                dimensions.push_back({[](Draw&) {}, [](Draw& draw) {
                                          for (auto& input : draw.target.fs_info.inputs) {
                                              input.is_default = false;
                                          }
                                      }});
            }
        }
        // A geometry stage reads the vertices an export stage wrote, as large as that one wrote
        // them, after that one's bindings: each export stage of the title's files may be the one
        // (a handful). The draws give it triangle lists, or a strip (the volume texture slices
        // UE 4.19 rasterizes a quad at a time).
        if (stage == Shader::Stage::Geometry) {
            std::vector<Choice> choices;
            for (const auto& es : ExportStages(pools)) {
                for (const auto primitive :
                     {AmdGpu::PrimitiveType::TriangleStrip, AmdGpu::PrimitiveType::TriangleList}) {
                    choices.push_back([es, primitive](Draw& draw) {
                        draw.target.gs_info.in_vertex_data_size = es.vertex_size;
                        draw.target.gs_info.in_primitive = primitive;
                        draw.before = es.after;
                    });
                }
            }
            if (choices.empty()) {
                return "no export stage feeds it";
            }
            dimensions.insert(dimensions.begin(), std::move(choices));
        }
        // The engine's clear replacement draws a rect list with clipping off (GNM RHI).
        if (stage == Shader::Stage::Vertex &&
            std::ranges::any_of(attributions, [](const auto& a) {
                return a.shader_type == "FClearReplacementVS";
            })) {
            const auto rect = [](Draw& draw) {
                draw.target.vs_info.tess_emulated_primitive = true;
                draw.target.vs_info.clip_disable = true;
            };
            rect(base);
            dimensions.push_back({[](Draw&) {}, [](Draw& draw) {
                                      draw.target.vs_info.tess_emulated_primitive = false;
                                      draw.target.vs_info.clip_disable = false;
                                  }});
        }
        // Cubes read before the last: the reflection capture the engine binds last is one, a
        // material's cube parameter may be given a 2D texture (two of six recorded material
        // cube slots were).
        std::vector<size_t> cubes;
        for (size_t i = 0; i < guesses.size(); ++i) {
            if (guesses[i].type == AmdGpu::ImageType::Cube) {
                cubes.push_back(i);
            }
        }
        if (!cubes.empty()) {
            cubes.pop_back();
        }
        for (const size_t i : cubes) {
            dimensions.push_back({[](Draw&) {},
                                  [i](Draw& draw) { draw.types[i] = AmdGpu::ImageType::Color2D; }});
        }        // Images read as integers and as numbers both.
        u32 num_candidates{};
        for (size_t i = 0; i < guesses.size(); ++i) {
            if (guesses[i].both && num_candidates++ < MaxIntegerCandidates) {
                dimensions.push_back({[i](Draw& draw) { draw.integer[i] = false; },
                                      [i](Draw& draw) { draw.integer[i] = true; }});
            }
        }
        // Within the bound, the choices of the dimensions added last are left out first.
        std::vector<size_t> counts;
        for (const auto& dimension : dimensions) {
            counts.push_back(dimension.size());
        }
        const auto product = [&counts] {
            size_t n = 1;
            for (const size_t count : counts) {
                n *= count;
            }
            return n;
        };
        while (product() > MaxVariantsPerProgram) {
            const auto last = std::ranges::find_if(counts | std::views::reverse,
                                                   [](size_t count) { return count > 1; });
            --*last;
        }

        std::unordered_set<u64> keys;
        const size_t total = product();
        for (size_t combination = 0; combination < total; ++combination) {
            size_t rest = combination;
            Draw draw = base;
            for (size_t d = 0; d < counts.size(); ++d) {
                dimensions[d][rest % counts[d]](draw);
                rest /= counts[d];
            }
            images.clear();
            for (size_t i = 0; i < probe.images.size(); ++i) {
                images.push_back(PlaceholderImage(draw.types[i], draw.integer[i],
                                                  probe.images[i].is_depth, draw.swizzles[i]));
            }
            FillSharps(probe, draw.buffers, images, flat);
            set_flat(std::move(flat));
            for (size_t k = 0; k < draw.inputs.size(); ++k) {
                sources.sharps[k].sharp = ElementBuffer(draw.inputs[k]);
                fetch.attributes[k].instance_data = draw.instance[k];
            }

            Shader::Info info{};
            auto given = draw.target;
            auto binding = draw.before;
            Shader::Backend::Bindings start{};
            std::vector<u32> spv;
            try {
                const auto program = translate(profile, given, info);
                if (!SameResourceList(probe, info)) {
                    return "its resources change with what is bound";
                }
                info.StartBindings(binding);
                start = binding;
                spv = Shader::Backend::SPIRV::EmitSPIRV(profile, given, program, binding);
            } catch (const std::exception&) {
                // An export stage that writes less than the geometry stage reads is not one
                // that feeds it.
                if (stage != Shader::Stage::Geometry) {
                    throw;
                }
                continue;
            }
            const Shader::StageSpecialization spec(info, draw.target, profile, start);
            const u64 key = SpecializationKey(spec);
            if (!keys.insert(key).second) {
                continue;
            }
            const u64 variant = PermutationVariant(spec, spv);
            VideoCore::PrebuiltShaderStore::Record record{};
            record.meta = MakeShaderMeta(info, spec.fetch_shader_data, spec, variant, false);
            record.spv = std::move(spv);
            record.walker = info.srt_info.walker_code;
            out.push_back({key, VideoCore::PrebuiltShaderStore::Pack(record)});
            if (after && out.size() == 1) {
                *after = start;
                info.AddBindings(*after);
            }
            if (specs) {
                specs->push_back(spec);
                specs->back().info = nullptr;
            }
        }
    } catch (const std::exception& ex) {
        out.clear();
        if (specs) {
            specs->clear();
        }
        return fmt::format("its translation failed: {}", ex.what());
    }
    if (out.empty()) {
        return "no export stage feeds it";
    }
    return {};
}

std::vector<PipelineCache::ExportStage> PipelineCache::ExportStages(Shader::Pools& pools) const {
    std::vector<u64> hashes;
    game_shaders->ForEachProgram([&hashes](u64 hash, IndexType type) {
        if (type == IndexType::Export) {
            hashes.push_back(hash);
        }
    });
    std::vector<ExportStage> out;
    std::vector<PrebuiltVariant> variants;
    for (const u64 hash : hashes) {
        const auto stream = game_shaders->FindStream(hash, IndexType::Export);
        GnmProgram gnm{};
        Shader::Backend::Bindings after{};
        variants.clear();
        if (!stream || ParseGnmProgram(*stream, gnm) ||
            !PrebuildProgram(hash, IndexType::Export, pools, variants, nullptr, &after).empty()) {
            continue;
        }
        if (std::ranges::none_of(out, [&](const ExportStage& es) {
                return es.vertex_size == gnm.es_vertex_size && es.after == after;
            })) {
            out.push_back({gnm.es_vertex_size, after});
        }
    }
    return out;
}

void PipelineCache::PrebuildShaders() {
    const auto start = std::chrono::steady_clock::now();
    if (!OpenGameShaderIndex([](u64 done, u64 total) {
            LOG_INFO(Render, "Indexing game shaders {}/{}", done, total);
        })) {
        LOG_WARNING(Render, "Prebuilt shaders: the game's files were not read");
        return;
    }
    const auto& elf = Common::ElfInfo::Instance();
    const auto dir = Common::FS::GetUserPath(Common::FS::PathType::CacheDir) /
                     fmt::format("{}.prebuilt", elf.GameSerial());
    std::vector<VideoCore::PrebuiltShaderStore::Done> done;
    if (!prebuilt.OpenForWriting(dir, PrebuiltIdentity(), done)) {
        return;
    }
    std::unordered_set<u64> done_programs;
    for (const auto& program : done) {
        done_programs.insert(HashCombine(program.hash, u64{program.type}));
    }
    struct Job {
        u64 hash;
        IndexType type;
    };
    std::vector<Job> jobs;
    size_t num_programs{};
    game_shaders->ForEachProgram([&](u64 hash, IndexType type) {
        if (!IsPrebuiltType(type)) {
            return;
        }
        ++num_programs;
        if (!done_programs.contains(HashCombine(hash, u64{type}))) {
            jobs.push_back({hash, type});
        }
    });
    LOG_INFO(Render, "Prebuilding the shaders of {} programs ({} done before) on {} threads",
             num_programs, num_programs - jobs.size(), std::thread::hardware_concurrency());
    // SHADPS4_PREBUILD_LIMIT=n: only n more programs this time (the rest at the next start).
    if (const char* limit = std::getenv("SHADPS4_PREBUILD_LIMIT")) {
        jobs.resize(std::min<size_t>(jobs.size(), std::strtoull(limit, nullptr, 10)));
    }
    const bool finishes = done_programs.size() + jobs.size() >= num_programs;

    std::atomic<size_t> next_job{};
    std::atomic<size_t> num_done{};
    std::atomic<size_t> num_variants{};
    std::mutex mutex;
    std::map<std::string, size_t> failures;
    std::array<size_t, 7> variants_by_stage{};
    auto last_commit = std::chrono::steady_clock::now();
    std::chrono::steady_clock::duration job_total{};
    std::chrono::steady_clock::duration job_max{};
    u64 job_max_hash{};
    const auto work = [&] {
        Common::SetCurrentThreadName("shadPS4:Prebuild");
        Shader::Pools pools;
        std::vector<PrebuiltVariant> variants;
        while (true) {
            const size_t index = next_job++;
            if (index >= jobs.size()) {
                break;
            }
            const auto& job = jobs[index];
            variants.clear();
            const auto job_start = std::chrono::steady_clock::now();
            auto error = PrebuildProgram(job.hash, job.type, pools, variants);
            const auto job_time = std::chrono::steady_clock::now() - job_start;
            const auto stage = StageOfIndexType(job.type);
            std::scoped_lock lk{mutex};
            for (const auto& variant : variants) {
                prebuilt.Add(job.hash, variant.spec_key, static_cast<u8>(stage), variant.packed);
            }
            prebuilt.AddDone({job.hash, static_cast<u32>(job.type),
                              static_cast<u32>(variants.size()) |
                                  (variants.empty() ? ExclusionOf(error) << 24 : 0)});
            num_variants += variants.size();
            job_total += job_time;
            if (job_time > job_max) {
                job_max = job_time;
                job_max_hash = job.hash;
            }
            variants_by_stage[static_cast<size_t>(stage)] += variants.size();
            if (!error.empty()) {
                if (failures[error]++ < 4) {
                    LOG_WARNING(Render, "Prebuilt shaders: program {:#x} not prebuilt: {}",
                                job.hash, error);
                }
            }
            const size_t finished = ++num_done;
            const auto now = std::chrono::steady_clock::now();
            if (now - last_commit > std::chrono::seconds{15}) {
                last_commit = now;
                prebuilt.Commit(false);
                LOG_INFO(Render, "Prebuilding shaders {}/{}: {} variants", finished, jobs.size(),
                         num_variants.load());
            }
        }
    };
    {
        std::vector<std::jthread> threads;
        const u32 num_threads = std::max(1u, std::thread::hardware_concurrency());
        for (u32 i = 0; i < num_threads; ++i) {
            threads.emplace_back(work);
        }
    }
    prebuilt.Commit(finishes);
    size_t num_failed{};
    for (const auto& [error, count] : failures) {
        LOG_WARNING(Render, "Prebuilt shaders: {} programs not prebuilt: {}", count, error);
        num_failed += count;
    }
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    LOG_INFO(Render,
             "Prebuilt shaders: {} programs in {:.1f} s, {} of them not prebuilt; {} variants now "
             "({} fs, {} vs, {} cs, {} es, {} gs; {} stored in all), {:.1f} MiB on disk, peak "
             "memory {:.0f} MiB",
             jobs.size(), seconds, num_failed, num_variants.load(),
             variants_by_stage[static_cast<size_t>(Shader::Stage::Fragment)],
             variants_by_stage[static_cast<size_t>(Shader::Stage::Vertex)],
             variants_by_stage[static_cast<size_t>(Shader::Stage::Compute)],
             variants_by_stage[static_cast<size_t>(Shader::Stage::Export)],
             variants_by_stage[static_cast<size_t>(Shader::Stage::Geometry)], prebuilt.NumEntries(),
             prebuilt.DataBytes() / 1048576.0, PeakMemory() / 1048576.0);
    LOG_INFO(Render, "Prebuilt shaders: {:.1f} s of work, at most {:.2f} s for program {:#x}",
             std::chrono::duration<double>(job_total).count(),
             std::chrono::duration<double>(job_max).count(), job_max_hash);
}

void PipelineCache::OpenPrebuiltStore() {
    const auto& elf = Common::ElfInfo::Instance();
    const auto dir = Common::FS::GetUserPath(Common::FS::PathType::CacheDir) /
                     fmt::format("{}.prebuilt", elf.GameSerial());
    std::error_code ec;
    if (!std::filesystem::exists(dir / "index.bin", ec)) {
        LOG_INFO(Render, "Prebuilt shaders: none");
        return;
    }
    if (!OpenGameShaderIndex([](u64, u64) {})) {
        LOG_WARNING(Render, "Prebuilt shaders: not used, the game's files were not read");
        return;
    }
    game_shaders->ForEachProgram([this](u64, IndexType type) {
        if (type != IndexType::VertexCopy) {
            ++coverage.found[static_cast<size_t>(StageOfIndexType(type))];
        }
    });
    if (!prebuilt.Open(dir, PrebuiltIdentity())) {
        LOG_WARNING(Render, "Prebuilt shaders: not used, made for something else or not whole");
        return;
    }
    for (const auto& program : prebuilt.DoneList()) {
        const auto stage = static_cast<size_t>(StageOfIndexType(static_cast<IndexType>(program.type)));
        const u32 variants = program.variants & 0xFFFFFF;
        if (variants != 0) {
            ++coverage.prebuilt[stage];
            coverage.variants[stage] += variants;
        } else {
            const u32 reason = std::min<u32>(program.variants >> 24, ExclusionNames.size() - 1);
            ++coverage.excluded[std::string{ExclusionNames[reason]}];
        }
    }
    // Programs of stages the store does not hold.
    std::array<u32, 7> done_by_stage{};
    for (const auto& program : prebuilt.DoneList()) {
        ++done_by_stage[static_cast<size_t>(StageOfIndexType(static_cast<IndexType>(program.type)))];
    }
    u32 not_handled{};
    for (size_t i = 0; i < done_by_stage.size(); ++i) {
        not_handled += coverage.found[i] > done_by_stage[i] ? coverage.found[i] - done_by_stage[i] : 0;
    }
    if (not_handled != 0) {
        coverage.excluded["stage_not_handled"] += not_handled;
    }
    LOG_INFO(Render, "Prebuilt shaders: {} variants, {:.1f} MiB", prebuilt.NumEntries(),
             prebuilt.DataBytes() / 1048576.0);
}

bool PipelineCache::LoadStored(u64 pgm_hash, Shader::Stage stage, u64 spec_key,
                               StoredShader& out) const {
    if (const auto* entry = prebuilt.Find(pgm_hash, spec_key);
        entry && entry->stage == static_cast<u8>(stage)) {
        VideoCore::PrebuiltShaderStore::Record record;
        if (prebuilt.Load(*entry, record)) {
            out.meta_blob = std::move(record.meta);
            out.spv = std::move(record.spv);
            out.walker = std::move(record.walker);
            out.from_cache = false;
            return true;
        }
    }
    const auto it = cache_variants.find(pgm_hash);
    if (it == cache_variants.end()) {
        return false;
    }
    for (const auto& cached : it->second) {
        if (cached.spec_key != spec_key) {
            continue;
        }
        auto& db = Storage::DataBase::Instance();
        db.Load(Storage::BlobType::ShaderMeta, fmt::format("{:#018x}", cached.perm_hash),
                out.meta_blob);
        db.Load(Storage::BlobType::ShaderBinary, ShaderBinaryName(pgm_hash, cached.variant),
                out.spv);
        out.walker.clear();
        out.from_cache = true;
        return !out.meta_blob.empty() && !out.spv.empty();
    }
    return false;
}

bool PipelineCache::UseStored(Program& program, const Shader::StageSpecialization& spec,
                              StoredShader& stored, const Shader::ShaderParams& params,
                              const Shader::RuntimeInfo& runtime_info,
                              std::chrono::steady_clock::time_point began) {
    ShaderMeta meta{};
    const auto& info = program.info;
    if (!LoadShaderMeta(stored.meta_blob, meta) || meta.info.stage != info.stage ||
        meta.info.l_stage != info.l_stage || !SameResources(info, meta.info) ||
        meta.info.srt_info.flattened_bufsize_dw != info.srt_info.flattened_bufsize_dw ||
        (meta.info.srt_info.walker_func_size != 0) != (info.srt_info.walker_func_size != 0) ||
        !SameSpecialization(meta.spec, spec)) {
        return false;
    }
    const u64 variant = PermutationVariant(spec, stored.spv);
    if (variant != meta.variant) {
        return false;
    }
    const auto module = CompileSPV(stored.spv, instance.GetDevice());
    if (!module) {
        return false;
    }
    const auto took = std::chrono::steady_clock::now() - began;
    auto& counts = store_counts;
    counts.hit_total += took;
    counts.hit_max = std::max(counts.hit_max, took);
    const auto stage = static_cast<size_t>(info.stage);
    ++(stored.from_cache ? counts.cache_hits : counts.store_hits)[stage];
    Vulkan::SetObjectName(instance.GetDevice(), module,
                          GetShaderName(info.stage, info.pgm_hash, program.modules.size()));

    if (verify_stored) {
        // The same draw translated: the identity misses a field the code depends on when the
        // two differ.
        try {
            const Common::ThrowOnAssert throw_on_assert;
            auto given = runtime_info;
            Shader::Info translated{info.stage, info.l_stage, params};
            const auto ir_program =
                Shader::TranslateProgram(params.code, pools, translated, given, profile);
            auto binding = spec.start;
            translated.StartBindings(binding);
            const auto spv = Shader::Backend::SPIRV::EmitSPIRV(profile, given, ir_program, binding);
            ++counts.verified;
            if (spv != stored.spv || !SameResources(translated, info)) {
                ++counts.verify_mismatches;
                std::string inputs;
                if (spec.fetch_shader_data) {
                    for (const auto& attrib : spec.fetch_shader_data->attributes) {
                        const auto sharp = attrib.GetSharp(info);
                        fmt::format_to(std::back_inserter(inputs), " {}:{}.{}", attrib.semantic,
                                       u32(sharp.data_format), u32(sharp.num_format));
                    }
                }
                LOG_ERROR(Render_Vulkan,
                          "Stored {} shader {:#x} (variant {:016x}, {}) is not what the draw "
                          "translates to (SPIR-V {} words, translated {}; vertex inputs{})",
                          info.stage, info.pgm_hash, variant,
                          stored.from_cache ? "player's cache" : "prebuilt", stored.spv.size(),
                          spv.size(), inputs.empty() ? " -" : inputs);
            }
        } catch (const std::exception& ex) {
            LOG_WARNING(Render_Vulkan, "Stored shader {:#x} not verified: {}", info.pgm_hash,
                        ex.what());
        }
    }

    if (!stored.from_cache) {
        // The .spv first: a meta is never saved without the SPIR-V it names.
        RegisterShaderBinary(std::move(stored.spv), info.pgm_hash, variant);
        RegisterShaderMeta(info, spec.fetch_shader_data, spec, variant, false);
    }
    auto saved_spec = spec;
    saved_spec.info = &program.info;
    program.AddPermut(module, std::move(saved_spec), variant);
    ReportMisses(false);
    return true;
}

bool PipelineCache::TakeStored(Program& program, const Shader::StageSpecialization& spec,
                               const Shader::ShaderParams& params,
                               const Shader::RuntimeInfo& runtime_info) {
    if (!prebuilt.IsOpen() && cache_variants.empty()) {
        CountStoreMiss(program.info.pgm_hash, program.info.stage, nullptr);
        return false;
    }
    const auto began = std::chrono::steady_clock::now();
    StoredShader stored;
    if (!LoadStored(program.info.pgm_hash, program.info.stage, SpecializationKey(spec), stored)) {
        CountStoreMiss(program.info.pgm_hash, program.info.stage, &spec);
        return false;
    }
    if (!UseStored(program, spec, stored, params, runtime_info, began)) {
        CountStoreMiss(program.info.pgm_hash, program.info.stage, &spec);
        return false;
    }
    return true;
}

bool PipelineCache::TakeStoredProgram(std::unique_ptr<Program>& slot, Shader::Stage stage,
                                      Shader::LogicalStage l_stage,
                                      const Shader::ShaderParams& params,
                                      Shader::Backend::Bindings& binding,
                                      const Shader::RuntimeInfo& runtime_info) {
    if (!prebuilt.IsOpen() && cache_variants.empty()) {
        CountStoreMiss(params.hash, stage, nullptr);
        return false;
    }
    const auto began = std::chrono::steady_clock::now();
    // The program's info, from any of its stored permutations.
    StoredShader first;
    bool found = false;
    for (const auto& entry : prebuilt.Find(params.hash)) {
        if (entry.stage == static_cast<u8>(stage) &&
            LoadStored(params.hash, stage, entry.spec_key, first)) {
            found = true;
            break;
        }
    }
    if (!found) {
        if (const auto it = cache_variants.find(params.hash); it != cache_variants.end()) {
            for (const auto& cached : it->second) {
                if (LoadStored(params.hash, stage, cached.spec_key, first)) {
                    found = true;
                    break;
                }
            }
        }
    }
    ShaderMeta meta{};
    if (!found || !LoadShaderMeta(first.meta_blob, meta) || meta.info.stage != stage ||
        meta.info.l_stage != l_stage) {
        CountStoreMiss(params.hash, stage, nullptr);
        return false;
    }
    auto program = std::make_unique<Program>();
    program->info = std::move(meta.info);
    auto& info = program->info;
    auto& srt = info.srt_info;
    if (srt.walker_func_size != 0) {
        // The SRT walker is native code: the store's own, or one made from the player's cache.
        if (!first.walker.empty()) {
            srt.walker_func = Shader::RegisterWalkerCode(first.walker.data(), first.walker.size());
            srt.walker_func_size = first.walker.size();
        } else if (const auto it = cache_walkers.find(params.hash);
                   it != cache_walkers.end() &&
                   it->second.flattened_bufsize_dw == srt.flattened_bufsize_dw) {
            srt = it->second;
        } else {
            srt.walker_func = nullptr;
        }
        if (!srt.walker_func) {
            CountStoreMiss(params.hash, stage, nullptr);
            return false;
        }
    }
    info.pgm_base = params.Base();
    info.user_data = params.user_data;
    info.RefreshFlatBuf();
    auto start = binding;
    info.StartBindings(start);
    const Shader::StageSpecialization spec(info, runtime_info, profile, start);
    StoredShader stored;
    StoredShader* use = &first;
    if (SpecializationKey(meta.spec) != SpecializationKey(spec)) {
        if (!LoadStored(params.hash, stage, SpecializationKey(spec), stored)) {
            CountStoreMiss(params.hash, stage, &spec);
            return false;
        }
        use = &stored;
    }
    if (!UseStored(*program, spec, *use, params, runtime_info, began)) {
        CountStoreMiss(params.hash, stage, &spec);
        return false;
    }
    binding = start;
    info.AddBindings(binding);
    slot = std::move(program);
    return true;
}

void PipelineCache::CountStoreMiss(u64 pgm_hash, Shader::Stage stage,
                                   const Shader::StageSpecialization* spec) {
    auto& counts = store_counts;
    ++counts.translated[static_cast<size_t>(stage)];
    std::vector<std::vector<u8>> metas;
    for (const auto& entry : prebuilt.Find(pgm_hash)) {
        VideoCore::PrebuiltShaderStore::Record record;
        if (entry.stage == static_cast<u8>(stage) && prebuilt.Load(entry, record)) {
            metas.push_back(std::move(record.meta));
        }
    }
    if (const auto it = cache_variants.find(pgm_hash); it != cache_variants.end()) {
        for (const auto& cached : it->second) {
            std::vector<u8> blob;
            Storage::DataBase::Instance().Load(Storage::BlobType::ShaderMeta,
                                               fmt::format("{:#018x}", cached.perm_hash), blob);
            metas.push_back(std::move(blob));
        }
    }
    if (metas.empty() || !spec) {
        ++counts.not_stored;
        const auto pass = PassOf(pgm_hash);
        LOG_INFO(Render_Vulkan, "Shader not stored: {} shader {:#x} [{}]{}", stage, pgm_hash,
                 pass.empty() ? "?" : pass, metas.empty() ? "" : " (stored with another info)");
        return;
    }
    ++counts.other_specialization;
    boost::container::small_vector<std::string_view, 8> nearest;
    Shader::StageSpecialization nearest_spec;
    bool first = true;
    for (const auto& blob : metas) {
        ShaderMeta meta{};
        if (!LoadShaderMeta(blob, meta)) {
            continue;
        }
        boost::container::small_vector<std::string_view, 8> fields;
        SpecializationDifferences(meta.spec, *spec, fields);
        if (first || fields.size() < nearest.size()) {
            nearest = std::move(fields);
            nearest_spec = std::move(meta.spec);
            first = false;
        }
    }
    std::string text;
    bool runtime{};
    for (const auto field : nearest) {
        ++counts.fields[field];
        runtime |= field.starts_with("runtime_info");
        fmt::format_to(std::back_inserter(text), "{}{}", text.empty() ? "" : ", ", field);
    }
    const auto pass = PassOf(pgm_hash);
    LOG_INFO(Render_Vulkan,
             "Shader stored for other draws: {} shader {:#x} [{}], differing in: {} | drawn {} | "
             "nearest stored {}{}",
             stage, pgm_hash, pass.empty() ? "?" : pass, text.empty() ? "-" : text,
             DescribeDrawState(*spec, nullptr), DescribeDrawState(nearest_spec, nullptr),
             runtime ? fmt::format(" | runtime drawn {} | nearest {}",
                                   DescribeRuntime(spec->runtime_info),
                                   DescribeRuntime(nearest_spec.runtime_info))
                     : "");
}

} // namespace Vulkan
