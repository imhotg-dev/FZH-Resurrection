// SPDX-FileCopyrightText: Copyright 2025 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iterator>
#include <string>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif
#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#endif

#include "common/assert.h"
#include "common/debug.h"
#include "common/frame_costs.h"
#include "common/logging/log.h"
#include "common/thread.h"
#include "imgui/renderer/texture_manager.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

namespace Vulkan {

constexpr u64 MAX_IN_FLIGHT_SUBMISSIONS = 8;

namespace {

/// A count kept by the thread that draws and read by the one that logs. Adding is a plain add:
/// an atomic one, a dozen times per draw, cost as much as the rest of a draw's bookkeeping.
/// The reader takes what was added since it last looked.
struct Tally {
    std::atomic<u64> value{};
    u64 taken{};

    void Add(u64 amount = 1) {
        value.store(value.load(std::memory_order_relaxed) + amount, std::memory_order_relaxed);
    }

    u64 Take() {
        const u64 now = value.load(std::memory_order_relaxed);
        return now - std::exchange(taken, now);
    }
};

struct FrameCounters {
    Tally passes;
    Tally loading_passes;
    Tally pass_pixels;
    Tally draws;
    Tally computes;
    Tally submits;
    std::atomic<u64> frames{};
    std::chrono::steady_clock::time_point since{std::chrono::steady_clock::now()};
};

FrameCounters g_frame_counters;

struct StageTimes {
    std::array<std::atomic<u64>, static_cast<size_t>(FrameStats::Stage::Count)> total{};
    std::array<std::atomic<u64>, static_cast<size_t>(FrameStats::Stage::Count)> count{};
    std::atomic<s64> guest_submit{};
};

StageTimes g_stage_times;

std::array<Tally, static_cast<size_t>(FrameStats::Counter::Count)> g_counters{};

/// Draws after which what has been recorded goes to the GPU at the next end of a render pass;
/// 0 leaves everything to the end of the frame. SHADPS4_FLUSH_DRAWS sets it.
u32 FlushDraws() {
    static const u32 draws = [] {
        const char* value = std::getenv("SHADPS4_FLUSH_DRAWS");
#ifdef ENABLE_BACHATA_RUNTIME
        constexpr u32 Default = 64;
#else
        constexpr u32 Default = 0;
#endif
        return value != nullptr ? static_cast<u32>(std::max(std::atoi(value), 0)) : Default;
    }();
    return draws;
}

/// One render pass of the frame that is being listed.
struct PassRecord {
    u32 width{};
    u32 height{};
    u32 colors{};
    u32 loaded_colors{};
    bool depth{};
    bool depth_loaded{};
    u32 color_view{};
    u32 depth_view{};
    vk::ImageLayout depth_layout{};
    u32 draws{};
    u64 vertices{};
    const char* ended_in{};
    u32 ended_at{};

