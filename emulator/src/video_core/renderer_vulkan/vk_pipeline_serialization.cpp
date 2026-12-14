// SPDX-FileCopyrightText: Copyright 2025-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <bit>
#include <bitset>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <thread>
#include <magic_enum/magic_enum.hpp>

#include "common/assert_scope.h"
#include "common/elf_info.h"
#include "common/hash.h"
#include "common/io_file.h"
#include "common/path_util.h"
#include "common/serdes.h"
#include "core/emulator_settings.h"
#include "shader_recompiler/backend/spirv/emit_spirv_quad_rect.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "shader_recompiler/info.h"
#include "video_core/cache_storage.h"
#include "video_core/renderer_vulkan/liverpool_to_vk.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"

namespace Serialization {
/* You should increment versions below once corresponding serialization scheme is changed. */
// Invalidate intermediate Farpoint shader experiments; retain upstream 0.20 ABI fixes.
// 7: thread masks follow a scalar register through the lanes of a vector register.
static constexpr u32 ShaderBinaryVersion = 7u;
// 7: written field by field (the same content gives the same bytes), without the SRT walker.
static constexpr u32 ShaderMetaVersion = 7u;
// 4: written field by field.
static constexpr u32 PipelineKeyVersion = 4u;
// The format before, which MigrateCache converts.
static constexpr u32 LegacyShaderMetaVersion = 6u;
static constexpr u32 LegacyPipelineKeyVersion = 3u;
// After the Info of a meta: what rebuilding the shader from the title's files needs besides
// (PipelineCache::RebuildShaders). The tag, flags, then the V#s of StoredSources. Only a meta
// converted from one saved before they were kept has none (LacksRebuildData).
static constexpr u32 MetaRebuildTag = 0x31444C42; // BLD1
static constexpr u32 MetaRuntimeInfoTranslated = 1u << 0;
static constexpr u32 MetaImported = 1u << 1;
static constexpr u32 MetaFlags = MetaRuntimeInfoTranslated | MetaImported;

namespace {

/// Writes a field at a time at the width given: the bytes are those of the content only, never
/// padding, unused capacity or a pointer.
class Out {
public:
    explicit Out(Archive& ar) : writer{ar} {}

    template <typename T>
        requires std::is_integral_v<T>
    void Int(T value) {
        writer.Write(value);
    }
    void Bool(bool value) {
        writer.Write(static_cast<u8>(value ? 1 : 0));
    }
    template <typename T>
    void U8(T value) {
        writer.Write(static_cast<u8>(value));
    }
    template <typename T>
    void U32(T value) {
        writer.Write(static_cast<u32>(value));
    }
    void Count(size_t count) {
        writer.Write(static_cast<u32>(count));
    }

private:
    Writer writer;
};

/// Reads what Out wrote and refuses what it does not write: a bool other than 0 or 1, a value
/// wider than its field, a count past its bound.
class In {
public:
    explicit In(Archive& ar_) : ar{ar_}, reader{ar_} {}

    template <typename T>
        requires std::is_integral_v<T>
    T Int() {
        T value{};
        reader.Read(value);
        return value;
    }
    bool Bool() {
        const u8 value = Int<u8>();
        bad |= value > 1;
        return value != 0;
    }
    u8 U8(u32 max) {
        const u8 value = Int<u8>();
        bad |= value > max;
        return value;
    }
    u32 U32(u32 max) {
        const u32 value = Int<u32>();
        bad |= value > max;
        return value;
    }
    u32 Count(u32 max) {
        const u32 count = U32(max);
        return bad ? 0 : count;
    }
    template <typename E>
    E Named() {
        const auto value = static_cast<E>(Int<u32>());
        bad |= !magic_enum::enum_contains(value);
        return value;
    }
    void Refuse() {
        bad = true;
    }
    bool Ok() const {
        return !bad && !ar.Failed();
    }

private:
    Archive& ar;
    Reader reader;
    bool bad{};
};

static_assert(sizeof(AmdGpu::Buffer) == 16 && sizeof(AmdGpu::Sampler) == 16);
static_assert(sizeof(AmdGpu::BlendControl) == sizeof(u32));
static_assert(sizeof(AmdGpu::PsInput) == sizeof(u32));
// The fields of PsInput, the bits below these.
constexpr u32 PsInputBits = 0xFFFF;

template <typename T>
void WriteWords(Out& out, const T& value) {
    std::array<u64, sizeof(T) / sizeof(u64)> words;
    std::memcpy(words.data(), &value, sizeof(value));
    for (const u64 word : words) {
        out.Int(word);
    }
}

template <typename T>
T ReadWords(In& in) {
    std::array<u64, sizeof(T) / sizeof(u64)> words;
    for (u64& word : words) {
        word = in.Int<u64>();
    }
    T value;
    std::memcpy(&value, words.data(), sizeof(value));
    return value;
}

void WriteMapping(Out& out, const AmdGpu::CompMapping& mapping) {
    for (const auto swizzle : mapping.array) {
        out.U8(swizzle);
    }
}

AmdGpu::CompMapping ReadMapping(In& in) {
    AmdGpu::CompMapping mapping{};
    for (auto& swizzle : mapping.array) {
        swizzle = static_cast<AmdGpu::CompSwizzle>(in.Int<u8>());
        if (!magic_enum::enum_contains(swizzle)) {
            in.Refuse();
        }
    }
    return mapping;
}

void WriteColorBuffer(Out& out, const Shader::PsColorBuffer& buffer) {
    out.U8(buffer.data_format);
    out.U8(buffer.num_format);
    out.U8(buffer.num_conversion);
    out.U8(buffer.export_format);
    WriteMapping(out, buffer.swizzle);
}

void ReadColorBuffer(In& in, Shader::PsColorBuffer& buffer) {
    buffer.data_format = static_cast<AmdGpu::DataFormat>(in.U8(63));
    buffer.num_format = static_cast<AmdGpu::NumberFormat>(in.U8(15));
    buffer.num_conversion = static_cast<AmdGpu::NumberConversion>(in.U8(7));
    buffer.export_format = static_cast<AmdGpu::ShaderExportFormat>(in.U8(15));
    buffer.swizzle = ReadMapping(in);
}

void WriteOutputs(Out& out, u32 num_outputs, const std::array<Shader::OutputMap, 3>& outputs) {
    out.Int(num_outputs);
    for (const auto& map : outputs) {
        for (const auto output : map) {
            out.U8(output);
        }
    }
}

void ReadOutputs(In& in, u32& num_outputs, std::array<Shader::OutputMap, 3>& outputs) {
    num_outputs = in.Int<u32>();
    for (auto& map : outputs) {
        for (auto& output : map) {
            output = static_cast<Shader::Output>(in.Int<u8>());
        }
    }
}

void WriteRuntimeInfo(Out& out, const Shader::RuntimeInfo& info) {
    using Shader::Stage;
    out.U32(info.stage);
    out.Int(info.num_user_data);
    out.Int(info.num_input_vgprs);
    out.Int(info.num_allocated_vgprs);
    out.U32(info.fp_denorm_mode32);
    out.U32(info.fp_denorm_mode16_64);
    out.U32(info.fp_round_mode32);
    out.U32(info.fp_round_mode16_64);
    const auto common_es_vs = [&] {
        out.Int(info.hs_es_vs_info.hs_output_cp_stride);
        out.U32(info.es_vs_info.tess_type);
        out.U32(info.es_vs_info.tess_topology);
        out.U32(info.es_vs_info.tess_partitioning);
    };
    switch (info.stage) {
    case Stage::Local:
        out.Int(info.ls_info.ls_stride);
        break;
    case Stage::Export:
        common_es_vs();
        out.Int(info.es_info.vertex_data_size);
        break;
    case Stage::Vertex: {
        const auto& vs = info.vs_info;
        common_es_vs();
        WriteOutputs(out, vs.num_outputs, vs.outputs);
        out.Bool(vs.tess_emulated_primitive);
        out.Bool(vs.emulate_depth_negative_one_to_one);
        out.Bool(vs.clip_disable);
        out.Int(vs.step_rate_0);
        out.Int(vs.step_rate_1);
        break;
    }
    case Stage::Hull: {
        const auto& hs = info.hs_info;
        out.Int(info.hs_es_vs_info.hs_output_cp_stride);
        out.Int(hs.num_input_control_points);
        out.Int(hs.num_threads);
        out.U32(hs.tess_type);
        out.Bool(hs.offchip_lds_enable);
        out.Int(hs.ls_stride);
        out.Int(hs.hs_output_base);
        break;
    }
    case Stage::Geometry: {
        const auto& gs = info.gs_info;
        WriteOutputs(out, gs.num_outputs, gs.outputs);
        out.Int(gs.num_invocations);
        out.Int(gs.output_vertices);
        out.Int(gs.in_vertex_data_size);
        out.Int(gs.out_vertex_data_size);
        out.U32(gs.in_primitive);
        for (const auto primitive : gs.out_primitive) {
            out.U32(primitive);
        }
        out.U32(gs.mode);
        out.Int(gs.vs_copy_hash);
        break;
    }
    case Stage::Fragment: {
        const auto& fs = info.fs_info;
        out.Int(std::bit_cast<u32>(fs.en_flags) & PsInputBits);
        out.Int(std::bit_cast<u32>(fs.addr_flags) & PsInputBits);
        out.Int(fs.num_inputs);
        for (const auto& input : fs.inputs) {
            out.Int(input.param_index);
            out.Bool(input.is_default);
            out.Bool(input.is_flat);
            out.Int(input.default_value);
        }
        for (const auto& buffer : fs.color_buffers) {
            WriteColorBuffer(out, buffer);
        }
        out.Int(fs.cb_shader_mask);
        out.U32(fs.z_export_format);
        out.Int(fs.mrtz_mask);
        out.Bool(fs.dual_source_blending);
        out.Bool(fs.clip_distance_emulation);
        break;
    }
    case Stage::Compute: {
        const auto& cs = info.cs_info;
        out.Int(cs.shared_memory_size);
        for (const u32 size : cs.workgroup_size) {
            out.Int(size);
        }
        for (const bool enable : cs.tgid_enable) {
            out.Bool(enable);
        }
        break;
    }
    }
}

void ReadRuntimeInfo(In& in, Shader::RuntimeInfo& info) {
    using Shader::Stage;
    info.Initialize(static_cast<Stage>(in.U32(static_cast<u32>(Stage::Compute))));
    if (!in.Ok()) {
        return;
    }
    info.num_user_data = in.Int<u32>();
    info.num_input_vgprs = in.Int<u32>();
    info.num_allocated_vgprs = in.Int<u32>();
    info.fp_denorm_mode32 = static_cast<AmdGpu::FpDenormMode>(in.Int<u32>());
    info.fp_denorm_mode16_64 = static_cast<AmdGpu::FpDenormMode>(in.Int<u32>());
    info.fp_round_mode32 = static_cast<AmdGpu::FpRoundMode>(in.Int<u32>());
    info.fp_round_mode16_64 = static_cast<AmdGpu::FpRoundMode>(in.Int<u32>());
    const auto common_es_vs = [&] {
        info.hs_es_vs_info.hs_output_cp_stride = in.Int<u32>();
        info.es_vs_info.tess_type = static_cast<AmdGpu::TessellationType>(in.Int<u32>());
        info.es_vs_info.tess_topology = static_cast<AmdGpu::TessellationTopology>(in.Int<u32>());
        info.es_vs_info.tess_partitioning =
            static_cast<AmdGpu::TessellationPartitioning>(in.Int<u32>());
    };
    switch (info.stage) {
    case Stage::Local:
        info.ls_info.ls_stride = in.Int<u32>();
        break;
    case Stage::Export:
        common_es_vs();
        info.es_info.vertex_data_size = in.Int<u32>();
        break;
    case Stage::Vertex: {
        auto& vs = info.vs_info;
        common_es_vs();
        ReadOutputs(in, vs.num_outputs, vs.outputs);
        vs.tess_emulated_primitive = in.Bool();
        vs.emulate_depth_negative_one_to_one = in.Bool();
        vs.clip_disable = in.Bool();
        vs.step_rate_0 = in.Int<u32>();
        vs.step_rate_1 = in.Int<u32>();
        break;
    }
    case Stage::Hull: {
        auto& hs = info.hs_info;
        info.hs_es_vs_info.hs_output_cp_stride = in.Int<u32>();
        hs.num_input_control_points = in.Int<u32>();
        hs.num_threads = in.Int<u32>();
        hs.tess_type = static_cast<AmdGpu::TessellationType>(in.Int<u32>());
        hs.offchip_lds_enable = in.Bool();
        hs.ls_stride = in.Int<u32>();
        hs.hs_output_base = in.Int<u32>();
        break;
    }
    case Stage::Geometry: {
        auto& gs = info.gs_info;
        ReadOutputs(in, gs.num_outputs, gs.outputs);
        gs.num_invocations = in.Int<u32>();
        gs.output_vertices = in.Int<u32>();
        gs.in_vertex_data_size = in.Int<u32>();
        gs.out_vertex_data_size = in.Int<u32>();
        gs.in_primitive = static_cast<AmdGpu::PrimitiveType>(in.Int<u32>());
        for (auto& primitive : gs.out_primitive) {
            primitive = static_cast<AmdGpu::GsOutputPrimitiveType>(in.Int<u32>());
        }
        gs.mode = static_cast<AmdGpu::GsScenario>(in.Int<u32>());
        gs.vs_copy_hash = in.Int<u64>();
        break;
    }
    case Stage::Fragment: {
        auto& fs = info.fs_info;
        fs.en_flags = std::bit_cast<AmdGpu::PsInput>(in.U32(PsInputBits));
        fs.addr_flags = std::bit_cast<AmdGpu::PsInput>(in.U32(PsInputBits));
        fs.num_inputs = in.Int<u32>();
        for (auto& input : fs.inputs) {
            input.param_index = in.Int<u8>();
            input.is_default = in.Bool();
            input.is_flat = in.Bool();
            input.default_value = in.Int<u8>();
        }
        for (auto& buffer : fs.color_buffers) {
            ReadColorBuffer(in, buffer);
        }
        fs.cb_shader_mask = in.Int<u32>();
        fs.z_export_format = static_cast<AmdGpu::ShaderExportFormat>(in.Int<u32>());
        fs.mrtz_mask = in.Int<u8>();
        fs.dual_source_blending = in.Bool();
        fs.clip_distance_emulation = in.Bool();
        break;
    }
    case Stage::Compute: {
        auto& cs = info.cs_info;
        cs.shared_memory_size = in.Int<u32>();
        for (u32& size : cs.workgroup_size) {
            size = in.Int<u32>();
        }
        for (bool& enable : cs.tgid_enable) {
            enable = in.Bool();
        }
        break;
    }
    }
}

void WriteBindings(Out& out, const Shader::Backend::Bindings& bindings) {
    out.Int(bindings.unified);
    out.Int(bindings.buffer);
    out.Int(bindings.user_data);
}

Shader::Backend::Bindings ReadBindings(In& in) {
    Shader::Backend::Bindings bindings{};
    bindings.unified = in.Int<u32>();
    bindings.buffer = in.Int<u32>();
    bindings.user_data = in.Int<u32>();
    return bindings;
}

void WriteFetchShader(Out& out, const Shader::Gcn::FetchShaderData& fetch) {
    out.Int(fetch.size);
    out.Int(fetch.vertex_offset_sgpr);
    out.Int(fetch.instance_offset_sgpr);
    out.Count(fetch.attributes.size());
    for (const auto& attrib : fetch.attributes) {
        out.Int(attrib.semantic);
        out.Int(attrib.dest_vgpr);
        out.Int(attrib.num_elements);
        out.Int(attrib.sgpr_base);
        out.Int(attrib.dword_offset);
        out.Int(attrib.instance_data);
        out.Int(attrib.inst_offset);
        out.Int(attrib.data_format);
        out.Int(attrib.num_format);
    }
}

void ReadFetchShader(In& in, Shader::Gcn::FetchShaderData& fetch) {
    fetch.size = in.Int<u32>();
    fetch.vertex_offset_sgpr = in.Int<s8>();
    fetch.instance_offset_sgpr = in.Int<s8>();
    const u32 count = in.Count(Shader::IR::NumParams);
    fetch.attributes.clear();
    for (u32 i = 0; i < count; ++i) {
        auto& attrib = fetch.attributes.emplace_back();
        attrib.semantic = in.Int<u8>();
        attrib.dest_vgpr = in.Int<u8>();
        attrib.num_elements = in.Int<u8>();
        attrib.sgpr_base = in.Int<u8>();
        attrib.dword_offset = in.Int<u8>();
        attrib.instance_data = in.Int<u8>();
        attrib.inst_offset = in.Int<u8>();
        attrib.data_format = in.Int<u8>();
        attrib.num_format = in.Int<u8>();
    }
}

// The V#s are saved as far as the translation and a specialization read them
// (SpecializedBuffer): what differs from one draw of the permutation to the next is not.
void WriteSharps(Out& out, const std::vector<Shader::StoredSources::Sharp>& sharps) {
    out.Count(sharps.size());
    for (const auto& sharp : sharps) {
        out.Int(sharp.sgpr_base);
        out.Int(sharp.dword_offset);
        WriteWords(out, Shader::SpecializedBuffer(sharp.sharp));
    }
}

// The flattened user data likewise: the V#s, T#s and S#s of the program's resources, which are
// what the translation and a specialization read of it, as far as they read them; every other
// word zero (pointers, constants the shader loads as it runs), but for the user data registers
// of a program that takes a GDS address from one.
std::vector<u32> CanonicalUserData(const Shader::Info& info) {
    const auto& in = info.flattened_ud_buf;
    std::vector<u32> out(in.size());
    const auto fits = [&in](u32 index, size_t words) {
        return index <= in.size() && words <= in.size() - index;
    };
    const auto read = [&in]<typename T>(u32 index, size_t words) {
        T value{};
        std::memcpy(&value, in.data() + index, words * sizeof(u32));
        return value;
    };
    const auto write = [&out](u32 index, const auto& value, size_t words) {
        std::memcpy(out.data() + index, &value, words * sizeof(u32));
    };
    if (std::ranges::any_of(info.buffers, [](const auto& buffer) {
            return buffer.buffer_type == Shader::BufferType::GdsBuffer;
        })) {
        std::copy_n(in.begin(), std::min<size_t>(in.size(), Shader::NUM_USER_DATA_REGS),
                    out.begin());
    }
    for (const auto& buffer : info.buffers) {
        if (!buffer.inline_cbuf && fits(buffer.sharp_idx, 4)) {
            write(buffer.sharp_idx,
                  Shader::SpecializedBuffer(read.template operator()<AmdGpu::Buffer>(
                      buffer.sharp_idx, 4)),
                  4);
        }
    }
    for (const auto& image : info.images) {
        const size_t words = image.is_r128 ? 4 : 8;
        if (fits(image.sharp_idx, words)) {
            const bool sized = image.mip_fallback_mode == Shader::MipStorageFallbackMode::DynamicIndex;
            write(image.sharp_idx,
                  Shader::SpecializedImage(
                      read.template operator()<AmdGpu::Image>(image.sharp_idx, words), sized),
                  words);
        }
    }
    for (const auto& sampler : info.samplers) {
        if (!sampler.is_inline_sampler && fits(sampler.sharp_idx, 4)) {
            write(sampler.sharp_idx,
                  read.template operator()<AmdGpu::Sampler>(sampler.sharp_idx, 4), 4);
        }
    }
    // Of an FMask the translation reads the size too.
    for (const auto& fmask : info.fmasks) {
        if (fits(fmask.sharp_idx, 8)) {
            auto sharp = read.template operator()<AmdGpu::Image>(fmask.sharp_idx, 8);
            sharp.base_address = sharp.base_address != 0 ? 1 : 0;
            write(fmask.sharp_idx, sharp, 8);
        }
    }
    return out;
}

void ReadSharps(In& in, std::vector<Shader::StoredSources::Sharp>& sharps) {
    const u32 count = in.Count(Shader::IR::NumParams);
    sharps.clear();
    for (u32 i = 0; i < count; ++i) {
        auto& sharp = sharps.emplace_back();
        sharp.sgpr_base = in.Int<u32>();
        sharp.dword_offset = in.Int<u32>();
        sharp.sharp = ReadWords<AmdGpu::Buffer>(in);
    }
}

} // Anonymous namespace

/// The meta of a permutation: its header, specialization and info, then the rebuild data when
/// sharps is not null.
void WriteShaderMeta(Archive& ar, const Shader::Info& info, const Shader::StageSpecialization& spec,
                     u64 perm_hash, u64 perm_idx, bool runtime_info_translated, bool imported,
                     const std::vector<Shader::StoredSources::Sharp>* sharps) {
    Out out{ar};
    out.Int(ShaderMetaVersion);
    out.Int(ShaderBinaryVersion);
    out.Int(perm_hash);
    out.Int(perm_idx);
    spec.Serialize(ar);
    info.Serialize(ar);
    if (sharps) {
        out.Int(MetaRebuildTag);
        out.Int((runtime_info_translated ? MetaRuntimeInfoTranslated : 0u) |
                (imported ? MetaImported : 0u));
        WriteSharps(out, *sharps);
    }
}

} // namespace Serialization

