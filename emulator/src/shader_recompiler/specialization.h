// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <bitset>

#include "common/types.h"
#include "shader_recompiler/backend/bindings.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "shader_recompiler/info.h"
#include "shader_recompiler/profile.h"

namespace Shader {

struct VsAttribSpecialization {
    u32 divisor{};
    AmdGpu::NumberClass num_class{};
    AmdGpu::CompMapping dst_select{};
    AmdGpu::NumberConversion num_conversion{};

    bool operator==(const VsAttribSpecialization&) const = default;
};

struct BufferSpecialization {
    u32 stride : 14;
    u32 is_storage : 1;
    u32 is_formatted : 1;
    u32 swizzle_enable : 1;
    u32 data_format : 6;
    u32 num_format : 4;
    u32 index_stride : 2;
    u32 element_size : 2;
    AmdGpu::CompMapping dst_select{};
    AmdGpu::NumberConversion num_conversion{};

    bool operator==(const BufferSpecialization& other) const {
        return stride == other.stride && is_storage == other.is_storage &&
               is_formatted == other.is_formatted && swizzle_enable == other.swizzle_enable &&
               (!is_formatted ||
                (data_format == other.data_format && num_format == other.num_format &&
                 dst_select == other.dst_select && num_conversion == other.num_conversion)) &&
               (!swizzle_enable ||
                (index_stride == other.index_stride && element_size == other.element_size));
    }
};

struct ImageSpecialization {
    AmdGpu::ImageType type = AmdGpu::ImageType::Color2D;
    bool is_1d_hosted_as_2d = false;
    bool is_integer = false;
    bool is_storage = false;
    bool is_cube = false;
    bool is_srgb = false;
    AmdGpu::CompMapping dst_select{};
    AmdGpu::NumberConversion num_conversion{};
    // FIXME any pipeline cache changes needed?
    u32 num_bindings = 0;

    bool operator==(const ImageSpecialization&) const = default;
};

struct FMaskSpecialization {
    u32 width;
    u32 height;

    bool operator==(const FMaskSpecialization&) const = default;
};

struct SamplerSpecialization {
    u8 force_unnormalized : 1;
    u8 force_degamma : 1;

    bool operator==(const SamplerSpecialization&) const = default;
};

/**
 * Alongside runtime information, this structure also checks bound resources
 * for compatibility. Can be used as a key for storing shader permutations.
 * Is separate from runtime information, because resource layout can only be deduced
 * after the first compilation of a module.
 */
struct StageSpecialization {
    static constexpr size_t MaxStageResources = 128;

    const Info* info{};
    RuntimeInfo runtime_info{};
    std::bitset<MaxStageResources> bitset{};
    std::optional<Gcn::FetchShaderData> fetch_shader_data{};
    boost::container::small_vector<VsAttribSpecialization, 32> vs_attribs;
    boost::container::small_vector<BufferSpecialization, 16> buffers;
    boost::container::small_vector<ImageSpecialization, 16> images;
    boost::container::small_vector<FMaskSpecialization, 8> fmasks;
    boost::container::small_vector<SamplerSpecialization, 16> samplers;
    Backend::Bindings start{};

