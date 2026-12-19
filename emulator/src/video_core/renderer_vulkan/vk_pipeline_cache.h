// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <tsl/robin_map.h>
#include "common/hash.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/recompiler.h"
#include "shader_recompiler/specialization.h"
#include "video_core/game_shader_index.h"
#include "video_core/prebuilt_shader_store.h"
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
        /// What the permutation is known by in the cache and in pipeline keys
        /// (PermutationVariant): its index in the list is only where it was put in this session.
        u64 variant{};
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

    void AddPermut(vk::ShaderModule module, Shader::StageSpecialization&& spec, u64 variant) {
        modules.emplace_back(module, std::move(spec), variant);
    }

    void InsertPermut(vk::ShaderModule module, Shader::StageSpecialization&& spec,
                      size_t perm_idx, u64 variant) {
        modules.resize(std::max(modules.size(), perm_idx + 1)); // <-- beware of realloc
        modules[perm_idx] = {module, std::move(spec), variant};
    }

    u64 PermHash(size_t perm_idx) const {
        return HashCombine(info.pgm_hash, modules[perm_idx].variant);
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
        u64 variant{};
        u64 local_perm_hash{};
        std::optional<Shader::SpecializationSource> pinned;
    };
    bool StagePipelineStage(u64 perm_hash, size_t stage, Shader::LogicalStage l_stage,
                            const std::filesystem::path* pack, StagedStage& staged);
    bool CompileStages();
    void CommitStages(const std::filesystem::path* pack);
    void DropStages();
    void ImportShaderPack();

    /// SHADPS4_PRELOAD_THREADS=<n>: the graphics pipelines of the cache are built on n threads
    /// at start (their shaders are still staged one after the other, here). One at a time, in
    /// the order of the cache, unless set.
    struct PreloadBuild {
        GraphicsPipelineKey key;
        std::array<const Shader::Info*, MaxShaderStages> infos{};
        std::array<Shader::RuntimeInfo, MaxShaderStages> runtime_infos{};
        std::optional<Shader::Gcn::FetchShaderData> fetch_shader;
        std::array<vk::ShaderModule, MaxShaderStages> modules{};
        GraphicsPipeline::SerializationSupport sdata{};
        std::unique_ptr<GraphicsPipeline> pipeline;
        std::chrono::steady_clock::duration took{};
    };
    struct PreloadBuilds;
    PreloadBuilds* preload_builds{};
    void QueuePreloadBuild(std::unique_ptr<PreloadBuild> build);
    void PreloadThread();

    /// Removes from the cache (directory mode only) the metas, keys and shaders of the formats
    /// before this one, which name permutations by the order they were made in: what they held
    /// is translated again when the game draws with it.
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

    /// The engine's pass and vertex factory a program was compiled for, as "BasePassVS / Local",
    /// from the title's shader maps; empty when not known.
    std::string PassOf(u64 hash) const;

