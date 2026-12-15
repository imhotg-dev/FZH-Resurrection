// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "common/io_file.h"
#include "common/types.h"

namespace VideoCore {

/// Shaders translated ahead of the title from its own files (PipelineCache::PrebuildShaders),
/// kept on this PC only: a few data files of zlib-compressed records and an index, in a folder
/// of the cache. The identity given names everything the translations depend on (emulator
/// build, formats, GPU profile, the title's files): a store of another identity is removed.
class PrebuiltShaderStore {
public:
    struct Entry {
        u64 pgm_hash;
        /// Of the specialization the shader was translated for, as it is serialized.
        u64 spec_key;
        u64 offset;
        u32 size;
        u32 raw_size;
        u16 file;
        u8 stage;
        u8 pad[5];
    };
    static_assert(sizeof(Entry) == 40);

    /// A program whose translations are all in the store (or that cannot be translated).
    struct Done {
        u64 hash;
        u32 type;
        /// The number of variants, and in the top byte why there are none (an exclusion class).
        u32 variants;
    };
    static_assert(sizeof(Done) == 16);

    struct Record {
        std::vector<u8> meta;
        std::vector<u32> spv;
        /// The SRT walker's native code, when the program has one.
        std::vector<u8> walker;
    };

    /// Opens the store kept in dir for reading; false when there is none of this identity, or
    /// it is not complete.
    bool Open(const std::filesystem::path& dir, u64 identity);
    /// Opens it for adding to: a store of this identity is taken up where it was left, any other
    /// is removed. done is what it has already.
    bool OpenForWriting(const std::filesystem::path& dir, u64 identity, std::vector<Done>& done);

    [[nodiscard]] bool IsOpen() const {
        return !files.empty();
    }
    [[nodiscard]] bool IsComplete() const {
        return complete;
    }

    /// The entries of a program, sorted by spec_key.
    std::span<const Entry> Find(u64 pgm_hash) const;
    const Entry* Find(u64 pgm_hash, u64 spec_key) const;
    /// Safe to call from more than one thread.
    bool Load(const Entry& entry, Record& record) const;

    /// Compresses a record (any thread), then adds it (one thread at a time).
    static std::vector<u8> Pack(const Record& record);
    void Add(u64 pgm_hash, u64 spec_key, u8 stage, const std::vector<u8>& packed);
    void AddDone(const Done& done);
    /// Writes the index (and with complete, marks the store whole).
    void Commit(bool complete);

    [[nodiscard]] std::span<const Done> DoneList() const {
        return done;
    }
    [[nodiscard]] size_t NumEntries() const {
        return entries.size();
    }
    [[nodiscard]] u64 DataBytes() const;

private:
    static constexpr u64 MaxFileSize = 512_MB;
    /// Records are written a few at a time: a file that grows a little at a time is scanned
    /// again and again by antivirus software.
    static constexpr size_t PendingSize = 64_MB;

    bool ReadIndex(u64 identity);
    void Reset();
    bool FlushPending();

    std::filesystem::path dir;
    u64 identity{};
    bool complete{};
    std::vector<Entry> entries; ///< By pgm_hash, then spec_key, once sorted.
    std::vector<Done> done;
    std::vector<std::unique_ptr<Common::FS::IOFile>> files;
    std::vector<u64> file_sizes;
    std::vector<u8> pending;
    mutable std::mutex file_mutex;
    bool sorted{};
};

} // namespace VideoCore
