// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_set>

#include "common/assert_scope.h"
#include "common/elf_info.h"
#include "common/hash.h"
#include "common/path_util.h"
#include "common/thread.h"
#include "core/emulator_settings.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/recompiler.h"
#include "video_core/cache_storage.h"
#include "video_core/game_shader_index.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"

namespace Vulkan {

namespace {

using IndexType = VideoCore::GameShaderIndex::Type;

IndexType IndexTypeOf(Shader::Stage stage) {
    switch (stage) {
    case Shader::Stage::Fragment:
        return IndexType::Pixel;
    case Shader::Stage::Vertex:
        return IndexType::Vertex;
    case Shader::Stage::Geometry:
        return IndexType::Geometry;
    case Shader::Stage::Export:
        return IndexType::Export;
    case Shader::Stage::Hull:
        return IndexType::Hull;
    case Shader::Stage::Local:
        return IndexType::Local;
    case Shader::Stage::Compute:
    default:
        return IndexType::Compute;
    }
}

} // namespace

// The pipeline built for the rebuilt SPIR-V is laid out from the meta's info, which is kept in
// the cache and used for every draw with the program: the translation must have found all of
// it as it is, else (a meta made with another profile, or not by the emulator) the two disagree.
bool SameResources(const Shader::Info& lhs, const Shader::InfoPersistent& rhs) {
    const auto same_buffer = [](const Shader::BufferResource& a, const Shader::BufferResource& b) {
        return a.sharp_idx == b.sharp_idx && a.used_types == b.used_types &&
               a.inline_cbuf == b.inline_cbuf && a.buffer_type == b.buffer_type &&
               a.instance_attrib == b.instance_attrib && a.is_written == b.is_written &&
               a.is_formatted == b.is_formatted && a.used_as_readconst == b.used_as_readconst;
    };
    const auto same_image = [](const Shader::ImageResource& a, const Shader::ImageResource& b) {
        return a.sharp_idx == b.sharp_idx && a.is_depth == b.is_depth &&
               a.is_atomic == b.is_atomic && a.is_array == b.is_array &&
               a.is_written == b.is_written && a.is_r128 == b.is_r128 &&
               a.mip_fallback_mode == b.mip_fallback_mode &&
               a.constant_mip_index == b.constant_mip_index;
    };
    const auto same_sampler = [](const Shader::SamplerResource& a,
                                 const Shader::SamplerResource& b) {
        return a.is_inline_sampler == b.is_inline_sampler &&
               (a.is_inline_sampler ? a.inline_sampler == b.inline_sampler
                                    : a.sharp_idx == b.sharp_idx) &&
               a.associated_image == b.associated_image && a.disable_aniso == b.disable_aniso;
    };
    const auto same_fmask = [](const Shader::FMaskResource& a, const Shader::FMaskResource& b) {
        return a.sharp_idx == b.sharp_idx;
    };
    return std::ranges::equal(lhs.buffers, rhs.buffers, same_buffer) &&
           std::ranges::equal(lhs.images, rhs.images, same_image) &&
           std::ranges::equal(lhs.samplers, rhs.samplers, same_sampler) &&
           std::ranges::equal(lhs.fmasks, rhs.fmasks, same_fmask) &&
           lhs.ud_mask.mask == rhs.ud_mask.mask && lhs.mrt_mask == rhs.mrt_mask &&
           lhs.has_fetch_shader == rhs.has_fetch_shader && lhs.uses_dma == rhs.uses_dma &&
           lhs.has_bitwise_xor == rhs.has_bitwise_xor &&
           lhs.tess_consts_dword_offset == rhs.tess_consts_dword_offset &&
           lhs.tess_consts_ptr_base == rhs.tess_consts_ptr_base &&
           (!lhs.has_fetch_shader || lhs.fetch_shader_sgpr_base == rhs.fetch_shader_sgpr_base);
}

bool PipelineCache::OpenGameShaderIndex(const std::function<void(u64, u64)>& progress) {
    if (!game_shaders_tried) {
        game_shaders_tried = true;
        const auto& elf = Common::ElfInfo::Instance();
        const auto index_path = Common::FS::GetUserPath(Common::FS::PathType::CacheDir) /
                                fmt::format("{}.shaderindex", elf.GameSerial());
        auto index = std::make_unique<VideoCore::GameShaderIndex>();
        if (index->Open(elf.GetGameFolder(), index_path, progress)) {
            game_shaders = std::move(index);
        }
    }
    return game_shaders != nullptr;
}

std::optional<PipelineCache::RebuiltShader> PipelineCache::RebuildShader(
    const std::vector<u8>& meta_blob, Shader::Pools& pools, bool pack, bool walker_only,
    std::string& error) const {
    ShaderMeta meta{};
    if (!LoadShaderMeta(meta_blob, meta)) {
        error = "its meta is not one this version reads";
        return std::nullopt;
    }
    const auto& kept = meta.info;
    const auto code = game_shaders->Find(kept.pgm_hash, IndexTypeOf(kept.stage), pack);
    if (!code) {
        error = "the program is not in the game's files";
        return std::nullopt;
    }
    const auto& fetch = meta.spec.fetch_shader_data;
    if (LacksRebuildData(meta) && !walker_only) {
        error = "its meta was saved before the vertex inputs' V#s were kept";
        return std::nullopt;
    }
    if (kept.flattened_ud_buf.size() < Shader::NUM_USER_DATA_REGS) {
        error = "its meta has no user data";
        return std::nullopt;
    }

    Shader::StoredSources sources{};
    std::copy_n(kept.flattened_ud_buf.begin(), Shader::NUM_USER_DATA_REGS,
                sources.user_data.begin());
    sources.flattened_ud_buf = kept.flattened_ud_buf;
    sources.fetch_shader = fetch ? &*fetch : nullptr;
    sources.sharps = meta.sharps;
    if (walker_only && fetch) {
        // The SRT walker follows from the program's code alone: the vertex inputs' V#s, which the
        // meta lacks, are given as any that translate, and what the translation makes of them is
        // not kept.
        AmdGpu::Buffer placeholder{};
        placeholder.stride = 16;
        placeholder.num_records = 1;
        placeholder.dst_sel_x = 4;
        placeholder.dst_sel_y = 5;
        placeholder.dst_sel_z = 6;
        placeholder.dst_sel_w = 7;
        placeholder.data_format = static_cast<u32>(AmdGpu::DataFormat::Format32_32_32_32);
        placeholder.num_format = static_cast<u32>(AmdGpu::NumberFormat::Float);
        sources.sharps.clear();
        for (const auto& attrib : fetch->attributes) {
            sources.sharps.push_back({attrib.sgpr_base, attrib.dword_offset, placeholder});
        }
    }

    auto runtime_info = GivenRuntimeInfo(meta);
    std::optional<std::vector<u32>> copy_code;
    if (kept.stage == Shader::Stage::Geometry) {
        copy_code = game_shaders->Find(runtime_info.gs_info.vs_copy_hash, IndexType::VertexCopy,
                                       pack);
        if (!copy_code) {
            error = "its copy shader is not in the game's files";
            return std::nullopt;
        }
        runtime_info.gs_info.vs_copy = *copy_code;
    }

    const Common::ThrowOnAssert throw_on_assert;
    try {
        const Shader::ShaderParams params{
            .user_data = sources.user_data,
            .code = *code,
            .hash = kept.pgm_hash,
        };
        Shader::Info info{kept.stage, kept.l_stage, params};
        info.stored = &sources;
        auto binding = meta.spec.start;
        const auto program =
            Shader::TranslateProgram(params.code, pools, info, runtime_info, profile);
        auto spv = Shader::Backend::SPIRV::EmitSPIRV(profile, runtime_info, program, binding);
        if (info.srt_info.flattened_bufsize_dw != kept.srt_info.flattened_bufsize_dw ||
            !SameResources(info, kept) ||
            (info.srt_info.walker_func_size != 0) != (kept.srt_info.walker_func_size != 0)) {
            error = "translated here, it does not use the resources its meta has";
            return std::nullopt;
        }
        if (walker_only) {
            return RebuiltShader{{}, info.srt_info, {}, {}};
        }

        // Everything else of the meta is made again from the translation and what the meta
        // kept of the title's memory (as GetProgram makes it), and must be what the meta says.
        ShaderMeta derived{};
        derived.info = info;
        derived.spec = Shader::StageSpecialization(
            info, meta.runtime_info_translated ? runtime_info : GivenRuntimeInfo(meta), profile,
            meta.spec.start);
        derived.perm_hash = meta.perm_hash;
        derived.perm_idx = meta.perm_idx;
        derived.runtime_info_translated = meta.runtime_info_translated;
        derived.imported = meta.imported;
        derived.has_sharps = true;
        if (const auto& fetch_data = derived.spec.fetch_shader_data) {
            for (const auto& attrib : fetch_data->attributes) {
                derived.sharps.push_back(
                    {attrib.sgpr_base, attrib.dword_offset,
                     info.ReadUdReg<AmdGpu::Buffer>(attrib.sgpr_base, attrib.dword_offset)});
            }
        }
        // But for what depends on this GPU's profile, which is taken from here.
        if (meta.spec.vs_attribs.size() == derived.spec.vs_attribs.size()) {
            for (size_t i = 0; i < meta.spec.vs_attribs.size(); ++i) {
                meta.spec.vs_attribs[i].num_class = derived.spec.vs_attribs[i].num_class;
            }
        }
        auto derived_blob = SerializeShaderMeta(derived);
        if (SerializeShaderMeta(meta) != derived_blob) {
            error = "translated here, it is not what its meta says";
            return std::nullopt;
        }
        return RebuiltShader{std::move(spv), info.srt_info, {}, std::move(derived_blob)};
    } catch (const std::exception& ex) {
        error = fmt::format("its translation failed: {}", ex.what());
        return std::nullopt;
    }
}

PipelineCache::RebuildCounts PipelineCache::RebuildShaders(const std::filesystem::path* pack,
                                                           size_t progress_after) {
    RebuildCounts counts{};
    rebuilt_shaders.clear();
    rebuilt_walkers.clear();
    auto& db = Storage::DataBase::Instance();
    if (!pack && EmulatorSettings.IsPipelineCacheArchived()) {
        return counts;
    }

    struct Job {
        std::string name;
        std::vector<u8> meta;
        u64 perm_hash{};
        u64 pgm_hash{};
        bool spv_missing{};
        bool forced{};
        bool walker_only{};
        std::optional<RebuiltShader> result;
        std::string error;
    };
    std::vector<Job> jobs;
    std::unordered_set<std::string> names;
    std::map<std::string, size_t> failures;

    // Of a pack, only the permutations its keys name are rebuilt, each of a program the game's
    // files have as that stage, and no more of them than MaxPackEntries and MaxPackMetaBytes.
    std::unordered_set<u64> referenced;
    size_t pack_meta_bytes{};
    bool index_built = false;
    if (pack) {
        Storage::ForEachBlob(*pack, Storage::BlobType::PipelineKey, [&](std::vector<u8>&& key) {
            for (const u64 hash : PipelineKeyStageHashes(key)) {
                referenced.insert(hash);
            }
        });
        const size_t estimate = std::max<size_t>(referenced.size(), 1);
        counts.have_index = OpenGameShaderIndex([&](u64 done, u64 total) {
            LOG_INFO(Render, "Indexing game shaders {}/{}", done, total);
            index_built = true;
            LOG_INFO(Render, "Importing shader pack {}/{}", done * estimate / total,
                     2 * estimate + progress_after);
        });
        if (!counts.have_index) {
            return counts;
        }
    }

    // Of the cache: what has no .spv, what MigrateCache converted, and a permutation of each
    // program with an SRT walker, which is only ever made by translating the program.
    std::unordered_set<u64> walker_programs;
    std::unordered_map<u64, Job> walker_candidates;
    const auto consider = [&](std::vector<u8>&& blob) {
        ShaderMeta meta{};
        const char* error{};
        if (!LoadShaderMeta(blob, meta, &error)) {
            if (pack) {
                ++pack_rejects.metas;
                ReportPackReject("a shader meta", error);
            }
            return;
        }
        const u64 pgm_hash = meta.info.pgm_hash;
        auto name = fmt::format("{:#018x}_{}", pgm_hash, meta.perm_idx);
        if (pack) {
            if (!referenced.contains(meta.perm_hash) || names.contains(name)) {
                return;
            }
            if (!game_shaders->Has(pgm_hash, IndexTypeOf(meta.info.stage), true)) {
                ++failures["the program is not in the game's files"];
                return;
            }
            if (jobs.size() >= MaxPackEntries || blob.size() > MaxPackMetaBytes - pack_meta_bytes) {
                ++pack_rejects.metas;
                ReportPackReject("a shader meta", "the pack has more shaders than are rebuilt");
                return;
            }
            // A permutation the cache has already: loading the pack takes the cache's.
            if (const auto it = program_cache.find(pgm_hash); it != program_cache.end()) {
                meta.spec.info = &it->second->info;
                if (std::ranges::any_of(it->second->modules, [&](const Program::Module& m) {
                        return m.spec.Valid() && SameSpecialization(m.spec, meta.spec);
                    })) {
                    return;
                }
            }
            pack_meta_bytes += blob.size();
            names.insert(name);
            jobs.push_back({.name = std::move(name),
                            .meta = std::move(blob),
                            .perm_hash = meta.perm_hash,
                            .pgm_hash = pgm_hash});
            return;
        }
        const bool spv_missing = !db.HasBlob(Storage::BlobType::ShaderBinary, name);
        const bool forced = forced_rebuild.contains(name);
        const bool has_walker = meta.info.srt_info.walker_func_size != 0;
        const bool needed = spv_missing || forced;
        if (needed && names.insert(name).second) {
            if (has_walker && !LacksRebuildData(meta)) {
                walker_programs.insert(pgm_hash);
            }
            jobs.push_back({.name = std::move(name),
                            .meta = std::move(blob),
                            .perm_hash = meta.perm_hash,
                            .pgm_hash = pgm_hash,
                            .spv_missing = spv_missing,
                            .forced = forced});
        } else if (has_walker && !needed) {
            // Of a meta with rebuild data if there is one: that rebuild checks everything.
            auto& candidate = walker_candidates[pgm_hash];
            if (candidate.meta.empty() || (candidate.walker_only && !LacksRebuildData(meta))) {
                candidate = {.name = std::move(name),
                             .meta = std::move(blob),
                             .perm_hash = meta.perm_hash,
                             .pgm_hash = pgm_hash,
                             .walker_only = LacksRebuildData(meta)};
            }
        }
    };
    if (pack) {
        Storage::ForEachBlob(*pack, Storage::BlobType::ShaderMeta, consider);
    } else {
        db.ForEachBlob(Storage::BlobType::ShaderMeta, consider);
    }
    counts.tried = jobs.size();
    for (auto& [pgm_hash, candidate] : walker_candidates) {
        if (!walker_programs.contains(pgm_hash) && names.insert(candidate.name).second) {
            counts.tried += candidate.walker_only ? 0 : 1;
            jobs.push_back(std::move(candidate));
        }
    }
    walker_candidates.clear();

    // A converted shader that cannot be rebuilt is not kept: its meta and .spv are removed, or
    // its .spv alone when the game's files were not read (it is rebuilt at a later start).
    size_t num_dropped{};
    const auto drop_converted = [&](const Job& job, bool keep_meta) {
        std::error_code ec;
        const auto& dir = db.GetPath();
        std::filesystem::remove(dir / (job.name + ".spv"), ec);
        if (!keep_meta) {
            std::filesystem::remove(dir / fmt::format("{:#018x}.meta", job.perm_hash), ec);
            ++num_dropped;
        }
    };

    if (jobs.empty()) {
        counts.have_index = true;
        for (const auto& [error, count] : failures) {
            LOG_WARNING(Render, "{} shaders cannot be rebuilt: {}", count, error);
        }
        return counts;
    }

    // The import's progress lines: the index (when it is made now), weighed as much as the
    // rebuild, the rebuild, then what comes after.
    const auto index_progress = [&](u64 done, u64 total) {
        LOG_INFO(Render, "Indexing game shaders {}/{}", done, total);
    };
    const auto start = std::chrono::steady_clock::now();
    if (!pack) {
        counts.have_index = OpenGameShaderIndex(index_progress);
    }
    if (!counts.have_index) {
        LOG_WARNING(Render, "{} shaders cannot be rebuilt: the game's files were not read",
                    jobs.size());
        for (const auto& job : jobs) {
            if (job.forced) {
                drop_converted(job, true);
            }
        }
        return counts;
    }
    const size_t progress_base = index_built ? std::max<size_t>(referenced.size(), 1) : 0;
    const size_t progress_total = progress_base + jobs.size() + progress_after;
    counts.progress = progress_base + jobs.size();

    const auto rebuild_start = std::chrono::steady_clock::now();
    const u32 num_threads =
        std::clamp<u32>(std::thread::hardware_concurrency(), 1, static_cast<u32>(jobs.size()));
    std::atomic<size_t> next_job{};
    std::atomic<size_t> done_jobs{};
    std::mutex progress_mutex;
    size_t reported_steps{};
    const auto work = [&] {
        Shader::Pools pools;
        while (true) {
            const size_t index = next_job++;
            if (index >= jobs.size()) {
                break;
            }
            auto& job = jobs[index];
            job.result = RebuildShader(job.meta, pools, pack != nullptr, job.walker_only, job.error);
            const size_t done = ++done_jobs;
            std::scoped_lock lk{progress_mutex};
            const size_t steps = done * 50 / jobs.size();
            if (steps > reported_steps) {
                reported_steps = steps;
                if (pack) {
                    LOG_INFO(Render, "Importing shader pack {}/{}", progress_base + done,
                             progress_total);
                } else {
                    LOG_INFO(Render, "Rebuilding shaders {}/{}", done, jobs.size());
                }
            }
        }
    };
    {
        std::vector<std::jthread> threads;
        for (u32 i = 0; i < num_threads; ++i) {
            threads.emplace_back(work);
        }
    }
    const auto end = std::chrono::steady_clock::now();

    size_t walkers_failed{};
    for (auto& job : jobs) {
        if (job.walker_only) {
            if (job.result) {
                rebuilt_walkers.try_emplace(job.pgm_hash, job.result->srt);
            } else {
                ++walkers_failed;
            }
            continue;
        }
        if (!job.result) {
            if (failures[job.error]++ < 4) {
                LOG_WARNING(Render, "Shader {} cannot be rebuilt: {}", job.name, job.error);
            }
            if (job.forced) {
                drop_converted(job, false);
            }
            continue;
        }
        ++counts.rebuilt;
        if (!pack) {
            // Of a shader rebuilt for its SRT walker, a .spv on disk that is not what the
            // rebuild gave (damaged) is put right.
            std::vector<u32> saved;
            if (!job.spv_missing && !job.forced) {
                db.Load(Storage::BlobType::ShaderBinary, job.name, saved);
            }
            if (saved != job.result->spv) {
                db.Save(Storage::BlobType::ShaderBinary, job.name,
                        std::vector<u32>{job.result->spv});
            }
        }
        if (job.result->srt.walker_func_size != 0) {
            rebuilt_walkers.try_emplace(job.pgm_hash, job.result->srt);
        }
        job.result->meta = std::move(job.meta);
        rebuilt_shaders.emplace(std::move(job.name), std::move(*job.result));
    }
    for (const auto& [error, count] : failures) {
        LOG_WARNING(Render, "{} shaders cannot be rebuilt: {}", count, error);
    }
    if (walkers_failed > 0) {
        LOG_WARNING(Render, "Shader cache: the SRT walkers of {} programs could not be made",
                    walkers_failed);
    }
    if (num_dropped > 0) {
        LOG_WARNING(Render, "Shader cache: {} converted shaders dropped: they could not be rebuilt",
                    num_dropped);
    }
    LOG_INFO(Render,
             "Rebuilt {} of {} shaders from the game's files in {:.1f} s ({:.1f} s on {} "
             "threads, {:.1f} s before)",
             counts.rebuilt, counts.tried, std::chrono::duration<double>(end - start).count(),
             std::chrono::duration<double>(end - rebuild_start).count(), num_threads,
             std::chrono::duration<double>(rebuild_start - start).count());
    return counts;
}

void PipelineCache::Backfill(Program& program, size_t perm_idx) {
    auto& permutation = program.modules[perm_idx];
    permutation.backfill = false;
    const u64 pgm_hash = program.info.pgm_hash;
    const u64 perm_hash = HashCombine(pgm_hash, perm_idx);
    BackfillJob job{
        .perm_hash = perm_hash,
        .spv_name = fmt::format("{:#018x}_{}", pgm_hash, perm_idx),
        .meta = MakeShaderMeta(program.info, permutation.spec.fetch_shader_data, permutation.spec,
                               perm_hash, perm_idx, permutation.runtime_info_translated),
    };
    {
        std::scoped_lock lk{backfill_mutex};
        backfill_queue.push_back(std::move(job));
        if (!backfill_thread.joinable()) {
            backfill_thread = std::jthread([this](std::stop_token stop) { BackfillThread(stop); });
        }
    }
    backfill_cv.notify_one();
}

void PipelineCache::Verify(Program& program, size_t perm_idx,
                           const Shader::SpecializationSource& source) {
    const auto& permutation = program.modules[perm_idx];
    const u64 pgm_hash = program.info.pgm_hash;
    const u64 perm_hash = HashCombine(pgm_hash, perm_idx);
    BackfillJob job{
        .perm_hash = perm_hash,
        .spv_name = fmt::format("{:#018x}_{}", pgm_hash, perm_idx),
        .meta = MakeShaderMeta(program.info, permutation.spec.fetch_shader_data, permutation.spec,
                               perm_hash, perm_idx, permutation.runtime_info_translated),
        .verify = true,
        .pgm_hash = pgm_hash,
        .perm_idx = perm_idx,
        .source = source,
    };
    {
        std::scoped_lock lk{backfill_mutex};
        backfill_queue.push_back(std::move(job));
        if (!backfill_thread.joinable()) {
            backfill_thread = std::jthread([this](std::stop_token stop) { BackfillThread(stop); });
        }
    }
    backfill_cv.notify_one();
}

void PipelineCache::ApplyVerifications() {
    std::vector<Verification> done;
    {
        std::scoped_lock lk{backfill_mutex};
        if (verifications.empty()) {
            return;
        }
        done = std::move(verifications);
        verifications.clear();
    }
    for (auto& result : done) {
        const auto it = program_cache.find(result.pgm_hash);
        if (it == program_cache.end() || result.perm_idx >= it->second->modules.size()) {
            continue;
        }
        auto& module = it.value()->modules[result.perm_idx];
        std::erase_if(module.pending, [&](const auto& source) {
            return std::ranges::equal(source, result.source);
        });
        (result.same ? module.accepted : module.refused).push_back(std::move(result.source));
    }
}

// A draw that finds a permutation may give V#s other than the ones it was translated with: the
// specialization does not go by all that the translation reads from them (the number format,
// with legacy vertex attributes; the number conversion; anything, for an export shader). So the
// meta is saved only when a rebuild from it gives the SPIR-V the cache has.
void PipelineCache::BackfillThread(std::stop_token stop) {
    Common::SetCurrentThreadName("shadPS4:ShaderBackfill");
    Shader::Pools pools;
    std::map<std::string, size_t> failures;
    while (true) {
        BackfillJob job;
        {
            std::unique_lock lk{backfill_mutex};
            if (!backfill_cv.wait(lk, stop, [this] { return !backfill_queue.empty(); })) {
                return;
            }
            job = std::move(backfill_queue.front());
            backfill_queue.pop_front();
        }

        std::string error;
        if (job.verify) {
            // The permutation merged from a list is taken for the draw's source only when the
            // draw's own data translate to its SPIR-V.
            bool same = false;
            if (OpenGameShaderIndex([](u64, u64) {})) {
                if (const auto rebuilt = RebuildShader(job.meta, pools, false, false, error)) {
                    std::vector<u32> spv;
                    Storage::DataBase::Instance().Load(Storage::BlobType::ShaderBinary,
                                                       job.spv_name, spv);
                    same = rebuilt->spv == spv;
                }
            }
            if (!same) {
                LOG_INFO(Render, "Shader {} from a shader list is not taken for a draw: {}",
                         job.spv_name, error.empty() ? "its SPIR-V is another" : error);
            }
            std::scoped_lock lk{backfill_mutex};
            verifications.push_back({job.pgm_hash, job.perm_idx, std::move(job.source), same});
            continue;
        }
        if (OpenGameShaderIndex([](u64, u64) {})) {
            if (const auto rebuilt = RebuildShader(job.meta, pools, false, false, error)) {
                std::vector<u32> spv;
                Storage::DataBase::Instance().Load(Storage::BlobType::ShaderBinary, job.spv_name,
                                                   spv);
                if (rebuilt->spv != spv) {
                    error = "rebuilt with the V#s of the draw, it is not the cache's SPIR-V";
                }
            }
        } else {
            error = "the game's files were not read";
        }

        if (error.empty()) {
            Storage::DataBase::Instance().Save(Storage::BlobType::ShaderMeta,
                                               fmt::format("{:#018x}", job.perm_hash),
                                               std::move(job.meta));
            ++num_backfilled;
        } else {
            ++num_backfill_failed;
            if (failures[error]++ < 4) {
                LOG_WARNING(Render, "Shader {} not completed for rebuilding: {}", job.spv_name,
                            error);
            }
        }
        const u32 done = num_backfilled + num_backfill_failed;
        if (done % 25 == 0 || done == num_backfills) {
            LOG_INFO(Render,
                     "Shader cache: {} older entries completed for rebuilding ({} left, {} that "
                     "cannot be)",
                     num_backfilled, num_backfills - done, num_backfill_failed);
        }
    }
}

} // namespace Vulkan