namespace Vulkan {

void RegisterPipelineData(const ComputePipelineKey& key,
                          ComputePipeline::SerializationSupport& sdata) {
    if (!Storage::DataBase::Instance().IsOpened()) {
        return;
    }

    Serialization::Archive ar{};
    Serialization::Writer pldata{ar};

    pldata.Write(Serialization::PipelineKeyVersion);
    pldata.Write(u32{1}); // compute

    key.Serialize(ar);
    sdata.Serialize(ar);

    Storage::DataBase::Instance().Save(Storage::BlobType::PipelineKey,
                                       fmt::format("c_{:#018x}", key.value), ar.TakeOff());
}

void RegisterPipelineData(const GraphicsPipelineKey& key, u64 hash,
                          GraphicsPipeline::SerializationSupport& sdata) {
    if (!Storage::DataBase::Instance().IsOpened()) {
        return;
    }

    Serialization::Archive ar{};
    Serialization::Writer pldata{ar};

    pldata.Write(Serialization::PipelineKeyVersion);
    pldata.Write(u32{0}); // graphics

    key.Serialize(ar);
    sdata.Serialize(ar);

    Storage::DataBase::Instance().Save(Storage::BlobType::PipelineKey,
                                       fmt::format("g_{:#018x}", hash), ar.TakeOff());
}

void RegisterShaderMeta(const Shader::Info& info,
                        const std::optional<Shader::Gcn::FetchShaderData>& fetch_shader_data,
                        const Shader::StageSpecialization& spec, size_t perm_hash, size_t perm_idx,
                        bool runtime_info_translated) {
    if (!Storage::DataBase::Instance().IsOpened()) {
        return;
    }
    Storage::DataBase::Instance().Save(
        Storage::BlobType::ShaderMeta, fmt::format("{:#018x}", perm_hash),
        MakeShaderMeta(info, fetch_shader_data, spec, perm_hash, perm_idx,
                       runtime_info_translated));
}

std::vector<u8> MakeShaderMeta(const Shader::Info& info,
                               const std::optional<Shader::Gcn::FetchShaderData>& fetch_shader_data,
                               const Shader::StageSpecialization& spec, size_t perm_hash,
                               size_t perm_idx, bool runtime_info_translated) {
    // The vertex inputs' V#s, of which the translation reads more than the specialization keeps.
    std::vector<Shader::StoredSources::Sharp> sharps;
    if (fetch_shader_data) {
        for (const auto& attrib : fetch_shader_data->attributes) {
            sharps.push_back({attrib.sgpr_base, attrib.dword_offset,
                              info.ReadUdReg<AmdGpu::Buffer>(attrib.sgpr_base,
                                                             attrib.dword_offset)});
        }
    }
    Serialization::Archive ar;
    Serialization::WriteShaderMeta(ar, info, spec, perm_hash, perm_idx, runtime_info_translated,
                                   false, &sharps);
    return ar.TakeOff();
}

std::vector<u8> SerializeShaderMeta(const ShaderMeta& meta) {
    Serialization::Archive ar;
    Serialization::WriteShaderMeta(ar, meta.info, meta.spec, meta.perm_hash, meta.perm_idx,
                                   meta.runtime_info_translated, meta.imported,
                                   meta.has_sharps ? &meta.sharps : nullptr);
    return ar.TakeOff();
}

std::vector<u64> PipelineKeyStageHashes(const std::vector<u8>& key) {
    std::vector<u64> hashes;
    const auto word = [&key](size_t offset) {
        u64 value{};
        std::memcpy(&value, key.data() + offset, sizeof(value));
        return value;
    };
    if (key.size() < 2 * sizeof(u32)) {
        return hashes;
    }
    u32 version{};
    u32 kind{};
    std::memcpy(&version, key.data(), sizeof(version));
    std::memcpy(&kind, key.data() + sizeof(u32), sizeof(kind));
    if (version != Serialization::PipelineKeyVersion) {
        return hashes;
    }
    if (kind == 1 && key.size() >= 16) {
        hashes.push_back(word(8));
    } else if (kind == 0 && key.size() >= 8 + 8 * MaxShaderStages) {
        for (u32 i = 0; i < MaxShaderStages; ++i) {
            if (const u64 hash = word(8 + 8 * i)) {
                hashes.push_back(hash);
            }
        }
    }
    return hashes;
}

void RegisterShaderBinary(std::vector<u32>&& spv, u64 pgm_hash, size_t perm_idx) {
    if (!Storage::DataBase::Instance().IsOpened()) {
        return;
    }

    Storage::DataBase::Instance().Save(Storage::BlobType::ShaderBinary,
                                       fmt::format("{:#018x}_{}", pgm_hash, perm_idx),
                                       std::move(spv));
}

// A meta or a pipeline key of the cache is the emulator's own, but one of a shader pack comes
// from another player: everything in it that is used as a count, an index, a size or an enum
// (in the translation, in the pipeline made from it, or in Vulkan's create infos) is checked
// against the bounds of the registers and lists it was taken from, and of what any Vulkan
// device must take. Each check gives what is wrong, or null.
namespace {

constexpr size_t MaxPermutationIndex = 1024;
constexpr size_t MaxFlattenedUserData = 16_KB;
constexpr u32 MaxVgprs = 256;
constexpr u32 MaxInputVgprs = 3;
constexpr u32 MaxPatchControlPoints = 32;
constexpr u32 MaxTessStride = 16 * Shader::IR::NumParams;
constexpr u32 MaxRingItemSize = 1u << 15;
constexpr u32 MaxGsOutputVertices = 256;
constexpr u32 MaxGsInvocations = 32;
constexpr u32 MaxWorkgroupInvocations = 1024;
constexpr u32 MaxSharedMemory = 64_KB;
constexpr u32 MaxUserDataPointer = Shader::NUM_USER_DATA_REGS - 2;
constexpr u32 MaxStartBinding = 1024;
constexpr u32 MaxAuxShaderWords = 16_KB;
// The IR types a resource can be used as (Shader::IR::Type).
constexpr u32 IrTypeBits = (1u << 26) - 1;

template <typename E>
bool IsEnum(E value) {
    return magic_enum::enum_contains(value);
}

// A bool read as its byte.
bool IsBool(const bool& value) {
    return std::bit_cast<u8>(value) <= 1;
}

bool IsMapping(const AmdGpu::CompMapping& mapping) {
    return IsEnum(mapping.r) && IsEnum(mapping.g) && IsEnum(mapping.b) && IsEnum(mapping.a);
}

bool IsSampleCount(u32 num_samples) {
    return num_samples != 0 && num_samples <= 16 && std::has_single_bit(num_samples);
}

bool IsStagePair(Shader::Stage stage, Shader::LogicalStage l_stage) {
    using Shader::LogicalStage;
    switch (stage) {
    case Shader::Stage::Fragment:
        return l_stage == LogicalStage::Fragment;
    case Shader::Stage::Vertex:
    case Shader::Stage::Export:
        return l_stage == LogicalStage::Vertex || l_stage == LogicalStage::TessellationEval;
    case Shader::Stage::Geometry:
        return l_stage == LogicalStage::Geometry;
    case Shader::Stage::Hull:
        return l_stage == LogicalStage::TessellationControl;
    case Shader::Stage::Local:
        return l_stage == LogicalStage::Vertex;
    case Shader::Stage::Compute:
        return l_stage == LogicalStage::Compute;
    }
    return false;
}

// The primitives a geometry shader can be fed with (see NumVertices of the SPIR-V backend), and
// those LiverpoolToVK::PrimitiveType draws.
bool IsGsInputPrimitive(AmdGpu::PrimitiveType type) {
    using AmdGpu::PrimitiveType;
    switch (type) {
    case PrimitiveType::PointList:
    case PrimitiveType::LineList:
    case PrimitiveType::LineStrip:
    case PrimitiveType::LineLoop:
    case PrimitiveType::TriangleList:
    case PrimitiveType::TriangleStrip:
    case PrimitiveType::TriangleFan:
    case PrimitiveType::Polygon:
    case PrimitiveType::RectList:
    case PrimitiveType::AdjTriangleList:
    case PrimitiveType::AdjTriangleStrip:
    case PrimitiveType::AdjLineList:
    case PrimitiveType::AdjLineStrip:
        return true;
    default:
        return false;
    }
}

bool IsDrawnPrimitive(AmdGpu::PrimitiveType type) {
    using AmdGpu::PrimitiveType;
    switch (type) {
    case PrimitiveType::PointList:
    case PrimitiveType::LineList:
    case PrimitiveType::LineStrip:
    case PrimitiveType::TriangleList:
    case PrimitiveType::TriangleFan:
    case PrimitiveType::Polygon:
    case PrimitiveType::TriangleStrip:
    case PrimitiveType::AdjLineList:
    case PrimitiveType::AdjLineStrip:
    case PrimitiveType::AdjTriangleList:
    case PrimitiveType::AdjTriangleStrip:
    case PrimitiveType::PatchPrimitive:
    case PrimitiveType::QuadList:
    case PrimitiveType::RectList:
        return true;
    default:
        return false;
    }
}

bool IsColorBuffer(const Shader::PsColorBuffer& buffer) {
    return LiverpoolToVK::IsSurfaceFormatKnown(buffer.data_format, buffer.num_format) &&
           IsEnum(buffer.num_conversion) && IsEnum(buffer.export_format) &&
           IsMapping(buffer.swizzle);
}

bool IsBlendControl(const AmdGpu::BlendControl& control) {
    return IsEnum(control.color_src_factor) && IsEnum(control.color_dst_factor) &&
           IsEnum(control.color_func) && IsEnum(control.alpha_src_factor) &&
           IsEnum(control.alpha_dst_factor) && IsEnum(control.alpha_func);
}

bool IsLogicOp(AmdGpu::ColorControl::LogicOp logic_op) {
    const u32 value = static_cast<u32>(logic_op);
    return value <= 0xFF && (value & 0xF) * 0x11 == value;
}

bool IsOutputMaps(u32 num_outputs, const std::array<Shader::OutputMap, 3>& outputs) {
    return num_outputs <= outputs.size() && std::ranges::all_of(outputs, [](const auto& map) {
               return std::ranges::all_of(map,
                                          [](Shader::Output output) { return IsEnum(output); });
           });
}

// Of the user data registers or of the buffers: count of them past start, all within max.
bool FitsPast(u32 start, size_t count, u32 max) {
    return start <= max && count <= max - start;
}

const char* CheckRuntimeInfo(const Shader::RuntimeInfo& runtime_info, Shader::LogicalStage l_stage,
                             bool translated) {
    using Shader::Stage;
    if (runtime_info.num_user_data > Shader::NUM_USER_DATA_REGS ||
        runtime_info.num_input_vgprs > MaxInputVgprs ||
        runtime_info.num_allocated_vgprs > MaxVgprs || !IsEnum(runtime_info.fp_denorm_mode32) ||
        !IsEnum(runtime_info.fp_denorm_mode16_64) || !IsEnum(runtime_info.fp_round_mode32) ||
        !IsEnum(runtime_info.fp_round_mode16_64)) {
        return "its runtime information has registers out of range";
    }
    const auto& es_vs = runtime_info.es_vs_info;
    const bool tess_eval_valid = l_stage != Shader::LogicalStage::TessellationEval ||
                                 (IsEnum(es_vs.tess_type) && IsEnum(es_vs.tess_partitioning) &&
                                  IsEnum(es_vs.tess_topology) &&
                                  runtime_info.hs_es_vs_info.hs_output_cp_stride <= MaxTessStride);
    bool valid = true;
    switch (runtime_info.stage) {
    case Stage::Local:
        valid = runtime_info.ls_info.ls_stride <= MaxTessStride;
        break;
    case Stage::Hull: {
        const auto& hs = runtime_info.hs_info;
        const u32 output_points = hs.NumOutputControlPoints();
        valid = hs.num_input_control_points >= 1 &&
                hs.num_input_control_points <= MaxPatchControlPoints && hs.num_threads >= 1 &&
                hs.num_threads <= MaxPatchControlPoints && output_points >= 1 &&
                output_points <= MaxPatchControlPoints && IsEnum(hs.tess_type) &&
                IsBool(hs.offchip_lds_enable) && hs.ls_stride <= MaxTessStride &&
                runtime_info.hs_es_vs_info.hs_output_cp_stride <= MaxTessStride;
        break;
    }
    case Stage::Export:
        valid = runtime_info.es_info.vertex_data_size <= MaxRingItemSize && tess_eval_valid;
        break;
    case Stage::Vertex: {
        const auto& vs = runtime_info.vs_info;
        valid = IsOutputMaps(vs.num_outputs, vs.outputs) && IsBool(vs.tess_emulated_primitive) &&
                IsBool(vs.emulate_depth_negative_one_to_one) && IsBool(vs.clip_disable) &&
                tess_eval_valid;
        break;
    }
    case Stage::Geometry: {
        const auto& gs = runtime_info.gs_info;
        // The SPIR-V backend has no output primitive for points.
        const auto out_primitive = gs.out_primitive[0];
        valid = IsOutputMaps(gs.num_outputs, gs.outputs) && gs.num_invocations >= 1 &&
                gs.num_invocations <= MaxGsInvocations && gs.output_vertices >= 1 &&
                gs.output_vertices <= MaxGsOutputVertices && gs.in_vertex_data_size >= 4 &&
                gs.in_vertex_data_size / 4 - 1 <= Shader::IR::NumParams &&
                gs.out_vertex_data_size <= MaxRingItemSize && IsGsInputPrimitive(gs.in_primitive) &&
                (out_primitive == AmdGpu::GsOutputPrimitiveType::LineStrip ||
                 out_primitive == AmdGpu::GsOutputPrimitiveType::TriangleStrip) &&
                std::ranges::all_of(gs.out_primitive,
                                    [](auto primitive) { return IsEnum(primitive); }) &&
                IsEnum(gs.mode);
        break;
    }
    case Stage::Fragment: {
        const auto& fs = runtime_info.fs_info;
        // The translation adds an input for the clip distances to those it was given.
        const u32 clip_inputs = fs.clip_distance_emulation ? 1 : 0;
        const u32 max_inputs = static_cast<u32>(fs.inputs.size()) - (translated ? 0 : clip_inputs);
        // The translation reads an input by the index the program's code gives, past
        // num_inputs too.
        valid = IsBool(fs.clip_distance_emulation) && IsBool(fs.dual_source_blending) &&
                fs.num_inputs <= max_inputs && (!translated || fs.num_inputs >= clip_inputs) &&
                std::ranges::all_of(fs.inputs,
                                    [&](const auto& input) {
                                        return input.param_index + clip_inputs <
                                                   Shader::IR::NumParams &&
                                               input.default_value < 4 &&
                                               IsBool(input.is_default) && IsBool(input.is_flat);
                                    }) &&
                std::ranges::all_of(fs.color_buffers, IsColorBuffer) &&
                IsEnum(fs.z_export_format) && fs.mrtz_mask <= 0xF;
        break;
    }
    case Stage::Compute: {
        const auto& cs = runtime_info.cs_info;
        const u64 invocations =
            u64{cs.workgroup_size[0]} * cs.workgroup_size[1] * cs.workgroup_size[2];
        valid = std::ranges::all_of(
                    cs.workgroup_size,
                    [](u32 size) { return size >= 1 && size <= MaxWorkgroupInvocations; }) &&
                invocations <= MaxWorkgroupInvocations &&
                cs.shared_memory_size <= MaxSharedMemory &&
                std::ranges::all_of(cs.tgid_enable, IsBool);
        break;
    }
    }
    return valid ? nullptr : "its runtime information is out of range for its stage";
}

const char* CheckInfo(const Shader::Info& info) {
    if (static_cast<u32>(info.stage) > static_cast<u32>(Shader::Stage::Compute) ||
        !IsStagePair(info.stage, info.l_stage)) {
        return "its stage is not one a program runs as";
    }
    if (static_cast<u32>(info.tess_consts_ptr_base) >
            static_cast<u32>(Shader::IR::ScalarReg::Max) ||
        info.ud_mask.mask >> Shader::NUM_USER_DATA_REGS != 0 ||
        info.fetch_shader_sgpr_base > MaxUserDataPointer || !IsBool(info.has_fetch_shader) ||
        !IsBool(info.has_bitwise_xor) || !IsBool(info.uses_dma) ||
        !std::ranges::all_of(info.buffers,
                             [](const auto& buffer) {
                                 return IsEnum(buffer.buffer_type) && IsBool(buffer.is_written) &&
                                        IsBool(buffer.is_formatted) &&
                                        IsBool(buffer.used_as_readconst) &&
                                        (static_cast<u32>(buffer.used_types) & ~IrTypeBits) == 0;
                             }) ||
        !std::ranges::all_of(info.images, [](const auto& image) {
            return IsEnum(image.mip_fallback_mode) && IsBool(image.is_depth) &&
                   IsBool(image.is_atomic) && IsBool(image.is_array) && IsBool(image.is_written) &&
                   IsBool(image.is_r128);
        })) {
        return "its resources are out of range";
    }
    if (info.flattened_ud_buf.size() > MaxFlattenedUserData ||
        info.srt_info.flattened_bufsize_dw < Shader::NUM_USER_DATA_REGS ||
        info.srt_info.flattened_bufsize_dw > MaxFlattenedUserData) {
        return "its user data is larger than it can be";
    }
    // The descriptors the resources are read from lie within the user data kept.
    const size_t words = info.flattened_ud_buf.size();
    const auto within = [words](u32 index, size_t size) {
        return words == 0 || (index <= words && size <= words - index);
    };
    if (!std::ranges::all_of(info.buffers,
                             [&](const auto& buffer) {
                                 return buffer.inline_cbuf || within(buffer.sharp_idx, 4);
                             }) ||
        !std::ranges::all_of(info.images,
                             [&](const auto& image) {
                                 return within(image.sharp_idx, image.is_r128 ? 4 : 8);
                             }) ||
        !std::ranges::all_of(info.samplers,
                             [&](const auto& sampler) {
                                 return sampler.is_inline_sampler || within(sampler.sharp_idx, 4);
                             }) ||
        !std::ranges::all_of(info.fmasks,
                             [&](const auto& fmask) { return within(fmask.sharp_idx, 8); })) {
        return "its resources lie outside its user data";
    }
    return nullptr;
}

const char* CheckFetchShader(const Shader::Gcn::FetchShaderData& fetch) {
    using InstanceIdType = Shader::Gcn::VertexAttribute::InstanceIdType;
    if (fetch.attributes.size() > Shader::IR::NumParams) {
        return "its fetch shader has too many vertex inputs";
    }
    const auto is_sgpr = [](s8 sgpr) {
        return sgpr >= -1 && sgpr < static_cast<s8>(Shader::NUM_USER_DATA_REGS);
    };
    if (!is_sgpr(fetch.vertex_offset_sgpr) || !is_sgpr(fetch.instance_offset_sgpr)) {
        return "its fetch shader's offsets are not in user data registers";
    }
    std::bitset<Shader::IR::NumParams> semantics;
    // The translation (EmitFetch) steps a register past the four components it writes. A
    // format the fetch shader overrides is the one of the vertex input the pipeline is made
    // with (LiverpoolToVK::SurfaceFormat).
    for (const auto& attrib : fetch.attributes) {
        if (attrib.semantic >= Shader::IR::NumParams || semantics.test(attrib.semantic) ||
            attrib.dest_vgpr + 4 >= MaxVgprs || attrib.num_elements > 4 ||
            attrib.sgpr_base > MaxUserDataPointer || attrib.instance_data > InstanceIdType::Plain ||
            attrib.data_format >= 64 || attrib.num_format >= 16 ||
            (attrib.data_format != 0 &&
             !LiverpoolToVK::IsSurfaceFormatKnown(
                 static_cast<AmdGpu::DataFormat>(attrib.data_format),
                 static_cast<AmdGpu::NumberFormat>(attrib.num_format)))) {
            return "its fetch shader has a vertex input out of range";
        }
        semantics.set(attrib.semantic);
    }
    return nullptr;
}

const char* CheckSpecialization(const Shader::StageSpecialization& spec, const Shader::Info& info) {
    if (spec.vs_attribs.size() > Shader::IR::NumParams ||
        spec.buffers.size() != info.buffers.size() || spec.images.size() != info.images.size() ||
        spec.fmasks.size() != info.fmasks.size() || spec.samplers.size() != info.samplers.size() ||
        std::ranges::any_of(spec.images,
                            [](const auto& image) { return image.num_bindings > 16; })) {
        return "its specialization does not match its resources";
    }
    // Where the stage's bindings start: past those of the stages before it, all in the
    // descriptor set and the push constants (PushData) of one pipeline.
    const auto& start = spec.start;
    if (start.unified > MaxStartBinding || start.buffer > start.unified ||
        !FitsPast(start.buffer, info.buffers.size(), Shader::NUM_BUFFERS) ||
        !FitsPast(start.user_data, info.ud_mask.NumRegs(), Shader::NUM_USER_DATA_REGS)) {
        return "its bindings start out of range";
    }
    // The specialization keeps the fetch shader the program calls (ParseFetchShader).
    if (spec.fetch_shader_data.has_value() != info.has_fetch_shader) {
        return "its fetch shader is not one its program has";
    }
    if (spec.fetch_shader_data) {
        return CheckFetchShader(*spec.fetch_shader_data);
    }
    return nullptr;
}

const char* CheckShaderMeta(const ShaderMeta& meta) {
    if (meta.perm_idx > MaxPermutationIndex) {
        return "its permutation index is out of range";
    }
    if (meta.perm_hash != HashCombine(meta.info.pgm_hash, meta.perm_idx)) {
        return "its permutation hash is not that of its program and index";
    }
    if (const char* error = CheckInfo(meta.info)) {
        return error;
    }
    if (meta.spec.runtime_info.stage != meta.info.stage) {
        return "its runtime information is for another stage";
    }
    if (const char* error = CheckRuntimeInfo(meta.spec.runtime_info, meta.info.l_stage,
                                             meta.runtime_info_translated)) {
        return error;
    }
    if (const char* error = CheckSpecialization(meta.spec, meta.info)) {
        return error;
    }
    const auto& fetch = meta.spec.fetch_shader_data;
    if (meta.has_sharps) {
        const auto& attributes = fetch ? fetch->attributes : decltype(fetch->attributes){};
        if (!std::ranges::equal(meta.sharps, attributes, [](const auto& sharp, const auto& attrib) {
                return sharp.sgpr_base == attrib.sgpr_base &&
                       sharp.dword_offset == attrib.dword_offset;
            })) {
            return "its vertex inputs' V#s are not one for each input";
        }
    } else if (!LacksRebuildData(meta)) {
        return "it has no rebuild data";
    }
    return nullptr;
}

} // namespace

Shader::RuntimeInfo GivenRuntimeInfo(const ShaderMeta& meta) {
    auto runtime_info = meta.spec.runtime_info;
    // The translation adds the clip distances it emulates to the fragment shader's inputs.
    if (meta.runtime_info_translated && meta.info.l_stage == Shader::LogicalStage::Fragment &&
        runtime_info.fs_info.clip_distance_emulation && runtime_info.fs_info.num_inputs > 0) {
        --runtime_info.fs_info.num_inputs;
    }
    return runtime_info;
}

bool LacksRebuildData(const ShaderMeta& meta) {
    const auto& fetch = meta.spec.fetch_shader_data;
    return fetch && !fetch->attributes.empty() && !meta.has_sharps;
}

bool LoadShaderMeta(const std::vector<u8>& blob, ShaderMeta& meta, const char** error) {
    const auto fail = [error](const char* why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    // The reader refuses what ends too soon without an assertion; this is in case another one
    // fails on what was read.
    const Common::ThrowOnAssert throw_on_assert;
    try {
        Serialization::Archive ar{std::vector<u8>{blob}};
        Serialization::In in{ar};

        const u32 meta_version = in.Int<u32>();
        const u32 binary_version = in.Int<u32>();
        if (ar.Failed()) {
            return fail("it is too short");
        }
        if (meta_version != Serialization::ShaderMetaVersion ||
            binary_version != Serialization::ShaderBinaryVersion) {
            return fail("it is of another version of the cache format");
        }

        meta.perm_hash = in.Int<u64>();
        meta.perm_idx = in.Int<u64>();

        if (!meta.spec.Deserialize(ar)) {
            return fail("its specialization is malformed");
        }
        if (!meta.info.Deserialize(ar)) {
            return fail("its info is malformed");
        }

        // Without the rebuild data, only the first permutation of a program had the runtime
        // information the translation left.
        meta.runtime_info_translated = meta.perm_idx == 0;
        meta.has_sharps = false;
        meta.imported = false;
        meta.sharps.clear();
        if (ar.Remaining() > 0) {
            Serialization::In trailer{ar};
            if (trailer.Int<u32>() != Serialization::MetaRebuildTag) {
                return fail("it ends with what is not a meta's");
            }
            const u32 flags = trailer.Int<u32>();
            Serialization::ReadSharps(trailer, meta.sharps);
            if (!trailer.Ok()) {
                return fail("its rebuild data are malformed");
            }
            if ((flags & ~Serialization::MetaFlags) != 0) {
                return fail("its rebuild data have unknown flags");
            }
            meta.has_sharps = true;
            meta.runtime_info_translated = (flags & Serialization::MetaRuntimeInfoTranslated) != 0;
            meta.imported = (flags & Serialization::MetaImported) != 0;
        }
        if (ar.Remaining() != 0) {
            return fail("it ends with what is not a meta's");
        }
        if (const char* why = CheckShaderMeta(meta)) {
            return fail(why);
        }
        return true;
    } catch (const std::exception&) {
        return fail("it could not be read");
    }
}

void ComputePipelineKey::Serialize(Serialization::Archive& ar) const {
    Serialization::Writer key{ar};
    key.Write(value);
}

bool ComputePipelineKey::Deserialize(Serialization::Archive& ar) {
    Serialization::Reader key{ar};
    key.Read(value);
    return !ar.Failed();
}

void ComputePipeline::SerializationSupport::Serialize(Serialization::Archive& ar) const {
    // Nothing here yet
    return;
}

bool ComputePipeline::SerializationSupport::Deserialize(Serialization::Archive& ar) {
    // Nothing here yet
    return true;
}

// A pipeline whose descriptor layout depends on the title's image sharps (an image whose mips
// the shader indexes: a binding for each) cannot be made before the title runs: it is not
// preloaded but compiled when the title first uses it. (Reading the sharps as the emulator
// starts read the title's memory before there was any.)
static bool UsesSharpsToLayOut(const Shader::Info& info) {
    return std::ranges::any_of(info.images, [](const Shader::ImageResource& image) {
        return image.mip_fallback_mode == Shader::MipStorageFallbackMode::DynamicIndex;
    });
}

template <typename T>
static void LoadCacheBlob(const std::filesystem::path* pack, Storage::BlobType type,
                          const std::string& name, std::vector<T>& data) {
    if (pack) {
        Storage::LoadBlob(*pack, type, name, data);
    } else if (Storage::DataBase::Instance().HasBlob(type, name)) {
        // A meta a stale key names, which is not in the cache, is not an error.
        Storage::DataBase::Instance().Load(type, name, data);
    } else {
        data.clear();
    }
}

// What the SPIR-V of the meta's permutation was translated from (Program::Module::pinned), as a
// draw gives it: from what the meta kept of the title's data.
static std::optional<Shader::SpecializationSource> PinnedSource(const ShaderMeta& meta) {
    const auto& kept = meta.info;
    if (kept.flattened_ud_buf.size() < Shader::NUM_USER_DATA_REGS || !meta.has_sharps) {
        return std::nullopt;
    }
    Shader::StoredSources sources{};
    std::copy_n(kept.flattened_ud_buf.begin(), Shader::NUM_USER_DATA_REGS,
                sources.user_data.begin());
    sources.flattened_ud_buf = kept.flattened_ud_buf;
    sources.fetch_shader = meta.spec.fetch_shader_data ? &*meta.spec.fetch_shader_data : nullptr;
    sources.sharps = meta.sharps;
    Shader::Info info = kept;
    info.user_data = sources.user_data;
    info.stored = &sources;
    const Common::ThrowOnAssert throw_on_assert;
    try {
        Shader::SpecializationSource source;
        Shader::CollectSpecializationSource(info, GivenRuntimeInfo(meta), source, true);
        return source;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

// A module the driver is given: whole SPIR-V, instruction by instruction, ending as the
// translation ends a module.
static bool IsSpirvModule(const std::vector<u32>& spv) {
    constexpr u32 SpirvMagic = 0x07230203;
    constexpr u32 OpFunctionEnd = 56;
    constexpr u32 MaxIdBound = 1u << 22;
    if (spv.size() < 5 || spv[0] != SpirvMagic || spv[3] == 0 || spv[3] > MaxIdBound) {
        return false;
    }
    size_t at = 5;
    u32 last = 0;
    while (at < spv.size()) {
        const u32 words = spv[at] >> 16;
        if (words == 0 || words > spv.size() - at) {
            return false;
        }
        last = spv[at] & 0xFFFF;
        at += words;
    }
    return last == OpFunctionEnd;
}

bool SameSpecialization(const Shader::StageSpecialization& lhs,
                        const Shader::StageSpecialization& rhs) {
    Serialization::Archive lhs_ar;
    Serialization::Archive rhs_ar;
    lhs.Serialize(lhs_ar);
    rhs.Serialize(rhs_ar);
    return lhs_ar.TakeOff() == rhs_ar.TakeOff();
}

PipelineCache::LoadResult PipelineCache::LoadComputePipeline(Serialization::Archive& ar,
                                                             const std::filesystem::path* pack) {
    ComputePipeline::SerializationSupport sdata{};
    if (!compute_key.Deserialize(ar) || !sdata.Deserialize(ar) || !ar.IsEoS()) {
        return Invalid("it is not as long as a compute pipeline's key");
    }

    // A pipeline of the cache that is not made now still leaves its shader for the draws.
    const auto skip = [this, pack] {
        if (!pack) {
            try {
                CompileStages();
                CommitStages(nullptr);
            } catch (const std::exception&) {
            }
        }
        DropStages();
        return LoadResult::Skipped;
    };

    // The key of a compute pipeline is the hash of its one permutation.
    if (!StagePipelineStage(compute_key.value, 0, Shader::LogicalStage::Compute, pack,
                            staged[0].emplace())) {
        DropStages();
        return LoadResult::Skipped;
    }
    compute_key.value = staged[0]->local_perm_hash;
    if (preload_starts[0] != Shader::Backend::Bindings{}) {
        return Invalid("its shader's bindings do not start at the first");
    }
    if (UsesSharpsToLayOut(*infos[0])) {
        return skip();
    }

    const auto [it, is_new] = compute_pipelines.try_emplace(compute_key);
    if (!is_new) {
        DropStages();
        return pack ? LoadResult::Present : LoadResult::Skipped;
    }

    try {
        CompileStages();
        it.value() = std::make_unique<ComputePipeline>(instance, scheduler, desc_heap, profile,
                                                       *pipeline_cache, compute_key, *infos[0],
                                                       modules[0], sdata, true);
    } catch (const std::exception& ex) {
        LOG_ERROR(Render_Vulkan, "Cached compute pipeline {:#x} failed: {}", compute_key.value,
                  ex.what());
        compute_pipelines.erase(compute_key);
        DropStages();
        return LoadResult::Skipped;
    }
    CommitStages(pack);
    if (pack) {
        RegisterPipelineData(compute_key, sdata);
    }
    DropStages();
    return LoadResult::Loaded;
}

void GraphicsPipelineKey::Serialize(Serialization::Archive& ar) const {
    Serialization::Out out{ar};
    for (const auto hash : stage_hashes) {
        out.Int(static_cast<u64>(hash));
    }
    for (const auto format : vertex_buffer_formats) {
        out.U32(format);
    }
    out.Int(patch_control_points);
    out.Int(num_color_attachments);
    for (const auto& buffer : color_buffers) {
        Serialization::WriteColorBuffer(out, buffer);
    }
    for (const auto& control : blend_controls) {
        out.Int(std::bit_cast<u32>(control));
    }
    for (const auto mask : write_masks) {
        out.Int(static_cast<VkColorComponentFlags>(mask));
    }
    out.Int(cb_shader_mask.raw);
    out.U32(logic_op);
    out.Int(num_samples);
    out.Int(depth_samples);
    for (const u8 samples : color_samples) {
        out.Int(samples);
    }
    out.Int(mrt_mask);
    out.U8(z_format);
    out.U8(stencil_format);
    out.U8(depth_clamp_enable);
    out.U8(prim_type);
    out.U8(polygon_mode);
    out.U8(clip_space);
    out.U8(provoking_vtx_last);
    out.U8(depth_clip_enable);
}

bool GraphicsPipelineKey::Deserialize(Serialization::Archive& ar) {
    // What is not a field (padding, the bits past a bit field) is zero, as in a key made for a
    // draw: keys are compared and hashed as their bytes.
    std::memset(this, 0, sizeof(*this));
    Serialization::In in{ar};
    for (auto& hash : stage_hashes) {
        hash = in.Int<u64>();
    }
    for (auto& format : vertex_buffer_formats) {
        format = static_cast<vk::Format>(in.Int<u32>());
    }
    patch_control_points = in.Int<u32>();
    num_color_attachments = in.Int<u32>();
    for (auto& buffer : color_buffers) {
        Serialization::ReadColorBuffer(in, buffer);
    }
    for (auto& control : blend_controls) {
        control = std::bit_cast<AmdGpu::BlendControl>(in.Int<u32>());
    }
    for (auto& mask : write_masks) {
        mask = vk::ColorComponentFlags{in.U32(0xF)};
    }
    cb_shader_mask.raw = in.Int<u32>();
    logic_op = static_cast<AmdGpu::ColorControl::LogicOp>(in.Int<u32>());
    num_samples = in.Int<u8>();
    depth_samples = in.Int<u8>();
    for (u8& samples : color_samples) {
        samples = in.Int<u8>();
    }
    mrt_mask = in.Int<u32>();
    z_format = static_cast<AmdGpu::DepthBuffer::ZFormat>(in.U8(3));
    stencil_format = static_cast<AmdGpu::DepthBuffer::StencilFormat>(in.U8(1));
    depth_clamp_enable = in.U8(1);
    prim_type = static_cast<AmdGpu::PrimitiveType>(in.U8(31));
    polygon_mode = static_cast<AmdGpu::PolygonMode>(in.U8(3));
    clip_space = static_cast<AmdGpu::ClipSpace>(in.U8(1));
    provoking_vtx_last = static_cast<AmdGpu::ProvokingVtxLast>(in.U8(1));
    depth_clip_enable = in.U8(1);
    return in.Ok();
}

void GraphicsPipeline::SerializationSupport::Serialize(Serialization::Archive& ar) const {
    Serialization::Out out{ar};
    out.Count(vertex_attributes.size());
    for (const auto& attribute : vertex_attributes) {
        out.Int(attribute.location);
        out.Int(attribute.binding);
        out.U32(attribute.format);
        out.Int(attribute.offset);
    }
    out.Count(vertex_bindings.size());
    for (const auto& binding : vertex_bindings) {
        out.Int(binding.binding);
        out.Int(binding.stride);
        out.U32(binding.inputRate);
    }
    out.Count(divisors.size());
    for (const auto& divisor : divisors) {
        out.Int(divisor.binding);
        out.Int(divisor.divisor);
    }
    out.Int(static_cast<VkPipelineMultisampleStateCreateFlags>(multisampling.flags));
    out.U32(multisampling.rasterizationSamples);
    out.Int(multisampling.sampleShadingEnable);
    out.Int(std::bit_cast<u32>(multisampling.minSampleShading));
    out.Int(multisampling.alphaToCoverageEnable);
    out.Int(multisampling.alphaToOneEnable);
    out.Count(tcs.size());
    for (const u32 word : tcs) {
        out.Int(word);
    }
    out.Count(tes.size());
    for (const u32 word : tes) {
        out.Int(word);
    }
}

bool GraphicsPipeline::SerializationSupport::Deserialize(Serialization::Archive& ar) {
    Serialization::In in{ar};
    vertex_attributes.clear();
    vertex_bindings.clear();
    divisors.clear();
    tcs.clear();
    tes.clear();
    const u32 num_attributes = in.Count(MaxVertexBufferCount);
    for (u32 i = 0; i < num_attributes; ++i) {
        auto& attribute = vertex_attributes.emplace_back();
        attribute.location = in.Int<u32>();
        attribute.binding = in.Int<u32>();
        attribute.format = static_cast<vk::Format>(in.Int<u32>());
        attribute.offset = in.Int<u32>();
    }
    const u32 num_bindings = in.Count(MaxVertexBufferCount);
    for (u32 i = 0; i < num_bindings; ++i) {
        auto& binding = vertex_bindings.emplace_back();
        binding.binding = in.Int<u32>();
        binding.stride = in.Int<u32>();
        binding.inputRate = static_cast<vk::VertexInputRate>(in.Int<u32>());
    }
    const u32 num_divisors = in.Count(MaxVertexBufferCount);
    for (u32 i = 0; i < num_divisors; ++i) {
        auto& divisor = divisors.emplace_back();
        divisor.binding = in.Int<u32>();
        divisor.divisor = in.Int<u32>();
    }
    multisampling = vk::PipelineMultisampleStateCreateInfo{};
    multisampling.flags = vk::PipelineMultisampleStateCreateFlags{in.Int<u32>()};
    multisampling.rasterizationSamples = static_cast<vk::SampleCountFlagBits>(in.Int<u32>());
    multisampling.sampleShadingEnable = in.Int<u32>();
    multisampling.minSampleShading = std::bit_cast<float>(in.Int<u32>());
    multisampling.alphaToCoverageEnable = in.Int<u32>();
    multisampling.alphaToOneEnable = in.Int<u32>();
    const u32 num_tcs = in.Count(MaxAuxShaderWords);
    for (u32 i = 0; i < num_tcs; ++i) {
        tcs.push_back(in.Int<u32>());
    }
    const u32 num_tes = in.Count(MaxAuxShaderWords);
    for (u32 i = 0; i < num_tes; ++i) {
        tes.push_back(in.Int<u32>());
    }
    return in.Ok();
}

namespace {

const char* CheckGraphicsKey(const GraphicsPipelineKey& key) {
    using Shader::LogicalStage;
    const auto has = [&key](LogicalStage stage) { return key.stage_hashes[u32(stage)] != 0; };
    if (!has(LogicalStage::Vertex) || has(LogicalStage::Compute) ||
        has(LogicalStage::TessellationControl) != has(LogicalStage::TessellationEval)) {
        return "its stages are not those of a pipeline";
    }
    if (key.mrt_mask > 0xFF ||
        key.num_color_attachments != static_cast<u32>(std::bit_width(key.mrt_mask))) {
        return "its colour targets do not add up";
    }
    for (u32 i = 0; i < key.num_color_attachments; ++i) {
        if (!IsColorBuffer(key.color_buffers[i]) || !IsBlendControl(key.blend_controls[i]) ||
            (static_cast<u32>(key.write_masks[i]) & ~0xFu) != 0) {
            return "a colour target of it is out of range";
        }
    }
    if (!IsLogicOp(key.logic_op) || !IsSampleCount(key.num_samples) ||
        !IsSampleCount(key.depth_samples) ||
        !std::ranges::all_of(key.color_samples,
                             [](u8 samples) { return samples == 0 || IsSampleCount(samples); }) ||
        !IsEnum(key.z_format) || !IsEnum(key.stencil_format) || !IsEnum(key.polygon_mode) ||
        !IsDrawnPrimitive(key.prim_type)) {
        return "its fixed function state is out of range";
    }
    const bool tessellated = has(LogicalStage::TessellationControl);
    if (tessellated != (key.prim_type == AmdGpu::PrimitiveType::PatchPrimitive) ||
        (tessellated &&
         (key.patch_control_points < 1 || key.patch_control_points > MaxPatchControlPoints))) {
        return "its tessellation does not match its primitive";
    }
    return nullptr;
}

// What a vertex input of the pipeline is when the vertex input is not dynamic state: one binding
// and one attribute at offset 0 for each vertex input of the fetch shader (GetVertexInputs).
const char* CheckVertexInputs(const GraphicsPipeline::SerializationSupport& sdata,
                              const Instance& instance) {
    std::bitset<MaxVertexBufferCount> bindings;
    std::bitset<MaxVertexBufferCount> instanced;
    for (const auto& binding : sdata.vertex_bindings) {
        if (binding.binding >= MaxVertexBufferCount || bindings.test(binding.binding) ||
            (binding.inputRate != vk::VertexInputRate::eVertex &&
             binding.inputRate != vk::VertexInputRate::eInstance)) {
            return "a vertex binding of it is out of range";
        }
        bindings.set(binding.binding);
        instanced.set(binding.binding, binding.inputRate == vk::VertexInputRate::eInstance);
    }
    std::bitset<Shader::IR::NumParams> locations;
    for (const auto& attribute : sdata.vertex_attributes) {
        if (attribute.location >= Shader::IR::NumParams || locations.test(attribute.location) ||
            attribute.binding >= MaxVertexBufferCount || !bindings.test(attribute.binding) ||
            attribute.offset != 0 || attribute.format == vk::Format::eUndefined ||
            !instance.IsFormatKnown(attribute.format) ||
            !instance.IsFormatSupported(attribute.format,
                                        vk::FormatFeatureFlagBits2::eVertexBuffer)) {
            return "a vertex attribute of it is out of range";
        }
        locations.set(attribute.location);
    }
    std::bitset<MaxVertexBufferCount> divided;
    for (const auto& divisor : sdata.divisors) {
        if (divisor.binding >= MaxVertexBufferCount || !instanced.test(divisor.binding) ||
            divided.test(divisor.binding)) {
            return "a vertex divisor of it is out of range";
        }
        divided.set(divisor.binding);
    }
    return nullptr;
}

// The vertex input of the pipeline when it is not dynamic state, as GetVertexInputs makes it for
// a draw: an attribute and a binding for each input of the fetch shader, in the format the key
// has for it, and a divisor for an instanced one where the GPU takes divisors. Only the strides
// (dynamic state) are taken from the key's file.
const char* DeriveVertexInputs(GraphicsPipeline::SerializationSupport& sdata,
                               const GraphicsPipelineKey& key,
                               const std::optional<Shader::Gcn::FetchShaderData>& fetch,
                               const Shader::RuntimeInfo& vs_runtime, const Instance& instance) {
    using InstanceIdType = Shader::Gcn::VertexAttribute::InstanceIdType;
    const auto strides = sdata.vertex_bindings;
    sdata.vertex_attributes.clear();
    sdata.vertex_bindings.clear();
    sdata.divisors.clear();
    const size_t num_inputs =
        instance.IsVertexInputDynamicState() || !fetch ? 0 : fetch->attributes.size();
    if (num_inputs > MaxVertexBufferCount ||
        !std::all_of(key.vertex_buffer_formats.begin() + num_inputs,
                     key.vertex_buffer_formats.end(),
                     [](vk::Format format) { return format == vk::Format::eUndefined; })) {
        return "its vertex formats are not those of its vertex inputs";
    }
    for (size_t i = 0; i < num_inputs; ++i) {
        const auto& attrib = fetch->attributes[i];
        const auto format = key.vertex_buffer_formats[i];
        if (format == vk::Format::eUndefined || !instance.IsFormatKnown(format) ||
            !instance.IsFormatSupported(format, vk::FormatFeatureFlagBits2::eVertexBuffer)) {
            return "a vertex format of it is out of range";
        }
        const auto step_rate = attrib.GetStepRate();
        const auto stride = std::ranges::find(strides, u32{attrib.semantic},
                                              &vk::VertexInputBindingDescription::binding);
        sdata.vertex_attributes.push_back({
            .location = attrib.semantic,
            .binding = attrib.semantic,
            .format = format,
            .offset = 0,
        });
        sdata.vertex_bindings.push_back({
            .binding = attrib.semantic,
            .stride = stride != strides.end() ? stride->stride : 0,
            .inputRate = step_rate == InstanceIdType::None ? vk::VertexInputRate::eVertex
                                                           : vk::VertexInputRate::eInstance,
        });
        if (instance.IsVertexAttributeDivisorSupported() && step_rate != InstanceIdType::None) {
            sdata.divisors.push_back({
                .binding = attrib.semantic,
                .divisor = step_rate == InstanceIdType::OverStepRate0
                               ? vs_runtime.vs_info.step_rate_0
                               : (step_rate == InstanceIdType::OverStepRate1
                                      ? vs_runtime.vs_info.step_rate_1
                                      : 1),
            });
        }
    }
    return nullptr;
}

// What the pipeline needs of the GPU: its stages, and its targets' formats as attachments.
const char* CheckDeviceSupport(const GraphicsPipelineKey& key, const Instance& instance) {
    using Shader::LogicalStage;
    const bool tessellated = key.stage_hashes[u32(LogicalStage::TessellationControl)] != 0 ||
                             key.prim_type == AmdGpu::PrimitiveType::RectList ||
                             key.prim_type == AmdGpu::PrimitiveType::QuadList;
    if ((tessellated && !instance.IsTessellationSupported()) ||
        (key.stage_hashes[u32(LogicalStage::Geometry)] != 0 &&
         !instance.IsGeometryStageSupported())) {
        return "it has a stage this GPU does not have";
    }
    const auto supported = [&instance](vk::Format format, vk::FormatFeatureFlags2 usage) {
        if (!instance.IsFormatKnown(format)) {
            return false;
        }
        const auto host_format = instance.GetSupportedFormat(format, usage);
        return instance.IsFormatKnown(host_format) &&
               instance.IsFormatSupported(host_format, usage);
    };
    for (u32 i = 0; i < key.num_color_attachments; ++i) {
        const auto& buffer = key.color_buffers[i];
        if (!supported(LiverpoolToVK::SurfaceFormat(buffer.data_format, buffer.num_format),
                       vk::FormatFeatureFlagBits2::eColorAttachment)) {
            return "a colour target of it has a format this GPU does not draw to";
        }
    }
    if (!supported(LiverpoolToVK::DepthFormat(key.z_format, key.stencil_format),
                   vk::FormatFeatureFlagBits2::eDepthStencilAttachment)) {
        return "its depth target has a format this GPU does not draw to";
    }
    return nullptr;
}

// As the pipeline sets it when it is made for a draw.
const char* CheckMultisampling(const vk::PipelineMultisampleStateCreateInfo& multisampling,
                               const GraphicsPipelineKey& key, const Instance& instance) {
    const auto samples = LiverpoolToVK::NumSamples(
        key.num_samples, instance.GetColorSampleCounts() & instance.GetDepthSampleCounts());
    if (multisampling.flags != vk::PipelineMultisampleStateCreateFlags{} ||
        multisampling.rasterizationSamples != samples ||
        (multisampling.sampleShadingEnable != VK_FALSE &&
         multisampling.sampleShadingEnable != VK_TRUE) ||
        std::bit_cast<u32>(multisampling.minSampleShading) != 0 ||
        multisampling.alphaToCoverageEnable != VK_FALSE ||
        multisampling.alphaToOneEnable != VK_FALSE) {
        return "its multisampling is not one a pipeline is made with";
    }
    return nullptr;
}

// The hardware stage each logical stage runs as, from those the pipeline has
// (RefreshGraphicsStages).
const char* CheckGraphicsStages(const GraphicsPipelineKey& key,
                                std::span<const Shader::Info* const, MaxShaderStages> infos) {
    using Shader::LogicalStage;
    using Shader::Stage;
    const auto* fs = infos[u32(LogicalStage::Fragment)];
    const bool tessellated = infos[u32(LogicalStage::TessellationControl)] != nullptr;
    const bool geometry = infos[u32(LogicalStage::Geometry)] != nullptr;
    const std::array<Stage, MaxShaderStages> expected = {
        Stage::Fragment,
        Stage::Hull,
        geometry ? Stage::Export : Stage::Vertex,
        tessellated ? Stage::Local : (geometry ? Stage::Export : Stage::Vertex),
        Stage::Geometry,
        Stage::Compute,
    };
    for (u32 i = 0; i < MaxShaderStages; ++i) {
        if (infos[i] && infos[i]->stage != expected[i]) {
            return "its stages do not run as those of a pipeline";
        }
    }
    if ((key.mrt_mask & ~(fs ? u32{fs->mrt_mask} : 0u)) != 0) {
        return "its colour targets are not those its fragment shader writes";
    }
    return nullptr;
}

} // namespace

// Each stage's bindings start past those of the stages before it (RefreshGraphicsStages): the
// SPIR-V of a stage was made with the start its meta gave.
const char* PipelineCache::CheckPreloadStarts() const {
    Shader::Backend::Bindings expected{};
    for (u32 i = 0; i < MaxShaderStages; ++i) {
        const auto* info = infos[i];
        if (!info) {
            continue;
        }
        const auto& start = preload_starts[i];
        const bool has_bindings =
            !info->buffers.empty() || !info->images.empty() || !info->samplers.empty();
        if ((has_bindings &&
             (start.unified != expected.unified || start.buffer != expected.buffer)) ||
            (info->ud_mask.mask != 0 && start.user_data != expected.user_data)) {
            return "its stages' bindings do not follow one another";
        }
        info->AddBindings(expected);
    }
    return nullptr;
}

PipelineCache::LoadResult PipelineCache::LoadGraphicsPipeline(Serialization::Archive& ar,
                                                              const std::filesystem::path* pack) {
    preload_fetch_shader.reset();
    GraphicsPipeline::SerializationSupport sdata{};
    if (!graphics_key.Deserialize(ar) || !sdata.Deserialize(ar) || !ar.IsEoS()) {
        return Invalid("it is not as long as a graphics pipeline's key");
    }
    if (const char* error = CheckGraphicsKey(graphics_key)) {
        return Invalid(error);
    }
    if (const char* error = CheckDeviceSupport(graphics_key, instance)) {
        LOG_WARNING(Render_Vulkan, "Not preloading a pipeline: {}", error);
        return LoadResult::Skipped;
    }
    if (const char* error = CheckVertexInputs(sdata, instance)) {
        return Invalid(error);
    }
    if (const char* error = CheckMultisampling(sdata.multisampling, graphics_key, instance)) {
        return Invalid(error);
    }

    // A pipeline of the cache that is not made now still leaves the shaders it could load for
    // the draws; nothing of a pack's is kept unless the pipeline is.
    const auto skip = [this, pack] {
        if (!pack) {
            try {
                CompileStages();
                CommitStages(nullptr);
            } catch (const std::exception&) {
            }
        }
        DropStages();
        return LoadResult::Skipped;
    };

    for (u32 stage_idx = 0; stage_idx < MaxShaderStages; ++stage_idx) {
        auto& hash = graphics_key.stage_hashes[stage_idx];
        if (!hash) {
            continue;
        }
        if (!StagePipelineStage(hash, stage_idx, Shader::LogicalStage(stage_idx), pack,
                                staged[stage_idx].emplace())) {
            staged[stage_idx].reset();
            return skip();
        }
        hash = staged[stage_idx]->local_perm_hash;
    }
    if (const char* error = CheckGraphicsStages(graphics_key, infos)) {
        return Invalid(error);
    }
    if (const char* error = CheckPreloadStarts()) {
        return Invalid(error);
    }
    if (const auto* vs_info = infos[u32(Shader::LogicalStage::Vertex)];
        vs_info && vs_info->has_fetch_shader && !preload_fetch_shader) {
        // A pipeline that would draw without its vertex input is not preloaded: it is compiled
        // when the title first draws with it, from the fetch shader it uses then.
        LOG_WARNING(Render_Vulkan,
                    "Not preloading a pipeline: vertex shader {:#x} has a fetch shader, but the "
                    "cache has no fetch data for it",
                    vs_info->pgm_hash);
        return skip();
    }

    if (std::ranges::any_of(infos, [](const Shader::Info* info) {
            return info != nullptr && UsesSharpsToLayOut(*info);
        })) {
        return skip();
    }

    // What the pipeline is made with besides its shaders is made here again, as the draw makes
    // it, never taken from the key's file: the vertex input (but for the strides, dynamic
    // state), the multisampling, and the tessellation shaders that draw rectangle and quad
    // lists, which are SPIR-V (from the fragment stage's runtime information; one without a
    // fragment stage passes nothing on).
    if (const char* error = DeriveVertexInputs(
            sdata, graphics_key, preload_fetch_shader,
            runtime_infos[u32(Shader::LogicalStage::Vertex)], instance)) {
        return Invalid(error);
    }
    const auto& fs_runtime = runtime_infos[u32(Shader::LogicalStage::Fragment)].fs_info;
    const bool has_fs = infos[u32(Shader::LogicalStage::Fragment)] != nullptr;
    sdata.multisampling = vk::PipelineMultisampleStateCreateInfo{
        .rasterizationSamples = LiverpoolToVK::NumSamples(
            graphics_key.num_samples,
            instance.GetColorSampleCounts() & instance.GetDepthSampleCounts()),
        .sampleShadingEnable = has_fs && (fs_runtime.addr_flags.persp_sample_ena ||
                                          fs_runtime.addr_flags.linear_sample_ena),
    };
    const bool emulated_primitive = graphics_key.prim_type == AmdGpu::PrimitiveType::RectList ||
                                    graphics_key.prim_type == AmdGpu::PrimitiveType::QuadList;
    {
        sdata.tcs.clear();
        sdata.tes.clear();
        if (emulated_primitive) {
            using Shader::Backend::SPIRV::AuxShaderType;
            const auto* fs_info = infos[u32(Shader::LogicalStage::Fragment)];
            const auto fs_runtime_info =
                fs_info ? runtime_infos[u32(Shader::LogicalStage::Fragment)].fs_info
                        : Shader::FragmentRuntimeInfo{};
            sdata.tcs = Shader::Backend::SPIRV::EmitAuxilaryTessShader(
                graphics_key.prim_type == AmdGpu::PrimitiveType::QuadList
                    ? AuxShaderType::QuadListTCS
                    : AuxShaderType::RectListTCS,
                fs_runtime_info);
            sdata.tes = Shader::Backend::SPIRV::EmitAuxilaryTessShader(
                AuxShaderType::PassthroughTES, fs_runtime_info);
        }
    }

    const auto [it, is_new] = graphics_pipelines.try_emplace(graphics_key);
    if (!is_new) {
        if (pack) {
            DropStages();
            return LoadResult::Present;
        }
        return skip();
    }

    const auto pipeline_hash = std::hash<GraphicsPipelineKey>{}(graphics_key);
    try {
        CompileStages();
        it.value() = std::make_unique<GraphicsPipeline>(
            instance, scheduler, desc_heap, profile, graphics_key, *pipeline_cache, infos,
            runtime_infos, preload_fetch_shader, modules, sdata, true);
    } catch (const std::exception& ex) {
        LOG_ERROR(Render_Vulkan, "Cached graphics pipeline {:#x} failed: {}", pipeline_hash,
                  ex.what());
        graphics_pipelines.erase(graphics_key);
        return skip();
    }
    CommitStages(pack);
    if (pack) {
        RegisterPipelineData(graphics_key, pipeline_hash, sdata);
    }
    DropStages();
    return LoadResult::Loaded;
}

bool PipelineCache::StagePipelineStage(u64 perm_hash, size_t stage, Shader::LogicalStage l_stage,
                                       const std::filesystem::path* pack, StagedStage& staged_stage) {
    std::vector<u8> meta_blob;
    LoadCacheBlob(pack, Storage::BlobType::ShaderMeta, fmt::format("{:#018x}", perm_hash),
                  meta_blob);
    if (meta_blob.empty()) {
        return false;
    }
    ShaderMeta meta{};
    if (!LoadShaderMeta(meta_blob, meta) || meta.info.l_stage != l_stage ||
        meta.perm_hash != perm_hash) {
        return false;
    }
    const u64 pgm_hash = meta.info.pgm_hash;
    const auto spv_name = fmt::format("{:#018x}_{}", pgm_hash, meta.perm_idx);
    auto rebuilt = rebuilt_shaders.find(spv_name);
    if (rebuilt != rebuilt_shaders.end() && rebuilt->second.meta != meta_blob) {
        rebuilt = rebuilt_shaders.end();
    }
    // A pack's shader is only what was rebuilt here from the title's files: its SPIR-V, and the
    // meta the translation here made of it (which the pack's matched, but for what depends on
    // this GPU's profile).
    if (pack) {
        if (rebuilt == rebuilt_shaders.end()) {
            return false;
        }
        meta = {};
        if (!LoadShaderMeta(rebuilt->second.derived, meta)) {
            return false;
        }
    }
    if (rebuilt != rebuilt_shaders.end()) {
        staged_stage.spv = rebuilt->second.spv;
    } else {
        Storage::DataBase::Instance().Load(Storage::BlobType::ShaderBinary, spv_name,
                                           staged_stage.spv);
    }
    // A .spv cut short or damaged on disk is not given to the driver: it is removed, and made
    // again when it can be rebuilt.
    if (!IsSpirvModule(staged_stage.spv)) {
        if (rebuilt == rebuilt_shaders.end() &&
            !Storage::DataBase::Instance().HasBlob(Storage::BlobType::ShaderBinary, spv_name)) {
            return false;
        }
        if (!pack && !EmulatorSettings.IsPipelineCacheArchived()) {
            std::error_code ec;
            std::filesystem::remove(
                Storage::DataBase::Instance().GetPath() / (spv_name + ".spv"), ec);
        }
        LOG_WARNING(Render_Vulkan, "Shader {} not preloaded: its SPIR-V is not whole", spv_name);
        return false;
    }
    // A permutation merged from a list is pinned to what it was translated from.
    if (pack || meta.imported) {
        staged_stage.pinned = PinnedSource(meta);
        if (!staged_stage.pinned) {
            return false;
        }
    }
    // One program in two stages of a pipeline is not one the title draws with.
    for (const auto& other : staged) {
        if (other && &*other != &staged_stage &&
            (other->program ? other->program->info : other->cached->info).pgm_hash == pgm_hash) {
            return false;
        }
    }

    staged_stage.runtime_info_translated = meta.runtime_info_translated;
    staged_stage.lacks_rebuild_data = LacksRebuildData(meta);
    staged_stage.rebuildable = !staged_stage.lacks_rebuild_data &&
                               meta.info.flattened_ud_buf.size() >= Shader::NUM_USER_DATA_REGS;
    const auto stage_runtime_info = GivenRuntimeInfo(meta);

    Program* program{};
    if (const auto it_pgm = program_cache.find(pgm_hash); it_pgm != program_cache.end()) {
        // Every permutation of a program is laid out and drawn with the program's info.
        program = it_pgm.value().get();
        const auto& info = program->info;
        if (info.stage != meta.info.stage || info.l_stage != meta.info.l_stage ||
            !SameResources(info, meta.info) ||
            info.srt_info.flattened_bufsize_dw != meta.info.srt_info.flattened_bufsize_dw ||
            (info.srt_info.walker_func_size != 0) != (meta.info.srt_info.walker_func_size != 0)) {
            return false;
        }
        staged_stage.cached = program;
    } else {
        staged_stage.program = std::make_unique<Program>();
        program = staged_stage.program.get();
        program->info = std::move(meta.info);
        auto& srt = program->info.srt_info;
        if (srt.walker_func_size != 0) {
            // The SRT walker is native code: only one this translated from the program.
            const auto walker = rebuilt_walkers.find(pgm_hash);
            if (walker == rebuilt_walkers.end() ||
                walker->second.flattened_bufsize_dw != srt.flattened_bufsize_dw) {
                return false;
            }
            srt = walker->second;
        }
    }

    staged_stage.spec = std::move(meta.spec);
    staged_stage.spec.info = &program->info;
    const auto& permutations = program->modules;
    const auto found_it = std::ranges::find_if(permutations, [&](const Program::Module& m) {
        return m.spec.Valid() && SameSpecialization(m.spec, staged_stage.spec);
    });
    staged_stage.found = found_it != permutations.end();
    const size_t found_idx =
        static_cast<size_t>(std::distance(permutations.begin(), found_it));
    if (staged_stage.found) {
        staged_stage.module = found_it->module;
    }

    if (!pack) {
        // Permutation hash depends on shader variation index. To prevent collisions, we need
        // insert it at the exact position rather than append
        staged_stage.perm_idx = meta.perm_idx;
        if (staged_stage.found && found_idx != meta.perm_idx) {
            LOG_WARNING(Render_Vulkan, "Permutation {} is already inserted at {}! ({}_{:x})",
                        meta.perm_idx, found_idx, program->info.stage, pgm_hash);
        }
        staged_stage.local_perm_hash = perm_hash;
    } else if (staged_stage.found) {
        staged_stage.perm_idx = found_idx;
        staged_stage.local_perm_hash = HashCombine(pgm_hash, found_idx);
    } else {
        // A permutation the cache does not have: it is added after the cache's own, past any
        // of them that is saved but was not loaded.
        if (permutations.size() >= MaxImportedPermutations) {
            return false;
        }
        size_t perm_idx = permutations.size();
        while (Storage::DataBase::Instance().HasBlob(
            Storage::BlobType::ShaderMeta,
            fmt::format("{:#018x}", HashCombine(pgm_hash, perm_idx)))) {
            ++perm_idx;
        }
        if (perm_idx > MaxPermutationIndex) {
            return false;
        }
        staged_stage.perm_idx = perm_idx;
        staged_stage.local_perm_hash = HashCombine(pgm_hash, perm_idx);
        ShaderMeta saved{};
        if (!LoadShaderMeta(rebuilt->second.derived, saved)) {
            return false;
        }
        saved.perm_hash = staged_stage.local_perm_hash;
        saved.perm_idx = perm_idx;
        saved.imported = true;
        staged_stage.meta = SerializeShaderMeta(saved);
    }

    infos[stage] = &program->info;
    runtime_infos[stage] = stage_runtime_info;
    preload_starts[stage] = staged_stage.found ? found_it->spec.start : staged_stage.spec.start;
    // Only the stage that has a fetch shader (the vertex stage) sets the pipeline's fetch data,
    // as at runtime. A later stage, a geometry shader above all, has none and must not clear it.
    if (staged_stage.spec.fetch_shader_data) {
        preload_fetch_shader = staged_stage.spec.fetch_shader_data;
    }
    return true;
}

bool PipelineCache::CompileStages() {
    for (u32 i = 0; i < MaxShaderStages; ++i) {
        auto& stage = staged[i];
        if (!stage) {
            continue;
        }
        if (!stage->found && !stage->compiled) {
            stage->module = CompileSPV(stage->spv, instance.GetDevice());
            stage->compiled = true;
        }
        modules[i] = stage->module;
    }
    return true;
}

void PipelineCache::CommitStages(const std::filesystem::path* pack) {
    for (u32 i = 0; i < MaxShaderStages; ++i) {
        auto& stage = staged[i];
        if (!stage) {
            continue;
        }
        Program* cached = stage->cached;
        if (stage->program) {
            const u64 pgm_hash = stage->program->info.pgm_hash;
            cached = program_cache.emplace(pgm_hash, std::move(stage->program))
                         .first.value()
                         .get();
        }
        const u64 pgm_hash = cached->info.pgm_hash;
        // The .spv first: a meta is never saved without the SPIR-V it names.
        if (pack && !stage->found) {
            Storage::DataBase::Instance().Save(
                Storage::BlobType::ShaderBinary,
                fmt::format("{:#018x}_{}", pgm_hash, stage->perm_idx), std::move(stage->spv));
            Storage::DataBase::Instance().Save(Storage::BlobType::ShaderMeta,
                                               fmt::format("{:#018x}", stage->local_perm_hash),
                                               std::move(stage->meta));
        }
        if (!stage->found || !pack) {
            cached->InsertPermut(stage->module, std::move(stage->spec), stage->perm_idx);
            auto& inserted = cached->modules[stage->perm_idx];
            inserted.runtime_info_translated = stage->runtime_info_translated;
            if (stage->pinned) {
                inserted.pinned = true;
                inserted.accepted.push_back(std::move(*stage->pinned));
            }
            // An archived cache is not read while it is written to.
            inserted.backfill =
                stage->lacks_rebuild_data && !EmulatorSettings.IsPipelineCacheArchived();
            if (!stage->found) {
                ++num_preloaded_shaders;
                num_rebuildable_shaders += stage->rebuildable;
                num_backfills += inserted.backfill;
            }
        }
        infos[i] = &cached->info;
        stage.reset();
    }
}

void PipelineCache::DropStages() {
    for (auto& stage : staged) {
        if (stage && stage->compiled) {
            instance.GetDevice().destroyShaderModule(stage->module);
        }
        stage.reset();
    }
    infos.fill(nullptr);
    modules.fill(nullptr);
    preload_fetch_shader.reset();
}

PipelineCache::LoadResult PipelineCache::LoadPipeline(Serialization::Archive& ar,
                                                      const std::filesystem::path* pack) {
    Serialization::Reader pldata{ar};

    u32 version{};
    u32 is_compute{};
    pldata.Read(version);
    pldata.Read(is_compute);
    if (ar.Failed()) {
        return Invalid("it is too short");
    }
    if (version != Serialization::PipelineKeyVersion) {
        return LoadResult::OtherVersion;
    }
    if (is_compute > 1) {
        return Invalid("it is of no kind of pipeline");
    }
    return is_compute ? LoadComputePipeline(ar, pack) : LoadGraphicsPipeline(ar, pack);
}

PipelineCache::LoadResult PipelineCache::Invalid(const char* reason) {
    DropStages();
    invalid_reason = reason;
    return LoadResult::Invalid;
}

void PipelineCache::ReportPackReject(std::string_view what, const char* reason) {
    if (pack_rejects.reported++ < MaxPackRejectsReported) {
        LOG_WARNING(Render, "Shader pack: {} left out: {}", what, reason);
    }
}

PipelineCache::LoadCounts PipelineCache::LoadPipelines(const std::filesystem::path* pack,
                                                       size_t progress_before) {
    auto& db = Storage::DataBase::Instance();
    LoadCounts counts{};
    const size_t total = pack ? Storage::CountBlobs(*pack, Storage::BlobType::PipelineKey)
                              : db.CountBlobs(Storage::BlobType::PipelineKey);
    const size_t progress_step = std::max<size_t>(1, (total + 49) / 50);

    const auto load_one = [&](std::vector<u8>&& data) {
        // What a key holds is checked before it is used, but a pipeline that cannot be made
        // fails an assertion: it is left out.
        const Common::ThrowOnAssert throw_on_assert;
        try {
            Serialization::Archive ar{std::move(data)};
            return LoadPipeline(ar, pack);
        } catch (const std::exception& ex) {
            LOG_ERROR(Render_Vulkan, "Cached pipeline not loaded: {}", ex.what());
            DropStages();
            return LoadResult::Skipped;
        }
    };
    const auto load = [&](std::vector<u8>&& data) {
        // An import adds no more than a cache of the title holds, many times over.
        const auto result = pack && counts.loaded >= MaxImportedPipelines
                                ? LoadResult::Skipped
                                : load_one(std::move(data));
        switch (result) {
        case LoadResult::Loaded:
            ++counts.loaded;
            break;
        case LoadResult::Present:
            ++counts.present;
            break;
        case LoadResult::Skipped:
            ++counts.skipped;
            break;
        case LoadResult::OtherVersion:
            ++counts.skipped;
            ++counts.other_version;
            break;
        case LoadResult::Invalid:
            ++counts.invalid;
            if (pack) {
                ReportPackReject("a pipeline key", invalid_reason);
            }
            break;
        }
        const u32 done = ++counts.total;
        if (done % progress_step == 0 || done == total) {
            if (pack) {
                LOG_INFO(Render, "Importing shader pack {}/{}", progress_before + done,
                         progress_before + total);
            } else {
                LOG_INFO(Render, "Preloading pipelines {}/{}", done, total);
            }
        }
    };
    if (pack) {
        Storage::ForEachBlob(*pack, Storage::BlobType::PipelineKey, load);
    } else {
        db.ForEachBlob(Storage::BlobType::PipelineKey, load);
    }
    return counts;
}

static void RemoveShaderPack(const std::filesystem::path& pack_dir) {
    std::error_code ec;
    std::filesystem::remove_all(pack_dir, ec);
    if (!ec) {
        return;
    }
    LOG_WARNING(Render, "Could not remove the shader pack {}: {}", pack_dir.string(), ec.message());
    auto failed_dir = pack_dir;
    failed_dir.replace_extension(".imported-failed");
    std::filesystem::remove_all(failed_dir, ec);
    std::filesystem::rename(pack_dir, failed_dir, ec);
    if (ec) {
        LOG_ERROR(Render, "Could not rename the shader pack {}: {}", pack_dir.string(),
                  ec.message());
    }
}

// A shader pack is another cache of the title (often from another player), put next to the
// cache as <serial>.import: it is merged into the cache once, then removed.
void PipelineCache::ImportShaderPack() {
    const auto cache_dir = Common::FS::GetUserPath(Common::FS::PathType::CacheDir);
    const auto serial = Common::ElfInfo::Instance().GameSerial();
    const auto import_dir = cache_dir / fmt::format("{}.import", serial);
    // A pack is merged from <serial>.importing, which a merge cut short leaves: then it is not
    // merged again at the next start, but removed.
    const auto pack_dir = cache_dir / fmt::format("{}.importing", serial);
    std::error_code ec;
    if (std::filesystem::exists(std::filesystem::symlink_status(pack_dir, ec))) {
        LOG_WARNING(Render, "Shader pack: removing what an import cut short left");
        RemoveShaderPack(pack_dir);
    }
    if (!std::filesystem::is_directory(import_dir, ec)) {
        return;
    }
    if (EmulatorSettings.IsPipelineCacheArchived()) {
        LOG_WARNING(Render, "Shader pack not imported: the pipeline cache is archived");
        RemoveShaderPack(import_dir);
        return;
    }
    if (!Storage::DataBase::Instance().IsOpened()) {
        LOG_WARNING(Render, "Shader pack not imported: the pipeline cache is not in use");
        RemoveShaderPack(import_dir);
        return;
    }
    // Windows refuses the rename while a scanner still holds a file the launcher just wrote.
    for (int attempt = 0; attempt < 100; ++attempt) {
        std::filesystem::rename(import_dir, pack_dir, ec);
        if (!ec) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (ec) {
        LOG_WARNING(Render, "Shader pack not imported: its folder could not be renamed: {}",
                    ec.message());
        RemoveShaderPack(import_dir);
        return;
    }

    // A pack may come from anyone: only its pipeline keys and shader metas are read, each
    // checked before it is used; its shaders are rebuilt from the title's files with this GPU's
    // profile, and what is kept of them is what that rebuild made.
    static constexpr std::array PackBlobTypes{Storage::BlobType::PipelineKey,
                                              Storage::BlobType::ShaderMeta,
                                              Storage::BlobType::ShaderProfile};
    const auto scan = Storage::ScanBlobDir(pack_dir, PackBlobTypes, MaxPackEntries);
    if (scan.unreadable || scan.entries > MaxPackEntries) {
        LOG_WARNING(Render, "Shader pack not imported: {}",
                    scan.unreadable ? "its folder could not be read"
                                    : fmt::format("it has more than {} files", MaxPackEntries));
        RemoveShaderPack(pack_dir);
        return;
    }
    pack_rejects = {};

    const size_t num_keys = Storage::CountBlobs(pack_dir, Storage::BlobType::PipelineKey);
    const auto rebuild = RebuildShaders(&pack_dir, num_keys);
    if (!rebuild.have_index) {
        LOG_WARNING(Render, "Shader pack not imported: the game's files to rebuild its shaders "
                            "from were not read");
        rebuilt_shaders.clear();
        rebuilt_walkers.clear();
        RemoveShaderPack(pack_dir);
        return;
    }

    const auto counts = LoadPipelines(&pack_dir, rebuild.progress);
    rebuilt_shaders.clear();
    rebuilt_walkers.clear();
    if (counts.total > 0 && counts.other_version == counts.total) {
        LOG_WARNING(Render,
                    "Shader pack not imported: it was made by another version of the emulator");
    } else {
        LOG_INFO(Render, "Shader pack imported: {} pipelines added, {} already present, {} skipped",
                 counts.loaded, counts.present, counts.skipped);
    }
    const size_t num_invalid = scan.rejected + pack_rejects.metas + counts.invalid;
    if (num_invalid > 0) {
        LOG_WARNING(Render,
                    "Shader pack: {} invalid entries left out ({} files not read, {} shader "
                    "metas, {} pipeline keys)",
                    num_invalid, scan.rejected, pack_rejects.metas, counts.invalid);
    }
    RemoveShaderPack(pack_dir);
}

namespace {

// The format before ShaderMetaVersion 7 and PipelineKeyVersion 4, read as it was written: parts
// of it as the bytes of the structures of the same build.
namespace Legacy {

constexpr size_t MaxMetaPadding = 512;

bool ReadSpec(Serialization::Archive& ar, Shader::StageSpecialization& spec) {
    Serialization::Reader reader{ar};
    reader.Read(spec.start);
    reader.Read(spec.runtime_info);
    if (spec.runtime_info.stage == Shader::Stage::Geometry) {
        spec.runtime_info.gs_info.vs_copy = {};
    }
    std::string bits{};
    reader.Read(bits);
    if (bits.size() != Shader::StageSpecialization::MaxStageResources ||
        !std::ranges::all_of(bits, [](char bit) { return bit == '0' || bit == '1'; })) {
        return false;
    }
    spec.bitset = std::bitset<Shader::StageSpecialization::MaxStageResources>(bits);
    u64 fetch_data_size{};
    reader.Read(fetch_data_size);
    if (fetch_data_size != 0 && fetch_data_size != sizeof(Shader::Gcn::FetchShaderData)) {
        return false;
    }
    if (fetch_data_size) {
        Shader::Gcn::FetchShaderData fetch;
        reader.Read(fetch.size);
        reader.Read(fetch.vertex_offset_sgpr);
        reader.Read(fetch.instance_offset_sgpr);
        reader.Read(fetch.attributes);
        spec.fetch_shader_data = std::move(fetch);
    }
    reader.Read(spec.vs_attribs);
    reader.Read(spec.buffers);
    reader.Read(spec.images);
    reader.Read(spec.fmasks);
    reader.Read(spec.samplers);
    return !ar.Failed();
}

bool ReadInfo(Serialization::Archive& ar, Shader::Info& info) {
    Serialization::Reader reader{ar};
    reader.Read(static_cast<Shader::InfoPersistent*>(&info), sizeof(Shader::InfoPersistent));
    if (info.buffers.size() > info.buffers.capacity() ||
        info.images.size() > info.images.capacity() ||
        info.samplers.size() > info.samplers.capacity() ||
        info.fmasks.size() > info.fmasks.capacity()) {
        info.buffers.clear();
        info.images.clear();
        info.samplers.clear();
        info.fmasks.clear();
        return false;
    }
    reader.Read(info.flattened_ud_buf);
    // The SRT walker's code is skipped: the walker is made again by translating the program.
    Shader::PersistentSrtInfo srt{};
    reader.Read(&srt, sizeof(srt));
    if (srt.walker_func_size > 1_MB || srt.walker_func_size > ar.Remaining()) {
        return false;
    }
    ar.Advance(srt.walker_func_size);
    info.srt_info = {};
    info.srt_info.flattened_bufsize_dw = srt.flattened_bufsize_dw;
    info.srt_info.walker_func_size = srt.walker_func_size != 0 ? 1 : 0;
    // A resource of the list's inline sampler is only read when it is one.
    for (auto& sampler : info.samplers) {
        if (!sampler.is_inline_sampler) {
            sampler.inline_sampler = {};
        }
    }
    return !ar.Failed();
}

bool ReadMeta(const std::vector<u8>& blob, ShaderMeta& meta) {
    Serialization::Archive ar{std::vector<u8>{blob}};
    Serialization::Reader reader{ar};
    u32 meta_version{};
    u32 binary_version{};
    reader.Read(meta_version);
    reader.Read(binary_version);
    if (ar.Failed() || meta_version != Serialization::LegacyShaderMetaVersion ||
        binary_version != Serialization::ShaderBinaryVersion) {
        return false;
    }
    u64 perm_idx{};
    reader.Read(meta.perm_hash);
    reader.Read(perm_idx);
    meta.perm_idx = perm_idx;
    if (!ReadSpec(ar, meta.spec) || !ReadInfo(ar, meta.info)) {
        return false;
    }
    meta.runtime_info_translated = meta.perm_idx == 0;
    meta.has_sharps = false;
    if (ar.Remaining() >= sizeof(u32)) {
        u32 tag{};
        reader.Read(tag);
        if (tag == Serialization::MetaRebuildTag) {
            u32 flags{};
            reader.Read(flags);
            reader.Read(meta.sharps);
            meta.has_sharps = true;
            meta.runtime_info_translated =
                (flags & Serialization::MetaRuntimeInfoTranslated) != 0;
            if ((flags & ~Serialization::MetaRuntimeInfoTranslated) != 0) {
                return false;
            }
        } else if (tag != 0) {
            return false;
        }
    }
    return !ar.Failed() && ar.Remaining() <= MaxMetaPadding &&
           std::all_of(ar.CurrPtr(), ar.CurrPtr() + ar.Remaining(),
                       [](u8 byte) { return byte == 0; });
}

// The key in this format and the name it is saved as, or false.
bool ConvertKey(const std::vector<u8>& blob, std::vector<u8>& key, std::string& name) {
    Serialization::Archive ar{std::vector<u8>{blob}};
    Serialization::Reader reader{ar};
    u32 version{};
    u32 is_compute{};
    reader.Read(version);
    reader.Read(is_compute);
    if (ar.Failed() || version != Serialization::LegacyPipelineKeyVersion || is_compute > 1) {
        return false;
    }
    Serialization::Archive out_ar;
    Serialization::Writer out{out_ar};
    out.Write(Serialization::PipelineKeyVersion);
    out.Write(is_compute);
    if (is_compute) {
        ComputePipelineKey compute{};
        reader.Read(compute.value);
        if (ar.Failed() || !ar.IsEoS()) {
            return false;
        }
        compute.Serialize(out_ar);
        name = fmt::format("c_{:#018x}", compute.value);
        key = out_ar.TakeOff();
        return true;
    }
    GraphicsPipelineKey graphics{};
    GraphicsPipeline::SerializationSupport sdata{};
    reader.Read(&graphics, sizeof(graphics));
    reader.Read(&sdata.vertex_attributes, sizeof(sdata.vertex_attributes));
    reader.Read(&sdata.vertex_bindings, sizeof(sdata.vertex_bindings));
    reader.Read(&sdata.divisors, sizeof(sdata.divisors));
    reader.Read(sdata.multisampling);
    reader.Read(sdata.tcs);
    reader.Read(sdata.tes);
    sdata.multisampling.pNext = nullptr;
    sdata.multisampling.pSampleMask = nullptr;
    if (sdata.vertex_attributes.size() > sdata.vertex_attributes.capacity() ||
        sdata.vertex_bindings.size() > sdata.vertex_bindings.capacity() ||
        sdata.divisors.size() > sdata.divisors.capacity()) {
        sdata.vertex_attributes.clear();
        sdata.vertex_bindings.clear();
        sdata.divisors.clear();
        return false;
    }
    if (ar.Failed() || !ar.IsEoS()) {
        return false;
    }
    // Made again by the emulator when the pipeline is loaded, never taken from the file.
    sdata.tcs.clear();
    sdata.tes.clear();
    graphics.Serialize(out_ar);
    sdata.Serialize(out_ar);
    key = out_ar.TakeOff();
    // Named, as a pipeline saved for a draw is, by the hash of the key read back.
    Serialization::Archive back{std::vector<u8>{key}};
    Serialization::Reader back_reader{back};
    u32 skip{};
    back_reader.Read(skip);
    back_reader.Read(skip);
    GraphicsPipelineKey read_back{};
    GraphicsPipeline::SerializationSupport read_sdata{};
    if (!read_back.Deserialize(back) || !read_sdata.Deserialize(back) || !back.IsEoS()) {
        return false;
    }
    name = fmt::format("g_{:#018x}", std::hash<GraphicsPipelineKey>{}(read_back));
    return true;
}

} // namespace Legacy

std::optional<std::vector<u8>> ReadCacheFile(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec || !std::filesystem::is_regular_file(status)) {
        return std::nullopt;
    }
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > 4_MB) {
        return std::nullopt;
    }
    const Common::FS::IOFile file{path, Common::FS::FileAccessMode::Read};
    std::vector<u8> data(size);
    if (!file.IsOpen() || file.ReadRaw<u8>(data.data(), data.size()) != data.size()) {
        return std::nullopt;
    }
    return data;
}

bool WriteCacheFile(const std::filesystem::path& path, const std::vector<u8>& data) {
    auto temp = path;
    temp += ".tmp";
    {
        const Common::FS::IOFile file{temp, Common::FS::FileAccessMode::Create};
        if (!file.IsOpen() || file.WriteRaw<u8>(data.data(), data.size()) != data.size()) {
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        return false;
    }
    return true;
}

u32 FileVersion(const std::vector<u8>& data) {
    u32 version{};
    if (data.size() >= sizeof(version)) {
        std::memcpy(&version, data.data(), sizeof(version));
    }
    return version;
}

} // namespace

void PipelineCache::MigrateCache() {
    forced_rebuild.clear();
    if (EmulatorSettings.IsPipelineCacheArchived()) {
        return;
    }
    namespace fs = std::filesystem;
    const auto& dir = Storage::DataBase::Instance().GetPath();
    std::vector<fs::path> metas;
    std::vector<fs::path> keys;
    std::error_code ec;
    for (fs::directory_iterator it{dir, ec}, end; !ec && it != end; it.increment(ec)) {
        const auto& path = it->path();
        if (path.extension() == ".meta") {
            metas.push_back(path);
        } else if (path.extension() == ".key") {
            keys.push_back(path);
        }
    }
    size_t num_metas{};
    size_t num_keys{};
    size_t num_dropped{};
    size_t num_unverified{};
    const auto remove_spv = [&dir](const ShaderMeta& meta) {
        std::error_code remove_ec;
        fs::remove(dir / fmt::format("{:#018x}_{}.spv", meta.info.pgm_hash, meta.perm_idx),
                   remove_ec);
    };
    const auto drop = [&num_dropped](const fs::path& path) {
        std::error_code remove_ec;
        fs::remove(path, remove_ec);
        ++num_dropped;
    };
    for (const auto& path : metas) {
        const auto data = ReadCacheFile(path);
        if (data && FileVersion(*data) == Serialization::ShaderMetaVersion) {
            continue;
        }
        // Nothing of the old meta is trusted: what can be rebuilt is (forced_rebuild), and
        // its SRT walker, native code, is never read.
        ShaderMeta meta{};
        const char* error{};
        bool converted = data && Legacy::ReadMeta(*data, meta);
        if (converted) {
            if (!meta.has_sharps && !LacksRebuildData(meta)) {
                meta.has_sharps = true;
            }
            const auto bytes = SerializeShaderMeta(meta);
            ShaderMeta check{};
            converted = LoadShaderMeta(bytes, check, &error) &&
                        path.stem() == fmt::format("{:#018x}", meta.perm_hash) &&
                        WriteCacheFile(path, bytes);
        }
        if (!converted) {
            if (data && Legacy::ReadMeta(*data, meta)) {
                remove_spv(meta);
            }
            drop(path);
            continue;
        }
        if (!meta.has_sharps) {
            // SPIR-V that cannot be made again here is not trusted (shader packs once carried
            // their own), and the meta alone is of no use: the permutation is translated again
            // when the game draws with it.
            remove_spv(meta);
            std::error_code remove_ec;
            fs::remove(path, remove_ec);
            ++num_unverified;
            continue;
        }
        ++num_metas;
        forced_rebuild.insert(fmt::format("{:#018x}_{}", meta.info.pgm_hash, meta.perm_idx));
    }
    for (const auto& path : keys) {
        const auto data = ReadCacheFile(path);
        if (data && FileVersion(*data) == Serialization::PipelineKeyVersion) {
            continue;
        }
        std::vector<u8> key;
        std::string name;
        if (!data || !Legacy::ConvertKey(*data, key, name) ||
            !WriteCacheFile(dir / (name + ".key"), key)) {
            drop(path);
            continue;
        }
        if (path.stem() != name) {
            std::error_code remove_ec;
            fs::remove(path, remove_ec);
        }
        ++num_keys;
    }
    if (num_metas + num_keys + num_dropped > 0) {
        LOG_INFO(Render,
                 "Shader cache converted to format {}.{}.{}: {} shader metas and {} pipeline "
                 "keys, {} entries dropped, {} shaders without rebuild data removed (translated "
                 "again when the game draws with them)",
                 Serialization::ShaderBinaryVersion, Serialization::ShaderMetaVersion,
                 Serialization::PipelineKeyVersion, num_metas, num_keys, num_dropped,
                 num_unverified);
    }
}

void PipelineCache::WarmUp() {
    if (!EmulatorSettings.IsPipelineCacheEnabled()) {
        return;
    }

#ifdef ENABLE_BACHATA_RUNTIME
    // Cached Shader::Info / pipeline keys can embed guest pointers. Reloading
    // them under FEX SIGSEGVs the host (Driveclub CUSA00093: read 0x6fc40c3ee0
    // immediately after swapchain + ImGui init). Compile on demand instead.
    std::fprintf(stderr, "BACHATA_PIPELINE_WARMUP_SKIP\n");
    return;
#endif

    LOG_INFO(Render, "Shader cache format {}.{}.{}", Serialization::ShaderBinaryVersion,
             Serialization::ShaderMetaVersion, Serialization::PipelineKeyVersion);

    Storage::DataBase::Instance().Open();

    // Check if cache is compatible
    std::vector<u8> profile_data{};
    Storage::DataBase::Instance().Load(Storage::BlobType::ShaderProfile, "profile", profile_data);
    if (profile_data.empty()) {
        Storage::DataBase::Instance().FinishPreload();

        profile_data.resize(sizeof(profile));
        std::memcpy(profile_data.data(), &profile, sizeof(profile));
        Storage::DataBase::Instance().Save(Storage::BlobType::ShaderProfile, "profile",
                                           std::move(profile_data));
        ImportShaderPack();
        ReportRebuildable();
        return;
    }
    if (profile_data.size() != sizeof(profile) ||
        std::memcmp(profile_data.data(), &profile, sizeof(profile)) != 0) {
        if (EmulatorSettings.IsPipelineCacheArchived()) {
            LOG_WARNING(Render,
                        "Pipeline cache isn't compatible with current system. Ignoring the cache");
            Storage::DataBase::Instance().Close();
            return;
        }
        // A cache left in place would be ignored at every start, and nothing would be cached
        // again: after a change of GPU or driver it starts over.
        LOG_WARNING(Render,
                    "Pipeline cache isn't compatible with current system. Starting a new cache");
        const auto cache_dir = Storage::DataBase::Instance().GetPath();
        Storage::DataBase::Instance().Close();
        std::error_code ec;
        std::filesystem::remove_all(cache_dir, ec);
        Storage::DataBase::Instance().Open();
        Storage::DataBase::Instance().FinishPreload();
        profile_data.resize(sizeof(profile));
        std::memcpy(profile_data.data(), &profile, sizeof(profile));
        Storage::DataBase::Instance().Save(Storage::BlobType::ShaderProfile, "profile",
                                           std::move(profile_data));
        ImportShaderPack();
        ReportRebuildable();
        return;
    }

    MigrateCache();
    RebuildShaders(nullptr, 0);
    forced_rebuild.clear();
    const auto counts = LoadPipelines(nullptr);
    rebuilt_shaders.clear();
    rebuilt_walkers.clear();
    LOG_INFO(Render, "Preloaded {} pipelines", counts.loaded);
    if (counts.total > counts.loaded) {
        LOG_WARNING(Render, "{} stale pipelines were found. Consider re-generating the cache",
                    counts.total - counts.loaded);
    }
    if (num_backfills > 0) {
        LOG_INFO(Render,
                 "Shader cache: {} entries have no rebuild data yet, completed when the game "
                 "draws with them",
                 num_backfills);
    }

    Storage::DataBase::Instance().FinishPreload();
    ImportShaderPack();
    ReportRebuildable();
}

void PipelineCache::ReportRebuildable() const {
    LOG_INFO(Render, "Shader cache: {} of {} shaders can be rebuilt from the game files",
             num_rebuildable_shaders, num_preloaded_shaders);
}

void PipelineCache::Sync() {
    Storage::DataBase::Instance().Close();
}

} // namespace Vulkan

namespace Shader {

void Info::Serialize(Serialization::Archive& ar) const {
    Serialization::Out out{ar};
    out.Count(buffers.size());
    for (const auto& buffer : buffers) {
        out.Int(buffer.sharp_idx);
        out.U32(buffer.used_types);
        Serialization::WriteWords(out, buffer.inline_cbuf);
        out.U32(buffer.buffer_type);
        out.Int(buffer.instance_attrib);
        out.Bool(buffer.is_written);
        out.Bool(buffer.is_formatted);
        out.Bool(buffer.used_as_readconst);
    }
    out.Count(images.size());
    for (const auto& image : images) {
        out.Int(image.sharp_idx);
        out.Bool(image.is_depth);
        out.Bool(image.is_atomic);
        out.Bool(image.is_array);
        out.Bool(image.is_written);
        out.Bool(image.is_r128);
        out.U32(image.mip_fallback_mode);
        out.Int(image.constant_mip_index);
    }
    out.Count(samplers.size());
    for (const auto& sampler : samplers) {
        out.Int(sampler.sharp_idx);
        // Read only when it is one.
        Serialization::WriteWords(out, sampler.is_inline_sampler ? sampler.inline_sampler
                                                                 : AmdGpu::Sampler{});
        out.Bool(sampler.is_inline_sampler);
        out.U8(sampler.associated_image);
        out.Bool(sampler.disable_aniso);
    }
    out.Count(fmasks.size());
    for (const auto& fmask : fmasks) {
        out.Int(fmask.sharp_idx);
    }
    out.Int(ud_mask.mask);
    out.Int(fetch_shader_sgpr_base);
    out.Int(pgm_hash);
    out.Int(tess_consts_dword_offset);
    out.U32(tess_consts_ptr_base);
    out.U32(stage);
    out.U32(l_stage);
    out.Int(mrt_mask);
    out.Bool(has_fetch_shader);
    out.Bool(has_bitwise_xor);
    out.Bool(uses_dma);
    const auto user_data = Serialization::CanonicalUserData(*this);
    out.Count(user_data.size());
    for (const u32 word : user_data) {
        out.Int(word);
    }
    srt_info.Serialize(ar);
}

bool Info::Deserialize(Serialization::Archive& ar) {
    Serialization::In in{ar};
    buffers.clear();
    images.clear();
    samplers.clear();
    fmasks.clear();
    const u32 num_buffers = in.Count(NUM_BUFFERS);
    for (u32 i = 0; i < num_buffers; ++i) {
        auto& buffer = buffers.emplace_back();
        buffer.sharp_idx = in.Int<u32>();
        buffer.used_types = static_cast<IR::Type>(in.Int<u32>());
        buffer.inline_cbuf = Serialization::ReadWords<AmdGpu::Buffer>(in);
        buffer.buffer_type = static_cast<BufferType>(in.Int<u32>());
        buffer.instance_attrib = in.Int<u8>();
        buffer.is_written = in.Bool();
        buffer.is_formatted = in.Bool();
        buffer.used_as_readconst = in.Bool();
    }
    const u32 num_images = in.Count(NUM_IMAGES);
    for (u32 i = 0; i < num_images; ++i) {
        auto& image = images.emplace_back();
        image.sharp_idx = in.Int<u32>();
        image.is_depth = in.Bool();
        image.is_atomic = in.Bool();
        image.is_array = in.Bool();
        image.is_written = in.Bool();
        image.is_r128 = in.Bool();
        image.mip_fallback_mode = static_cast<MipStorageFallbackMode>(in.Int<u32>());
        image.constant_mip_index = in.Int<u32>();
    }
    const u32 num_samplers = in.Count(NUM_SAMPLERS);
    for (u32 i = 0; i < num_samplers; ++i) {
        auto& sampler = samplers.emplace_back();
        sampler.sharp_idx = in.Int<u32>();
        sampler.inline_sampler = Serialization::ReadWords<AmdGpu::Sampler>(in);
        sampler.is_inline_sampler = in.Bool();
        sampler.associated_image = in.U8(15);
        sampler.disable_aniso = in.Bool();
        if (!sampler.is_inline_sampler && sampler.inline_sampler != AmdGpu::Sampler{}) {
            in.Refuse();
        }
    }
    const u32 num_fmasks = in.Count(NUM_FMASKS);
    for (u32 i = 0; i < num_fmasks; ++i) {
        fmasks.emplace_back().sharp_idx = in.Int<u32>();
    }
    ud_mask.mask = in.Int<u32>();
    fetch_shader_sgpr_base = in.Int<u32>();
    pgm_hash = in.Int<u64>();
    tess_consts_dword_offset = in.Int<s32>();
    tess_consts_ptr_base = static_cast<IR::ScalarReg>(in.Int<u32>());
    stage = static_cast<Stage>(in.U32(static_cast<u32>(Stage::Compute)));
    l_stage = static_cast<LogicalStage>(in.U32(static_cast<u32>(LogicalStage::Compute)));
    mrt_mask = in.Int<u8>();
    has_fetch_shader = in.Bool();
    has_bitwise_xor = in.Bool();
    uses_dma = in.Bool();
    const u32 num_words = in.Count(static_cast<u32>(16_KB));
    flattened_ud_buf.resize(num_words);
    for (u32& word : flattened_ud_buf) {
        word = in.Int<u32>();
    }
    return in.Ok() && srt_info.Deserialize(ar);
}

void PersistentSrtInfo::Serialize(Serialization::Archive& ar) const {
    Serialization::Out out{ar};
    out.Int(flattened_bufsize_dw);
    out.Bool(walker_func_size != 0);
}

bool PersistentSrtInfo::Deserialize(Serialization::Archive& ar) {
    Serialization::In in{ar};
    flattened_bufsize_dw = in.Int<u32>();
    walker_func = nullptr;
    walker_func_size = in.Bool() ? 1 : 0;
    return in.Ok();
}

void Gcn::FetchShaderData::Serialize(Serialization::Archive& ar) const {
    Serialization::Out out{ar};
    Serialization::WriteFetchShader(out, *this);
}

bool Gcn::FetchShaderData::Deserialize(Serialization::Archive& ar) {
    Serialization::In in{ar};
    Serialization::ReadFetchShader(in, *this);
    return in.Ok();
}

void StageSpecialization::Serialize(Serialization::Archive& ar) const {
    Serialization::Out out{ar};
    Serialization::WriteBindings(out, start);
    Serialization::WriteRuntimeInfo(out, runtime_info);

    std::array<u64, MaxStageResources / 64> words{};
    for (size_t i = 0; i < MaxStageResources; ++i) {
        if (bitset.test(i)) {
            words[i / 64] |= u64{1} << (i % 64);
        }
    }
    for (const u64 word : words) {
        out.Int(word);
    }

    out.Bool(fetch_shader_data.has_value());
    if (fetch_shader_data) {
        Serialization::WriteFetchShader(out, *fetch_shader_data);
    }

    out.Count(vs_attribs.size());
    for (const auto& attrib : vs_attribs) {
        out.Int(attrib.divisor);
        out.U8(attrib.num_class);
        Serialization::WriteMapping(out, attrib.dst_select);
    }
    out.Count(buffers.size());
    for (const auto& buffer : buffers) {
        out.U32(buffer.stride);
        out.Bool(buffer.is_storage);
        out.Bool(buffer.is_formatted);
        out.Bool(buffer.swizzle_enable);
        out.U8(buffer.data_format);
        out.U8(buffer.num_format);
        out.U8(buffer.index_stride);
        out.U8(buffer.element_size);
        Serialization::WriteMapping(out, buffer.dst_select);
        out.U32(buffer.num_conversion);
    }
    out.Count(images.size());
    for (const auto& image : images) {
        out.U32(image.type);
        out.Bool(image.is_1d_hosted_as_2d);
        out.Bool(image.is_integer);
        out.Bool(image.is_storage);
        out.Bool(image.is_cube);
        out.Bool(image.is_srgb);
        Serialization::WriteMapping(out, image.dst_select);
        out.U32(image.num_conversion);
        out.Int(image.num_bindings);
    }
    out.Count(fmasks.size());
    for (const auto& fmask : fmasks) {
        out.Int(fmask.width);
        out.Int(fmask.height);
    }
    out.Count(samplers.size());
    for (const auto& sampler : samplers) {
        out.Bool(sampler.force_unnormalized);
        out.Bool(sampler.force_degamma);
    }
}

bool StageSpecialization::Deserialize(Serialization::Archive& ar) {
    Serialization::In in{ar};
    start = Serialization::ReadBindings(in);
    Serialization::ReadRuntimeInfo(in, runtime_info);

    bitset.reset();
    for (size_t word = 0; word < MaxStageResources / 64; ++word) {
        const u64 bits = in.Int<u64>();
        for (size_t i = 0; i < 64; ++i) {
            bitset.set(word * 64 + i, ((bits >> i) & 1) != 0);
        }
    }

    fetch_shader_data.reset();
    if (in.Bool()) {
        Serialization::ReadFetchShader(in, fetch_shader_data.emplace());
    }

    vs_attribs.clear();
    const u32 num_attribs = in.Count(IR::NumParams);
    for (u32 i = 0; i < num_attribs; ++i) {
        auto& attrib = vs_attribs.emplace_back();
        attrib.divisor = in.Int<u32>();
        attrib.num_class = static_cast<AmdGpu::NumberClass>(in.Int<u8>());
        attrib.dst_select = Serialization::ReadMapping(in);
        if (!magic_enum::enum_contains(attrib.num_class)) {
            in.Refuse();
        }
    }
    buffers.clear();
    const u32 num_buffers = in.Count(NUM_BUFFERS);
    for (u32 i = 0; i < num_buffers; ++i) {
        auto& buffer = buffers.emplace_back();
        buffer.stride = in.U32(0x3FFF);
        buffer.is_storage = in.Bool();
        buffer.is_formatted = in.Bool();
        buffer.swizzle_enable = in.Bool();
        buffer.data_format = in.U8(63);
        buffer.num_format = in.U8(15);
        buffer.index_stride = in.U8(3);
        buffer.element_size = in.U8(3);
        buffer.dst_select = Serialization::ReadMapping(in);
        buffer.num_conversion = in.Named<AmdGpu::NumberConversion>();
    }
    images.clear();
    const u32 num_images = in.Count(NUM_IMAGES);
    for (u32 i = 0; i < num_images; ++i) {
        auto& image = images.emplace_back();
        image.type = in.Named<AmdGpu::ImageType>();
        image.is_1d_hosted_as_2d = in.Bool();
        image.is_integer = in.Bool();
        image.is_storage = in.Bool();
        image.is_cube = in.Bool();
        image.is_srgb = in.Bool();
        image.dst_select = Serialization::ReadMapping(in);
        image.num_conversion = in.Named<AmdGpu::NumberConversion>();
        image.num_bindings = in.Int<u32>();
    }
    fmasks.clear();
    const u32 num_fmasks = in.Count(NUM_FMASKS);
    for (u32 i = 0; i < num_fmasks; ++i) {
        auto& fmask = fmasks.emplace_back();
        fmask.width = in.Int<u32>();
        fmask.height = in.Int<u32>();
    }
    samplers.clear();
    const u32 num_samplers = in.Count(NUM_SAMPLERS);
    for (u32 i = 0; i < num_samplers; ++i) {
        auto& sampler = samplers.emplace_back();
        sampler.force_unnormalized = in.Bool();
        sampler.force_degamma = in.Bool();
    }
    return in.Ok();
}

} // namespace Shader
