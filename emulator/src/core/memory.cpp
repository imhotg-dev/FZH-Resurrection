// SPDX-FileCopyrightText: Copyright 2025-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <boost/container/small_vector.hpp>
#include "common/alignment.h"
#include "common/assert.h"
#include "common/debug.h"
#ifndef _WIN32
#include <unistd.h>
#endif
#include "common/elf_info.h"
#include "common/frame_costs.h"
#include "core/emulator_settings.h"
#include "core/file_sys/fs.h"
#include "core/libraries/kernel/memory.h"
#include "core/libraries/kernel/orbis_error.h"
#include "core/libraries/kernel/process.h"
#include "core/memory.h"
#include "video_core/renderer_vulkan/vk_rasterizer.h"

namespace Core {

namespace {

/// SHADPS4_FRAME_STATS: how often the title commits and decommits pooled memory, what a call
/// costs and how many physical pieces the areas it touches are made of. Some titles do both
/// every frame, with their rendering waiting on it.
class PoolCallTimer {
public:
    explicit PoolCallTimer(bool decommit_) : decommit{decommit_} {
        if (Enabled()) {
            begin = std::chrono::steady_clock::now();
        }
    }

    ~PoolCallTimer() {
        if (!Enabled()) {
            return;
        }
        static std::atomic<u64> calls[2]{}, spent_ns[2]{}, most_pieces{}, told_s{};
        const auto end = std::chrono::steady_clock::now();
        calls[decommit].fetch_add(1, std::memory_order_relaxed);
        spent_ns[decommit].fetch_add((end - begin).count(), std::memory_order_relaxed);
        u64 most = most_pieces.load(std::memory_order_relaxed);
        while (pieces > most && !most_pieces.compare_exchange_weak(most, pieces)) {
        }
        const u64 now_s =
            std::chrono::duration_cast<std::chrono::seconds>(end.time_since_epoch()).count();
        u64 last = told_s.load(std::memory_order_relaxed);
        if (now_s >= last + 5 && told_s.compare_exchange_strong(last, now_s)) {
            const u64 n[2] = {calls[0].exchange(0), calls[1].exchange(0)};
            const u64 ns[2] = {spent_ns[0].exchange(0), spent_ns[1].exchange(0)};
            const u64 largest = most_pieces.exchange(0);
            if (last != 0 && n[0] + n[1] != 0) {
                const double seconds = double(now_s - last);
                LOG_INFO(Lib_Kernel,
                         "pool memory: {:.0f} commits a second at {:.0f} us each, {:.0f} "
                         "decommits at {:.0f} us each; the largest area touched is in {} "
                         "physical pieces",
                         n[0] / seconds, n[0] ? ns[0] / 1e3 / n[0] : 0.0, n[1] / seconds,
                         n[1] ? ns[1] / 1e3 / n[1] : 0.0, largest);
            }
        }
    }

    void Pieces(u64 count) {
        pieces = std::max(pieces, count);
    }

private:
    static bool Enabled() {
        static const bool enabled = [] {
            const char* value = std::getenv("SHADPS4_FRAME_STATS");
            return value != nullptr && value[0] != 0 && value[0] != '0';
        }();
        return enabled;
    }