private:
    bool RefreshGraphicsKey();
    bool RefreshGraphicsStages();
    bool RefreshComputeKey();

    void DumpShader(std::span<const u32> code, u64 hash, Shader::Stage stage, size_t perm_idx,
                    std::string_view ext);
    std::optional<std::vector<u32>> GetShaderPatch(u64 hash, Shader::Stage stage, size_t perm_idx,
                                                   std::string_view ext);
    /// Translates the program with its bindings from where the stages before end (binding, then
    /// past its own), into its module; start and spv: where its bindings start, its SPIR-V.
    vk::ShaderModule CompileModule(Shader::Info& info, Shader::RuntimeInfo& runtime_info,
                                   const std::span<const u32>& code, size_t perm_idx,
                                   Shader::Backend::Bindings& binding,
                                   Shader::Backend::Bindings& start, std::vector<u32>& spv);
    /// Counts a shader translated while the title runs: of a program not seen before (program
    /// null), else a new permutation of it, by the fields its specialization differs in from
    /// the nearest permutation the program has.
    void CountMiss(const Program* program, const Shader::StageSpecialization& spec);
    void ReportMisses(bool force);

    /// Translates ahead of the title, from its own files, the permutations of each of its
    /// programs that its draws are predicted to give, into the prebuilt store
    /// (SHADPS4_PREPARE_SHADERS=1). Taken up where it was left; made anew when what the
    /// translations depend on changes (PrebuiltIdentity).
    void PrebuildShaders();
    struct PrebuiltVariant {
        u64 spec_key;
        std::vector<u8> packed;
    };
    /// The permutations of a program to prebuild; empty with what keeps it from being prebuilt.
    /// With specs, their specializations too; with after, the bindings that follow the first.
    std::string PrebuildProgram(u64 hash, VideoCore::GameShaderIndex::Type type,
                                Shader::Pools& pools, std::vector<PrebuiltVariant>& out,
                                std::vector<Shader::StageSpecialization>* specs = nullptr,
                                Shader::Backend::Bindings* after = nullptr) const;
    /// The export stages of the title's files as a geometry stage reads them: the size of the
    /// vertex each writes, and the bindings after it (each draws after the pixel stage).
    struct ExportStage {
        u32 vertex_size;
        Shader::Backend::Bindings after;
    };
    std::vector<ExportStage> ExportStages(Shader::Pools& pools) const;
    void OpenPrebuiltStore();
    u64 PrebuiltIdentity() const;
    /// Scores what PrebuildProgram predicts against the shaders of player caches (the folders
    /// in dirs, separated by ';'): each of their permutations is or is not among the program's
    /// predicted ones, and differs from the nearest in some fields (SHADPS4_SCORE_PREBUILT).
    void ScorePrebuild(std::string_view dirs);

    /// A permutation of a stored program (in the prebuilt store or the player's cache) whose
    /// specialization is the draw's own, added to the program, which has those of its info:
    /// what the draw needs, without translating it. False when there is none.
    bool TakeStored(Program& program, const Shader::StageSpecialization& spec,
                    const Shader::ShaderParams& params, const Shader::RuntimeInfo& runtime_info);
    /// The same for a program not seen yet: made from a stored permutation's info.
    bool TakeStoredProgram(std::unique_ptr<Program>& slot, Shader::Stage stage,
                           Shader::LogicalStage l_stage, const Shader::ShaderParams& params,
                           Shader::Backend::Bindings& binding,
                           const Shader::RuntimeInfo& runtime_info);
    struct StoredShader {
        std::vector<u8> meta_blob;
        std::vector<u32> spv;
        std::vector<u8> walker;
        bool from_cache{};
    };
    /// The stored shader of the program with that specialization key, from the store first.
    bool LoadStored(u64 pgm_hash, Shader::Stage stage, u64 spec_key, StoredShader& out) const;
    bool UseStored(Program& program, const Shader::StageSpecialization& spec, StoredShader& stored,
                   const Shader::ShaderParams& params, const Shader::RuntimeInfo& runtime_info,
                   std::chrono::steady_clock::time_point began);
    /// Why a program's draw found nothing stored: the program is not stored, or by the fields
    /// its specialization differs in from the nearest stored one.
    void CountStoreMiss(u64 pgm_hash, Shader::Stage stage, const Shader::StageSpecialization* spec);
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

    /// The shaders translated while the title runs (CountMiss), reported every
    /// MissReportInterval and at the end.
    struct MissCounts {
        u32 programs{};
        u32 permutations{};
        /// Of the permutations, those that differ from the nearest in no field: the list's
        /// permutation of that specialization was not taken for the draw.
        u32 same_specialization{};
        std::map<std::string_view, u32> fields;
        std::chrono::steady_clock::time_point reported{};
        u32 reported_total{};
    };
    static constexpr auto MissReportInterval = std::chrono::seconds{10};
    MissCounts misses{};

    /// Translated ahead from the title's files (PrebuildShaders).
    VideoCore::PrebuiltShaderStore prebuilt;
    /// The permutations of the player's cache, by program, whether preloaded or not.
    struct CachedVariant {
        u64 spec_key;
        u64 perm_hash;
        u64 variant;
    };
    std::unordered_map<u64, std::vector<CachedVariant>> cache_variants;
    /// The SRT walkers RebuildShaders made for programs of the cache that were not preloaded.
    std::unordered_map<u64, Shader::PersistentSrtInfo> cache_walkers;
    /// SHADPS4_VERIFY_PREBUILT=1: each stored shader taken is translated too, and compared.
    bool verify_stored{};
    /// Of the shaders a draw needed that were not in memory, by stage: taken from the store,
    /// from the player's cache, translated. And why those translated were not stored.
    struct StoreCounts {
        std::array<u32, 7> store_hits{};
        std::array<u32, 7> cache_hits{};
        std::array<u32, 7> translated{};
        u32 not_stored{};
        u32 other_specialization{};
        std::map<std::string_view, u32> fields;
        std::chrono::steady_clock::duration hit_total{};
        std::chrono::steady_clock::duration hit_max{};
        u32 verified{};
        u32 verify_mismatches{};
    };
    StoreCounts store_counts{};

    /// How far the title's shaders and pipelines were ready before play (ReportCoverage).
    struct Coverage {
        /// Programs in the title's files, by stage; in the prebuilt store, and their variants.
        std::array<u32, 7> found{};
        std::array<u32, 7> prebuilt{};
        std::array<u32, 7> variants{};
        /// Programs of the title's files left out of the store, by why.
        std::map<std::string, u32> excluded;
        /// The pipeline keys of the player's cache, and what preloading made of them.
        LoadCounts keys{};
        /// Pipelines made in play, graphics then compute: with all their shaders already there,
        /// or after translating some.
        std::array<u32, 2> new_ready{};
        std::array<u32, 2> new_translated{};
        /// Shaders translated for the pipeline being looked up.
        u32 lookup_translations{};
        /// The time the draws waited for shaders and pipelines (as Pipeline wait reports it),
        /// and the draws left out while their pipeline was being built.
        std::chrono::steady_clock::duration draw_wait{};
        u32 draws_left_out{};
    };
    Coverage coverage{};
    void CountNewPipeline(bool compute);
    void ReportCoverage();

    /// How long the pipelines made in play took to build, by kind: graphics ones whose shaders
    /// were all ready, graphics ones that needed a translation, compute ones; and how long the
    /// graphics ones built off the draw waited for a builder thread.
    struct BuildTimes {
        u32 count{};
        std::chrono::steady_clock::duration total{};
        std::chrono::steady_clock::duration max{};
        void Add(std::chrono::steady_clock::duration took) {
            ++count;
            total += took;
            max = std::max(max, took);
        }
    };
    struct PipelineBuilds {
        std::array<BuildTimes, 2> graphics{};
        BuildTimes compute{};
        BuildTimes queued{};
        /// Of the graphics ones, those built on the draw's thread.
        u32 on_draw{};
    };
    PipelineBuilds builds{};
    std::mutex builds_mutex;

    /// The Vulkan pipeline cache's data is kept between starts, for this GPU and driver, next
    /// to the shader cache: loaded at start, saved when pipelines were made (from a thread of
    /// its own, every VulkanCacheSaveInterval) and at exit.
    void CreateVulkanPipelineCache();
    void SaveVulkanPipelineCache();
    void VulkanCacheSaveThread(std::stop_token stop);
    static constexpr auto VulkanCacheSaveInterval = std::chrono::seconds{20};
    std::filesystem::path vk_cache_path;
    size_t vk_cache_loaded{};
    const char* vk_cache_state = "none";
    std::atomic<u32> vk_cache_new{};

    // Only if Config::collectShadersForDebug()
    tsl::robin_map<vk::ShaderModule,
                   std::vector<std::variant<GraphicsPipelineKey, ComputePipelineKey>>>
        module_related_pipelines;

    // Graphics pipelines built away from the title's draws, so that a draw never waits for the
    // driver to compile: until its pipeline is ready the draw is left out. On by default where
    // the vertex input is dynamic state; SHADPS4_ASYNC_PIPELINES=0 builds them in the draw again.
    /// What a draw does with depth, for the pipelines it waits for.
    enum class DrawRole : u8 {
        Other,
        DepthOnly, ///< Writes depth and no colour: a depth prepass.
        OverDepth, ///< Writes colour where depth drawn before is equal or nearer: a base pass.
    };
    DrawRole RoleOfDraw() const;

    struct PendingGraphics {
        std::unique_ptr<GraphicsPipeline> pipeline;
        GraphicsPipeline::SerializationSupport sdata{};
        std::atomic<bool> done{false};
        bool failed{false};
        DrawRole role{};
        VAddr depth_address{};
        std::chrono::steady_clock::time_point asked{};
        std::chrono::nanoseconds queued{};
        std::chrono::nanoseconds built{};
        // For the frame statistics.
        u64 vs_hash{};
        u64 ps_hash{};
        u32 draws_left_out{};
        /// Of them, base pass draws while no depth prepass of the same time was kept back:
        /// drawn over depth already there, they leave a hole.
        u32 holes{};
        std::chrono::steady_clock::time_point held_since{};
    };
    void BuildThread(std::stop_token stop);

    /// A depth prepass made ready is held back while a base pass asked for at the same time on
    /// the same depth target is still being built: the object is then missing for those frames
    /// rather than drawn in depth with nothing over it (black where the colour was cleared).
    /// Off unless SHADPS4_PIPELINE_DEPTH_GATE=1. (Base passes are built first either way.)
    bool HoldDepthPrepass(PendingGraphics& pending);
    /// Whether a depth prepass asked for with `pending` is still left out.
    bool DepthPrepassLeftOut(const PendingGraphics& pending) const;

