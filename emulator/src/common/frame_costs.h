// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include "common/types.h"

namespace Common::FrameCosts {

/// SHADPS4_FRAME_STATS: what the threads spent their time on between two frames, for the
/// frames that come late (Vulkan::FrameStats::FrameShown tells them). Every cost adds up its
/// time, its calls and its longest call until the next frame is shown.
enum class Cost : u32 {
    PoolCommit,           ///< sceKernelMemoryPoolCommit, all of it.
    PoolCommitLock,       ///< ... waiting for the memory manager's locks.
    PoolCommitSearch,     ///< ... looking for free pooled memory and keeping the maps.
    PoolCommitMap,        ///< ... mapping it on the host.
    PoolDecommit,         ///< sceKernelMemoryPoolDecommit, all of it.
    PoolDecommitLock,     ///< ... waiting for the memory manager's locks.
    PoolDecommitGpu,      ///< ... telling the GPU caches that the range goes.
    PoolDecommitMaps,     ///< ... keeping the maps.
    PoolDecommitUnmap,    ///< ... unmapping it on the host.
    TextureCacheUnmapLock, ///< A range going away waiting for the texture cache's lock.
    TextureCacheFaultLock, ///< A write to a watched page waiting for the texture cache's lock.
    MemoryOther,          ///< Other calls that change the guest's mappings.
    MemoryReaderLock,     ///< Readers of the mappings (GPU thread copies) waiting for writers.
    ShortSleep,           ///< The title's short sleeps (Unreal polls the GPU with them).
    GpuThreadIdle,        ///< The GPU thread waiting for the title's command lists.
    FenceWait,            ///< Waiting for the GPU to get through submitted work.
    PipelineWait,         ///< Draws waiting for shaders or pipelines to be made.
    TextureUpload,        ///< Bringing the guest's image data to the GPU.
    TextureUploadHash,    ///< ... telling whether GPU-written images changed.
    TextureUploadCopy,    ///< ... copying the guest's data for the GPU.
    TextureUploadDetile,  ///< ... detiling and recording the upload.
    PageFault,            ///< Writes to watched pages.
    Count,
};

inline constexpr const char* Names[] = {
    "pool commits",
    "commit lock waits",
    "commit searches",
    "commit host maps",
    "pool decommits",
    "decommit lock waits",
    "decommit GPU unmaps",
    "decommit map upkeep",
    "decommit host unmaps",
    "texture cache lock waits",
    "fault texture cache waits",
    "other mapping calls",
    "mapping reader waits",
    "short sleeps",
    "GPU thread idle",
    "fence waits",
    "pipeline waits",
    "texture uploads",
    "upload hashing",
    "upload copies",
    "upload detiling",
    "page faults",
};
static_assert(std::size(Names) == static_cast<size_t>(Cost::Count));

struct Totals {
    u64 ns;
    u64 calls;
    u64 longest_ns;
};

inline bool Enabled() {
    static const bool enabled = [] {
        const char* value = std::getenv("SHADPS4_FRAME_STATS");
        return value != nullptr && value[0] != 0 && value[0] != '0';
    }();
    return enabled;
}

namespace Detail {
struct Slot {
    std::atomic<u64> ns{};
    std::atomic<u64> calls{};
    std::atomic<u64> longest_ns{};
};
inline std::array<Slot, static_cast<size_t>(Cost::Count)> slots{};
} // namespace Detail

inline void Add(Cost cost, std::chrono::nanoseconds time) {
    auto& slot = Detail::slots[static_cast<size_t>(cost)];
    const u64 ns = static_cast<u64>(std::max<s64>(time.count(), 0));
    slot.ns.fetch_add(ns, std::memory_order_relaxed);
    slot.calls.fetch_add(1, std::memory_order_relaxed);
    u64 longest = slot.longest_ns.load(std::memory_order_relaxed);
    while (ns > longest &&
           !slot.longest_ns.compare_exchange_weak(longest, ns, std::memory_order_relaxed)) {
    }
}

/// What was spent since the last call.
inline std::array<Totals, static_cast<size_t>(Cost::Count)> Take() {
    std::array<Totals, static_cast<size_t>(Cost::Count)> totals{};
    for (size_t i = 0; i < totals.size(); ++i) {
        auto& slot = Detail::slots[i];
        totals[i] = {slot.ns.exchange(0, std::memory_order_relaxed),
                     slot.calls.exchange(0, std::memory_order_relaxed),
                     slot.longest_ns.exchange(0, std::memory_order_relaxed)};
    }
    return totals;
}

/// Times its scope, or until Stop(); does nothing unless statistics are on.
class Timer {
public:
    explicit Timer(Cost cost_) : cost{cost_}, running{Enabled()} {
        if (running) {
            begin = std::chrono::steady_clock::now();
        }
    }
    ~Timer() {
        Stop();
    }
    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;

    void Stop() {
        if (running) {
            running = false;
            Add(cost, std::chrono::steady_clock::now() - begin);
        }
    }

private:
    Cost cost;
    bool running;
    std::chrono::steady_clock::time_point begin{};
};

} // namespace Common::FrameCosts