    bool SameAs(const PassRecord& other) const {
        return width == other.width && height == other.height && colors == other.colors &&
               loaded_colors == other.loaded_colors && depth == other.depth &&
               depth_loaded == other.depth_loaded && color_view == other.color_view &&
               depth_view == other.depth_view && depth_layout == other.depth_layout &&
               draws == other.draws && vertices == other.vertices &&
               ended_in == other.ended_in && ended_at == other.ended_at;
    }
};

enum class Listing { Idle, Armed, Recording };

struct FrameListing {
    std::mutex mutex;
    Listing state{Listing::Idle};
    std::vector<PassRecord> passes;
};

FrameListing g_frame_listing;

int FrameStatsLevel() {
    static const int level = [] {
        const char* value = std::getenv("SHADPS4_FRAME_STATS");
        return value != nullptr ? std::atoi(value) : 0;
    }();
    return level;
}

const char* FileName(const char* path) {
    const char* name = path;
    for (const char* at = path; *at != '\0'; ++at) {
        if (*at == '/' || *at == '\\') {
            name = at + 1;
        }
    }
    return name;
}

} // namespace

bool FrameStats::Enabled() {
    return FrameStatsLevel() > 0;
}

void FrameStats::RenderPass(const RenderState& state) {
    if (!Enabled()) {
        return;
    }
    PassRecord record;
    record.width = state.width;
    record.height = state.height;
    record.colors = state.num_color_attachments;
    for (u32 i = 0; i < state.num_color_attachments; ++i) {
        const auto& attachment = state.color_attachments[i];
        if (!attachment.image_view) {
            continue;
        }
        if (record.color_view == 0) {
            record.color_view = static_cast<u32>(
                reinterpret_cast<uintptr_t>(static_cast<VkImageView>(attachment.image_view)));
        }
        if (!attachment.is_clear) {
            record.loaded_colors |= 1u << i;
        }
    }
    const auto& db = state.depth_stencil_attachment;
    record.depth = db.has_depth || db.has_stencil;
    record.depth_loaded =
        (db.has_depth && !db.depth_clear) || (db.has_stencil && !db.stencil_clear);
    if (record.depth) {
        record.depth_view = static_cast<u32>(
            reinterpret_cast<uintptr_t>(static_cast<VkImageView>(db.image_view)));
        record.depth_layout = db.image_layout;
    }

    const bool has_targets = record.color_view != 0 || record.depth;
    g_frame_counters.passes.Add();
    g_frame_counters.loading_passes.Add(record.loaded_colors != 0 || record.depth_loaded ? 1 : 0);
    // A pass without targets is as large as a framebuffer may be, and costs nothing.
    g_frame_counters.pass_pixels.Add(has_targets ? u64{state.width} * state.height : 0);

    if (FrameStatsLevel() > 1) {
        std::scoped_lock lock{g_frame_listing.mutex};
        if (g_frame_listing.state == Listing::Recording) {
            g_frame_listing.passes.push_back(record);
        }
    }
}

void FrameStats::PassEnded(const std::source_location& where) {
    if (FrameStatsLevel() < 2) {
        return;
    }
    std::scoped_lock lock{g_frame_listing.mutex};
    if (g_frame_listing.state == Listing::Recording && !g_frame_listing.passes.empty() &&
        g_frame_listing.passes.back().ended_in == nullptr) {
        g_frame_listing.passes.back().ended_in = FileName(where.file_name());
        g_frame_listing.passes.back().ended_at = where.line();
    }
}

void FrameStats::Draw() {
    if (!Enabled()) {
        return;
    }
    g_frame_counters.draws.Add();
    if (FrameStatsLevel() > 1) {
        std::scoped_lock lock{g_frame_listing.mutex};
        if (g_frame_listing.state == Listing::Recording && !g_frame_listing.passes.empty()) {
            ++g_frame_listing.passes.back().draws;
        }
    }
}

void FrameStats::Compute() {
    if (Enabled()) {
        g_frame_counters.computes.Add();
    }
}

void FrameStats::Submit() {
    if (Enabled()) {
        g_frame_counters.submits.Add();
    }
}

void FrameStats::Time(Stage stage, std::chrono::nanoseconds time) {
    if (Enabled() && time.count() >= 0) {
        g_stage_times.total[static_cast<size_t>(stage)] += static_cast<u64>(time.count());
        ++g_stage_times.count[static_cast<size_t>(stage)];
    }
}

void FrameStats::Add(Counter counter, u64 amount) {
    if (!Enabled()) {
        return;
    }
    g_counters[static_cast<size_t>(counter)].Add(amount);
    if (counter == Counter::Vertices && FrameStatsLevel() > 1) {
        std::scoped_lock lock{g_frame_listing.mutex};
        if (g_frame_listing.state == Listing::Recording && !g_frame_listing.passes.empty()) {
            g_frame_listing.passes.back().vertices += amount;
        }
    }
}

void FrameStats::GuestSubmit() {
    if (!Enabled()) {
        return;
    }
    s64 expected = 0;
    g_stage_times.guest_submit.compare_exchange_strong(
        expected, std::chrono::steady_clock::now().time_since_epoch().count());
}

std::chrono::steady_clock::time_point FrameStats::TakeGuestSubmit() {
    using Clock = std::chrono::steady_clock;
    return Clock::time_point{Clock::duration{g_stage_times.guest_submit.exchange(0)}};
}

namespace {
std::atomic<u32> g_gpu_looks{};
std::atomic<u32> g_gpu_busy_looks{};
// The same, kept apart for the frame statistics (TakeGpuLoad empties the two above).
std::atomic<u32> g_stat_gpu_looks{};
std::atomic<u32> g_stat_gpu_busy_looks{};
} // namespace

void FrameStats::GpuLook(bool busy) {
    g_gpu_looks.fetch_add(1, std::memory_order_relaxed);
    g_stat_gpu_looks.fetch_add(1, std::memory_order_relaxed);
    if (busy) {
        g_gpu_busy_looks.fetch_add(1, std::memory_order_relaxed);
        g_stat_gpu_busy_looks.fetch_add(1, std::memory_order_relaxed);
    }
}

float FrameStats::TakeGpuLoad() {
    const u32 looks = g_gpu_looks.exchange(0, std::memory_order_relaxed);
    const u32 busy = g_gpu_busy_looks.exchange(0, std::memory_order_relaxed);
    return looks != 0 ? static_cast<float>(busy) / static_cast<float>(looks) : -1.0f;
}

std::chrono::nanoseconds FrameStats::ThreadTime() {
#ifdef _WIN32
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user)) {
        return std::chrono::nanoseconds{0};
    }
    const auto ticks = [](const FILETIME& time) {
        return (static_cast<u64>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    };
    // Windows reports CPU time in 100 ns units, excluding sleeps and GPU waits.
    return std::chrono::nanoseconds{static_cast<s64>((ticks(kernel) + ticks(user)) * 100)};
#else
    timespec time{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time);
    return std::chrono::seconds{time.tv_sec} + std::chrono::nanoseconds{time.tv_nsec};
#endif
}

const bool g_draw_reuse = [] {
    const char* off = std::getenv("SHADPS4_DBG_NO_DRAW_REUSE");
    return off == nullptr || off[0] == '\0' || off[0] == '0';
}();

namespace {
struct LateFrames {
    u32 frames;
    u32 late;
    u32 over_20_ms;
    double worst_ms;
};
// (Only the present thread shows frames and logs the statistics.)
LateFrames g_late_frames{};

double LateFrameMs() {
    static const double late_ms = [] {
        const char* value = std::getenv("SHADPS4_LATE_FRAME_MS");
        const double ms = value != nullptr ? std::atof(value) : 0.0;
        return ms > 0.0 ? ms : 50.0;
    }();
    return late_ms;
}
} // namespace

void FrameStats::FrameShown(const FrameStamps& stamps) {
    if (!Enabled()) {
        return;
    }
    using Clock = std::chrono::steady_clock;
    static FrameStamps last{};
    const auto costs = Common::FrameCosts::Take();
    const auto ms = [](std::chrono::nanoseconds time) {
        return std::chrono::duration<double, std::milli>(time).count();
    };
    const auto apart = [&](Clock::time_point now, Clock::time_point before) {
        return now != Clock::time_point{} && before != Clock::time_point{} ? ms(now - before)
                                                                            : -1.0;
    };
    if (last.shown != Clock::time_point{}) {
        const double gap = ms(stamps.shown - last.shown);
        auto& late = g_late_frames;
        ++late.frames;
        late.worst_ms = std::max(late.worst_ms, gap);
        late.over_20_ms += gap >= 20.0 ? 1 : 0;
        if (gap >= LateFrameMs()) {
            ++late.late;
            std::string spent;
            for (size_t i = 0; i < costs.size(); ++i) {
                if (costs[i].calls != 0) {
                    fmt::format_to(std::back_inserter(spent), "; {} {} for {:.2f} ms ({:.2f})",
                                   Common::FrameCosts::Names[i], costs[i].calls,
                                   costs[i].ns / 1e6, costs[i].longest_ns / 1e6);
                }
            }
            const auto wall = std::chrono::system_clock::now();
            const std::time_t seconds = std::chrono::system_clock::to_time_t(wall);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &seconds);
#else
            localtime_r(&seconds, &local);
#endif
            const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    wall.time_since_epoch())
                                    .count() %
                                1000;
            LOG_INFO(Render_Vulkan,
                     "late frame at {:02}:{:02}:{:02}.{:03}: shown {:.1f} ms after the last; "
                     "against the last one, the title started it {:.1f} ms and handed it over "
                     "{:.1f} ms later, the GPU thread had it ready {:.1f} ms later ({:.1f} ms of "
                     "its processor); meanwhile (calls for ms, longest){}",
                     local.tm_hour, local.tm_min, local.tm_sec, millis, gap,
                     apart(stamps.started, last.started),
                     apart(stamps.handed_over, last.handed_over),
                     apart(stamps.prepared, last.prepared), ms(stamps.gpu_thread_time), spent);
        }
    }
    last = stamps;
}