public:
    /// Called for every draw after GetGraphicsPipeline, with what identifies the object it draws
    /// (`shape`): whether to leave out the draw, a depth prepass of an object whose base pass is
    /// left out over the depth drawn (a hole) while its pipeline is built. Without the depth,
    /// the object is missing rather than black.
    bool LeaveOutForHole(u64 shape, bool has_pipeline);

private:
    bool last_left_out_hole{};
    tsl::robin_map<u64, std::chrono::steady_clock::time_point> hole_shapes;
    u64 depth_left_out_for_holes{};
    void LogLeftOut(const PendingGraphics& pending, u64 pipeline_hash) const;
    /// For the frame statistics: why a draw needs a pipeline not built yet.
    void DescribeNewPipeline(u64 pipeline_hash) const;

    /// Issue 20 without a match: SHADPS4_DBG_DROP_BASE_PASS_AT=<s> throws away the built base
    /// pass pipelines once, that many seconds after start, so that they are built again while
    /// the scene is in view; SHADPS4_DBG_BASE_PASS_DELAY_MS=<ms> makes each base pass build take
    /// that much longer, like a driver compiling it for the first time.
    void DebugDropBasePasses();
    std::chrono::milliseconds dbg_drop_base_passes{};
    std::chrono::steady_clock::time_point dbg_drop_time{};
    std::chrono::milliseconds dbg_base_pass_delay{};

    /// A base pass draw over depth already drawn waits for its pipeline instead of leaving a
    /// hole: black where the object should be, lit surfaces and all, for as long as the driver
    /// takes (issue 20). At most SHADPS4_PIPELINE_WAIT_MS (default DefaultHoleWait, 0 turns it
    /// off) after the pipeline was asked for, and that much in all within each second; past
    /// that the draw is left out as before.
    bool WaitForHole(PendingGraphics& pending);
    static constexpr std::chrono::milliseconds DefaultHoleWait{400};
    std::chrono::nanoseconds hole_wait_budget{};
    std::chrono::nanoseconds hole_wait_used{};
    std::chrono::steady_clock::time_point hole_wait_window{};

    bool async_pipelines{};
    bool depth_gate{};
    tsl::robin_map<GraphicsPipelineKey, std::shared_ptr<PendingGraphics>> pending_graphics;
    std::mutex build_mutex;
    std::condition_variable_any build_cv;
    /// Pipelines of base passes are built first: their draws left out show as holes.
    std::deque<std::function<void()>> build_queue_first;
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
    std::jthread vk_cache_saver;
};

} // namespace Vulkan
