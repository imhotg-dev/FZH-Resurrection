// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Stress check of reads of guest memory racing with its decommit (Windows only). One thread
// decommits and commits again a 64 KiB block the way MemoryManager::PoolDecommit/PoolCommit do
// (writer lock, MemoryRemovalLog::Note before the unmap); another copies a range that ends 16
// bytes into that block, as a buffer declared past the end of its block is copied. The read
// faults are counted, not fatal. Modes:
//   deferred   the copy of BufferCache::MakeDeferredCopy before the fix: the range is found
//              mapped when the draw is translated, and copied with a plain memcpy later.
//   unguarded  the lock-free path of MemoryManager::CopySparseMemory before the fix: the log
//              is checked, then the range copied, with nothing keeping the unmap away between.
//   fixed      CopySparseMemory now: the check and the copy under a LocklessRead, else the
//              shared lock with unmapped bytes read as zeros.
// Usage: memory_race_checks [mode|all] [seconds]. "all" expects the first two to fault and the
// last not to, and exits with 1 otherwise.

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>

#include <windows.h>

#include "core/memory_map_generation.h"

namespace {

constexpr std::uint64_t Block = 64 * 1024;
constexpr std::uint64_t CopySize = 0x200;

struct Guest {
    std::uint8_t* base;
    std::shared_mutex mutex;
    bool second_mapped = true;
    Core::MemoryRemovalLog removal_log;

    std::uint64_t Source() const {
        return reinterpret_cast<std::uint64_t>(base) + Block - (CopySize - 0x10);
    }
};

// A pause that widens the window between a check and its copy, as the recording thread does by
// running the copy a moment after the draw.
void Widen(int spins) {
    for (volatile int i = 0; i < spins; i = i + 1) {
    }
}

// What was copied is looked at, so that no copy is left out as unused; and the copy is a call
// (the runtime's memcpy, as in the emulator), which is what __try sees faulting.
volatile std::uint8_t sink;
void* (*volatile copy_memory)(void*, const void*, std::size_t) = std::memcpy;

bool CopyCatchingFaults(void* dest, const void* source, std::size_t size) {
    __try {
        copy_memory(dest, source, size);
        sink = sink + static_cast<const volatile std::uint8_t*>(dest)[size - 1];
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                 : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// MemoryManager::CopySparseMemory's locked path: what is not mapped is read as zeros.
bool CopyLocked(Guest& guest, std::uint8_t* dest, std::uint64_t& known_removals, bool& known) {
    std::shared_lock lk{guest.mutex};
    const std::uint64_t first = Block - guest.Source() + reinterpret_cast<std::uint64_t>(
                                                             guest.base);
    if (!CopyCatchingFaults(dest, reinterpret_cast<const void*>(guest.Source()), first)) {
        return false;
    }
    if (guest.second_mapped) {
        if (!CopyCatchingFaults(dest + first, guest.base + Block, CopySize - first)) {
            return false;
        }
        known = true;
        known_removals = guest.removal_log.Count();
    } else {
        std::memset(dest + first, 0, CopySize - first);
        known = false;
    }
    return true;
}

bool ReadOnce(const std::string& mode, Guest& guest, std::uint8_t* dest, int spins,
              std::uint64_t& known_removals, bool& known) {
    const auto* source = reinterpret_cast<const void*>(guest.Source());
    if (mode == "deferred") {
        bool mapped;
        {
            std::shared_lock lk{guest.mutex};
            mapped = guest.second_mapped;
        }
        if (!mapped) {
            return true;
        }
        Widen(spins);
        return CopyCatchingFaults(dest, source, CopySize);
    }
    const std::uint64_t begin = reinterpret_cast<std::uint64_t>(guest.base);
    if (mode == "unguarded") {
        if (known && guest.removal_log.Untouched(begin, 2 * Block, known_removals)) {
            Widen(spins);
            return CopyCatchingFaults(dest, source, CopySize);
        }
        return CopyLocked(guest, dest, known_removals, known);
    }
    if (known) {
        Core::MemoryRemovalLog::LocklessRead reading{guest.removal_log};
        if (guest.removal_log.Untouched(begin, 2 * Block, known_removals)) {
            Widen(spins);
            return CopyCatchingFaults(dest, source, CopySize);
        }
    }
    return CopyLocked(guest, dest, known_removals, known);
}

struct Result {
    std::uint64_t reads;
    std::uint64_t faults;
    std::uint64_t decommits;
};

Result Run(const std::string& mode, double seconds) {
    Guest guest;
    guest.base = static_cast<std::uint8_t*>(
        VirtualAlloc(nullptr, 2 * Block, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    std::memset(guest.base, 0x5a, 2 * Block);
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> decommits{0};
    std::thread unmapper([&] {
        std::uint8_t* const second = guest.base + Block;
        while (!stop.load(std::memory_order_relaxed)) {
            {
                std::unique_lock lk{guest.mutex};
                guest.removal_log.Note(reinterpret_cast<std::uint64_t>(second), Block);
                guest.second_mapped = false;
                VirtualFree(second, Block, MEM_DECOMMIT);
            }
            decommits.fetch_add(1, std::memory_order_relaxed);
            std::this_thread::yield();
            {
                std::unique_lock lk{guest.mutex};
                VirtualAlloc(second, Block, MEM_COMMIT, PAGE_READWRITE);
                guest.second_mapped = true;
                guest.removal_log.NoteAdded(reinterpret_cast<std::uint64_t>(second), Block);
            }
            std::this_thread::yield();
        }
    });
    Result result{};
    std::uint8_t dest[CopySize];
    std::uint64_t known_removals = 0;
    bool known = false;
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (std::chrono::steady_clock::now() < end) {
        for (int i = 0; i < 256; ++i) {
            ++result.reads;
            if (!ReadOnce(mode, guest, dest, 200 + (i & 63) * 20, known_removals, known)) {
                ++result.faults;
                known = false;
            }
        }
    }
    stop = true;
    unmapper.join();
    result.decommits = decommits.load();
    VirtualFree(guest.base, 0, MEM_RELEASE);
    return result;
}

} // namespace

int main(int argc, char** argv) {
    const std::string which = argc > 1 ? argv[1] : "all";
    const double seconds = argc > 2 ? std::atof(argv[2]) : 3.0;
    int failures = 0;
    for (const char* mode : {"deferred", "unguarded", "fixed"}) {
        if (which != "all" && which != mode) {
            continue;
        }
        const Result result = Run(mode, seconds);
        const bool should_fault = std::string{mode} != "fixed";
        const bool as_expected = which != "all" || (result.faults != 0) == should_fault;
        std::printf("%-9s %llu reads, %llu decommits, %llu faulting reads%s\n", mode,
                    static_cast<unsigned long long>(result.reads),
                    static_cast<unsigned long long>(result.decommits),
                    static_cast<unsigned long long>(result.faults),
                    as_expected ? "" : "  <- not as expected");
        failures += as_expected ? 0 : 1;
        if (which != "all" && result.faults != 0) {
            failures = 1;
        }
    }
    std::printf(failures == 0 ? "memory race checks passed\n" : "memory race checks FAILED\n");
    return failures == 0 ? 0 : 1;
}