void FrameStats::EndFrame() {
    if (!Enabled()) {
        return;
    }
    auto& c = g_frame_counters;
    const u64 frames = ++c.frames;

    if (FrameStatsLevel() > 1) {
        std::vector<PassRecord> passes;
        {
            std::scoped_lock lock{g_frame_listing.mutex};
            if (g_frame_listing.state == Listing::Recording) {
                passes.swap(g_frame_listing.passes);
                g_frame_listing.state = Listing::Idle;
            } else if (g_frame_listing.state == Listing::Armed) {
                g_frame_listing.state = Listing::Recording;
            }
        }
        for (size_t i = 0; i < passes.size();) {
            const auto& pass = passes[i];
            size_t run = 1;
            while (i + run < passes.size() && passes[i + run].SameAs(pass)) {
                ++run;
            }
            LOG_INFO(Render_Vulkan,
                     "  pass {:3}{}: {}x{} colour {:04x} x{} (loaded {:#x}) depth {:04x}{}{} "
                     "{} draws, {} thousand vertices, ended by {}:{}",
                     i, run > 1 ? fmt::format(" (x{})", run) : std::string{}, pass.width,
                     pass.height, pass.color_view & 0xffff, pass.colors, pass.loaded_colors,
                     pass.depth_view & 0xffff,
                     !pass.depth ? " (none)" : pass.depth_loaded ? " (loaded)" : " (cleared)",
                     pass.depth ? " " + vk::to_string(pass.depth_layout) : std::string{},
                     pass.draws, (pass.vertices + 500) / 1000,
                     pass.ended_in != nullptr ? pass.ended_in : "the frame",
                     pass.ended_at);
            i += run;
        }
    }

    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(now - c.since).count();
    // Every five seconds, or as often as SHADPS4_FRAME_STATS_EVERY (seconds) says.
    static const double interval = [] {
        const char* value = std::getenv("SHADPS4_FRAME_STATS_EVERY");
        const double every = value != nullptr ? std::atof(value) : 0.0;
        return every > 0.0 ? every : 5.0;
    }();
    if (seconds < interval) {
        return;
    }
    if (FrameStatsLevel() > 1) {
        std::scoped_lock lock{g_frame_listing.mutex};
        if (g_frame_listing.state == Listing::Idle) {
            g_frame_listing.state = Listing::Armed;
        }
    }
    const double n = static_cast<double>(frames);
    static const auto start = now;
    LOG_INFO(Render_Vulkan,
             "frame stats at {:.0f} s: {:.1f} fps, per frame {:.1f} passes ({:.1f} loading their "
             "targets, {:.1f} Mpx), {:.0f} draws, {:.1f} dispatches, {:.1f} submits",
             std::chrono::duration<double>(now - start).count(), n / seconds,
             c.passes.Take() / n, c.loading_passes.Take() / n, c.pass_pixels.Take() / n / 1e6,
             c.draws.Take() / n, c.computes.Take() / n, c.submits.Take() / n);
    const auto stage_ms = [](Stage stage) {
        const u64 total = g_stage_times.total[static_cast<size_t>(stage)].exchange(0);
        const u64 count = g_stage_times.count[static_cast<size_t>(stage)].exchange(0);
        return count != 0 ? static_cast<double>(total) / static_cast<double>(count) / 1e6 : 0.0;
    };
    if (g_stage_times.count[static_cast<size_t>(Stage::Latency)] != 0) {
        LOG_INFO(Render_Vulkan,
                 "frame path: the title hands its lists over within {:.1f} ms, the GPU thread "
                 "is through them {:.1f} ms later ({:.1f} ms of its time per frame), the frame "
                 "is taken {:.1f} ms after that and flipped {:.1f} ms later; {:.1f} ms from the "
                 "first command list to the flip",
                 stage_ms(Stage::Submitting), stage_ms(Stage::CatchUp),
                 stage_ms(Stage::Translate), stage_ms(Stage::Queued), stage_ms(Stage::GpuWait),
                 stage_ms(Stage::Latency));
    }
    if (const u32 looks = g_stat_gpu_looks.exchange(0); looks != 0) {
        LOG_INFO(Render_Vulkan, "GPU load: busy at {:.0f}% of {} looks",
                 100.0 * g_stat_gpu_busy_looks.exchange(0) / looks, looks);
    }
    const auto per_frame = [n](Counter counter) {
        return static_cast<double>(g_counters[static_cast<size_t>(counter)].Take()) / n;
    };
    const double lookups = per_frame(Counter::ImageLookups);
    const double binds = per_frame(Counter::PipelineBinds);
    if (lookups > 0.0 || binds > 0.0) {
        LOG_INFO(Render_Vulkan,
                 "frame shortcuts: {:.0f} of {:.0f} image lookups ({:.1f} images added or "
                 "removed), {:.0f} of {:.0f} pipeline binds; {:.0f} thousand vertices drawn",
                 per_frame(Counter::ImageLookupsShort), lookups,
                 per_frame(Counter::ImageRegistrations), per_frame(Counter::PipelineBindsShort),
                 binds, per_frame(Counter::Vertices) / 1e3);
    }
    if (g_late_frames.frames != 0) {
        LOG_INFO(Render_Vulkan,
                 "late frames: {} of {} shown {:.0f} ms or more after the one before, {} 20 ms "
                 "or more; {:.1f} ms the longest",
                 g_late_frames.late, g_late_frames.frames, LateFrameMs(),
                 g_late_frames.over_20_ms, g_late_frames.worst_ms);
        g_late_frames = {};
    }
    c.frames = 0;
    c.since = now;
}

