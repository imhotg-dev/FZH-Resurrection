// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <tsl/robin_map.h>
#include "shader_recompiler/profile.h"
#include "shader_recompiler/recompiler.h"
#include "shader_recompiler/specialization.h"
#include "video_core/renderer_vulkan/vk_compute_pipeline.h"
#include "video_core/renderer_vulkan/vk_graphics_pipeline.h"
#include "video_core/renderer_vulkan/vk_resource_pool.h"

template <>
struct std::hash<vk::ShaderModule> {
    std::size_t operator()(const vk::ShaderModule& module) const noexcept {
        return std::hash<size_t>{}(reinterpret_cast<size_t>((VkShaderModule)module));
    }
};

namespace AmdGpu {
class Liverpool;
}

namespace VideoCore {
class GameShaderIndex;
}

namespace Serialization {
struct Archive;
}

namespace Shader {
struct Info;
}

namespace Vulkan {

class Instance;
class Scheduler;
class ShaderCache;

struct Program {
    struct Module {
        vk::ShaderModule module;
        Shader::StageSpecialization spec;
        /// Preloaded from a meta saved before the vertex inputs' V#s were kept: they are read
        /// at the first draw with it (PipelineCache::Backfill).
        bool backfill{};
        bool runtime_info_translated{};
        /// Of a permutation merged from a shader list (pinned), the draws' sources
        /// (CollectSpecializationSource, pinned) known to translate to its SPIR-V, first the one
        /// it was translated from; those known not to; and those being found out (off the draw,
        /// BackfillThread). The specialization does not go by all that the translation reads: a
        /// draw takes the permutation only for an accepted source, and is left out while its
        /// source is found out.
        bool pinned{};
        std::vector<Shader::SpecializationSource> accepted;
        std::vector<Shader::SpecializationSource> refused;
        std::vector<Shader::SpecializationSource> pending;
    };
    static constexpr size_t MaxPermutations = 8;
    using ModuleList = boost::container::small_vector<Module, MaxPermutations>;

    Shader::Info info;
    ModuleList modules{};

    /// The last draw with the program for which a permutation of it was found: what its
    /// specialization was made from, and which permutation that was. Most draws of a program
    /// differ from the one before only in where their buffers and textures lie, which a
    /// specialization does not go by: they are told from this, without making the
    /// specialization and comparing it with every permutation again (an eighth of what a
    /// draw cost the GPU thread).
    struct LastUse {
        bool valid{};
        Shader::RuntimeInfo runtime_info{};
        Shader::Backend::Bindings start{};
        boost::container::small_vector<u64, 96> source;
        size_t perm_idx{};
    };
    LastUse last_use;

    Program() = default;
    Program(Shader::Stage stage, Shader::LogicalStage l_stage, Shader::ShaderParams params)
        : info{stage, l_stage, params} {}

    void AddPermut(vk::ShaderModule module, Shader::StageSpecialization&& spec) {
        modules.emplace_back(module, std::move(spec));
    }

    void InsertPermut(vk::ShaderModule module, Shader::StageSpecialization&& spec,
                      size_t perm_idx) {
        modules.resize(std::max(modules.size(), perm_idx + 1)); // <-- beware of realloc
        modules[perm_idx] = {module, std::move(spec)};
    }
};

class PipelineCache {
public:
    explicit PipelineCache(const Instance& instance, Scheduler& scheduler,
                           AmdGpu::Liverpool* liverpool);
    ~PipelineCache();

    void WarmUp();
    void Sync();

    /// What became of a pipeline key loaded from the cache or from a shader pack.
    enum class LoadResult {
        Loaded,
        Present, ///< A pack's pipeline that the cache already has.
        Skipped,
        OtherVersion, ///< Saved by another version of the cache format.
        Invalid,      ///< Not what a key holds, or not within its bounds: see invalid_reason.
    };
    struct LoadCounts {
        u32 total{};
        u32 loaded{};
        u32 present{};
        u32 skipped{};
        u32 other_version{};
        u32 invalid{};
    };