    StageSpecialization() = default;
    StageSpecialization(const Info& info_, RuntimeInfo runtime_info_, const Profile& profile_,
                        Backend::Bindings start_)
        : info{&info_}, runtime_info{runtime_info_}, start{start_} {
        fetch_shader_data = Gcn::ParseFetchShader(info_);
        // The length of the fetch shader's code is not in the translation.
        if (fetch_shader_data) {
            fetch_shader_data->size = 0;
        }
        // The translation reads only the render targets the program exports to (and the first,
        // for dual source blending), as long as CB_SHADER_MASK does not move them.
        if (info_.stage == Stage::Fragment && runtime_info.fs_info.cb_shader_mask == 0) {
            auto& fs = runtime_info.fs_info;
            for (u32 i = 0; i < MaxColorBuffers; ++i) {
                if (((info_.exported_targets >> i) & 1) == 0 &&
                    !(fs.dual_source_blending && i == 0)) {
                    fs.color_buffers[i] = {};
                }
            }
        }
        if (info_.stage == Stage::Vertex && fetch_shader_data) {
            // Specialize shader on VS input number types to follow spec.
            ForEachSharp(vs_attribs, fetch_shader_data->attributes,
                         [this](auto& spec, const auto& desc, AmdGpu::Buffer sharp) {
                             using InstanceIdType = Shader::Gcn::VertexAttribute::InstanceIdType;
                             if (const auto step_rate = desc.GetStepRate();
                                 step_rate != InstanceIdType::None) {
                                 spec.divisor = step_rate == InstanceIdType::OverStepRate0
                                                    ? runtime_info.vs_info.step_rate_0
                                                    : (step_rate == InstanceIdType::OverStepRate1
                                                           ? runtime_info.vs_info.step_rate_1
                                                           : 1);
                             }
                             // The input is declared with the format's number class, and
                             // converted as the V# says, with legacy vertex attributes too.
                             spec.num_class = AmdGpu::GetNumberClass(sharp.GetNumberFmt());
                             spec.dst_select = sharp.DstSelect();
                             spec.num_conversion = sharp.GetNumberConversion();
                         });
        }
        u32 binding{};
        ForEachSharp(binding, buffers, info->buffers,
                     [](auto& spec, const auto& desc, AmdGpu::Buffer sharp) {
                         // The stride is in the code only of a buffer that is indexed.
                         spec.stride = desc.is_indexed || sharp.swizzle_enable ||
                                               sharp.add_tid_enable
                                           ? sharp.GetStride()
                                           : 0;
                         spec.is_storage = desc.IsStorage(sharp);
                         spec.is_formatted = desc.is_formatted;
                         spec.swizzle_enable = sharp.swizzle_enable;
                         if (spec.is_formatted) {
                             spec.data_format = static_cast<u32>(sharp.GetDataFmt());
                             spec.num_format = static_cast<u32>(sharp.GetNumberFmt());
                             spec.dst_select = sharp.DstSelect();
                             spec.num_conversion = sharp.GetNumberConversion();
                         }
                         if (spec.swizzle_enable) {
                             spec.index_stride = sharp.index_stride;
                             spec.element_size = sharp.element_size;
                         }
                     });
        ForEachSharp(binding, images, info->images,
                     [&](auto& spec, const auto& desc, AmdGpu::Image sharp) {
                         spec.type = desc.GetHostViewType(sharp);
                         spec.is_1d_hosted_as_2d = desc.Is1DHostedAs2D(sharp);
                         spec.is_integer = AmdGpu::IsInteger(sharp.GetNumberFmt());
                         spec.is_storage = desc.is_written;
                         spec.is_cube = sharp.IsCube();
                         if (spec.is_storage) {
                             spec.dst_select = sharp.DstSelect();
                         } else {
                             spec.is_srgb = sharp.GetNumberFmt() == AmdGpu::NumberFormat::Srgb;
                         }
                         spec.num_conversion = sharp.GetNumberConversion();
                         spec.num_bindings = desc.NumBindings(*info);
                     });
        ForEachSharp(binding, fmasks, info->fmasks,
                     [](auto& spec, const auto& desc, AmdGpu::Image sharp) {
                         spec.width = sharp.width;
                         spec.height = sharp.height;
                     });
        ForEachSharp(samplers, info->samplers,
                     [](auto& spec, const auto& desc, AmdGpu::Sampler sharp) {
                         spec.force_unnormalized = sharp.force_unnormalized;
                         spec.force_degamma = sharp.force_degamma;
                     });
        // A texture's sRGB number format reaches the SPIR-V only through a sampler that forces
        // degamma, which converts what it samples unless the texture is sRGB: without one, an
        // sRGB texture and a linear one give the same code.
        if (std::ranges::none_of(samplers, [](const auto& spec) { return spec.force_degamma; })) {
            for (auto& spec : images) {
                spec.is_srgb = false;
            }
        }

        // Initialize runtime_info fields that rely on analysis in tessellation passes
        if (info->l_stage == LogicalStage::TessellationControl ||
            info->l_stage == LogicalStage::TessellationEval) {
            TessellationDataConstantBuffer tess_constants{};
            info->ReadTessConstantBuffer(tess_constants);
            runtime_info.InitFromTessConstants(tess_constants);
        }
    }