std::mutex Scheduler::submit_mutex;

namespace {

void RecordPause() {
#if defined(_M_X64) || defined(__x86_64__)
    _mm_pause();
#else
    std::this_thread::yield();
#endif
}

/// Off with SHADPS4_DBG_NO_RECORD_THREAD, and with the other shortcuts of the draw path.
bool RecordThreadEnabled() {
    const char* off = std::getenv("SHADPS4_DBG_NO_RECORD_THREAD");
    return DrawReuseEnabled() && (off == nullptr || off[0] == '\0' || off[0] == '0');
}

/// What DynamicState::Commit calls on a command buffer, doing nothing: for the thread that
/// hands the state over to see what Commit leaves dirty.
struct NoCommands {
#define NO_COMMAND(name)                                                                          \
    template <typename... Args>                                                                   \
    void name(Args&&...) const {}
    NO_COMMAND(setViewportWithCount)
    NO_COMMAND(setScissorWithCount)
    NO_COMMAND(setDepthTestEnable)
    NO_COMMAND(setDepthWriteEnable)
    NO_COMMAND(setDepthCompareOp)
    NO_COMMAND(setDepthBoundsTestEnable)
    NO_COMMAND(setDepthBounds)
    NO_COMMAND(setDepthBiasEnable)
    NO_COMMAND(setDepthBias)
    NO_COMMAND(setStencilTestEnable)
    NO_COMMAND(setStencilOp)
    NO_COMMAND(setStencilReference)
    NO_COMMAND(setStencilWriteMask)
    NO_COMMAND(setStencilCompareMask)
    NO_COMMAND(setPrimitiveRestartEnable)
    NO_COMMAND(setRasterizerDiscardEnable)
    NO_COMMAND(setCullMode)
    NO_COMMAND(setFrontFace)
    NO_COMMAND(setBlendConstants)
    NO_COMMAND(setColorWriteMaskEXT)
    NO_COMMAND(setLineWidth)
    NO_COMMAND(setAttachmentFeedbackLoopEnableEXT)
#undef NO_COMMAND
};

} // namespace

Scheduler::Scheduler(const Instance& instance)
    : instance{instance}, master_semaphore{instance}, command_pool{instance, &master_semaphore},
      record_threaded{RecordThreadEnabled()},
      // (With room for the header that marks the rest of the ring as left out.)
      record_buffer{std::make_unique_for_overwrite<u8[]>(RecordSize + sizeof(RecordHeader))} {
#if TRACY_GPU_ENABLED
    profiler_scope = reinterpret_cast<tracy::VkCtxScope*>(std::malloc(sizeof(tracy::VkCtxScope)));
#endif
    AllocateWorkerCommandBuffers();
    priority_pending_ops_thread =
        std::jthread(std::bind_front(&Scheduler::PriorityPendingOpsThread, this));
}

Scheduler::~Scheduler() {
    if (record_thread.joinable()) {
        Drain();
        record_stop = true;
        record_published.store(~0ULL);
        record_published.notify_one();
        record_thread.join();
    }
#if TRACY_GPU_ENABLED
    std::free(profiler_scope);
#endif
}

/// Whether a pass begun with `current` can take a draw that asks for `next`: the same targets in
/// the same layouts, with nothing left to clear. Titles clear a target with the first draw to
/// it; ending the pass there, only to load everything again for the second draw, costs a GPU
/// that renders in tiles a round trip of the targets through memory.
static bool ContinuesPass(const RenderState& current, const RenderState& next) {
    if (current.width != next.width || current.height != next.height ||
        current.num_layers != next.num_layers ||
        current.num_color_attachments != next.num_color_attachments) {
        return false;
    }
    for (u32 i = 0; i < next.num_color_attachments; ++i) {
        const auto& ours = current.color_attachments[i];
        const auto& theirs = next.color_attachments[i];
        if (ours.image_view != theirs.image_view || ours.image_layout != theirs.image_layout ||
            theirs.is_clear != 0) {
            return false;
        }
    }
    const auto& ours = current.depth_stencil_attachment;
    const auto& theirs = next.depth_stencil_attachment;
    return ours.image_view == theirs.image_view && ours.image_layout == theirs.image_layout &&
           ours.has_depth == theirs.has_depth && ours.has_stencil == theirs.has_stencil &&
           !theirs.depth_clear && !theirs.stencil_clear;
}

void Scheduler::BeginRendering(const RenderState& new_state) {
    if (is_rendering && render_state == new_state) {
        return;
    }
    if (is_rendering && ContinuesPass(render_state, new_state)) {
        // From here on the pass is one without clears: a draw that asks for a clear again
        // means a new one.
        render_state = new_state;
        return;
    }
    if (is_rendering) {
        RecordEndRendering();
    }
    is_rendering = true;
    ++pass_serial;
    render_state = new_state;
    bound_pipeline = nullptr;

    Record([state = new_state](vk::CommandBuffer cmdbuf, const u8*) {
        BeginRenderingOf(state, cmdbuf);
    });

    FrameStats::RenderPass(render_state);
}