    bool decommit;
    u64 pieces{};
    std::chrono::steady_clock::time_point begin{};
};

/// Moves the physical areas of one area behind those of another, which ends where the first
/// starts: the nodes change map, nothing is copied.
void AppendPhysAreas(VirtualMemoryArea& to, u64 base_offset, VirtualMemoryArea& from) {
    auto& areas = from.phys_areas;
    for (auto it = areas.begin(); it != areas.end();) {
        auto node = areas.extract(it++);
        node.key() += base_offset;
        to.phys_areas.insert(to.phys_areas.end(), std::move(node));
    }
}

} // Anonymous namespace

u64 MaxDirectMemorySize() {
    if (!EmulatorSettings.IsNeo() && !EmulatorSettings.IsDevKit()) {
        return ORBIS_KERNEL_TOTAL_MEM;
    }
    return ORBIS_KERNEL_TOTAL_MEM_DEV_PRO;
}

MemoryManager::MemoryManager() {
    LOG_INFO(Kernel_Vmm, "Virtual memory space initialized with regions:");

    // Construct vma_map using the regions reserved by the address space
    auto regions = impl.GetUsableRegions();
    u64 total_usable_space = 0;
    for (auto region : regions) {
        vma_map.emplace(region.lower(),
                        VirtualMemoryArea{region.lower(), region.upper() - region.lower()});
        LOG_INFO(Kernel_Vmm, "{:#x} - {:#x}", region.lower(), region.upper());
    }

    // Pre-initialize direct backing
    auto total_size = MaxDirectMemorySize();
    s32 extra_dmem = EmulatorSettings.GetExtraDmemInMBytes();
    if (extra_dmem != 0) {
        total_size += extra_dmem * 1_MB;
    }
    total_direct_size = total_size;
    dmem_map.clear();
    dmem_map.emplace(0, PhysicalMemoryArea{0, total_direct_size});

    // Pre-initialize flexible backing
    total_flexible_size = ORBIS_KERNEL_FLEXIBLE_MEMORY_SIZE;
    fmem_map.clear();
    fmem_map.emplace(total_size, PhysicalMemoryArea{total_size, total_flexible_size});

    ASSERT_MSG(Libraries::Kernel::sceKernelGetCompiledSdkVersion(&sdk_version) == 0,
               "Failed to get compiled SDK version");
}

MemoryManager::~MemoryManager() = default;

void MemoryManager::SetupMemoryRegions(u64 flexible_size, bool use_extended_mem1,
                                       bool use_extended_mem2) {
    // Calculate actual direct and flexible memory sizes
    const bool is_neo = ::Libraries::Kernel::sceKernelIsNeoMode();
    auto total_size = is_neo ? ORBIS_KERNEL_TOTAL_MEM_PRO : ORBIS_KERNEL_TOTAL_MEM;
    if (EmulatorSettings.IsDevKit()) {
        total_size = is_neo ? ORBIS_KERNEL_TOTAL_MEM_DEV_PRO : ORBIS_KERNEL_TOTAL_MEM_DEV;
    }
    s32 extra_dmem = EmulatorSettings.GetExtraDmemInMBytes();
    if (extra_dmem != 0) {
        LOG_WARNING(Kernel_Vmm,
                    "extraDmemInMbytes is {} MB! Old Direct Size: {:#x} -> New Direct Size: {:#x}",
                    extra_dmem, total_size, total_size + extra_dmem * 1_MB);
        total_size += extra_dmem * 1_MB;
    }
    if (!use_extended_mem1 && is_neo) {
        total_size -= 256_MB;
    }
    if (!use_extended_mem2 && !is_neo) {
        total_size -= 128_MB;
    }

    // Update stored totals
    total_flexible_size = flexible_size - ORBIS_KERNEL_FLEXIBLE_MEMORY_BASE;
    ASSERT_MSG(total_flexible_size >= flexible_usage, "Unable to shrink flexible memory size");
    u64 old_direct_size = total_direct_size;
    total_direct_size = total_size - flexible_size;

    // Limit direct memory space to match actual limit
    auto last_dmem_area = FindDmemArea(total_direct_size);
    ASSERT_MSG(last_dmem_area->second.dma_type == PhysicalMemoryType::Free &&
                   last_dmem_area->second.size >= old_direct_size - total_direct_size,
               "Unable to shrink dmem map");
    last_dmem_area->second.size -= (old_direct_size - total_direct_size);

    LOG_INFO(Kernel_Vmm, "Configured memory regions: flexible size = {:#x}, direct size = {:#x}",
             total_flexible_size, total_direct_size);
}

u64 MemoryManager::ClampRangeSize(VAddr virtual_addr, u64 size) {
    // A range inside one page is mapped whenever its start is: no map lookup for those. Larger
    // ones are looked up: a title may declare a vertex buffer a few kilobytes longer than the
    // memory it mapped, and copying that reads past the mapping.
    if (size == 0 || (virtual_addr >> 12) == ((virtual_addr + size - 1) >> 12)) {
        return size;
    }

    // The same ranges are asked about for every draw, thousands of times a frame, and the lock
    // below is held by whatever thread of the title is mapping or releasing memory (Unreal
    // commits and decommits pool memory all the time): the GPU thread was found waiting for
    // it for an eighth of its time. "Mapped all through", which is nearly every answer, stays
    // good until some of the range is unmapped, which the log of removed ranges tells. A
    // clamped answer can also change when memory is mapped after it: that one stays good
    // until the mappings change at all, which their generation tells: even when at rest, odd
    // while a change is under way. An answer found just before a change that is still under
    // way is as good as asking a moment earlier.
    struct KnownRange {
        VAddr address;
        u64 size;
        u64 generation;
        u64 clamped;
        u64 removals;
    };
    // Two slots for each range, picked by a hash of all of its address: a frame asks about a
    // couple of thousand ranges, many of them a few bytes apart in the same page, and with one
    // slot picked by page number a seventh of the questions found another range in theirs.
    // (On the heap, for the threads that ask: thread-local storage is paid by every thread.)
    thread_local std::unique_ptr<std::array<KnownRange, 8192>> known_table;
    if (!known_table) {
        known_table = std::make_unique<std::array<KnownRange, 8192>>();
    }
    auto& known_ranges = *known_table;
    const u64 slot =
        ((virtual_addr * 0x9E3779B97F4A7C15ULL) ^ (size * 0xC2B2AE3D27D4EB4FULL)) >> 51;
    KnownRange* known = &known_ranges[slot & ~u64{1}];
    for (int way = 0; way < 2; ++way) {
        auto& candidate = known_ranges[(slot & ~u64{1}) + way];
        if (candidate.address != virtual_addr || candidate.size != size) {
            continue;
        }
        if (candidate.clamped == size
                ? removal_log.Untouched(virtual_addr, size, candidate.removals)
                : candidate.generation == (mapping_generation.Load() & ~u64{1}) + 2) {
            return candidate.clamped;
        }
        known = &candidate;
        break;
    }
    if (known->address != virtual_addr || known->size != size) {
        // Not remembered: it takes the empty slot of the two, or else one of them in turn.
        thread_local u64 turn = 0;
        auto& second = known_ranges[(slot & ~u64{1}) + 1];
        if (known->size != 0 && (second.size == 0 || (++turn & 1) != 0)) {
            known = &second;
        }
    }

    // A range the title has just committed, as its buffers of the frame are: the title is busy
    // committing more of them right now, and the lock below would wait for it every time.
    if (u64 seen; removal_log.JustMapped(virtual_addr, size, seen)) {
        *known = KnownRange{virtual_addr, size, 0, size, seen};
        return size;
    }

    Common::FrameCosts::Timer lock_wait{Common::FrameCosts::Cost::MemoryReaderLock};
    std::shared_lock lk{mutex};
    lock_wait.Stop();
    ASSERT_MSG(IsValidMapping(virtual_addr), "Attempted to access invalid address {:#x}",
               virtual_addr);

    // Clamp size to the remaining size of the current VMA.
    auto vma = FindVMA(virtual_addr);
    u64 clamped_size = vma->second.base + vma->second.size - virtual_addr;
    ++vma;

    // Keep adding to the size while there is contigious virtual address space.
    while (vma != vma_map.end() && vma->second.IsMapped() && clamped_size < size) {
        clamped_size += vma->second.size;
        ++vma;
    }
    clamped_size = std::min(clamped_size, size);

    if (size != clamped_size) {
        // Once per second at most: a title that does this does it on every draw.
        static std::atomic<u64> last_report{};
        const u64 now = static_cast<u64>(
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());
        if (last_report.exchange(now) != now) {
            LOG_WARNING(Kernel_Vmm,
                        "Clamped requested buffer range addr={:#x}, size={:#x} to {:#x}",
                        virtual_addr, size, clamped_size);
        }
    }
    // (Two more than the generation, so that an empty slot never matches.)
    // (The lock is still held: no change is under way, and the log's count dates the answer.)
    *known = KnownRange{virtual_addr, size, mapping_generation.Load() + 2, clamped_size,
                        removal_log.Count()};
    return clamped_size;
}

void MemoryManager::SetPrtArea(u32 id, VAddr address, u64 size) {
    PrtArea& area = prt_areas[id];
    if (area.mapped) {
        rasterizer->UnmapMemory(area.start, area.end - area.start);
    }

    area.start = address;
    area.end = address + size;
    area.mapped = true;

    // Pretend the entire PRT area is mapped to avoid GPU tracking errors.
    // The caches will use CopySparseMemory to fetch data which avoids unmapped areas.
    rasterizer->MapMemory(address, size);
}

void MemoryManager::CopySparseMemory(VAddr virtual_addr, u8* dest, u64 size) {
    // The GPU thread reads through here the vertices and textures a title has written since
    // they were last used, dozens of ranges a frame, and was found waiting for the lock below
    // (held by whatever thread of the title is mapping or releasing memory) for a twentieth of
    // its time. Memory found mapped all through stays so until some of it is unmapped, which
    // the log of removed ranges tells (see ClampRangeSize): a range inside such memory is
    // copied without the lock. What is remembered is the mapped memory around a range, no
    // further than the 64 KiB blocks it lies in: titles hand out their memory in such blocks,
    // and a block released next to it must not void the answer.
    struct KnownMapped {
        VAddr begin;
        VAddr end;
        u64 removals;
    };
    thread_local std::unique_ptr<std::array<KnownMapped, 1024>> known_table;
    if (!known_table) {
        known_table = std::make_unique<std::array<KnownMapped, 1024>>();
    }
    auto& known = (*known_table)[(virtual_addr >> 16) & 1023];
    if (size != 0 && known.begin <= virtual_addr && virtual_addr + size <= known.end) {
        // Without it a decommit could unmap the range between the check and the copy.
        MemoryRemovalLog::LocklessRead reading{removal_log};
        if (removal_log.Untouched(known.begin, known.end - known.begin, known.removals)) {
            std::memcpy(dest, std::bit_cast<const u8*>(virtual_addr), size);
            return;
        }
    }

    Common::FrameCosts::Timer lock_wait{Common::FrameCosts::Cost::MemoryReaderLock};
    std::shared_lock lk{mutex};
    lock_wait.Stop();
    ASSERT_MSG(IsValidMapping(virtual_addr), "Attempted to access invalid address {:#x}",
               virtual_addr);

    auto vma = FindVMA(virtual_addr);
    const VAddr asked_begin = virtual_addr;
    const VAddr asked_end = virtual_addr + size;
    const VAddr mapped_begin = vma->first;
    VAddr mapped_end = mapped_begin;
    bool all_mapped = size != 0;
    while (size) {
        u64 copy_size = std::min<u64>(vma->second.size - (virtual_addr - vma->first), size);
        if (vma->second.IsMapped()) {
            std::memcpy(dest, std::bit_cast<const u8*>(virtual_addr), copy_size);
        } else {
            std::memset(dest, 0, copy_size);
            all_mapped = false;
        }
        mapped_end = vma->first + vma->second.size;
        size -= copy_size;
        virtual_addr += copy_size;
        dest += copy_size;
        ++vma;
    }
    if (all_mapped) {
        // (The lock is still held: the log's count dates the answer.)
        known = KnownMapped{
            .begin = std::max(mapped_begin, Common::AlignDown(asked_begin, 64_KB)),
            .end = std::min(mapped_end, Common::AlignUp(asked_end, 64_KB)),
            .removals = removal_log.Count(),
        };
    }
}

bool MemoryManager::TryWriteBacking(void* address, const void* data, u64 size) {
    const auto* source = static_cast<const u8*>(data);
    const VAddr virtual_addr = std::bit_cast<VAddr>(address);

    // The GPU thread writes the title's fences and labels through here, a few bytes at a time
    // into the same pages, and was found waiting for the lock below (held by whatever thread
    // of the title is mapping or releasing memory) for a seventh of its time. Where a page's
    // backing is known and the mappings have not changed since (see ClampRangeSize), the write
    // goes straight there.
    struct KnownPage {
        VAddr page;
        u64 generation;
        u8* backing;
    };
    thread_local std::array<KnownPage, 256> known_pages{};
    const VAddr page = virtual_addr & ~VAddr{0xFFF};
    const bool one_page = size != 0 && page == ((virtual_addr + size - 1) & ~VAddr{0xFFF});
    auto& known = known_pages[(virtual_addr >> 12) & 255];
    if (one_page && known.page == page &&
        known.generation == (mapping_generation.Load() & ~u64{1}) + 2) {
        memcpy(known.backing + (virtual_addr - page), source, size);
        return true;
    }

    Common::FrameCosts::Timer lock_wait{Common::FrameCosts::Cost::MemoryReaderLock};
    std::shared_lock lk{mutex};
    lock_wait.Stop();
    ASSERT_MSG(IsValidMapping(virtual_addr, size), "Attempted to access invalid address {:#x}",
               virtual_addr);

    // The areas are read under the lock taken above: no need to copy them, with their lists of
    // physical pieces, to write through them.
    boost::container::small_vector<const VirtualMemoryArea*, 4> vmas_to_write;
    auto current_vma = FindVMA(virtual_addr);
    while (current_vma != vma_map.end() && current_vma->second.Overlaps(virtual_addr, size)) {
        if (!HasPhysicalBacking(current_vma->second)) {
            break;
        }
        vmas_to_write.push_back(&current_vma->second);
        current_vma++;
    }

    if (vmas_to_write.empty()) {
        return false;
    }

    for (const VirtualMemoryArea* vma_ptr : vmas_to_write) {
        const VirtualMemoryArea& vma = *vma_ptr;
        auto start_in_vma = std::max<VAddr>(virtual_addr, vma.base) - vma.base;
        auto phys_handle = std::prev(vma.phys_areas.upper_bound(start_in_vma));
        for (; phys_handle != vma.phys_areas.end(); phys_handle++) {
            if (!size) {
                break;
            }
            const u64 start_in_dma =
                std::max<u64>(start_in_vma, phys_handle->first) - phys_handle->first;
            u8* backing = impl.BackingBase() + phys_handle->second.base + start_in_dma;
            u64 copy_size = std::min<u64>(size, phys_handle->second.size - start_in_dma);
            // The whole page lies in this one area: its backing is remembered.
            if (const u64 in_page = virtual_addr - page;
                one_page && source == data && copy_size == size && start_in_dma >= in_page &&
                phys_handle->second.size - (start_in_dma - in_page) >= 0x1000) {
                known = KnownPage{page, mapping_generation.Load() + 2, backing - in_page};
            }
            memcpy(backing, source, copy_size);
            source += copy_size;
            size -= copy_size;
        }
    }

    return true;
}

PAddr MemoryManager::PoolExpand(PAddr search_start, PAddr search_end, u64 size, u64 alignment) {
    std::scoped_lock lk{mutex, unmap_mutex};
    alignment = alignment > 0 ? alignment : 64_KB;

    auto dmem_area = FindDmemArea(search_start);
    auto mapping_start = search_start > dmem_area->second.base
                             ? Common::AlignUp(search_start, alignment)
                             : Common::AlignUp(dmem_area->second.base, alignment);
    auto mapping_end = mapping_start + size;

    // Find the first free, large enough dmem area in the range.
    while (dmem_area->second.dma_type != PhysicalMemoryType::Free ||
           dmem_area->second.GetEnd() < mapping_end) {
        // The current dmem_area isn't suitable, move to the next one.
        dmem_area++;
        if (dmem_area == dmem_map.end()) {
            break;
        }

        // Update local variables based on the new dmem_area
        mapping_start = Common::AlignUp(dmem_area->second.base, alignment);
        mapping_end = mapping_start + size;
    }

    if (dmem_area == dmem_map.end()) {
        // There are no suitable mappings in this range
        LOG_ERROR(Kernel_Vmm, "Unable to find free direct memory area: size = {:#x}", size);
        return -1;
    }

    // Add the allocated region to the list and commit its pages.
    auto& area = CarvePhysArea(dmem_map, mapping_start, size)->second;
    area.dma_type = PhysicalMemoryType::Pooled;
    area.memory_type = 3;

    // Track how much dmem was allocated for pools.
    pool_budget += size;

    return mapping_start;
}

PAddr MemoryManager::Allocate(PAddr search_start, PAddr search_end, u64 size, u64 alignment,
                              s32 memory_type) {
    Common::FrameCosts::Timer cost{Common::FrameCosts::Cost::MemoryOther};
    std::scoped_lock lk{mutex, unmap_mutex};
    alignment = alignment > 0 ? alignment : 16_KB;

    auto dmem_area = FindDmemArea(search_start);
    auto mapping_start =
        Common::AlignUp(std::max<PAddr>(search_start, dmem_area->second.base), alignment);
    auto mapping_end = mapping_start + size;

    // Find the first free, large enough dmem area in the range.
    while (dmem_area->second.dma_type != PhysicalMemoryType::Free ||
           dmem_area->second.GetEnd() < mapping_end) {
        // The current dmem_area isn't suitable, move to the next one.
        dmem_area++;
        if (dmem_area == dmem_map.end()) {
            break;
        }

        // Update local variables based on the new dmem_area
        mapping_start = Common::AlignUp(dmem_area->second.base, alignment);
        mapping_end = mapping_start + size;
    }

    if (dmem_area == dmem_map.end() || mapping_end > search_end) {
        // There are no suitable mappings in this range
        LOG_ERROR(Kernel_Vmm, "Unable to find free direct memory area: size = {:#x}", size);
        return -1;
    }

    // Add the allocated region to the list and commit its pages.
    auto& area = CarvePhysArea(dmem_map, mapping_start, size)->second;
    area.memory_type = memory_type;
    area.dma_type = PhysicalMemoryType::Allocated;
    MergeAdjacent(dmem_map, dmem_area);

    return mapping_start;
}

s32 MemoryManager::Free(PAddr phys_addr, u64 size, bool is_checked) {
    // Basic bounds checking
    if (phys_addr > total_direct_size || (is_checked && phys_addr + size > total_direct_size)) {
        LOG_ERROR(Kernel_Vmm, "phys_addr {:#x}, size {:#x} goes outside dmem map", phys_addr, size);
        if (is_checked) {
            return ORBIS_KERNEL_ERROR_ENOENT;
        }
        return ORBIS_OK;
    }

    Common::FrameCosts::Timer cost{Common::FrameCosts::Cost::MemoryOther};
    std::scoped_lock lk{unmap_mutex};
    // If this is a checked free, then all direct memory in range must be allocated.
    std::vector<std::pair<PAddr, u64>> free_list;
    u64 remaining_size = size;
    auto phys_handle = FindDmemArea(phys_addr);
    for (; phys_handle != dmem_map.end(); phys_handle++) {
        if (remaining_size == 0) {
            // Done searching
            break;
        }
        auto& dmem_area = phys_handle->second;
        if (dmem_area.dma_type == PhysicalMemoryType::Free) {
            if (is_checked) {
                // Checked frees will error if anything in the area isn't allocated.
                // Unchecked frees will just ignore free areas.
                LOG_ERROR(Kernel_Vmm, "Attempting to release a free dmem area");
                return ORBIS_KERNEL_ERROR_ENOENT;
            }
            continue;
        }

        // Store physical address and size to release
        const PAddr current_phys_addr = std::max<PAddr>(phys_addr, phys_handle->first);
        const u64 start_in_dma = current_phys_addr - phys_handle->first;
        const u64 size_in_dma =
            std::min<u64>(remaining_size, phys_handle->second.size - start_in_dma);
        free_list.emplace_back(current_phys_addr, size_in_dma);

        // Track remaining size to free
        remaining_size -= size_in_dma;
    }

    // Release any dmem mappings that reference this physical block.
    std::vector<std::pair<VAddr, u64>> remove_list;
    for (const auto& [addr, mapping] : vma_map) {
        if (mapping.type != VMAType::Direct) {
            continue;
        }
        for (auto& [offset_in_vma, phys_mapping] : mapping.phys_areas) {
            if (phys_addr + size > phys_mapping.base &&
                phys_addr < phys_mapping.base + phys_mapping.size) {
                const u64 phys_offset =
                    std::max<u64>(phys_mapping.base, phys_addr) - phys_mapping.base;
                const VAddr addr_in_vma = mapping.base + offset_in_vma + phys_offset;
                const u64 unmap_size = std::min<u64>(phys_mapping.size - phys_offset, size);

                // Unmapping might erase from vma_map. We can't do it here.
                remove_list.emplace_back(addr_in_vma, unmap_size);
            }
        }
    }

    // Early unmap from GPU to avoid deadlocking.
    for (auto& [addr, unmap_size] : remove_list) {
        if (IsValidGpuMapping(addr, unmap_size)) {
            rasterizer->UnmapMemory(addr, unmap_size);
        }
    }

    // Acquire writer lock
    std::scoped_lock lk2{mutex};
    auto mapping_mutation = mapping_generation.BeginMutation();
    removal_log.NoteAll();

    for (const auto& [addr, size] : remove_list) {
        LOG_INFO(Kernel_Vmm, "Unmapping direct mapping {:#x} with size {:#x}", addr, size);
        UnmapMemoryImpl(addr, size);
    }

    // Unmap all dmem areas within this area.
    for (auto& [phys_addr, size] : free_list) {
        // Carve a free dmem area in place of this one.
        const auto dmem_handle = CarvePhysArea(dmem_map, phys_addr, size);
        auto& new_dmem_area = dmem_handle->second;
        new_dmem_area.dma_type = PhysicalMemoryType::Free;
        new_dmem_area.memory_type = 0;

        // Merge the new dmem_area with dmem_map
        MergeAdjacent(dmem_map, dmem_handle);
    }

    return ORBIS_OK;
}

s32 MemoryManager::PoolCommit(VAddr virtual_addr, u64 size, MemoryProt prot, s32 mtype) {
    PoolCallTimer timer{false};
    using Common::FrameCosts::Cost;
    Common::FrameCosts::Timer cost{Cost::PoolCommit};
    Common::FrameCosts::Timer lock_wait{Cost::PoolCommitLock};
    std::scoped_lock lk{unmap_mutex};
    std::unique_lock lk2{mutex};
    lock_wait.Stop();
    const auto search_begin = Common::FrameCosts::Enabled()
                                  ? std::chrono::steady_clock::now()
                                  : std::chrono::steady_clock::time_point{};
    std::chrono::nanoseconds host_map{};
    auto mapping_mutation = mapping_generation.BeginMutation();
    ASSERT_MSG(IsValidMapping(virtual_addr, size), "Attempted to access invalid address {:#x}",
               virtual_addr);

    // Input addresses to PoolCommit are treated as fixed, and have a constant alignment.
    const u64 alignment = 64_KB;
    VAddr mapped_addr = Common::AlignUp(virtual_addr, alignment);

    auto& vma = FindVMA(mapped_addr)->second;
    if (vma.type != VMAType::PoolReserved) {
        // If we're attempting to commit non-pooled memory, return EINVAL
        LOG_ERROR(Kernel_Vmm, "Attempting to commit non-pooled memory at {:#x}", mapped_addr);
        return ORBIS_KERNEL_ERROR_EINVAL;
    }

    if (!vma.Contains(mapped_addr, size)) {
        // If there's not enough space to commit, return EINVAL
        LOG_ERROR(Kernel_Vmm,
                  "Pooled region {:#x} to {:#x} is not large enough to commit from {:#x} to {:#x}",
                  vma.base, vma.base + vma.size, mapped_addr, mapped_addr + size);
        return ORBIS_KERNEL_ERROR_EINVAL;
    }

    if (pool_budget <= size) {
        // If there isn't enough pooled memory to perform the mapping, return ENOMEM
        LOG_ERROR(Kernel_Vmm, "Not enough pooled memory to perform mapping");
        return ORBIS_KERNEL_ERROR_ENOMEM;
    } else {
        // Track how much pooled memory this commit will take
        pool_budget -= size;
    }

    if (True(prot & MemoryProt::CpuWrite)) {
        // On PS4, read is appended to write mappings.
        prot |= MemoryProt::CpuRead;
    }

    // Create the virtual mapping for the commit
    const auto new_vma_handle = CarveVMA(virtual_addr, size);
    auto& new_vma = new_vma_handle->second;
    new_vma.disallow_merge = false;
    new_vma.prot = prot;
    new_vma.name = "anon";
    new_vma.type = Core::VMAType::Pooled;
    new_vma.phys_areas.clear();

    // Find suitable physical addresses
    auto handle = dmem_map.begin();
    u64 remaining_size = size;
    VAddr current_addr = mapped_addr;
    while (handle != dmem_map.end() && remaining_size > 0) {
        if (handle->second.dma_type != PhysicalMemoryType::Pooled) {
            // Non-pooled means it's either not for pool use, or already committed.
            handle++;
            continue;
        }

        // On PS4, commits can make sparse physical mappings.
        u64 size_to_map = std::min<u64>(remaining_size, handle->second.size);

        // Use the start of this area as the physical backing for this mapping.
        const auto new_dmem_handle = CarvePhysArea(dmem_map, handle->second.base, size_to_map);
        auto& new_dmem_area = new_dmem_handle->second;
        new_dmem_area.dma_type = PhysicalMemoryType::Committed;
        new_dmem_area.memory_type = mtype;

        // Add the dmem area to this vma, merge it with any similar tracked areas.
        new_vma.phys_areas[current_addr - mapped_addr] = new_dmem_handle->second;
        MergeAdjacent(new_vma.phys_areas, new_vma.phys_areas.find(current_addr - mapped_addr));

        // Perform an address space mapping for each physical area
        const auto map_begin =
            Common::FrameCosts::Enabled() ? std::chrono::steady_clock::now()
                                          : std::chrono::steady_clock::time_point{};
        void* out_addr = impl.Map(current_addr, size_to_map, new_dmem_area.base);
        if (Common::FrameCosts::Enabled()) {
            host_map += std::chrono::steady_clock::now() - map_begin;
        }
        // Tracy memory tracking breaks from merging memory areas. Disabled for now.
        // TRACK_ALLOC(out_addr, size_to_map, "VMEM");

        handle = MergeAdjacent(dmem_map, new_dmem_handle);
        current_addr += size_to_map;
        remaining_size -= size_to_map;
        handle++;
    }
    ASSERT_MSG(remaining_size == 0, "Failed to commit pooled memory");

    // Merge this VMA with similar nearby areas
    timer.Pieces(MergeAdjacent(vma_map, new_vma_handle)->second.phys_areas.size());

    if (mapped_addr == virtual_addr) {
        removal_log.NoteAdded(virtual_addr, size);
    }
    mapping_mutation.Finish();
    lk2.unlock();
    if (Common::FrameCosts::Enabled()) {
        Common::FrameCosts::Add(Cost::PoolCommitSearch,
                                std::chrono::steady_clock::now() - search_begin - host_map);
        Common::FrameCosts::Add(Cost::PoolCommitMap, host_map);
    }
    if (IsValidGpuMapping(mapped_addr, size)) {
        rasterizer->MapMemory(mapped_addr, size);
        // Watched memory loses its execute permission (PageManager::Protect).
        if (False(prot & MemoryProt::CpuExec)) {
            rasterizer->NotePoolCommit(mapped_addr, size);
        }
    }

    return ORBIS_OK;
}

MemoryManager::VMAHandle MemoryManager::CreateArea(VAddr virtual_addr, u64 size, MemoryProt prot,
                                                   MemoryMapFlags flags, VMAType type,
                                                   std::string_view name, u64 alignment) {
    // Locate the VMA representing the requested region
    auto vma = FindVMA(virtual_addr)->second;
    if (True(flags & MemoryMapFlags::Fixed)) {
        // If fixed is specified, map directly to the region of virtual_addr + size.
        // Callers should check to ensure the NoOverwrite flag is handled appropriately beforehand.
        auto unmap_addr = virtual_addr;
        auto unmap_size = size;
        while (unmap_size > 0) {
            auto unmapped = UnmapBytesFromEntry(unmap_addr, vma, unmap_size);
            unmap_addr += unmapped;
            unmap_size -= unmapped;
            vma = FindVMA(unmap_addr)->second;
        }
    }
    vma = FindVMA(virtual_addr)->second;

    // By this point, vma should be free and ready to map.
    // Caller performs address searches for non-fixed mappings before this.
    ASSERT_MSG(vma.IsFree(), "VMA to map is not free");

    // Create a memory area representing this mapping.
    const auto new_vma_handle = CarveVMA(virtual_addr, size);
    auto& new_vma = new_vma_handle->second;
    const bool is_exec = True(prot & MemoryProt::CpuExec);
    if (True(prot & MemoryProt::CpuWrite)) {
        // On PS4, read is appended to write mappings.
        prot |= MemoryProt::CpuRead;
    }

    // Update VMA appropriately.
    new_vma.disallow_merge = True(flags & MemoryMapFlags::NoCoalesce);
    new_vma.prot = prot;
    new_vma.name = name;
    new_vma.type = type;
    new_vma.phys_areas.clear();
    return new_vma_handle;
}

s32 MemoryManager::MapMemory(void** out_addr, VAddr virtual_addr, u64 size, MemoryProt prot,
                             MemoryMapFlags flags, VMAType type, std::string_view name,
                             bool validate_dmem, PAddr phys_addr, u64 alignment) {
    // Certain games perform flexible mappings on loop to determine
    // the available flexible memory size. Questionable but we need to handle this.
    if (type == VMAType::Flexible && flexible_usage + size > total_flexible_size) {
        LOG_ERROR(Kernel_Vmm,
                  "Out of flexible memory, available flexible memory = {:#x}"
                  " requested size = {:#x}",
                  total_flexible_size - flexible_usage, size);
        return ORBIS_KERNEL_ERROR_EINVAL;
    }
    Common::FrameCosts::Timer cost{Common::FrameCosts::Cost::MemoryOther};
    std::scoped_lock lk{unmap_mutex};

    PhysHandle dmem_area;
    // Validate the requested physical address range
    if (phys_addr != -1) {
        if (total_direct_size < phys_addr + size) {
            LOG_ERROR(Kernel_Vmm, "Unable to map {:#x} bytes at physical address {:#x}", size,
                      phys_addr);
            return ORBIS_KERNEL_ERROR_ENOMEM;
        }

        // Validate direct memory areas involved in this call.
        auto dmem_area = FindDmemArea(phys_addr);
        while (dmem_area != dmem_map.end() && dmem_area->second.base < phys_addr + size) {
            // If any requested dmem area is not allocated, return an error.
            if (dmem_area->second.dma_type != PhysicalMemoryType::Allocated &&
                dmem_area->second.dma_type != PhysicalMemoryType::Mapped) {
                LOG_ERROR(Kernel_Vmm, "Unable to map {:#x} bytes at physical address {:#x}", size,
                          phys_addr);
                return ORBIS_KERNEL_ERROR_ENOMEM;
            }

            // If we need to perform extra validation, then check for Mapped dmem areas too.
            if (validate_dmem && dmem_area->second.dma_type == PhysicalMemoryType::Mapped) {
                LOG_ERROR(Kernel_Vmm, "Unable to map {:#x} bytes at physical address {:#x}", size,
                          phys_addr);
                return ORBIS_KERNEL_ERROR_EBUSY;
            }

            dmem_area++;
        }
    }

    if (True(flags & MemoryMapFlags::Fixed) && True(flags & MemoryMapFlags::NoOverwrite)) {
        // Perform necessary error checking for Fixed & NoOverwrite case
        ASSERT_MSG(IsValidMapping(virtual_addr, size), "Attempted to access invalid address {:#x}",
                   virtual_addr);
        auto vma = FindVMA(virtual_addr)->second;
        auto remaining_size = vma.base + vma.size - virtual_addr;
        if (!vma.IsFree() || remaining_size < size) {
            LOG_ERROR(Kernel_Vmm, "Unable to map {:#x} bytes at address {:#x}", size, virtual_addr);
            return ORBIS_KERNEL_ERROR_ENOMEM;
        }
    } else if (False(flags & MemoryMapFlags::Fixed)) {
        // Find a free virtual addr to map
        alignment = alignment > 0 ? alignment : 16_KB;
        virtual_addr = virtual_addr == 0 ? DEFAULT_MAPPING_BASE : virtual_addr;
        virtual_addr = SearchFree(virtual_addr, size, alignment);
        if (virtual_addr == -1) {
            // No suitable memory areas to map to
            return ORBIS_KERNEL_ERROR_ENOMEM;
        }
    }

    // Perform early GPU unmap to avoid potential deadlocks
    if (IsValidGpuMapping(virtual_addr, size)) {
        rasterizer->UnmapMemory(virtual_addr, size);
    }

    // Acquire writer lock.
    std::unique_lock lk2{mutex};
    auto mapping_mutation = mapping_generation.BeginMutation();
    removal_log.NoteAll();

    // Create VMA representing this mapping.
    auto new_vma_handle = CreateArea(virtual_addr, size, prot, flags, type, name, alignment);
    auto& new_vma = new_vma_handle->second;
    auto mapped_addr = new_vma.base;
    bool is_exec = True(prot & MemoryProt::CpuExec);

    // If type is Flexible, we need to track how much flexible memory is used here.
    // We also need to determine a reasonable physical base to perform this mapping at.
    if (type == VMAType::Flexible) {
        // Find suitable physical addresses
        auto handle = fmem_map.begin();
        u64 remaining_size = size;
        VAddr current_addr = mapped_addr;
        while (handle != fmem_map.end() && remaining_size != 0) {
            if (handle->second.dma_type != PhysicalMemoryType::Free) {
                // If the handle isn't free, we cannot use it.
                handle++;
                continue;
            }

            // Determine the size we can map here.
            u64 size_to_map = std::min<u64>(remaining_size, handle->second.size);

            // Create a physical area
            const auto new_fmem_handle = CarvePhysArea(fmem_map, handle->second.base, size_to_map);
            auto& new_fmem_area = new_fmem_handle->second;
            new_fmem_area.dma_type = PhysicalMemoryType::Flexible;

            // Add the new area to the vma, merge it with any similar tracked areas.
            new_vma.phys_areas[current_addr - mapped_addr] = new_fmem_handle->second;
            MergeAdjacent(new_vma.phys_areas, new_vma.phys_areas.find(current_addr - mapped_addr));

            // Perform an address space mapping for each physical area
            void* out_addr = impl.Map(current_addr, size_to_map, new_fmem_area.base, is_exec);
            // Tracy memory tracking breaks from merging memory areas. Disabled for now.
            // TRACK_ALLOC(out_addr, size_to_map, "VMEM");

            // Merge this handle with adjacent areas
            handle = MergeAdjacent(fmem_map, new_fmem_handle);

            // Get the next flexible area.
            current_addr += size_to_map;
            remaining_size -= size_to_map;
            flexible_usage += size_to_map;
            handle++;
        }
        ASSERT_MSG(remaining_size == 0, "Failed to map physical memory");
    } else if (type == VMAType::Direct) {
        // Map the physical memory for this direct memory mapping.
        auto current_phys_addr = phys_addr;
        u64 remaining_size = size;
        auto dmem_area = FindDmemArea(phys_addr);
        while (dmem_area != dmem_map.end() && remaining_size > 0) {
            // Carve a new dmem area in place of this one with the appropriate type.
            // Ensure the carved area only covers the current dmem area.
            const auto start_phys_addr = std::max<PAddr>(current_phys_addr, dmem_area->second.base);
            const auto offset_in_dma = start_phys_addr - dmem_area->second.base;
            const auto size_in_dma =
                std::min<u64>(dmem_area->second.size - offset_in_dma, remaining_size);
            const auto dmem_handle = CarvePhysArea(dmem_map, start_phys_addr, size_in_dma);
            auto& new_dmem_area = dmem_handle->second;
            new_dmem_area.dma_type = PhysicalMemoryType::Mapped;

            // Add the dmem area to this vma, merge it with any similar tracked areas.
            const u64 offset_in_vma = current_phys_addr - phys_addr;
            new_vma.phys_areas[offset_in_vma] = dmem_handle->second;
            MergeAdjacent(new_vma.phys_areas, new_vma.phys_areas.find(offset_in_vma));

            // Merge the new dmem_area with dmem_map
            MergeAdjacent(dmem_map, dmem_handle);

            // Get the next relevant dmem area.
            current_phys_addr += size_in_dma;
            remaining_size -= size_in_dma;
            dmem_area = FindDmemArea(current_phys_addr);
        }
        ASSERT_MSG(remaining_size == 0, "Failed to map physical memory");
    }

    if (new_vma.type != VMAType::Direct || sdk_version >= Common::ElfInfo::FW_200) {
        // Merge this VMA with similar nearby areas
        // Direct memory mappings only coalesce on SDK version 2.00 or later.
        MergeAdjacent(vma_map, new_vma_handle);
    }

    if (type != VMAType::Reserved && type != VMAType::PoolReserved) {
        // Flexible address space mappings were performed while finding direct memory areas.
        if (type != VMAType::Flexible) {
            impl.Map(mapped_addr, size, phys_addr, is_exec);
            // Tracy memory tracking breaks from merging memory areas. Disabled for now.
            // TRACK_ALLOC(mapped_addr, size, "VMEM");
        }

        mapping_mutation.Finish();
        lk2.unlock();

        // If this is not a reservation, then map to GPU and address space
        if (IsValidGpuMapping(mapped_addr, size)) {
            rasterizer->MapMemory(mapped_addr, size);
        }
    } else {
        mapping_mutation.Finish();
        lk2.unlock();
    }

    // Written with the lock released: a write that faults is handled by the GPU caches, and the
    // GPU thread may be waiting for this lock with theirs held.
    *out_addr = std::bit_cast<void*>(mapped_addr);
    return ORBIS_OK;
}

s32 MemoryManager::MapFile(void** out_addr, VAddr virtual_addr, u64 size, MemoryProt prot,
                           MemoryMapFlags flags, s32 fd, s64 phys_addr) {
    uintptr_t handle = 0;
    Common::FrameCosts::Timer cost{Common::FrameCosts::Cost::MemoryOther};
    std::scoped_lock lk{unmap_mutex};
    // Get the file to map
    auto* h = Common::Singleton<Core::FileSys::HandleTable>::Instance();
    auto file = h->GetFile(fd);
    if (file == nullptr) {
        LOG_WARNING(Kernel_Vmm, "Invalid file for mmap, fd {}", fd);
        return ORBIS_KERNEL_ERROR_EBADF;
    }

    if (file->type != Core::FileSys::FileType::Regular) {
        LOG_WARNING(Kernel_Vmm, "Unsupported file type for mmap, fd {}", fd);
        return ORBIS_KERNEL_ERROR_EBADF;
    }

    if (True(prot & MemoryProt::CpuWrite)) {
        // On PS4, read is appended to write mappings.
        prot |= MemoryProt::CpuRead;
    }

    handle = file->f.GetFileMapping();

    if (False(file->f.GetAccessMode() & Common::FS::FileAccessMode::Write) &&
        False(file->f.GetAccessMode() & Common::FS::FileAccessMode::Append)) {
        // If the file does not have write access, ensure prot does not contain write
        // permissions. On real hardware, these mappings succeed, but the memory cannot be
        // written to.
        prot &= ~MemoryProt::CpuWrite;
    }

    if (prot >= MemoryProt::GpuRead) {
        // On real hardware, GPU file mmaps cause a full system crash due to an internal error.
        ASSERT_MSG(false, "Files cannot be mapped to GPU memory");
    }

    if (True(prot & MemoryProt::CpuExec)) {
        // On real hardware, execute permissions are silently removed.
        prot &= ~MemoryProt::CpuExec;
    }

    if (True(flags & MemoryMapFlags::Fixed) && True(flags & MemoryMapFlags::NoOverwrite)) {
        ASSERT_MSG(IsValidMapping(virtual_addr, size), "Attempted to access invalid address {:#x}",
                   virtual_addr);
        auto vma = FindVMA(virtual_addr)->second;

        auto remaining_size = vma.base + vma.size - virtual_addr;
        if (!vma.IsFree() || remaining_size < size) {
            LOG_ERROR(Kernel_Vmm, "Unable to map {:#x} bytes at address {:#x}", size, virtual_addr);
            return ORBIS_KERNEL_ERROR_ENOMEM;
        }
    } else if (False(flags & MemoryMapFlags::Fixed)) {
        virtual_addr = virtual_addr == 0 ? DEFAULT_MAPPING_BASE : virtual_addr;
        virtual_addr = SearchFree(virtual_addr, size, 16_KB);
        if (virtual_addr == -1) {
            // No suitable memory areas to map to
            return ORBIS_KERNEL_ERROR_ENOMEM;
        }
    }

    // Perform early GPU unmap to avoid potential deadlocks
    if (IsValidGpuMapping(virtual_addr, size)) {
        rasterizer->UnmapMemory(virtual_addr, size);
    }

    // Aquire writer lock
    std::unique_lock lk2{mutex};
    auto mapping_mutation = mapping_generation.BeginMutation();
    removal_log.NoteAll();

    // Update VMA map and map to address space.
    auto new_vma_handle = CreateArea(virtual_addr, size, prot, flags, VMAType::File, "anon", 0);

    auto& new_vma = new_vma_handle->second;
    new_vma.fd = fd;
    auto mapped_addr = new_vma.base;
    bool is_exec = True(prot & MemoryProt::CpuExec);

    impl.MapFile(mapped_addr, size, phys_addr, std::bit_cast<u32>(prot), handle);

#ifndef _WIN32
    // PS4 pages are 16KB and mmap zero-fills the mapped tail past EOF. Host pages
    // are 4KB, so host pages fully past EOF raise SIGBUS on access (e.g. IL2CPP
    // reading past the end of global-metadata.dat). Back that tail with anonymous
    // zero pages to match PS4 semantics.
    const u64 file_size = file->f.GetSize();
    const u64 file_bytes =
        file_size > static_cast<u64>(phys_addr) ? file_size - static_cast<u64>(phys_addr) : 0;
    const u64 host_page = static_cast<u64>(sysconf(_SC_PAGESIZE));
    const u64 valid_size = std::min(size, Common::AlignUp(file_bytes, host_page));
    if (valid_size < size) {
        impl.Map(mapped_addr + valid_size, size - valid_size);
    }
#endif

    mapping_mutation.Finish();
    lk2.unlock();
    *out_addr = std::bit_cast<void*>(mapped_addr);
    return ORBIS_OK;
}

s32 MemoryManager::PoolDecommit(VAddr virtual_addr, u64 size) {
    PoolCallTimer timer{true};
    using Common::FrameCosts::Cost;
    Common::FrameCosts::Timer cost{Cost::PoolDecommit};
    Common::FrameCosts::Timer lock_wait{Cost::PoolDecommitLock};
    std::scoped_lock lk{unmap_mutex};
    lock_wait.Stop();
    ASSERT_MSG(IsValidMapping(virtual_addr, size), "Attempted to access invalid address {:#x}",
               virtual_addr);

    // Do an initial search to ensure this decommit is valid.
    auto it = FindVMA(virtual_addr);
    while (it != vma_map.end() && it->second.base + it->second.size <= virtual_addr + size) {
        if (it->second.type != VMAType::PoolReserved && it->second.type != VMAType::Pooled) {
            LOG_ERROR(Kernel_Vmm, "Attempting to decommit non-pooled memory!");
            return ORBIS_KERNEL_ERROR_EINVAL;
        }
        it++;
    }

    // Perform early GPU unmap to avoid potential deadlocks
    if (IsValidGpuMapping(virtual_addr, size)) {
        Common::FrameCosts::Timer gpu{Cost::PoolDecommitGpu};
        rasterizer->UnmapMemory(virtual_addr, size);
    }

    // Aquire writer mutex
    Common::FrameCosts::Timer writer_wait{Cost::PoolDecommitLock};
    std::scoped_lock lk2{mutex};
    writer_wait.Stop();
    Common::FrameCosts::Timer upkeep{Cost::PoolDecommitMaps};
    const auto mapping_mutation = mapping_generation.BeginMutation();
    removal_log.Note(virtual_addr, size);

    // Loop through all vmas in the area, unmap them.
    u64 remaining_size = size;
    VAddr current_addr = virtual_addr;
    while (remaining_size != 0) {
        const auto handle = FindVMA(current_addr);
        const auto& vma_base = handle->second;
        const auto start_in_vma = current_addr - vma_base.base;
        const auto size_in_vma = std::min<u64>(remaining_size, vma_base.size - start_in_vma);
        timer.Pieces(vma_base.phys_areas.size());
        if (vma_base.type == VMAType::Pooled) {
            // Track how much pooled memory is decommitted
            pool_budget += size_in_vma;

            // Re-pool the direct memory used by this mapping
            u64 size_to_free = size_in_vma;
            auto phys_handle = std::prev(vma_base.phys_areas.upper_bound(start_in_vma));
            while (phys_handle != vma_base.phys_areas.end() && size_to_free > 0) {
                // Calculate physical memory offset, address, and size
                u64 dma_offset =
                    std::max<PAddr>(phys_handle->first, start_in_vma) - phys_handle->first;
                PAddr phys_addr = phys_handle->second.base + dma_offset;
                u64 size_in_dma =
                    std::min<u64>(size_to_free, phys_handle->second.size - dma_offset);

                // Create a new dmem area reflecting the pooled region
                const auto new_dmem_handle = CarvePhysArea(dmem_map, phys_addr, size_in_dma);
                auto& new_dmem_area = new_dmem_handle->second;
                new_dmem_area.dma_type = PhysicalMemoryType::Pooled;

                // Coalesce with nearby direct memory areas.
                MergeAdjacent(dmem_map, new_dmem_handle);

                // Increment loop
                size_to_free -= size_in_dma;
                phys_handle++;
            }
            ASSERT_MSG(size_to_free == 0, "Failed to decommit pooled memory");
        }

        // Mark region as pool reserved and attempt to coalesce it with neighbours.
        const auto new_it = CarveVMA(current_addr, size_in_vma);
        auto& vma = new_it->second;
        vma.type = VMAType::PoolReserved;
        vma.prot = MemoryProt::NoAccess;
        vma.disallow_merge = false;
        vma.name = "anon";
        vma.phys_areas.clear();
        MergeAdjacent(vma_map, new_it);

        current_addr += size_in_vma;
        remaining_size -= size_in_vma;
    }

    upkeep.Stop();
    // Unmap from address space
    Common::FrameCosts::Timer host_unmap{Cost::PoolDecommitUnmap};
    impl.Unmap(virtual_addr, size);
    // Tracy memory tracking breaks from merging memory areas. Disabled for now.
    // TRACK_FREE(virtual_addr, "VMEM");

    return ORBIS_OK;
}

s32 MemoryManager::UnmapMemory(VAddr virtual_addr, u64 size) {
    if (size == 0) {
        return ORBIS_OK;
    }

    Common::FrameCosts::Timer cost{Common::FrameCosts::Cost::MemoryOther};
    std::scoped_lock lk{unmap_mutex};
    // Align address and size appropriately
    virtual_addr = Common::AlignDown(virtual_addr, 16_KB);
    size = Common::AlignUp(size, 16_KB);
    ASSERT_MSG(IsValidMapping(virtual_addr, size), "Attempted to access invalid address {:#x}",
               virtual_addr);

    // If the requested range has GPU access, unmap from GPU.
    if (IsValidGpuMapping(virtual_addr, size)) {
        rasterizer->UnmapMemory(virtual_addr, size);
    }

    // Acquire writer lock.
    std::scoped_lock lk2{mutex};
    const auto mapping_mutation = mapping_generation.BeginMutation();
    removal_log.Note(virtual_addr, size);
    return UnmapMemoryImpl(virtual_addr, size);
}

u64 MemoryManager::UnmapBytesFromEntry(VAddr virtual_addr, VirtualMemoryArea vma_base, u64 size) {
    const auto start_in_vma = virtual_addr - vma_base.base;
    const auto size_in_vma = std::min<u64>(vma_base.size - start_in_vma, size);
    const auto vma_type = vma_base.type;
    if (vma_base.type == VMAType::Free || vma_base.type == VMAType::Pooled) {
        return size_in_vma;
    }

    VAddr current_addr = virtual_addr;
    if (vma_base.phys_areas.size() > 0) {
        u64 size_to_free = size_in_vma;
        auto phys_handle = std::prev(vma_base.phys_areas.upper_bound(start_in_vma));
        while (phys_handle != vma_base.phys_areas.end() && size_to_free > 0) {
            // Calculate physical memory offset, address, and size
            u64 dma_offset = std::max<PAddr>(phys_handle->first, start_in_vma) - phys_handle->first;
            PAddr phys_addr = phys_handle->second.base + dma_offset;
            u64 size_in_dma = std::min<u64>(size_to_free, phys_handle->second.size - dma_offset);

            // Create a new dmem area reflecting the pooled region
            if (vma_type == VMAType::Direct) {
                const auto new_dmem_handle = CarvePhysArea(dmem_map, phys_addr, size_in_dma);
                auto& new_dmem_area = new_dmem_handle->second;
                new_dmem_area.dma_type = PhysicalMemoryType::Allocated;

                // Coalesce with nearby direct memory areas.
                MergeAdjacent(dmem_map, new_dmem_handle);
            } else if (vma_type == VMAType::Flexible) {
                // Update fmem_map
                const auto new_fmem_handle = CarvePhysArea(fmem_map, phys_addr, size_in_dma);
                auto& new_fmem_area = new_fmem_handle->second;
                new_fmem_area.dma_type = PhysicalMemoryType::Free;

                // Coalesce with nearby flexible memory areas.
                MergeAdjacent(fmem_map, new_fmem_handle);

                // Zero out the old memory data
                const auto unmap_hardware_address = impl.BackingBase() + phys_addr;
                std::memset(unmap_hardware_address, 0, size_in_dma);

                // Update flexible usage
                flexible_usage -= size_in_dma;
            }

            // Increment through loop
            size_to_free -= size_in_dma;
            phys_handle++;
        }
        ASSERT_MSG(size_to_free == 0, "Failed to unmap physical memory");
    }

    // Mark region as free and attempt to coalesce it with neighbours.
    const auto new_it = CarveVMA(virtual_addr, size_in_vma);
    auto& vma = new_it->second;
    vma.type = VMAType::Free;
    vma.prot = MemoryProt::NoAccess;
    vma.phys_areas.clear();
    vma.disallow_merge = false;
    vma.name = "";
    MergeAdjacent(vma_map, new_it);

    if (vma_type != VMAType::Reserved && vma_type != VMAType::PoolReserved) {
        // Unmap the memory region.
        impl.Unmap(virtual_addr, size_in_vma);
        // Tracy memory tracking breaks from merging memory areas. Disabled for now.
        // TRACK_FREE(virtual_addr, "VMEM");
    }
    return size_in_vma;
}

s32 MemoryManager::UnmapMemoryImpl(VAddr virtual_addr, u64 size) {
    u64 unmapped_bytes = 0;
    do {
        auto it = FindVMA(virtual_addr + unmapped_bytes);
        auto& vma_base = it->second;
        auto unmapped =
            UnmapBytesFromEntry(virtual_addr + unmapped_bytes, vma_base, size - unmapped_bytes);
        ASSERT_MSG(unmapped > 0, "Failed to unmap memory, progress is impossible");
        unmapped_bytes += unmapped;
    } while (unmapped_bytes < size);

    return ORBIS_OK;
}

s32 MemoryManager::QueryProtection(VAddr addr, void** start, void** end, u32* prot,
                                   u64* generation) {
    std::shared_lock lk{mutex};
    VAddr min_query_addr = impl.SystemManagedVirtualBase();
    if (addr < min_query_addr) {
        LOG_TRACE(Kernel_Vmm, "Address {:#x} is not mapped", addr);
        return ORBIS_KERNEL_ERROR_EACCES;
    }

    const auto it = FindVMA(addr);
    const auto& vma = it->second;
    if (vma.IsFree()) {
        LOG_TRACE(Kernel_Vmm, "Address {:#x} is not mapped", addr);
        return ORBIS_KERNEL_ERROR_EACCES;
    }
    const u64 found_generation = mapping_generation.Load();
    const VAddr base = vma.base;
    const u64 vma_size = vma.size;
    const auto vma_prot = static_cast<u32>(vma.prot);
    lk.unlock();
    if (generation != nullptr) {
        *generation = found_generation;
    }
    if (start != nullptr) {
        *start = reinterpret_cast<void*>(base);
    }
    if (end != nullptr) {
        *end = reinterpret_cast<void*>(base + vma_size);
    }
    if (prot != nullptr) {
        *prot = vma_prot;
    }
    return ORBIS_OK;
}

s64 MemoryManager::ProtectBytes(VAddr addr, VirtualMemoryArea& vma_base, u64 size,
                                MemoryProt prot) {
    const auto start_in_vma = addr - vma_base.base;
    const auto adjusted_size = std::min<u64>(vma_base.size - start_in_vma, size);
    const MemoryProt old_prot = vma_base.prot;
    const MemoryProt new_prot = prot;

    if (vma_base.type == VMAType::Free || vma_base.type == VMAType::PoolReserved) {
        // On PS4, protecting freed memory does nothing.
        return adjusted_size;
    }

    if (True(prot & MemoryProt::CpuWrite)) {
        // On PS4, read is appended to write mappings.
        prot |= MemoryProt::CpuRead;
    }

    // Set permissions
    Core::MemoryPermission perms{};

    if (True(prot & MemoryProt::CpuRead)) {
        perms |= Core::MemoryPermission::Read;
    }
    if (True(prot & MemoryProt::CpuReadWrite)) {
        perms |= Core::MemoryPermission::ReadWrite;
    }
    if (True(prot & MemoryProt::CpuExec)) {
        perms |= Core::MemoryPermission::Execute;
    }
    if (True(prot & MemoryProt::GpuRead)) {
        perms |= Core::MemoryPermission::Read;
    }
    if (True(prot & MemoryProt::GpuWrite)) {
        perms |= Core::MemoryPermission::Write;
    }
    if (True(prot & MemoryProt::GpuReadWrite)) {
        perms |= Core::MemoryPermission::ReadWrite;
    }

    if (vma_base.type == VMAType::Direct || vma_base.type == VMAType::Pooled ||
        vma_base.type == VMAType::File) {
        // On PS4, execute permissions are hidden from direct memory and file mappings.
        // Tests show that execute permissions still apply, so handle this after reading perms.
        prot &= ~MemoryProt::CpuExec;
    }

    // Split VMAs and apply protection change.
    const auto new_it = CarveVMA(addr, adjusted_size);
    auto& new_vma = new_it->second;
    new_vma.prot = prot;
    MergeAdjacent(vma_map, new_it);

    if (vma_base.type == VMAType::Reserved) {
        // On PS4, protections change vma_map, but don't apply.
        // Return early to avoid protecting memory that isn't mapped in address space.
        return adjusted_size;
    }

    // Perform address-space memory protections if needed.
    if (new_prot != old_prot) {
        impl.Protect(addr, adjusted_size, perms);
    }

    return adjusted_size;
}

s32 MemoryManager::SealGuestExecutable(VAddr addr, u64 size) {
    if (size == 0) return ORBIS_OK;

    std::scoped_lock lk{mutex, unmap_mutex};
    if (!IsValidMapping(addr, size) || addr > std::numeric_limits<VAddr>::max() - size) {
        return ORBIS_KERNEL_ERROR_EACCES;
    }

    const auto end = addr + size;
    auto cursor = addr;
    while (cursor < end) {
        const auto it = FindVMA(cursor);
        const auto& vma = it->second;
        if (vma.base > cursor || vma.IsFree() || vma.type == VMAType::Reserved ||
            vma.type == VMAType::PoolReserved || False(vma.prot & MemoryProt::CpuExec) ||
            True(vma.prot & MemoryProt::CpuWrite)) {
            return ORBIS_KERNEL_ERROR_EACCES;
        }
        const auto vma_end = vma.base + vma.size;
        if (vma_end <= cursor) return ORBIS_KERNEL_ERROR_EACCES;
        cursor = std::min(end, vma_end);
    }

    impl.Protect(addr, size, MemoryPermission::Read | MemoryPermission::Execute);
    return ORBIS_OK;
}

s32 MemoryManager::Protect(VAddr addr, u64 size, MemoryProt prot) {
    // If size is zero, then there's nothing to protect
    if (size == 0) {
        return ORBIS_OK;
    }

    // Ensure the range to modify is valid
    Common::FrameCosts::Timer cost{Common::FrameCosts::Cost::MemoryOther};
    std::scoped_lock lk{mutex, unmap_mutex};
    const auto mapping_mutation = mapping_generation.BeginMutation();
    ASSERT_MSG(IsValidMapping(addr, size), "Attempted to access invalid address {:#x}", addr);

    // Appropriately restrict flags.
    constexpr static MemoryProt flag_mask =
        MemoryProt::CpuReadWrite | MemoryProt::CpuExec | MemoryProt::GpuReadWrite;
    MemoryProt valid_flags = prot & flag_mask;

    // Protect all VMAs between addr and addr + size.
    s64 protected_bytes = 0;
    while (protected_bytes < size) {
        auto it = FindVMA(addr + protected_bytes);
        auto& vma_base = it->second;
        if (vma_base.base > addr + protected_bytes) {
            // Account for potential gaps in memory map.
            protected_bytes += vma_base.base - (addr + protected_bytes);
        }
        auto result = ProtectBytes(addr + protected_bytes, vma_base, size - protected_bytes, prot);
        if (result < 0) {
            // ProtectBytes returned an error, return it
            return result;
        }
        protected_bytes += result;
    }

    return ORBIS_OK;
}

s32 MemoryManager::VirtualQuery(VAddr addr, s32 flags,
                                ::Libraries::Kernel::OrbisVirtualQueryInfo* info) {
    // FindVMA on addresses before the vma_map return garbage data.
    auto query_addr =
        addr < impl.SystemManagedVirtualBase() ? impl.SystemManagedVirtualBase() : addr;
    if (addr < query_addr && flags == 0) {
        LOG_WARNING(Kernel_Vmm, "VirtualQuery on free memory region");
        return ORBIS_KERNEL_ERROR_EACCES;
    }

    std::shared_lock lk{mutex};
    auto it = FindVMA(query_addr);

    while (it != vma_map.end() && it->second.type == VMAType::Free && flags == 1) {
        ++it;
    }
    if (it == vma_map.end() || it->second.type == VMAType::Free) {
        LOG_WARNING(Kernel_Vmm, "VirtualQuery on free memory region");
        return ORBIS_KERNEL_ERROR_EACCES;
    }

    const auto& vma = it->second;
    ::Libraries::Kernel::OrbisVirtualQueryInfo found{};
    const auto out = info;
    info = &found;
    info->start = vma.base;
    info->end = vma.base + vma.size;
    info->offset = 0;
    info->protection = static_cast<s32>(vma.prot);
    info->is_flexible = vma.type == VMAType::Flexible ? 1 : 0;
    info->is_direct = vma.type == VMAType::Direct ? 1 : 0;
    info->is_stack = vma.type == VMAType::Stack ? 1 : 0;
    info->is_pooled = vma.type == VMAType::PoolReserved || vma.type == VMAType::Pooled ? 1 : 0;
    info->is_committed = vma.IsMapped() ? 1 : 0;
    info->memory_type = 0;
    if (vma.type == VMAType::Direct) {
        // Offset is only assigned for direct mappings.
        ASSERT_MSG(vma.phys_areas.size() > 0, "No physical backing for direct mapping?");
        info->offset = vma.phys_areas.begin()->second.base;
        info->memory_type = vma.phys_areas.begin()->second.memory_type;
    }
    if (vma.type == VMAType::Reserved || vma.type == VMAType::PoolReserved) {
        // Protection is hidden from reserved mappings.
        info->protection = 0;
    }

    strncpy(info->name, vma.name.data(), ::Libraries::Kernel::ORBIS_KERNEL_MAXIMUM_NAME_LENGTH);
    lk.unlock();
    *out = found;
    return ORBIS_OK;
}

s32 MemoryManager::DirectMemoryQuery(PAddr addr, bool find_next,
                                     ::Libraries::Kernel::OrbisQueryInfo* out_info) {
    if (addr >= total_direct_size) {
        LOG_WARNING(Kernel_Vmm, "Unable to find allocated direct memory region to query!");
        return ORBIS_KERNEL_ERROR_EACCES;
    }

    std::shared_lock lk{mutex};
    auto dmem_area = FindDmemArea(addr);
    while (dmem_area != dmem_map.end() && dmem_area->second.dma_type == PhysicalMemoryType::Free &&
           find_next) {
        dmem_area++;
    }

    if (dmem_area == dmem_map.end() || dmem_area->second.dma_type == PhysicalMemoryType::Free) {
        LOG_WARNING(Kernel_Vmm, "Unable to find allocated direct memory region to query!");
        return ORBIS_KERNEL_ERROR_EACCES;
    }

    ::Libraries::Kernel::OrbisQueryInfo found{};
    const auto out = out_info;
    out_info = &found;
    out_info->start = dmem_area->second.base;
    out_info->memoryType = dmem_area->second.memory_type;

    // Loop through all sequential mapped or allocated dmem areas
    // to determine the hardware accurate end.
    while (dmem_area != dmem_map.end() && dmem_area->second.memory_type == out_info->memoryType &&
           (dmem_area->second.dma_type == PhysicalMemoryType::Mapped ||
            dmem_area->second.dma_type == PhysicalMemoryType::Allocated)) {
        out_info->end = dmem_area->second.GetEnd();
        dmem_area++;
    }
    lk.unlock();
    *out = found;
    return ORBIS_OK;
}

s32 MemoryManager::DirectQueryAvailable(PAddr search_start, PAddr search_end, u64 alignment,
                                        PAddr* phys_addr_out, u64* size_out) {
    std::shared_lock lk{mutex};

    auto dmem_area = FindDmemArea(search_start);
    PAddr paddr{};
    u64 max_size{};

    while (dmem_area != dmem_map.end()) {
        if (dmem_area->second.dma_type != PhysicalMemoryType::Free) {
            dmem_area++;
            continue;
        }

        auto aligned_base = alignment > 0 ? Common::AlignUp(dmem_area->second.base, alignment)
                                          : dmem_area->second.base;
        const auto alignment_size = aligned_base - dmem_area->second.base;
        auto remaining_size =
            dmem_area->second.size >= alignment_size ? dmem_area->second.size - alignment_size : 0;

        if (dmem_area->second.base < search_start) {
            // We need to trim remaining_size to ignore addresses before search_start
            remaining_size = remaining_size > (search_start - dmem_area->second.base)
                                 ? remaining_size - (search_start - dmem_area->second.base)
                                 : 0;
            aligned_base = alignment > 0 ? Common::AlignUp(search_start, alignment) : search_start;
        }

        if (dmem_area->second.GetEnd() > search_end) {
            // We need to trim remaining_size to ignore addresses beyond search_end
            remaining_size = remaining_size > (dmem_area->second.GetEnd() - search_end)
                                 ? remaining_size - (dmem_area->second.GetEnd() - search_end)
                                 : 0;
        }

        if (remaining_size > max_size) {
            paddr = aligned_base;
            max_size = remaining_size;
        }
        dmem_area++;
    }

    lk.unlock();
    *phys_addr_out = paddr;
    *size_out = max_size;
    return ORBIS_OK;
}

s32 MemoryManager::SetDirectMemoryType(VAddr addr, u64 size, s32 memory_type) {
    std::scoped_lock lk{mutex, unmap_mutex};
    const auto mapping_mutation = mapping_generation.BeginMutation();

    ASSERT_MSG(IsValidMapping(addr, size), "Attempted to access invalid address {:#x}", addr);

    // Search through all VMAs covered by the provided range.
    // We aren't modifying these VMAs, so it's safe to iterate through them.
    VAddr current_addr = addr;
    u64 remaining_size = size;
    auto vma_handle = FindVMA(addr);
    while (vma_handle != vma_map.end() && remaining_size > 0) {
        // Calculate position in vma
        const VAddr start_in_vma = current_addr - vma_handle->second.base;
        const u64 size_in_vma =
            std::min<u64>(remaining_size, vma_handle->second.size - start_in_vma);

        // Direct and Pooled mappings are the only ones with a memory type.
        if (vma_handle->second.type == VMAType::Direct ||
            vma_handle->second.type == VMAType::Pooled) {
            // Split area to modify into a new VMA.
            vma_handle = CarveVMA(current_addr, size_in_vma);
            auto phys_handle = vma_handle->second.phys_areas.begin();
            while (phys_handle != vma_handle->second.phys_areas.end()) {
                // Update internal physical areas
                phys_handle->second.memory_type = memory_type;

                // Carve a new dmem area in dmem_map, update memory type there
                auto dmem_handle =
                    CarvePhysArea(dmem_map, phys_handle->second.base, phys_handle->second.size);
                auto& dmem_area = dmem_handle->second;
                dmem_area.memory_type = memory_type;

                // Increment phys_handle
                phys_handle++;
            }
        }
        current_addr += size_in_vma;
        remaining_size -= size_in_vma;

        // Check if VMA can be merged with adjacent areas after modifications.
        vma_handle = MergeAdjacent(vma_map, vma_handle);
        if (vma_handle->second.base + vma_handle->second.size <= current_addr) {
            // If we're now in the next VMA, then go to the next handle.
            vma_handle++;
        }
    }

    return ORBIS_OK;
}

void MemoryManager::NameVirtualRange(VAddr virtual_addr, u64 size, std::string_view name) {
    std::scoped_lock lk{mutex, unmap_mutex};
    const auto mapping_mutation = mapping_generation.BeginMutation();

    // Sizes are aligned up to the nearest 16_KB
    u64 aligned_size = Common::AlignUp(size, 16_KB);
    // Addresses are aligned down to the nearest 16_KB
    VAddr aligned_addr = Common::AlignDown(virtual_addr, 16_KB);

    ASSERT_MSG(IsValidMapping(aligned_addr, aligned_size),
               "Attempted to access invalid address {:#x}", aligned_addr);
    auto it = FindVMA(aligned_addr);
    u64 remaining_size = aligned_size;
    VAddr current_addr = aligned_addr;
    while (remaining_size > 0 && it != vma_map.end()) {
        const u64 start_in_vma = current_addr - it->second.base;
        const u64 size_in_vma = std::min<u64>(remaining_size, it->second.size - start_in_vma);
        // Nothing needs to be done to free VMAs
        if (!it->second.IsFree()) {
            if (size_in_vma < it->second.size) {
                it = CarveVMA(current_addr, size_in_vma);
                auto& new_vma = it->second;
                new_vma.name = name;
            } else {
                auto& vma = it->second;
                vma.name = name;
            }
        }
        remaining_size -= size_in_vma;
        current_addr += size_in_vma;

        // Check if VMA can be merged with adjacent areas after modifications.
        it = MergeAdjacent(vma_map, it);
        if (it->second.base + it->second.size <= current_addr) {
            // If we're now in the next VMA, then go to the next handle.
            it++;
        }
    }
}

s32 MemoryManager::GetDirectMemoryType(PAddr addr, s32* directMemoryTypeOut,
                                       void** directMemoryStartOut, void** directMemoryEndOut) {
    if (addr >= total_direct_size) {
        LOG_ERROR(Kernel_Vmm, "Unable to find allocated direct memory region to check type!");
        return ORBIS_KERNEL_ERROR_ENOENT;
    }

    std::shared_lock lk{mutex};
    const auto& dmem_area = FindDmemArea(addr)->second;
    if (dmem_area.dma_type == PhysicalMemoryType::Free) {
        LOG_ERROR(Kernel_Vmm, "Unable to find allocated direct memory region to check type!");
        return ORBIS_KERNEL_ERROR_ENOENT;
    }

    const PAddr base = dmem_area.base;
    const PAddr end = dmem_area.GetEnd();
    const s32 memory_type = dmem_area.memory_type;
    lk.unlock();
    *directMemoryStartOut = reinterpret_cast<void*>(base);
    *directMemoryEndOut = reinterpret_cast<void*>(end);
    *directMemoryTypeOut = memory_type;
    return ORBIS_OK;
}

s32 MemoryManager::IsStack(VAddr addr, void** start, void** end) {
    std::shared_lock lk{mutex};
    ASSERT_MSG(IsValidMapping(addr), "Attempted to access invalid address {:#x}", addr);
    const auto& vma = FindVMA(addr)->second;
    if (vma.IsFree()) {
        return ORBIS_KERNEL_ERROR_EACCES;
    }

    u64 stack_start = 0;
    u64 stack_end = 0;
    if (vma.type == VMAType::Stack) {
        stack_start = vma.base;
        stack_end = vma.base + vma.size;
    }
    lk.unlock();

    if (start != nullptr) {
        *start = reinterpret_cast<void*>(stack_start);
    }

    if (end != nullptr) {
        *end = reinterpret_cast<void*>(stack_end);
    }
    return ORBIS_OK;
}

s32 MemoryManager::GetMemoryPoolStats(::Libraries::Kernel::OrbisKernelMemoryPoolBlockStats* stats) {
    std::shared_lock lk{mutex};

    // Run through dmem_map, determine how much physical memory is currently committed
    constexpr u64 block_size = 64_KB;
    u64 committed_size = 0;

    auto dma_handle = dmem_map.begin();
    while (dma_handle != dmem_map.end()) {
        if (dma_handle->second.dma_type == PhysicalMemoryType::Committed) {
            committed_size += dma_handle->second.size;
        }
        dma_handle++;
    }

    lk.unlock();
    stats->allocated_flushed_blocks = committed_size / block_size;
    stats->available_flushed_blocks = committed_size / block_size;
    // TODO: Determine how "cached blocks" work
    stats->allocated_cached_blocks = 0;
    stats->available_cached_blocks = 0;

    return ORBIS_OK;
}

void MemoryManager::InvalidateMemory(const VAddr addr, const u64 size) const {
    if (rasterizer) {
        rasterizer->InvalidateMemory(addr, size);
    }
}

VAddr MemoryManager::SearchFree(VAddr virtual_addr, u64 size, u32 alignment) {
    // Calculate the minimum and maximum addresses present in our address space.
    auto min_search_address = impl.SystemManagedVirtualBase();
    auto max_search_address = impl.UserVirtualBase() + impl.UserVirtualSize();

    // If the requested address is below the mapped range, start search from the lowest address
    if (virtual_addr < min_search_address) {
        virtual_addr = min_search_address;
    }

    // If the requested address is beyond the maximum our code can handle, throw an assert
    ASSERT_MSG(IsValidMapping(virtual_addr), "Input address {:#x} is out of bounds", virtual_addr);

    // Align up the virtual_addr first.
    virtual_addr = Common::AlignUp(virtual_addr, alignment);
    auto it = FindVMA(virtual_addr);

    // If the VMA is free and contains the requested mapping we are done.
    if (it->second.IsFree() && it->second.Contains(virtual_addr, size)) {
        return virtual_addr;
    }

    // If we didn't hit the return above, then we know the current VMA isn't suitable
    it++;

    // Search for the first free VMA that fits our mapping.
    while (it != vma_map.end()) {
        if (!it->second.IsFree()) {
            it++;
            continue;
        }

        const auto& vma = it->second;
        virtual_addr = Common::AlignUp(vma.base, alignment);
        // Sometimes the alignment itself might be larger than the VMA.
        if (virtual_addr > vma.base + vma.size) {
            it++;
            continue;
        }

        // Make sure the address is within our defined bounds
        if (virtual_addr >= max_search_address) {
            // There are no free mappings within our safely usable address space.
            break;
        }

        // If there's enough space in the VMA, return the address.
        const u64 remaining_size = vma.base + vma.size - virtual_addr;
        if (remaining_size >= size) {
            return virtual_addr;
        }
        it++;
    }

    // Couldn't find a suitable VMA, return an error.
    LOG_ERROR(Kernel_Vmm, "Couldn't find a free mapping for address {:#x}, size {:#x}",
              virtual_addr, size);
    return -1;
}

MemoryManager::VMAHandle MemoryManager::MergeAdjacent(VMAMap& handle_map, VMAHandle iter) {
    const auto next_vma = std::next(iter);
    if (next_vma != handle_map.end() && iter->second.CanMergeWith(next_vma->second)) {
        u64 base_offset = iter->second.size;
        iter->second.size += next_vma->second.size;
        AppendPhysAreas(iter->second, base_offset, next_vma->second);
        handle_map.erase(next_vma);
    }

    if (iter != handle_map.begin()) {
        auto prev_vma = std::prev(iter);
        if (prev_vma->second.CanMergeWith(iter->second)) {
            u64 base_offset = prev_vma->second.size;
            prev_vma->second.size += iter->second.size;
            AppendPhysAreas(prev_vma->second, base_offset, iter->second);
            handle_map.erase(iter);
            iter = prev_vma;
        }
    }

    return iter;
}

MemoryManager::PhysHandle MemoryManager::MergeAdjacent(PhysMap& handle_map, PhysHandle iter) {
    const auto next_vma = std::next(iter);
    if (next_vma != handle_map.end() && iter->second.CanMergeWith(next_vma->second)) {
        iter->second.size += next_vma->second.size;
        handle_map.erase(next_vma);
    }

    if (iter != handle_map.begin()) {
        auto prev_vma = std::prev(iter);
        if (prev_vma->second.CanMergeWith(iter->second)) {
            prev_vma->second.size += iter->second.size;
            handle_map.erase(iter);
            iter = prev_vma;
        }
    }

    return iter;
}

MemoryManager::VMAHandle MemoryManager::CarveVMA(VAddr virtual_addr, u64 size) {
    auto vma_handle = FindVMA(virtual_addr);

    const VirtualMemoryArea& vma = vma_handle->second;
    ASSERT_MSG(vma.base <= virtual_addr, "Adding a mapping to already mapped region");

    const VAddr start_in_vma = virtual_addr - vma.base;
    const VAddr end_in_vma = start_in_vma + size;

    if (start_in_vma == 0 && size == vma.size) {
        // if requsting the whole VMA, return it
        return vma_handle;
    }

    ASSERT_MSG(end_in_vma <= vma.size,
               "Mapping of {:#x} bytes at {:#x} cannot fit inside free region {:#x} - {:#x}", size,
               virtual_addr, vma.base, vma.base + vma.size);

    if (end_in_vma != vma.size) {
        // Split VMA at the end of the allocated region
        Split(vma_handle, end_in_vma);
    }
    if (start_in_vma != 0) {
        // Split VMA at the start of the allocated region
        vma_handle = Split(vma_handle, start_in_vma);
    }

    return vma_handle;
}

MemoryManager::PhysHandle MemoryManager::CarvePhysArea(PhysMap& map, PAddr addr, u64 size) {
    auto pmem_handle = std::prev(map.upper_bound(addr));
    ASSERT_MSG(addr <= pmem_handle->second.GetEnd(), "Physical address not in map");

    const PhysicalMemoryArea& area = pmem_handle->second;
    ASSERT_MSG(area.base <= addr, "Adding an allocation to already allocated region");

    const PAddr start_in_area = addr - area.base;
    const PAddr end_in_vma = start_in_area + size;
    ASSERT_MSG(end_in_vma <= area.size, "Mapping cannot fit inside free region: size = {:#x}",
               size);

    if (end_in_vma != area.size) {
        // Split VMA at the end of the allocated region
        Split(map, pmem_handle, end_in_vma);
    }
    if (start_in_area != 0) {
        // Split VMA at the start of the allocated region
        pmem_handle = Split(map, pmem_handle, start_in_area);
    }

    return pmem_handle;
}

MemoryManager::VMAHandle MemoryManager::Split(VMAHandle vma_handle, u64 offset_in_vma) {
    auto& old_vma = vma_handle->second;
    ASSERT(offset_in_vma < old_vma.size && offset_in_vma > 0);

    // The second half takes everything from the first but its list of physical areas. A pooled
    // area can be made of thousands of them, and this used to copy the whole list several times
    // for every split: a title that commits and decommits pool memory every frame (Firewall
    // Zero Hour does, with its rendering waiting on it) paid milliseconds a frame for that.
    VirtualMemoryArea new_vma;
    new_vma.base = old_vma.base + offset_in_vma;
    new_vma.size = old_vma.size - offset_in_vma;
    new_vma.type = old_vma.type;
    new_vma.prot = old_vma.prot;
    new_vma.name = old_vma.name;
    new_vma.fd = old_vma.fd;
    new_vma.disallow_merge = old_vma.disallow_merge;
    old_vma.size = offset_in_vma;

    if (HasPhysicalBacking(old_vma)) {
        auto& old_areas = old_vma.phys_areas;
        // The first physical area that starts in the second half.
        auto moved = old_areas.lower_bound(offset_in_vma);
        if (moved != old_areas.begin()) {
            // The one before it may reach across the split: it is cut in two.
            auto& [offset, region] = *std::prev(moved);
            if (offset + region.size > offset_in_vma) {
                const u64 size_in_old = offset_in_vma - offset;
                new_vma.phys_areas.emplace(
                    0, PhysicalMemoryArea{region.base + size_in_old, region.size - size_in_old,
                                          region.memory_type, region.dma_type});
                region.size = size_in_old;
            }
        }
        // The rest changes map node by node, its offsets now counted from the new base.
        while (moved != old_areas.end()) {
            auto node = old_areas.extract(moved++);
            node.key() -= offset_in_vma;
            new_vma.phys_areas.insert(new_vma.phys_areas.end(), std::move(node));
        }
    } else {
        new_vma.phys_areas = old_vma.phys_areas;
    }

    const VAddr new_base = new_vma.base;
    return vma_map.emplace_hint(std::next(vma_handle), new_base, std::move(new_vma));
}

MemoryManager::PhysHandle MemoryManager::Split(PhysMap& map, PhysHandle phys_handle,
                                               u64 offset_in_area) {
    auto& old_area = phys_handle->second;
    ASSERT(offset_in_area < old_area.size && offset_in_area > 0);

    auto new_area = old_area;
    old_area.size = offset_in_area;
    new_area.memory_type = old_area.memory_type;
    new_area.base += offset_in_area;
    new_area.size -= offset_in_area;

    return map.emplace_hint(std::next(phys_handle), new_area.base, new_area);
}

} // namespace Core
