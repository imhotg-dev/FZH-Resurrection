// SPDX-FileCopyrightText: Copyright 2025 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <span>
#include <string>
#include "common/hash.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"

namespace Vulkan {

void RegisterPipelineData(const ComputePipelineKey& key,
                          ComputePipeline::SerializationSupport& sdata);
void RegisterPipelineData(const GraphicsPipelineKey& key, u64 hash,
                          GraphicsPipeline::SerializationSupport& sdata);
/// What a permutation of a program is known by in the cache and in pipeline keys: its
/// specialization as it is saved and its SPIR-V. The same on every PC with the same GPU profile
/// and in every session, whatever order the permutations were made in.
u64 PermutationVariant(const Shader::StageSpecialization& spec, std::span<const u32> spv);
inline u64 PermutationHash(u64 pgm_hash, u64 variant) {
    return HashCombine(pgm_hash, variant);
}
/// The name of the permutation's .spv.
std::string ShaderBinaryName(u64 pgm_hash, u64 variant);

/// runtime_info_translated: the specialization's runtime information is the one the translation
/// left (it may change it), not the one it was given.
void RegisterShaderMeta(const Shader::Info& info,
                        const std::optional<Shader::Gcn::FetchShaderData>& fetch_shader_data,
                        const Shader::StageSpecialization& spec, u64 variant,
                        bool runtime_info_translated);
/// The meta RegisterShaderMeta saves. It reads the vertex inputs' V#s from the title's memory.
std::vector<u8> MakeShaderMeta(const Shader::Info& info,
                               const std::optional<Shader::Gcn::FetchShaderData>& fetch_shader_data,
                               const Shader::StageSpecialization& spec, u64 variant,
                               bool runtime_info_translated);
void RegisterShaderBinary(std::vector<u32>&& spv, u64 pgm_hash, u64 variant);

/// A shader meta as RegisterShaderMeta saves it.
struct ShaderMeta {
    Shader::Info info;
    Shader::StageSpecialization spec;
    u64 perm_hash{};
    u64 variant{};
    bool runtime_info_translated{};
    /// Merged from a shader list: matched to a draw only on all it was translated from
    /// (Program::Module::pinned).
    bool imported{};
    /// The V#s the translation reads through pointers in the user data, when the meta has them
    /// (saved since they are kept).
    bool has_sharps{};
    std::vector<Shader::StoredSources::Sharp> sharps;
};

/// The meta as RegisterShaderMeta saves it, field by field: the same content gives the same
/// bytes on any PC.
std::vector<u8> SerializeShaderMeta(const ShaderMeta& meta);

/// The permutation hashes a pipeline key of this format names (its stages', or the compute
/// pipeline's), from its header only; none for another format.
std::vector<u64> PipelineKeyStageHashes(const std::vector<u8>& key);

/// Saved before the vertex inputs' V#s were kept: it cannot be rebuilt until they are read again.
bool LacksRebuildData(const ShaderMeta& meta);

/// False, with what is wrong in error, when the meta is of another version, or does not hold what
/// a meta holds, all within the bounds of what it was made from, written as SerializeShaderMeta
/// writes it. The specialization's info is left null.
bool LoadShaderMeta(const std::vector<u8>& blob, ShaderMeta& meta, const char** error = nullptr);

/// The runtime information the stage was translated with (and the pipeline built with): that of
/// the specialization, less what the translation added to it.
Shader::RuntimeInfo GivenRuntimeInfo(const ShaderMeta& meta);

/// The resources and what the pipeline is laid out from are the same in both (one a program's
/// translation, the other a meta's or another translation's).
bool SameResources(const Shader::Info& lhs, const Shader::InfoPersistent& rhs);

/// Every field of the two equal (as they are saved), for permutations that may come from a pack.
bool SameSpecialization(const Shader::StageSpecialization& lhs,
                        const Shader::StageSpecialization& rhs);

/// What a stored permutation is looked up by: its specialization as it is saved.
u64 SpecializationKey(const Shader::StageSpecialization& spec);

/// The versions of the cache's formats, as one number.
u64 CacheFormatIdentity();

/// The fields in which two specializations of a program differ.
void SpecializationDifferences(const Shader::StageSpecialization& a,
                               const Shader::StageSpecialization& b,
                               boost::container::small_vector<std::string_view, 8>& out);

} // namespace Vulkan