void Scheduler::BeginRenderingOf(const RenderState& render_state, vk::CommandBuffer cmdbuf) {
    std::array<vk::RenderingAttachmentInfo, 8> color_attachments;
    for (u32 i = 0; i < render_state.num_color_attachments; ++i) {
        const auto& cb = render_state.color_attachments[i];
        color_attachments[i] = vk::RenderingAttachmentInfo{
            .imageView = cb.image_view,
            .imageLayout = cb.image_layout,
            .loadOp = cb.is_clear ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad,
            .storeOp = vk::AttachmentStoreOp::eStore,
            .clearValue = vk::ClearValue{.color = vk::ClearColorValue{.uint32 = cb.clear_value}},
        };
    }

    const auto& db = render_state.depth_stencil_attachment;
    const vk::RenderingAttachmentInfo depth_attachment = {
        .imageView = db.image_view,
        .imageLayout = db.image_layout,
        .loadOp = db.depth_clear ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue =
            vk::ClearValue{.depthStencil = vk::ClearDepthStencilValue{.depth = std::bit_cast<float>(
                                                                          db.clear_value[0])}},
    };
    const vk::RenderingAttachmentInfo stencil_attachment = {
        .imageView = db.image_view,
        .imageLayout = db.image_layout,
        .loadOp = db.stencil_clear ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = vk::ClearValue{.depthStencil =
                                         vk::ClearDepthStencilValue{.stencil = db.clear_value[1]}},
    };

    const vk::RenderingInfo rendering_info = {
        .renderArea =
            {
                .offset = {0, 0},
                .extent = {render_state.width, render_state.height},
            },
        .layerCount = render_state.num_layers,
        .colorAttachmentCount = render_state.num_color_attachments,
        .pColorAttachments = color_attachments.data(),
        .pDepthAttachment = db.has_depth ? &depth_attachment : nullptr,
        .pStencilAttachment = db.has_stencil ? &stencil_attachment : nullptr,
    };

    cmdbuf.beginRendering(rendering_info);
}

void Scheduler::EndRendering(std::source_location where) {
    if (!is_rendering) {
        return;
    }
    FrameStats::PassEnded(where);
    RecordEndRendering();
    // Callers go on with a command buffer they may have asked for before.
    Drain();
}

void Scheduler::EndRenderingRecorded(std::source_location where) {
    if (!is_rendering) {
        return;
    }
    FrameStats::PassEnded(where);
    RecordEndRendering();
}

void Scheduler::RecordEndRendering() {
    is_rendering = false;
    bound_pipeline = nullptr;
    if (const u32 limit = FlushDraws(); limit != 0 && draws_since_flush >= limit) {
        flush_due = true;
    }
    EndQuery();
    Record([](vk::CommandBuffer cmdbuf, const u8*) { cmdbuf.endRendering(); });
}

void Scheduler::CommitDynamicState() {
    if (!dynamic_state.IsDirty()) {
        return;
    }
    if (dynamic_state.dirty_state.viewports || dynamic_state.dirty_state.scissors) {
        Record([this, state = dynamic_state](vk::CommandBuffer cmdbuf, const u8*) mutable {
            state.Commit(instance, cmdbuf);
        });
    } else {
        // Without the viewports and scissors, which are nine tenths of the state and change
        // once a pass: what is handed over is paid by the byte.
        static constexpr size_t RestOffset = offsetof(DynamicState, depth_test_enabled);
        static_assert(RestOffset > offsetof(DynamicState, viewports) &&
                      RestOffset > offsetof(DynamicState, scissors));
        std::array<u8, sizeof(DynamicState) - RestOffset> rest;
        std::memcpy(rest.data(), reinterpret_cast<const u8*>(&dynamic_state) + RestOffset,
                    rest.size());
        Record([this, dirty = dynamic_state.dirty_state, rest](vk::CommandBuffer cmdbuf,
                                                               const u8*) {
            DynamicState state;
            state.dirty_state = dirty;
            std::memcpy(reinterpret_cast<u8*>(&state) + RestOffset, rest.data(), rest.size());
            state.Commit(instance, cmdbuf);
        });
    }
    dynamic_state.Commit(instance, NoCommands{});
}

Scheduler::RecordHeader* Scheduler::ReserveRecord(u32 size) {
    ASSERT(size <= MaxRecord);
    if (!record_threaded) {
        record_reserved = reinterpret_cast<RecordHeader*>(record_buffer.get());
    } else {
        u32 offset = static_cast<u32>(record_produced % RecordSize);
        if (offset + size > RecordSize) {
            // The rest of the ring is left out.
            const u32 rest = RecordSize - offset;
            WaitRecordSpace(rest);
            auto* const skip = reinterpret_cast<RecordHeader*>(record_buffer.get() + offset);
            skip->run = nullptr;
            skip->size = rest;
            record_produced += rest;
            offset = 0;
        }
        WaitRecordSpace(size);
        record_reserved = reinterpret_cast<RecordHeader*>(record_buffer.get() + offset);
    }
    record_reserved->size = size;
    return record_reserved;
}

void Scheduler::WaitRecordSpace(u64 needed) {
    if (record_produced + needed - record_consumed_seen <= RecordSize) {
        return;
    }
    Kick();
    while (true) {
        record_consumed_seen = record_consumed.load(std::memory_order_acquire);
        if (record_produced + needed - record_consumed_seen <= RecordSize) {
            return;
        }
        RecordPause();
    }
}

void Scheduler::KickRecords() {
    if (!record_thread.joinable()) {
        record_thread = std::thread{&Scheduler::RecordThread, this};
    }
    record_kicked = record_produced;
    record_draws_unkicked = 0;
    record_published.store(record_produced);
    if (record_sleeping.load()) {
        record_published.notify_one();
    }
}

void Scheduler::WaitDrained() const {
    auto* const self = const_cast<Scheduler*>(this);
    u32 spins = 0;
    while (record_produced != record_consumed.load(std::memory_order_acquire)) {
        if (!self->record_running.exchange(true)) {
            // Nobody is at it: what is left is run here, with no waking up to wait for.
            self->record_kicked = record_produced;
            self->record_draws_unkicked = 0;
            self->record_published.store(record_produced);
            self->RunRecords(record_produced);
            self->record_running.store(false);
            return;
        }
        self->Kick();
        if (++spins < 20000) {
            RecordPause();
        } else {
            std::this_thread::yield();
        }
    }
}

void Scheduler::CheckGuestRead(u64 address, u64 size) {
    const bool drained = record_produced == record_consumed.load(std::memory_order_acquire);
    if (!drained) {
        const bool overlaps =
            guest_writes_overflow || std::ranges::any_of(guest_writes, [&](const auto& write) {
                return write.address < address + size && address < write.address + write.size;
            });
        if (!overlaps) {
            return;
        }
        WaitDrained();
    }
    guest_writes.clear();
    guest_writes_overflow = false;
    guest_writes_pending = false;
}