    /// With pack null, from the cache; else from the shader pack in that directory, whose
    /// permutations are given the cache's own indices and saved there with the pipelines it
    /// did not have. The progress lines count progress_before steps done before these.
    LoadCounts LoadPipelines(const std::filesystem::path* pack, size_t progress_before = 0);
    LoadResult LoadPipeline(Serialization::Archive& ar, const std::filesystem::path* pack);
    LoadResult LoadComputePipeline(Serialization::Archive& ar, const std::filesystem::path* pack);
    LoadResult LoadGraphicsPipeline(Serialization::Archive& ar, const std::filesystem::path* pack);
    /// The permutation saved as perm_hash for the stage, which runs as l_stage, as a pipeline
    /// being loaded takes it: nothing is compiled, kept or saved before the whole pipeline
    /// passed its checks and was made (CompileStages, CommitStages).
    struct StagedStage {
        /// A program the cache does not have yet, else the one it has.
        std::unique_ptr<Program> program;
        Program* cached{};
        Shader::StageSpecialization spec;
        std::vector<u32> spv;
        /// For a pack's permutation the cache does not have: the meta to save, made here.
        std::vector<u8> meta;
        vk::ShaderModule module{};
        bool compiled{};
        size_t perm_idx{};
        bool found{};
        bool runtime_info_translated{};
        bool lacks_rebuild_data{};
        bool rebuildable{};
        u64 local_perm_hash{};
        std::optional<Shader::SpecializationSource> pinned;
    };
    bool StagePipelineStage(u64 perm_hash, size_t stage, Shader::LogicalStage l_stage,
                            const std::filesystem::path* pack, StagedStage& staged);
    bool CompileStages();
    void CommitStages(const std::filesystem::path* pack);
    void DropStages();
    void ImportShaderPack();

    /// Converts the cache's metas and keys of the format before this one, in place (directory
    /// mode only). What was converted is not trusted: each shader that can be rebuilt is, and
    /// dropped when it cannot (RebuildShaders, forced_rebuild).
    void MigrateCache();

    /// Rebuilds from the title's own files the SPIR-V (and the SRT walker) of the permutations
    /// whose .spv the cache (pack null) does not have, or of all the pack's permutations that the
    /// cache does not have. Loading them then takes what was rebuilt; of a pack, nothing else.
    /// The progress lines (of the import) count progress_after steps still to come after these.
    struct RebuildCounts {
        size_t tried{};
        size_t rebuilt{};
        bool have_index{};
        size_t progress{}; ///< Steps of the import's progress lines done.
    };
    RebuildCounts RebuildShaders(const std::filesystem::path* pack, size_t progress_after);

    const GraphicsPipeline* GetGraphicsPipeline();

    /// The colour targets (a bit each) that the graphics pipelines asked for from now on leave
    /// out, as if the draw had nothing bound there. For a draw that has one surface bound as
    /// more than one of its targets, which is drawn once for each (Rasterizer::Draw).
    void LeaveTargetsOut(u8 targets) {
        targets_left_out = targets;
    }

    const ComputePipeline* GetComputePipeline();

    /// The fetch shader data is the one kept with the program's permutation, or null: good
    /// until that program gets another permutation.
    using Result = std::tuple<const Shader::Info*, vk::ShaderModule,
                              const Shader::Gcn::FetchShaderData*, u64>;
    Result GetProgram(Shader::Stage stage, Shader::LogicalStage l_stage,
                      const Shader::ShaderParams& params, Shader::Backend::Bindings& binding);

    std::optional<vk::ShaderModule> ReplaceShader(vk::ShaderModule module,
                                                  std::span<const u32> spv_code);
    bool ReplaceDiagnosticGroundShader(std::span<const u32> spv_code);

    static std::string GetShaderName(Shader::Stage stage, u64 hash,
                                     std::optional<size_t> perm = {});

    auto& GetProfile() const {
        return profile;
    }

private:
    bool RefreshGraphicsKey();
    bool RefreshGraphicsStages();
    bool RefreshComputeKey();