    void ForEachSharp(auto& spec_list, auto& desc_list, auto&& func) {
        for (const auto& desc : desc_list) {
            auto& spec = spec_list.emplace_back();
            const auto sharp = desc.GetSharp(*info);
            if (!sharp) {
                continue;
            }
            func(spec, desc, sharp);
        }
    }

    void ForEachSharp(u32& binding, auto& spec_list, auto& desc_list, auto&& func) {
        for (const auto& desc : desc_list) {
            auto& spec = spec_list.emplace_back();
            const auto sharp = desc.GetSharp(*info);
            if (!sharp) {
                binding++;
                continue;
            }
            bitset.set(binding++);
            func(spec, desc, sharp);
        }
    }

    [[nodiscard]] bool Valid() const {
        return info != nullptr;
    }

    bool operator==(const StageSpecialization& other) const {
        if (!Valid()) {
            return false;
        }

        // The lists below are indexed by this one's sizes.
        if (buffers.size() != other.buffers.size() || images.size() != other.images.size() ||
            samplers.size() != other.samplers.size()) {
            return false;
        }

        if (vs_attribs != other.vs_attribs) {
            return false;
        }

        if (runtime_info != other.runtime_info) {
            return false;
        }

        if (fetch_shader_data != other.fetch_shader_data) {
            return false;
        }

        if (fmasks != other.fmasks) {
            return false;
        }

        // For VS which only generates geometry and doesn't have any inputs, its start
        // bindings still may change as they depend on previously processed FS. The check below
        // handles this case and prevents generation of redundant permutations. This is also safe
        // for other types of shaders with no bindings.
        // The user data it pushes still start where its start says.
        if (bitset.none() && other.bitset.none()) {
            return info->ud_mask.mask == 0 || start.user_data == other.start.user_data;
        }

        if (start != other.start) {
            return false;
        }

        u32 binding{};
        for (u32 i = 0; i < buffers.size(); i++) {
            if (other.bitset[binding++] && buffers[i] != other.buffers[i]) {
                return false;
            }
        }
        for (u32 i = 0; i < images.size(); i++) {
            if (other.bitset[binding++] && images[i] != other.images[i]) {
                return false;
            }
        }

        for (u32 i = 0; i < samplers.size(); i++) {
            if (samplers[i] != other.samplers[i]) {
                return false;
            }
        }
        return true;
    }