Scheduler::GuestWrite Scheduler::PendingGuestWrite(u64 address, u32 bytes, u32& value) {
    if (!guest_writes_pending) {
        return GuestWrite::None;
    }
    if (record_produced == record_consumed.load(std::memory_order_acquire)) {
        guest_writes.clear();
        guest_writes_overflow = false;
        guest_writes_pending = false;
        return GuestWrite::None;
    }
    if (guest_writes_overflow) {
        return GuestWrite::Unknown;
    }
    // The last one that touches the range decides, if it covers all of it.
    for (auto it = guest_writes.rbegin(); it != guest_writes.rend(); ++it) {
        if (it->address < address + bytes && address < it->address + it->size) {
            if (it->address != address || it->size < bytes || bytes > sizeof(u32)) {
                return GuestWrite::Unknown;
            }
            value = static_cast<u32>(it->data);
            return GuestWrite::Known;
        }
    }
    return GuestWrite::None;
}

void Scheduler::RunRecords(u64 end) {
    u64 at = record_consumed.load(std::memory_order_relaxed);
    while (at != end) {
        auto* const header = reinterpret_cast<RecordHeader*>(record_buffer.get() + at % RecordSize);
        if (header->run != nullptr) {
            header->run(current_cmdbuf, reinterpret_cast<u8*>(header + 1));
        }
        at += header->size;
    }
    record_consumed.store(at, std::memory_order_release);
}

void Scheduler::RecordThread() {
    Common::SetCurrentThreadName("shadPS4:GpuCommandRecorder");
    using Clock = std::chrono::steady_clock;
    u32 idle = 0;
    Clock::time_point idle_since;
    while (true) {
        const u64 end = record_published.load();
        if (record_stop.load()) {
            return;
        }
        if (record_consumed.load() == end) {
            // Draws come microseconds apart while a frame is translated: sleeping between
            // them would cost each of them a wake-up.
            if (idle == 0) {
                idle_since = Clock::now();
            }
            if ((++idle & 127) != 0 ||
                Clock::now() - idle_since < std::chrono::microseconds{200}) {
                RecordPause();
                continue;
            }
            record_sleeping.store(true);
            record_published.wait(end);
            record_sleeping.store(false);
            idle = 0;
            continue;
        }
        idle = 0;
        if (record_running.exchange(true)) {
            RecordPause();
            continue;
        }
        const u64 now_end = record_published.load();
        if (!record_stop.load()) {
            RunRecords(now_end);
        }
        record_running.store(false);
    }
}

void Scheduler::Flush(SubmitInfo& info) {
    // When flushing, we only send data to the driver; no waiting is necessary.
    SubmitExecution(info);
}

void Scheduler::Flush() {
    SubmitInfo info{};
    Flush(info);
}

void Scheduler::Finish() {
    // When finishing, we need to wait for the submission to have executed on the device.
    const u64 presubmit_tick = CurrentTick();
    SubmitInfo info{};
    SubmitExecution(info);
    Wait(presubmit_tick);
    PopPendingOperations();
}

void Scheduler::Wait(u64 tick) {
    if (tick >= master_semaphore.CurrentTick()) {
        // Make sure we are not waiting for the current tick without signalling
        SubmitInfo info{};
        Flush(info);
    }
    // From here on the tick has been submitted and the wait is for the GPU: milliseconds. A
    // driver that has lost track of the tick only finds it again when something newer is
    // submitted, and the thread that would do that is this one.
    Common::FrameCosts::Timer wait{Common::FrameCosts::Cost::FenceWait};
    while (!master_semaphore.Wait(tick, std::chrono::seconds{1})) {
        LOG_WARNING(Render_Vulkan,
                    "Tick {} was not reached within a second (the GPU is at {}): submitting again "
                    "to move the driver along",
                    tick, master_semaphore.KnownGpuTick());
        SubmitInfo info{};
        Flush(info);
    }
}

void Scheduler::PopPendingOperations() {
    // SubmitExecution's in-flight limit periodically advances the cached GPU tick. Querying the
    // timeline semaphore here makes Turnip enter a blocking ioctl on every submission, defeating
    // that batching. Only reclaim objects already proven idle; Finish() drains after its wait.
    while (true) {
        PendingOp op;
        {
            std::scoped_lock lk{pending_ops_mutex};
            if (pending_ops.empty() || !master_semaphore.IsFree(pending_ops.front().gpu_tick)) {
                break;
            }
            // A callback can wait/submit and re-enter this drain. Remove it first
            // and keep it alive locally so nested drains cannot invoke or destroy it.
            op = std::move(pending_ops.front());
            pending_ops.pop();
        }
        // Outside the lock: the callback may defer operations of its own.
        op.callback();
    }
}

void Scheduler::AllocateWorkerCommandBuffers() {
    const vk::CommandBufferBeginInfo begin_info = {
        .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit,
    };

    current_cmdbuf = command_pool.Commit();
    Check(current_cmdbuf.begin(begin_info));

    // Invalidate dynamic state so it gets applied to the new command buffer.
    dynamic_state.Invalidate();
    bound_pipeline = nullptr;

#if TRACY_GPU_ENABLED
    auto* profiler_ctx = instance.GetProfilerContext();
    if (profiler_ctx) {
        static const auto scope_loc =
            GPU_SCOPE_LOCATION("Guest Frame", MarkersPalette::GpuMarkerColor);
        new (profiler_scope) tracy::VkCtxScope{profiler_ctx, &scope_loc, current_cmdbuf, true};
    }
#endif
}

bool IsSyncTraceEnabled() {
    static const bool enabled = std::getenv("SHADPS4_TRACE_SYNC") != nullptr;
    return enabled;
}

void TraceSync(const char* format, ...) {
    // The monotonic clock, as the driver shim's trace uses.
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now().time_since_epoch())
                         .count();
    char line[320];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    std::fprintf(stderr, "vk   %ld.%03ld %s\n", static_cast<long>(now / 1000 % 1000),
                 static_cast<long>(now % 1000), line);
}