    void DumpShader(std::span<const u32> code, u64 hash, Shader::Stage stage, size_t perm_idx,
                    std::string_view ext);
    std::optional<std::vector<u32>> GetShaderPatch(u64 hash, Shader::Stage stage, size_t perm_idx,
                                                   std::string_view ext);
    vk::ShaderModule CompileModule(Shader::Info& info, Shader::RuntimeInfo& runtime_info,
                                   const std::span<const u32>& code, size_t perm_idx,
                                   Shader::Backend::Bindings& binding);
    const Shader::RuntimeInfo& BuildRuntimeInfo(Shader::Stage stage, Shader::LogicalStage l_stage);

    struct RebuiltShader {
        std::vector<u32> spv;
        Shader::PersistentSrtInfo srt;
        /// The meta it was rebuilt from: another one with the same name is not this shader.
        std::vector<u8> meta;
        /// The meta as the translation here makes it (with this GPU's profile).
        std::vector<u8> derived;
    };
    /// Of a pack, the program is only taken as the stage it is of in the title's files. With
    /// walker_only, only the SRT walker is made (of a meta that may lack the rebuild data).
    std::optional<RebuiltShader> RebuildShader(const std::vector<u8>& meta_blob,
                                               Shader::Pools& pools, bool pack, bool walker_only,
                                               std::string& error) const;
    bool OpenGameShaderIndex(const std::function<void(u64, u64)>& progress);

    LoadResult Invalid(const char* reason);
    void ReportPackReject(std::string_view what, const char* reason);
    const char* CheckPreloadStarts() const;

    /// Saves again, with the V#s of this draw, the meta of a permutation that lacks the rebuild
    /// data: once a rebuild from it gives the cache's own SPIR-V (BackfillThread).
    void Backfill(Program& program, size_t perm_idx);
    /// Finds out off the draw whether the draw's source translates the pinned permutation to its
    /// SPIR-V; ApplyVerifications takes the answers.
    void Verify(Program& program, size_t perm_idx, const Shader::SpecializationSource& source);
    void ApplyVerifications();
    void BackfillThread(std::stop_token stop);
    void ReportRebuildable() const;

    [[nodiscard]] bool IsPipelineCacheDirty() const {
        return num_new_pipelines > 0;
    }

private:
    const Instance& instance;
    Scheduler& scheduler;
    AmdGpu::Liverpool* liverpool;
    DescriptorHeap desc_heap;
    vk::UniquePipelineCache pipeline_cache;
    vk::UniquePipelineLayout pipeline_layout;
    Shader::Profile profile{};
    Shader::Pools pools;
    tsl::robin_map<size_t, std::unique_ptr<Program>> program_cache;
    tsl::robin_map<ComputePipelineKey, std::unique_ptr<ComputePipeline>> compute_pipelines;
    tsl::robin_map<GraphicsPipelineKey, std::unique_ptr<GraphicsPipeline>> graphics_pipelines;
    std::array<Shader::RuntimeInfo, MaxShaderStages> runtime_infos{};
    std::array<const Shader::Info*, MaxShaderStages> infos{};
    std::array<vk::ShaderModule, MaxShaderStages> modules{};
    /// Of the vertex stage of the pipeline being looked up; see Result.
    const Shader::Gcn::FetchShaderData* fetch_shader{};
    // Preloading must retain vertex fetch data across later shader stages.
    std::optional<Shader::Gcn::FetchShaderData> preload_fetch_shader{};
    GraphicsPipelineKey graphics_key{};
    /// The pipeline the last draw was given, and its key: for most draws it is the one of the
    /// draw before, and the two keys are compared sooner than one is looked up.
    GraphicsPipelineKey last_graphics_key{};
    const GraphicsPipeline* last_graphics_pipeline{};
    Shader::SpecializationSource specialization_source;
    Shader::SpecializationSource pinned_source;
    /// Time spent translating shaders and building a pipeline for the draw being looked up.
    std::chrono::steady_clock::duration compile_wait{};
    u8 targets_left_out{};
    ComputePipelineKey compute_key{};
    u32 num_new_pipelines{}; // new pipelines added to the cache since the game start

