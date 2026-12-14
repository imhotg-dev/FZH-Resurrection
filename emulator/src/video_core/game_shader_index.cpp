// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_set>
#include <zlib.h>

#include "common/io_file.h"
#include "common/logging/log.h"
#include "video_core/game_shader_index.h"

namespace VideoCore {

namespace {

constexpr std::array<char, 8> IndexMagic = {'F', 'Z', 'H', 'S', 'I', 'D', 'X', '2'};
constexpr u32 PakMagic = 0x5A6F12E1;
constexpr u32 PakFooterSize = 44;
// What a pak entry repeats before its data, when stored: offset, size, uncompressed size,
// compression method, hash, flags, compression block size.
constexpr u64 PakStoredRecordSize = 8 + 8 + 8 + 4 + 20 + 1 + 4;
constexpr u32 VccHiToken = 0xBEEB03FF;
constexpr std::string_view BinaryInfoSignature = "OrbShdr";
constexpr u32 BinaryInfoSize = 28;
// Unreal Engine writes a shader's code as its size, a zero and the size of the zlib stream
// that follows; before them the hash of its output and two counts. Equal 40 bytes there are
// the same shader, kept by many assets: it is inflated once.
constexpr u32 StreamHeaderSize = 40;
constexpr u32 MaxStreamSize = 16_MB;

template <typename T>
T Read(const u8* p) {
    T value;
    std::memcpy(&value, p, sizeof(T));
    return value;
}

struct Entry {
    u8 pak;
    u64 offset;
    u64 size;
};

// The stored entries of a pak (versions 3 to 6, unencrypted index) that may hold cooked shaders.
bool ReadPakEntries(const std::filesystem::path& path, u8 pak, std::vector<Entry>& entries) {
    const Common::FS::IOFile file{path, Common::FS::FileAccessMode::Read};
    if (!file.IsOpen()) {
        return false;
    }
    const u64 file_size = file.GetSize();
    if (file_size < PakFooterSize + 1) {
        return false;
    }
    std::array<u8, PakFooterSize + 1> footer{};
    if (!file.Seek(static_cast<s64>(file_size - footer.size())) ||
        file.ReadRaw<u8>(footer.data(), footer.size()) != footer.size()) {
        return false;
    }
    const bool encrypted_index = footer[0] != 0;
    const u32 magic = Read<u32>(&footer[1]);
    const u32 version = Read<u32>(&footer[5]);
    const u64 index_offset = Read<u64>(&footer[9]);
    const u64 index_size = Read<u64>(&footer[17]);
    if (magic != PakMagic || version < 3 || version > 6 || (version >= 4 && encrypted_index) ||
        index_offset > file_size || index_size > file_size - index_offset || index_size > 1_GB) {
        LOG_WARNING(Render, "Shader index: {} is not a pak file this can read (version {})",
                    path.filename().string(), version);
        return false;
    }
    std::vector<u8> index(index_size);
    if (!file.Seek(static_cast<s64>(index_offset)) ||
        file.ReadRaw<u8>(index.data(), index.size()) != index.size()) {
        return false;
    }

    size_t pos = 0;
    const auto have = [&](size_t n) { return n <= index.size() - pos; };
    const auto read_string = [&](std::string& out) {
        if (!have(4)) {
            return false;
        }
        const s32 length = Read<s32>(&index[pos]);
        pos += 4;
        out.clear();
        if (length < 0) {
            const u64 bytes = u64(-s64{length}) * 2;
            if (!have(bytes)) {
                return false;
            }
            // Names are ASCII; only the extension is looked at.
            for (u64 i = 0; i < bytes; i += 2) {
                out.push_back(static_cast<char>(index[pos + i]));
            }
            pos += bytes;
        } else {
            if (!have(length)) {
                return false;
            }
            out.assign(reinterpret_cast<const char*>(&index[pos]), length);
            pos += length;
        }
        while (!out.empty() && out.back() == '\0') {
            out.pop_back();
        }
        return true;
    };

    std::string name;
    if (!read_string(name) || !have(4)) {
        return false;
    }
    const s32 count = Read<s32>(&index[pos]);
    pos += 4;
    for (s32 i = 0; i < count; ++i) {
        if (!read_string(name) || !have(8 + 8 + 8 + 4 + 20)) {
            return false;
        }
        const u64 offset = Read<u64>(&index[pos]);
        const u64 size = Read<u64>(&index[pos + 8]);
        const u64 uncompressed_size = Read<u64>(&index[pos + 16]);
        const u32 method = Read<u32>(&index[pos + 24]);
        pos += 8 + 8 + 8 + 4 + 20;
        if (method != 0) {
            if (!have(4)) {
                return false;
            }
            const u32 blocks = Read<u32>(&index[pos]);
            pos += 4;
            if (!have(u64{blocks} * 16)) {
                return false;
            }
            pos += u64{blocks} * 16;
        }
        if (!have(1 + 4)) {
            return false;
        }
        const bool encrypted = (index[pos] & 1) != 0;
        pos += 1 + 4;

        const auto dot = name.rfind('.');
        std::string ext = dot == std::string::npos ? std::string{} : name.substr(dot + 1);
        std::ranges::transform(ext, ext.begin(), [](char c) { return char(std::tolower(c)); });
        const bool may_hold_shaders = ext == "uexp" || ext == "uasset" || ext == "umap" ||
                                      ext == "bin" || ext == "ushaderbytecode";
        if (!may_hold_shaders || method != 0 || encrypted || size != uncompressed_size ||
            offset > file_size || PakStoredRecordSize + size > file_size - offset) {
            continue;
        }
        entries.push_back({pak, offset + PakStoredRecordSize, size});
    }
    return true;
}

// Where the program that starts with s_mov_b32 vcc_hi, <n> has its binary info: n + 1 qwords on.
std::optional<u32> FindCodeStart(const u8* data, u32 info_offset) {
    for (u32 c = 0; c + 8 <= info_offset; c += 4) {
        if (Read<u32>(data + c) == VccHiToken &&
            c + (u64{Read<u32>(data + c + 4)} + 1) * 8 == info_offset) {
            return c;
        }
    }
    return std::nullopt;
}

} // namespace

bool GameShaderIndex::Open(const std::filesystem::path& game_folder,
                           const std::filesystem::path& index_path, const Progress& progress) {
    paks.clear();
    records.clear();

    std::error_code ec;
    for (auto it =
             std::filesystem::recursive_directory_iterator{
                 game_folder,
                 std::filesystem::directory_options::skip_permission_denied |
                     std::filesystem::directory_options::follow_directory_symlink,
                 ec};
         it != std::filesystem::recursive_directory_iterator{}; it.increment(ec)) {
        if (ec) {
            break;
        }
        // <title>/Content/Paks/*.pak
        if (it.depth() >= 3) {
            it.disable_recursion_pending();
        }
        auto ext = it->path().extension().string();
        std::ranges::transform(ext, ext.begin(), [](char c) { return char(std::tolower(c)); });
        if (ext != ".pak" || !it->is_regular_file(ec)) {
            continue;
        }
        const auto time = std::filesystem::last_write_time(it->path(), ec);
        paks.push_back({
            .path = it->path(),
            .name = std::filesystem::relative(it->path(), game_folder, ec).generic_string(),
            .size = it->file_size(ec),
            .mtime = static_cast<s64>(time.time_since_epoch().count()),
        });
    }
    std::ranges::sort(paks, {}, &PakFile::name);
    if (paks.empty() || paks.size() > 255) {
        LOG_WARNING(Render, "Shader index: the game folder has no pak files");
        paks.clear();
        return false;
    }

    if (Load(index_path)) {
        LOG_INFO(Render, "Game shader index loaded: {} programs", records.size());
        return true;
    }
    Build(progress);
    Save(index_path);
    return true;
}

bool GameShaderIndex::Load(const std::filesystem::path& index_path) {
    const Common::FS::IOFile file{index_path, Common::FS::FileAccessMode::Read};
    if (!file.IsOpen()) {
        return false;
    }
    std::vector<u8> data(file.GetSize());
    if (file.ReadSpan<u8>(data) != data.size() || data.size() < 20 ||
        std::memcmp(data.data(), IndexMagic.data(), IndexMagic.size()) != 0) {
        return false;
    }
    const u32 count = Read<u32>(&data[8]);
    const u32 record_size = Read<u32>(&data[12]);
    const u32 num_paks = Read<u32>(&data[16]);
    if (record_size != sizeof(Record) || num_paks != paks.size()) {
        return false;
    }
    size_t pos = 20;
    for (const auto& pak : paks) {
        if (data.size() - pos < 20) {
            return false;
        }
        const u64 size = Read<u64>(&data[pos]);
        const s64 mtime = Read<s64>(&data[pos + 8]);
        const u32 name_length = Read<u32>(&data[pos + 16]);
        pos += 20;
        if (data.size() - pos < name_length || size != pak.size || mtime != pak.mtime ||
            std::string_view{reinterpret_cast<const char*>(&data[pos]), name_length} != pak.name) {
            return false;
        }
        pos += name_length;
    }
    if ((data.size() - pos) / sizeof(Record) != count || (data.size() - pos) % sizeof(Record)) {
        return false;
    }
    records.resize(count);
    std::memcpy(records.data(), &data[pos], count * sizeof(Record));
    if (std::ranges::any_of(records, [&](const Record& r) { return r.pak >= paks.size(); })) {
        records.clear();
        return false;
    }
    return true;
}

void GameShaderIndex::Save(const std::filesystem::path& index_path) const {
    std::vector<u8> data(IndexMagic.begin(), IndexMagic.end());
    const auto put = [&data](const void* p, size_t n) {
        data.insert(data.end(), static_cast<const u8*>(p), static_cast<const u8*>(p) + n);
    };
    const u32 count = static_cast<u32>(records.size());
    const u32 record_size = sizeof(Record);
    const u32 num_paks = static_cast<u32>(paks.size());
    put(&count, 4);
    put(&record_size, 4);
    put(&num_paks, 4);
    for (const auto& pak : paks) {
        const u32 name_length = static_cast<u32>(pak.name.size());
        put(&pak.size, 8);
        put(&pak.mtime, 8);
        put(&name_length, 4);
        put(pak.name.data(), name_length);
    }
    put(records.data(), records.size() * sizeof(Record));

    auto temp_path = index_path;
    temp_path += ".tmp";
    {
        const Common::FS::IOFile file{temp_path, Common::FS::FileAccessMode::Create};
        if (!file.IsOpen() || file.WriteSpan<u8>(data) != data.size()) {
            LOG_WARNING(Render, "Shader index: could not write {}", temp_path.string());
            return;
        }
    }
    std::error_code ec;
    std::filesystem::rename(temp_path, index_path, ec);
    if (ec) {
        LOG_WARNING(Render, "Shader index: could not write {}: {}", index_path.string(),
                    ec.message());
    }
}

void GameShaderIndex::Build(const Progress& progress) {
    const auto start = std::chrono::steady_clock::now();
    std::vector<Entry> entries;
    for (size_t i = 0; i < paks.size(); ++i) {
        ReadPakEntries(paks[i].path, static_cast<u8>(i), entries);
    }
    std::ranges::sort(entries, [](const Entry& a, const Entry& b) {
        return std::tie(a.pak, a.offset) < std::tie(b.pak, b.offset);
    });
    u64 total_bytes{};
    for (const auto& entry : entries) {
        total_bytes += entry.size;
    }
    const u64 total_mib = std::max<u64>(1, total_bytes >> 20);

    struct HeaderHash {
        size_t operator()(const std::array<u8, StreamHeaderSize>& h) const noexcept {
            return Read<size_t>(h.data());
        }
    };
    std::mutex seen_mutex;
    std::unordered_set<std::array<u8, StreamHeaderSize>, HeaderHash> seen;
    std::mutex records_mutex;
    std::atomic<size_t> next_entry{};
    std::atomic<u64> done_bytes{};
    std::atomic<u64> streams{};
    std::mutex progress_mutex;
    u64 reported_steps{};

    const auto scan = [&] {
        std::vector<std::unique_ptr<Common::FS::IOFile>> files(paks.size());
        std::vector<u8> data;
        std::vector<u8> inflated;
        std::vector<Record> found;
        while (true) {
            const size_t index = next_entry++;
            if (index >= entries.size()) {
                break;
            }
            const auto& entry = entries[index];
            auto& file = files[entry.pak];
            if (!file) {
                file = std::make_unique<Common::FS::IOFile>(paks[entry.pak].path,
                                                            Common::FS::FileAccessMode::Read);
            }
            data.resize(entry.size);
            if (!file->IsOpen() || !file->Seek(static_cast<s64>(entry.offset)) ||
                file->ReadRaw<u8>(data.data(), data.size()) != data.size()) {
                continue;
            }
            const u8* bytes = data.data();
            const size_t size = data.size();
            size_t p = StreamHeaderSize;
            while (p + 2 <= size) {
                const auto* hit = static_cast<const u8*>(std::memchr(bytes + p, 0x78, size - p));
                if (!hit) {
                    break;
                }
                p = hit - bytes;
                const u8 flags = p + 1 < size ? bytes[p + 1] : 0;
                if (flags != 0x01 && flags != 0x5E && flags != 0x9C && flags != 0xDA) {
                    ++p;
                    continue;
                }
                const u32 zlib_size = Read<u32>(bytes + p - 4);
                const u32 zero = Read<u32>(bytes + p - 8);
                const u32 out_size = Read<u32>(bytes + p - 12);
                if (zero != 0 || zlib_size < 8 || zlib_size > size - p || out_size < 64 ||
                    out_size > MaxStreamSize) {
                    ++p;
                    continue;
                }
                std::array<u8, StreamHeaderSize> header;
                std::memcpy(header.data(), bytes + p - StreamHeaderSize, StreamHeaderSize);
                bool is_new;
                {
                    std::scoped_lock lk{seen_mutex};
                    is_new = seen.insert(header).second;
                }
                if (!is_new) {
                    p += zlib_size;
                    continue;
                }
                inflated.resize(out_size);
                uLongf inflated_size = out_size;
                if (uncompress(inflated.data(), &inflated_size, bytes + p, zlib_size) != Z_OK ||
                    inflated_size != out_size) {
                    ++p;
                    continue;
                }
                ++streams;
                const std::string_view text{reinterpret_cast<const char*>(inflated.data()),
                                            inflated.size()};
                for (size_t i = text.find(BinaryInfoSignature); i != std::string_view::npos;
                     i = text.find(BinaryInfoSignature, i + 1)) {
                    if (i + BinaryInfoSize > inflated.size()) {
                        break;
                    }
                    const u32 bits = Read<u32>(&inflated[i + 8]);
                    const auto code = FindCodeStart(inflated.data(), static_cast<u32>(i));
                    const u32 length = bits >> 8;
                    if (!code || *code + u64{length} > inflated.size()) {
                        continue;
                    }
                    found.push_back({
                        .hash = Read<u64>(&inflated[i + 16]),
                        .offset = entry.offset + p,
                        .zlib_size = zlib_size,
                        .code_offset = *code,
                        .code_length = length,
                        .size = out_size,
                        .type = static_cast<u8>((bits >> 2) & 0xF),
                        .pak = entry.pak,
                        .pad = {},
                    });
                }
                p += zlib_size;
            }
            const u64 done = (done_bytes += entry.size) >> 20;
            if (progress) {
                std::scoped_lock lk{progress_mutex};
                const u64 steps = done * 50 / total_mib;
                if (steps > reported_steps) {
                    reported_steps = steps;
                    progress(std::min(done, total_mib), total_mib);
                }
            }
        }
        std::scoped_lock lk{records_mutex};
        records.insert(records.end(), found.begin(), found.end());
    };

    const u32 num_threads = std::max(2u, std::thread::hardware_concurrency());
    {
        std::vector<std::jthread> threads;
        for (u32 i = 0; i < num_threads; ++i) {
            threads.emplace_back(scan);
        }
    }

    // One record for a program of a type: the first in the files.
    std::ranges::sort(records, [](const Record& a, const Record& b) {
        return std::tie(a.hash, a.type, a.pak, a.offset) <
               std::tie(b.hash, b.type, b.pak, b.offset);
    });
    const auto [first, last] = std::ranges::unique(records, [](const Record& a, const Record& b) {
        return a.hash == b.hash && a.type == b.type;
    });
    records.erase(first, last);

    const auto seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    LOG_INFO(Render,
             "Indexed {} game shader programs in {:.1f} s: {} pak files, {} assets, {} MiB, {} "
             "distinct zlib streams",
             records.size(), seconds, paks.size(), entries.size(), total_bytes >> 20,
             streams.load());
}

const GameShaderIndex::Record* GameShaderIndex::FindRecord(u64 hash, Type type,
                                                          bool exact) const {
    const auto range = std::ranges::equal_range(records, hash, {}, &Record::hash);
    const Record* record = nullptr;
    for (const auto& r : range) {
        if (r.type == type) {
            record = &r;
        }
    }
    // Which type a stage the title has not used here is given is not known for certain.
    if (!record && !exact && range.size() == 1 && range.front().type != VertexCopy) {
        record = &range.front();
    }
    return record;
}

bool GameShaderIndex::Has(u64 hash, Type type, bool exact) const {
    return FindRecord(hash, type, exact) != nullptr;
}

std::optional<std::vector<u32>> GameShaderIndex::Find(u64 hash, Type type, bool exact) const {
    const Record* record = FindRecord(hash, type, exact);
    if (!record) {
        return std::nullopt;
    }

    const Common::FS::IOFile file{paks[record->pak].path, Common::FS::FileAccessMode::Read};
    std::vector<u8> compressed(record->zlib_size);
    if (!file.IsOpen() || !file.Seek(static_cast<s64>(record->offset)) ||
        file.ReadRaw<u8>(compressed.data(), compressed.size()) != compressed.size()) {
        return std::nullopt;
    }
    std::vector<u8> inflated(record->size);
    uLongf inflated_size = record->size;
    if (uncompress(inflated.data(), &inflated_size, compressed.data(), record->zlib_size) != Z_OK ||
        inflated_size != record->size) {
        return std::nullopt;
    }
    // As AmdGpu::GetParams finds the program's binary info, which must be the indexed one.
    const u64 code = record->code_offset;
    if (code + 8 > inflated.size() || Read<u32>(&inflated[code]) != VccHiToken) {
        return std::nullopt;
    }
    const u64 info = code + (u64{Read<u32>(&inflated[code + 4])} + 1) * 8;
    if (info + BinaryInfoSize > inflated.size() ||
        std::memcmp(&inflated[info], BinaryInfoSignature.data(), BinaryInfoSignature.size()) != 0 ||
        Read<u64>(&inflated[info + 16]) != hash ||
        (Read<u32>(&inflated[info + 8]) >> 8) != record->code_length ||
        code + record->code_length > inflated.size()) {
        return std::nullopt;
    }
    std::vector<u32> program(record->code_length / sizeof(u32));
    std::memcpy(program.data(), &inflated[code], program.size() * sizeof(u32));
    return program;
}

} // namespace VideoCore