void Scheduler::SubmitExecution(SubmitInfo& info) {
    std::scoped_lock lk{submit_mutex};
    const u64 signal_value = master_semaphore.NextTick();
    if (signal_value > MAX_IN_FLIGHT_SUBMISSIONS) {
        master_semaphore.Wait(signal_value - MAX_IN_FLIGHT_SUBMISSIONS);
    }

#if TRACY_GPU_ENABLED
    auto* profiler_ctx = instance.GetProfilerContext();
    if (profiler_ctx) {
        profiler_scope->~VkCtxScope();
        TracyVkCollect(profiler_ctx, current_cmdbuf);
    }
#endif

    EndRendering();
    Drain();
    draws_since_flush = 0;
    flush_due = false;
    Check(current_cmdbuf.end());

    const vk::Semaphore timeline = master_semaphore.Handle();
    info.AddSignal(timeline, signal_value);

    static constexpr std::array<vk::PipelineStageFlags, 2> wait_stage_masks = {
        vk::PipelineStageFlagBits::eAllCommands,
        vk::PipelineStageFlagBits::eColorAttachmentOutput,
    };

    const vk::TimelineSemaphoreSubmitInfo timeline_si = {
        .waitSemaphoreValueCount = info.num_wait_semas,
        .pWaitSemaphoreValues = info.wait_ticks.data(),
        .signalSemaphoreValueCount = info.num_signal_semas,
        .pSignalSemaphoreValues = info.signal_ticks.data(),
    };

    const vk::SubmitInfo submit_info = {
        .pNext = &timeline_si,
        .waitSemaphoreCount = info.num_wait_semas,
        .pWaitSemaphores = info.wait_semas.data(),
        .pWaitDstStageMask = wait_stage_masks.data(),
        .commandBufferCount = 1U,
        .pCommandBuffers = &current_cmdbuf,
        .signalSemaphoreCount = info.num_signal_semas,
        .pSignalSemaphores = info.signal_semas.data(),
    };

    ImGui::Core::TextureManager::Submit();
    if (IsSyncTraceEnabled()) {
        char waits[160] = "";
        int length = 0;
        // The last signal is this scheduler's own timeline.
        for (u32 i = 0; i < info.num_wait_semas && length < 120; ++i) {
            length += std::snprintf(waits + length, sizeof(waits) - length, " wait %llx@%llu",
                                    static_cast<unsigned long long>(
                                        reinterpret_cast<uintptr_t>(static_cast<VkSemaphore>(
                                            info.wait_semas[i]))),
                                    static_cast<unsigned long long>(info.wait_ticks[i]));
        }
        TraceSync("submit timeline %llx tick %llu%s fence %llx",
                  static_cast<unsigned long long>(
                      reinterpret_cast<uintptr_t>(static_cast<VkSemaphore>(timeline))),
                  static_cast<unsigned long long>(signal_value), waits,
                  static_cast<unsigned long long>(
                      reinterpret_cast<uintptr_t>(static_cast<VkFence>(info.fence))));
    }
    FrameStats::Submit();
    auto submit_result = instance.GetGraphicsQueue().submit(submit_info, info.fence);
    if (IsSyncTraceEnabled()) {
        TraceSync("submit tick %llu returned %d", static_cast<unsigned long long>(signal_value),
                  static_cast<int>(submit_result));
    }
    ASSERT_MSG(submit_result != vk::Result::eErrorDeviceLost, "Device lost during submit");
    if (submit_result != vk::Result::eSuccess) {
        // Whatever was to be signalled by this submission never will be: say so, or the
        // resulting wait looks like a hang out of nowhere.
        LOG_CRITICAL(Render_Vulkan, "Queue submission {} failed: {}", signal_value,
                     vk::to_string(submit_result));
    }

    AllocateWorkerCommandBuffers();

    // Apply pending operations
    PopPendingOperations();
}

void Scheduler::PriorityPendingOpsThread(std::stop_token stoken) {
    Common::SetCurrentThreadName("shadPS4:GpuSchedPriorityPendingOpsRunner");

    while (!stoken.stop_requested()) {
        PendingOp op;
        {
            std::unique_lock lk(priority_pending_ops_mutex);
            priority_pending_ops_cv.wait(lk, stoken,
                                         [this] { return !priority_pending_ops.empty(); });
            if (stoken.stop_requested()) {
                break;
            }

            op = std::move(priority_pending_ops.front());
            priority_pending_ops.pop();
        }

        master_semaphore.Wait(op.gpu_tick);
        if (stoken.stop_requested()) {
            break;
        }

        op.callback();
    }
}

