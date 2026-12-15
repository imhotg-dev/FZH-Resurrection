// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <cstring>
#include <tuple>
#include <zlib.h>

#include "common/logging/log.h"
#include "video_core/prebuilt_shader_store.h"

namespace VideoCore {

namespace {

constexpr std::array<char, 8> IndexMagic = {'F', 'Z', 'H', 'P', 'B', 'S', '0', '1'};
constexpr const char* IndexName = "index.bin";

struct IndexHeader {
    std::array<char, 8> magic;
    u64 identity;
    u32 complete;
    u32 num_files;
    u64 num_entries;
    u64 num_done;
};
static_assert(sizeof(IndexHeader) == 40);

struct RecordHeader {
    u32 meta_size;
    u32 spv_words;
    u32 walker_size;
};

std::filesystem::path DataPath(const std::filesystem::path& dir, size_t file) {
    return dir / fmt::format("data.{}.bin", file);
}

} // namespace

bool PrebuiltShaderStore::ReadIndex(u64 identity_) {
    const Common::FS::IOFile file{dir / IndexName, Common::FS::FileAccessMode::Read};
    IndexHeader header{};
    if (!file.IsOpen() || !file.ReadObject(header) || header.magic != IndexMagic ||
        header.identity != identity_ || header.num_files > 64 ||
        header.num_entries > (1ULL << 24) || header.num_done > (1ULL << 24)) {
        return false;
    }
    entries.resize(header.num_entries);
    done.resize(header.num_done);
    if (file.ReadSpan<Entry>(entries) != entries.size() ||
        file.ReadSpan<Done>(done) != done.size()) {
        entries.clear();
        done.clear();
        return false;
    }
    identity = identity_;
    complete = header.complete != 0;
    file_sizes.assign(header.num_files, 0);
    for (const auto& entry : entries) {
        if (entry.file >= header.num_files) {
            entries.clear();
            done.clear();
            return false;
        }
        file_sizes[entry.file] = std::max(file_sizes[entry.file], entry.offset + entry.size);
    }
    return true;
}

void PrebuiltShaderStore::Reset() {
    std::scoped_lock lk{file_mutex};
    pending.clear();
    files.clear();
    file_sizes.clear();
    entries.clear();
    done.clear();
    complete = false;
    sorted = false;
}

bool PrebuiltShaderStore::Open(const std::filesystem::path& dir_, u64 identity_) {
    Reset();
    dir = dir_;
    if (!ReadIndex(identity_) || !complete) {
        Reset();
        return false;
    }
    for (size_t i = 0; i < file_sizes.size(); ++i) {
        auto file = std::make_unique<Common::FS::IOFile>(DataPath(dir, i),
                                                         Common::FS::FileAccessMode::Read);
        if (!file->IsOpen() || file->GetSize() < file_sizes[i]) {
            LOG_WARNING(Render, "Prebuilt shaders: {} is missing or cut short",
                        DataPath(dir, i).string());
            Reset();
            return false;
        }
        files.push_back(std::move(file));
    }
    std::ranges::sort(entries, [](const Entry& a, const Entry& b) {
        return std::tie(a.pgm_hash, a.spec_key) < std::tie(b.pgm_hash, b.spec_key);
    });
    sorted = true;
    return true;
}

bool PrebuiltShaderStore::OpenForWriting(const std::filesystem::path& dir_, u64 identity_,
                                         std::vector<Done>& done_out) {
    Reset();
    dir = dir_;
    identity = identity_;
    std::error_code ec;
    if (!ReadIndex(identity_)) {
        entries.clear();
        done.clear();
        file_sizes.clear();
        std::filesystem::remove_all(dir, ec);
    }
    std::filesystem::create_directories(dir, ec);
    if (file_sizes.empty()) {
        file_sizes.push_back(0);
    }
    // What was written after the index last was is not in it: it is cut off, and made again.
    for (size_t i = 0; i < file_sizes.size(); ++i) {
        auto file = std::make_unique<Common::FS::IOFile>(DataPath(dir, i),
                                                         Common::FS::FileAccessMode::ReadAppend);
        if (!file->IsOpen()) {
            LOG_ERROR(Render, "Prebuilt shaders: {} cannot be written", DataPath(dir, i).string());
            Reset();
            return false;
        }
        if (file->GetSize() != file_sizes[i]) {
            file->SetSize(file_sizes[i]);
        }
        files.push_back(std::move(file));
    }
    complete = false;
    done_out = done;
    return true;
}

std::span<const PrebuiltShaderStore::Entry> PrebuiltShaderStore::Find(u64 pgm_hash) const {
    if (!sorted) {
        return {};
    }
    const auto range = std::ranges::equal_range(entries, pgm_hash, {}, &Entry::pgm_hash);
    return {range.begin(), range.end()};
}

const PrebuiltShaderStore::Entry* PrebuiltShaderStore::Find(u64 pgm_hash, u64 spec_key) const {
    for (const auto& entry : Find(pgm_hash)) {
        if (entry.spec_key == spec_key) {
            return &entry;
        }
    }
    return nullptr;
}

bool PrebuiltShaderStore::Load(const Entry& entry, Record& record) const {
    std::vector<u8> packed(entry.size);
    {
        std::scoped_lock lk{file_mutex};
        if (entry.file >= files.size()) {
            return false;
        }
        const auto& file = *files[entry.file];
        if (!file.Seek(static_cast<s64>(entry.offset)) ||
            file.ReadRaw<u8>(packed.data(), packed.size()) != packed.size()) {
            return false;
        }
    }
    std::vector<u8> raw(entry.raw_size);
    uLongf raw_size = entry.raw_size;
    if (uncompress(raw.data(), &raw_size, packed.data(), entry.size) != Z_OK ||
        raw_size != entry.raw_size || raw_size < sizeof(RecordHeader)) {
        return false;
    }
    RecordHeader header;
    std::memcpy(&header, raw.data(), sizeof(header));
    const u64 total = sizeof(header) + u64{header.meta_size} + u64{header.spv_words} * 4 +
                      header.walker_size;
    if (total != raw_size) {
        return false;
    }
    const u8* p = raw.data() + sizeof(header);
    record.meta.assign(p, p + header.meta_size);
    p += header.meta_size;
    record.spv.resize(header.spv_words);
    std::memcpy(record.spv.data(), p, u64{header.spv_words} * 4);
    p += u64{header.spv_words} * 4;
    record.walker.assign(p, p + header.walker_size);
    return true;
}

std::vector<u8> PrebuiltShaderStore::Pack(const Record& record) {
    const RecordHeader header{
        .meta_size = static_cast<u32>(record.meta.size()),
        .spv_words = static_cast<u32>(record.spv.size()),
        .walker_size = static_cast<u32>(record.walker.size()),
    };
    std::vector<u8> raw(sizeof(header) + record.meta.size() + record.spv.size() * 4 +
                        record.walker.size());
    u8* p = raw.data();
    std::memcpy(p, &header, sizeof(header));
    p += sizeof(header);
    std::memcpy(p, record.meta.data(), record.meta.size());
    p += record.meta.size();
    std::memcpy(p, record.spv.data(), record.spv.size() * 4);
    p += record.spv.size() * 4;
    std::memcpy(p, record.walker.data(), record.walker.size());

    uLongf packed_size = compressBound(static_cast<uLong>(raw.size()));
    std::vector<u8> packed(sizeof(u32) + packed_size);
    const u32 raw_size = static_cast<u32>(raw.size());
    std::memcpy(packed.data(), &raw_size, sizeof(raw_size));
    if (compress2(packed.data() + sizeof(u32), &packed_size, raw.data(),
                  static_cast<uLong>(raw.size()), 6) != Z_OK) {
        return {};
    }
    packed.resize(sizeof(u32) + packed_size);
    return packed;
}

void PrebuiltShaderStore::Add(u64 pgm_hash, u64 spec_key, u8 stage,
                              const std::vector<u8>& packed) {
    if (packed.size() <= sizeof(u32) || files.empty()) {
        return;
    }
    std::scoped_lock lk{file_mutex};
    if (file_sizes.back() + packed.size() > MaxFileSize) {
        if (!FlushPending()) {
            return;
        }
        const size_t index = files.size();
        auto file = std::make_unique<Common::FS::IOFile>(DataPath(dir, index),
                                                         Common::FS::FileAccessMode::Create);
        if (!file->IsOpen()) {
            return;
        }
        files.push_back(std::move(file));
        file_sizes.push_back(0);
    }
    const size_t index = files.size() - 1;
    const size_t size = packed.size() - sizeof(u32);
    pending.insert(pending.end(), packed.begin() + sizeof(u32), packed.end());
    u32 raw_size;
    std::memcpy(&raw_size, packed.data(), sizeof(raw_size));
    entries.push_back({
        .pgm_hash = pgm_hash,
        .spec_key = spec_key,
        .offset = file_sizes[index],
        .size = static_cast<u32>(size),
        .raw_size = raw_size,
        .file = static_cast<u16>(index),
        .stage = stage,
        .pad = {},
    });
    file_sizes[index] += size;
    if (pending.size() >= PendingSize) {
        FlushPending();
    }
}

bool PrebuiltShaderStore::FlushPending() {
    if (pending.empty()) {
        return true;
    }
    const bool written = files.back()->WriteRaw<u8>(pending.data(), pending.size()) ==
                         pending.size();
    if (!written) {
        LOG_ERROR(Render, "Prebuilt shaders: {} cannot be written",
                  DataPath(dir, files.size() - 1).string());
    }
    pending.clear();
    return written;
}

void PrebuiltShaderStore::AddDone(const Done& done_) {
    std::scoped_lock lk{file_mutex};
    done.push_back(done_);
}

void PrebuiltShaderStore::Commit(bool complete_) {
    std::scoped_lock lk{file_mutex};
    if (!FlushPending()) {
        return;
    }
    const auto temp = dir / "index.tmp";
    {
        const Common::FS::IOFile file{temp, Common::FS::FileAccessMode::Create};
        const IndexHeader header{
            .magic = IndexMagic,
            .identity = identity,
            .complete = complete_ ? 1u : 0u,
            .num_files = static_cast<u32>(files.size()),
            .num_entries = entries.size(),
            .num_done = done.size(),
        };
        if (!file.IsOpen() || !file.WriteObject(header) ||
            file.WriteSpan<Entry>(entries) != entries.size() ||
            file.WriteSpan<Done>(done) != done.size()) {
            LOG_ERROR(Render, "Prebuilt shaders: the index cannot be written");
            return;
        }
    }
    std::error_code ec;
    std::filesystem::rename(temp, dir / IndexName, ec);
    if (ec) {
        LOG_ERROR(Render, "Prebuilt shaders: the index cannot be written: {}", ec.message());
        return;
    }
    complete = complete_;
}

u64 PrebuiltShaderStore::DataBytes() const {
    std::scoped_lock lk{file_mutex};
    u64 total{};
    for (const u64 size : file_sizes) {
        total += size;
    }
    return total;
}

} // namespace VideoCore