    void Serialize(Serialization::Archive& ar) const;
    bool Deserialize(Serialization::Archive& ar);
};

/// Everything the constructor above reads to make the specialization of a stage, other than
/// the runtime information and the bindings it starts at, as plain words: the fetch shader, the
/// instance step rates, and every V#, T# and S# as it is in the title's data, less what a
/// specialization does not go by and what differs from one mesh or texture to the next:
///  - where a resource lies in memory (only whether a texture has an address at all counts);
///  - how many records a buffer has (only whether it has any);
///  - a texture's width, pitch and lowest level of detail; and, unless it is a 1D texture
///    (which may be bound as a 2D one, depending on these) or is bound once for every mip
///    level, its height and its mip levels.
/// Two draws of a program that give the same words here, with the same runtime information
/// and start, have equal specializations: then the permutation found for the first is the
/// one for the second, and the specialization need not be made to find it. This reads more
/// than the constructor goes by, never less: what is left out here must be something neither
/// the constructor nor what it calls on a V# or T# reads. Not for the tessellation stages,
/// whose specialization also reads a constant buffer.
using SpecializationSource = boost::container::small_vector<u64, 192>;

/// A V# less what neither a specialization nor the translation goes by: where the buffer lies,
/// and how many records it has (only whether it has any).
inline AmdGpu::Buffer SpecializedBuffer(AmdGpu::Buffer sharp) {
    sharp.base_address = 0;
    sharp.num_records = sharp.num_records != 0 ? 1 : 0;
    return sharp;
}

/// A T# less the same (see SpecializationSource); sized when the texture is bound once for
/// every mip level.
inline AmdGpu::Image SpecializedImage(AmdGpu::Image sharp, bool sized) {
    sharp.base_address = sharp.base_address != 0 ? 1 : 0;
    sharp.min_lod = 0;
    sharp.width = 0;
    sharp.pitch = 0;
    if (!sized && static_cast<AmdGpu::ImageType>(sharp.type) != AmdGpu::ImageType::Color1D) {
        sharp.height = 0;
        sharp.base_level = 0;
        sharp.last_level = 0;
    }
    return sharp;
}

/// With pinned, what a permutation imported from a shader list is matched on besides its
/// specialization: all that the translation reads of the title's data, which the specialization
/// does not all go by (the vertex inputs' V#s of any stage, a texture's format...), as far as
/// the translation reads it; not the fetch shader's identity (the specialization compares its
/// data), and the user data registers of a program that takes a GDS address from one.
inline void CollectSpecializationSource(const Info& info, const RuntimeInfo& runtime_info,
                                        SpecializationSource& out, bool pinned = false) {
    const auto add_buffer = [&out](AmdGpu::Buffer sharp) {
        sharp = SpecializedBuffer(sharp);
        std::array<u64, 2> words;
        std::memcpy(words.data(), &sharp, sizeof(words));
        out.insert(out.end(), words.begin(), words.end());
    };
    const auto add_image = [&out](AmdGpu::Image sharp, bool sized) {
        sharp = SpecializedImage(sharp, sized);
        std::array<u64, 4> words;
        std::memcpy(words.data(), &sharp, sizeof(words));
        out.insert(out.end(), words.begin(), words.end());
    };
    out.clear();
    if (info.has_fetch_shader) {
        const auto fetch = Gcn::FindFetchShader(info);
        if (!pinned) {
            out.push_back(reinterpret_cast<u64>(fetch.data));
            out.push_back(fetch.serial);
        }
        if (info.stage == Stage::Vertex) {
            out.push_back(u64{runtime_info.vs_info.step_rate_0} << 32 |
                          runtime_info.vs_info.step_rate_1);
        }
        if (info.stage == Stage::Vertex || pinned) {
            for (const auto& attrib : fetch.data->attributes) {
                add_buffer(info.ReadUdReg<AmdGpu::Buffer>(attrib.sgpr_base, attrib.dword_offset));
            }
        }
    }
    for (const auto& desc : info.buffers) {
        if (!desc.inline_cbuf) {
            add_buffer(info.ReadUdSharp<AmdGpu::Buffer>(desc.sharp_idx));
        }
    }
    for (const auto& desc : info.images) {
        const bool every_mip = desc.mip_fallback_mode == MipStorageFallbackMode::DynamicIndex;
        if (desc.is_r128) {
            AmdGpu::Image sharp{};
            const auto half = info.ReadUdSharp<u128>(desc.sharp_idx);
            std::memcpy(&sharp, &half, sizeof(half));
            add_image(sharp, every_mip);
        } else {
            add_image(info.ReadUdSharp<AmdGpu::Image>(desc.sharp_idx), every_mip);
        }
    }
    for (const auto& desc : info.fmasks) {
        // Of these the width and the height are what counts.
        auto sharp = info.ReadUdSharp<AmdGpu::Image>(desc.sharp_idx);
        out.push_back(u64{sharp.width} << 32 | sharp.height);
        add_image(sharp, true);
    }
    for (const auto& desc : info.samplers) {
        if (!desc.is_inline_sampler) {
            const auto sharp = info.ReadUdSharp<std::array<u64, 2>>(desc.sharp_idx);
            out.push_back(sharp[0]);
            out.push_back(sharp[1]);
        }
    }
    if (pinned && std::ranges::any_of(info.buffers, [](const auto& desc) {
            return desc.buffer_type == BufferType::GdsBuffer;
        })) {
        for (size_t i = 0; i < NUM_USER_DATA_REGS && i < info.user_data.size(); ++i) {
            out.push_back(info.user_data[i]);
        }
    }
}

} // namespace Shader