template <typename Commands>
void DynamicState::Commit(const Instance& instance, const Commands& cmdbuf) {
    if (dirty_state.viewports) {
        dirty_state.viewports = false;
        cmdbuf.setViewportWithCount(viewports);
    }
    if (dirty_state.scissors) {
        dirty_state.scissors = false;
        cmdbuf.setScissorWithCount(scissors);
    }
    if (dirty_state.depth_test_enabled) {
        dirty_state.depth_test_enabled = false;
        cmdbuf.setDepthTestEnable(depth_test_enabled);
    }
    if (dirty_state.depth_write_enabled) {
        dirty_state.depth_write_enabled = false;
        // Note that this must be set in a command buffer even if depth test is disabled.
        cmdbuf.setDepthWriteEnable(depth_write_enabled);
    }
    if (depth_test_enabled && dirty_state.depth_compare_op) {
        dirty_state.depth_compare_op = false;
        cmdbuf.setDepthCompareOp(depth_compare_op);
    }
    if (dirty_state.depth_bounds_test_enabled) {
        dirty_state.depth_bounds_test_enabled = false;
        if (instance.IsDepthBoundsSupported()) {
            cmdbuf.setDepthBoundsTestEnable(depth_bounds_test_enabled);
        }
    }
    if (depth_bounds_test_enabled && dirty_state.depth_bounds) {
        dirty_state.depth_bounds = false;
        if (instance.IsDepthBoundsSupported()) {
            cmdbuf.setDepthBounds(depth_bounds_min, depth_bounds_max);
        }
    }
    if (dirty_state.depth_bias_enabled) {
        dirty_state.depth_bias_enabled = false;
        cmdbuf.setDepthBiasEnable(depth_bias_enabled);
    }
    if (depth_bias_enabled && dirty_state.depth_bias) {
        dirty_state.depth_bias = false;
        cmdbuf.setDepthBias(depth_bias_constant, depth_bias_clamp, depth_bias_slope);
    }
    if (dirty_state.stencil_test_enabled) {
        dirty_state.stencil_test_enabled = false;
        cmdbuf.setStencilTestEnable(stencil_test_enabled);
    }
    if (stencil_test_enabled) {
        if (dirty_state.stencil_front_ops && dirty_state.stencil_back_ops &&
            stencil_front_ops == stencil_back_ops) {
            dirty_state.stencil_front_ops = false;
            dirty_state.stencil_back_ops = false;
            cmdbuf.setStencilOp(vk::StencilFaceFlagBits::eFrontAndBack, stencil_front_ops.fail_op,
                                stencil_front_ops.pass_op, stencil_front_ops.depth_fail_op,
                                stencil_front_ops.compare_op);
        } else {
            if (dirty_state.stencil_front_ops) {
                dirty_state.stencil_front_ops = false;
                cmdbuf.setStencilOp(vk::StencilFaceFlagBits::eFront, stencil_front_ops.fail_op,
                                    stencil_front_ops.pass_op, stencil_front_ops.depth_fail_op,
                                    stencil_front_ops.compare_op);
            }
            if (dirty_state.stencil_back_ops) {
                dirty_state.stencil_back_ops = false;
                cmdbuf.setStencilOp(vk::StencilFaceFlagBits::eBack, stencil_back_ops.fail_op,
                                    stencil_back_ops.pass_op, stencil_back_ops.depth_fail_op,
                                    stencil_back_ops.compare_op);
            }
        }
        if (dirty_state.stencil_front_reference && dirty_state.stencil_back_reference &&
            stencil_front_reference == stencil_back_reference) {
            dirty_state.stencil_front_reference = false;
            dirty_state.stencil_back_reference = false;
            cmdbuf.setStencilReference(vk::StencilFaceFlagBits::eFrontAndBack,
                                       stencil_front_reference);
        } else {
            if (dirty_state.stencil_front_reference) {
                dirty_state.stencil_front_reference = false;
                cmdbuf.setStencilReference(vk::StencilFaceFlagBits::eFront,
                                           stencil_front_reference);
            }
            if (dirty_state.stencil_back_reference) {
                dirty_state.stencil_back_reference = false;
                cmdbuf.setStencilReference(vk::StencilFaceFlagBits::eBack, stencil_back_reference);
            }
        }
        if (dirty_state.stencil_front_write_mask && dirty_state.stencil_back_write_mask &&
            stencil_front_write_mask == stencil_back_write_mask) {
            dirty_state.stencil_front_write_mask = false;
            dirty_state.stencil_back_write_mask = false;
            cmdbuf.setStencilWriteMask(vk::StencilFaceFlagBits::eFrontAndBack,
                                       stencil_front_write_mask);
        } else {
            if (dirty_state.stencil_front_write_mask) {
                dirty_state.stencil_front_write_mask = false;
                cmdbuf.setStencilWriteMask(vk::StencilFaceFlagBits::eFront,
                                           stencil_front_write_mask);
            }
            if (dirty_state.stencil_back_write_mask) {
                dirty_state.stencil_back_write_mask = false;
                cmdbuf.setStencilWriteMask(vk::StencilFaceFlagBits::eBack, stencil_back_write_mask);
            }
        }
        if (dirty_state.stencil_front_compare_mask && dirty_state.stencil_back_compare_mask &&
            stencil_front_compare_mask == stencil_back_compare_mask) {
            dirty_state.stencil_front_compare_mask = false;
            dirty_state.stencil_back_compare_mask = false;
            cmdbuf.setStencilCompareMask(vk::StencilFaceFlagBits::eFrontAndBack,
                                         stencil_front_compare_mask);
        } else {
            if (dirty_state.stencil_front_compare_mask) {
                dirty_state.stencil_front_compare_mask = false;
                cmdbuf.setStencilCompareMask(vk::StencilFaceFlagBits::eFront,
                                             stencil_front_compare_mask);
            }
            if (dirty_state.stencil_back_compare_mask) {
                dirty_state.stencil_back_compare_mask = false;
                cmdbuf.setStencilCompareMask(vk::StencilFaceFlagBits::eBack,
                                             stencil_back_compare_mask);
            }
        }
    }
    if (dirty_state.primitive_restart_enable) {
        dirty_state.primitive_restart_enable = false;
        cmdbuf.setPrimitiveRestartEnable(primitive_restart_enable);
    }
    if (dirty_state.rasterizer_discard_enable) {
        dirty_state.rasterizer_discard_enable = false;
        cmdbuf.setRasterizerDiscardEnable(rasterizer_discard_enable);
    }
    if (dirty_state.cull_mode) {
        dirty_state.cull_mode = false;
        cmdbuf.setCullMode(cull_mode);
    }
    if (dirty_state.front_face) {
        dirty_state.front_face = false;
        cmdbuf.setFrontFace(front_face);
    }
    if (dirty_state.blend_constants) {
        dirty_state.blend_constants = false;
        cmdbuf.setBlendConstants(blend_constants.data());
    }
    if (dirty_state.color_write_masks) {
        dirty_state.color_write_masks = false;
        if (instance.IsDynamicColorWriteMaskSupported()) {
            cmdbuf.setColorWriteMaskEXT(0, color_write_masks);
        }
    }
    if (dirty_state.line_width) {
        dirty_state.line_width = false;
        cmdbuf.setLineWidth(line_width);
    }
    if (dirty_state.feedback_loop_enabled && instance.IsAttachmentFeedbackLoopLayoutSupported()) {
        dirty_state.feedback_loop_enabled = false;
        cmdbuf.setAttachmentFeedbackLoopEnableEXT(feedback_loop_enabled
                                                      ? vk::ImageAspectFlagBits::eColor
                                                      : vk::ImageAspectFlagBits::eNone);
    }
}

} // namespace Vulkan