    /// The title's shader programs in its own files, once a shader had to be rebuilt.
    std::unique_ptr<VideoCore::GameShaderIndex> game_shaders;
    bool game_shaders_tried{};
    /// What RebuildShaders made for the cache or the pack being loaded, by .spv name, and the
    /// SRT walkers it made, by program.
    std::unordered_map<std::string, RebuiltShader> rebuilt_shaders;
    std::unordered_map<u64, Shader::PersistentSrtInfo> rebuilt_walkers;
    /// Converted by MigrateCache: rebuilt even with their .spv, removed when that fails.
    std::unordered_set<std::string> forced_rebuild;
    /// The stages of the pipeline being loaded.
    std::array<std::optional<StagedStage>, MaxShaderStages> staged{};
    /// Where the bindings of each stage of the pipeline being loaded start.
    std::array<Shader::Backend::Bindings, MaxShaderStages> preload_starts{};
    /// Why the last key loaded was LoadResult::Invalid.
    const char* invalid_reason{};
    /// A pack's entries left out as invalid, besides its keys (LoadCounts::invalid), and how many
    /// of all those were reported one by one.
    static constexpr size_t MaxPackEntries = 32768;
    /// The metas of a pack kept at once to be rebuilt, all together.
    static constexpr size_t MaxPackMetaBytes = 64_MB;
    /// What one import adds at most: pipelines, and permutations of a program (a recorded cache
    /// of the title has 1,427 pipelines and at most 10 permutations of a program).
    static constexpr u32 MaxImportedPipelines = 8192;
    static constexpr size_t MaxImportedPermutations = 64;
    static constexpr u32 MaxPackRejectsReported = 4;
    struct PackRejects {
        u32 metas{};
        u32 reported{};
    };
    PackRejects pack_rejects{};
    /// The permutations preloaded, those of them that can be rebuilt, and those that will be
    /// once the title draws with them.
    u32 num_preloaded_shaders{};
    u32 num_rebuildable_shaders{};
    u32 num_backfills{};
    /// Of those, by BackfillThread.
    u32 num_backfilled{};
    u32 num_backfill_failed{};

    // Only if Config::collectShadersForDebug()
    tsl::robin_map<vk::ShaderModule,
                   std::vector<std::variant<GraphicsPipelineKey, ComputePipelineKey>>>
        module_related_pipelines;

    // Graphics pipelines built away from the title's draws, so that a draw never waits for the
    // driver to compile: until its pipeline is ready the draw is left out. On by default where
    // the vertex input is dynamic state; SHADPS4_ASYNC_PIPELINES=0 builds them in the draw again.
    struct PendingGraphics {
        std::unique_ptr<GraphicsPipeline> pipeline;
        GraphicsPipeline::SerializationSupport sdata{};
        std::atomic<bool> done{false};
        bool failed{false};
    };
    void BuildThread(std::stop_token stop);

    bool async_pipelines{};
    tsl::robin_map<GraphicsPipelineKey, std::shared_ptr<PendingGraphics>> pending_graphics;
    std::mutex build_mutex;
    std::condition_variable_any build_cv;
    std::deque<std::function<void()>> build_queue;

    struct BackfillJob {
        u64 perm_hash;
        std::string spv_name;
        std::vector<u8> meta;
        bool verify{};
        u64 pgm_hash{};
        size_t perm_idx{};
        Shader::SpecializationSource source;
    };
    struct Verification {
        u64 pgm_hash;
        size_t perm_idx;
        Shader::SpecializationSource source;
        bool same;
    };
    std::vector<Verification> verifications;
    /// A draw's program waits for a verification: the draw is left out.
    bool program_pending{};
    std::mutex backfill_mutex;
    std::condition_variable_any backfill_cv;
    std::deque<BackfillJob> backfill_queue;

    // Last, so that the threads are gone before anything they use is.
    std::jthread backfill_thread;
    std::vector<std::jthread> build_threads;
};

} // namespace Vulkan
