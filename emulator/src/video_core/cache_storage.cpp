// SPDX-FileCopyrightText: Copyright 2025-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "common/elf_info.h"
#include "common/io_file.h"
#include "common/polyfill_thread.h"
#include "common/thread.h"
#include "core/emulator_settings.h"

#include "video_core/cache_storage.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"

#include <miniz.h>

#include <algorithm>
#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <optional>
#include <queue>

namespace {

std::mutex submit_mutex{};
u32 num_requests{};
std::condition_variable_any request_cv{};
std::queue<std::packaged_task<void()>> req_queue{};
std::mutex m_request{};

mz_zip_archive zip_ar{};
bool ar_is_read_only{true};

} // namespace

namespace Storage {

void ProcessIO(const std::stop_token& stoken) {
    Common::SetCurrentThreadName("shadPS4:PipelineCacheIO");

    while (true) {
        {
            std::unique_lock lk{submit_mutex};
            Common::CondvarWait(request_cv, lk, stoken, [&] { return num_requests; });
        }

        // Also once a stop is requested: what was queued before is still written, so that
        // closing the cache does not lose it.
        while (true) {
            std::packaged_task<void()> request{};
            {
                std::scoped_lock lock{m_request};
                if (req_queue.empty()) {
                    break;
                }
                request = std::move(req_queue.front());
                req_queue.pop();
            }

            if (request.valid()) {
                request();
                request.get_future().wait();
            }

            std::scoped_lock lk{submit_mutex};
            --num_requests;
        }

        if (stoken.stop_requested()) {
            break;
        }
    }
}

constexpr std::string GetBlobFileExtension(BlobType type) {
    switch (type) {
    case BlobType::ShaderMeta: {
        return "meta";
    }
    case BlobType::ShaderBinary: {
        return "spv";
    }
    case BlobType::PipelineKey: {
        return "key";
    }
    case BlobType::ShaderProfile: {
        return "bin";
    }
    default:
        UNREACHABLE();
    }
}

void DataBase::Open() {
    if (opened) {
        return;
    }

    const auto& game_info = Common::ElfInfo::Instance();

    using namespace Common::FS;
    if (EmulatorSettings.IsPipelineCacheArchived()) {
        mz_zip_zero_struct(&zip_ar);

        cache_path = GetUserPath(PathType::CacheDir) /
                     std::filesystem::path{game_info.GameSerial()}.replace_extension(".zip");

        if (!mz_zip_reader_init_file(&zip_ar, cache_path.string().c_str(),
                                     MZ_ZIP_FLAG_READ_ALLOW_WRITING) ||
            !mz_zip_validate_archive(&zip_ar, 0)) {
            LOG_INFO(Render, "Cache archive {} is not found or archive is corrupted",
                     cache_path.string().c_str());
            mz_zip_reader_end(&zip_ar);
            mz_zip_writer_init_file(&zip_ar, cache_path.string().c_str(), 0);
        }
    } else {
        cache_path = GetUserPath(PathType::CacheDir) / game_info.GameSerial();
        if (!std::filesystem::exists(cache_path)) {
            std::filesystem::create_directories(cache_path);
        }
    }

    io_worker = std::jthread{ProcessIO};
    opened = true;
}

void DataBase::Close() {
    if (!IsOpened()) {
        return;
    }

    io_worker.request_stop();
    io_worker.join();

    if (EmulatorSettings.IsPipelineCacheArchived()) {
        mz_zip_writer_finalize_archive(&zip_ar);
        mz_zip_writer_end(&zip_ar);
    }

    opened = false;
    LOG_INFO(Render, "Cache dumped");
}

template <typename T>
bool WriteVector(const BlobType type, std::filesystem::path&& path_, std::vector<T>&& v) {
    {
        auto request = std::packaged_task<void()>{[=]() {
            auto path{path_};
            path.replace_extension(GetBlobFileExtension(type));
            if (EmulatorSettings.IsPipelineCacheArchived()) {
                ASSERT_MSG(!ar_is_read_only,
                           "The archive is read-only. Did you forget to call `FinishPreload`?");
                if (!mz_zip_writer_add_mem(&zip_ar, path.string().c_str(), v.data(),
                                           v.size() * sizeof(T), MZ_BEST_COMPRESSION)) {
                    LOG_ERROR(Render, "Failed to add {} to the archive", path.string().c_str());
                }
            } else {
                // Written whole under another name, then put in place: a file cut short (the
                // emulator stopped while writing) is never in the cache.
                using namespace Common::FS;
                auto temp = path;
                temp += ".tmp";
                bool written = false;
                {
                    const auto file = IOFile{temp, FileAccessMode::Create};
                    written = file.IsOpen() && file.Write(v) == v.size();
                }
                std::error_code ec;
                if (written) {
                    std::filesystem::rename(temp, path, ec);
                }
                if (!written || ec) {
                    std::filesystem::remove(temp, ec);
                    LOG_ERROR(Render, "Failed to write {}", path.string());
                }
            }
        }};
        std::scoped_lock lock{m_request};
        req_queue.emplace(std::move(request));
    }

    std::scoped_lock lk{submit_mutex};
    ++num_requests;
    request_cv.notify_one();
    return true;
}

template <typename T>
void LoadFileVector(const std::filesystem::path& path, std::vector<T>& v) {
    using namespace Common::FS;
    const auto file = IOFile{path, FileAccessMode::Read};
    const auto size = file.GetSize();
    if (size % sizeof(T) != 0) {
        v.clear();
        return;
    }
    v.resize(size / sizeof(T));
    if (file.Read(v) != v.size()) {
        v.clear();
    }
}

template <typename T>
void LoadVector(BlobType type, std::filesystem::path& path, std::vector<T>& v) {
    using namespace Common::FS;
    path.replace_extension(GetBlobFileExtension(type));
    if (EmulatorSettings.IsPipelineCacheArchived()) {
        int index{-1};
        index = mz_zip_reader_locate_file(&zip_ar, path.string().c_str(), nullptr, 0);
        if (index < 0) {
            LOG_WARNING(Render, "File {} is not found in the archive", path.string().c_str());
            return;
        }
        mz_zip_archive_file_stat stat{};
        mz_zip_reader_file_stat(&zip_ar, index, &stat);
        v.resize(stat.m_uncomp_size / sizeof(T));
        mz_zip_reader_extract_to_mem(&zip_ar, index, v.data(), stat.m_uncomp_size, 0);
    } else {
        LoadFileVector(path, v);
    }
}

bool DataBase::Save(BlobType type, const std::string& name, std::vector<u8>&& data) {
    if (!opened) {
        return false;
    }

    auto path = EmulatorSettings.IsPipelineCacheArchived() ? std::filesystem::path{name}
                                                           : cache_path / name;
    return WriteVector(type, std::move(path), std::move(data));
}

bool DataBase::Save(BlobType type, const std::string& name, std::vector<u32>&& data) {
    if (!opened) {
        return false;
    }

    auto path = EmulatorSettings.IsPipelineCacheArchived() ? std::filesystem::path{name}
                                                           : cache_path / name;
    return WriteVector(type, std::move(path), std::move(data));
}

void DataBase::Load(BlobType type, const std::string& name, std::vector<u8>& data) {
    if (!opened) {
        return;
    }

    auto path = EmulatorSettings.IsPipelineCacheArchived() ? std::filesystem::path{name}
                                                           : cache_path / name;
    return LoadVector(type, path, data);
}

void DataBase::Load(BlobType type, const std::string& name, std::vector<u32>& data) {
    if (!opened) {
        return;
    }

    auto path = EmulatorSettings.IsPipelineCacheArchived() ? std::filesystem::path{name}
                                                           : cache_path / name;
    return LoadVector(type, path, data);
}

void DataBase::ForEachBlob(BlobType type, const std::function<void(std::vector<u8>&& data)>& func) {
    const auto& ext = GetBlobFileExtension(type);
    if (EmulatorSettings.IsPipelineCacheArchived()) {
        const auto num_files = mz_zip_reader_get_num_files(&zip_ar);
        for (int index = 0; index < num_files; ++index) {
            std::array<char, MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE> file_name{};
            file_name.fill(0);
            mz_zip_reader_get_filename(&zip_ar, index, file_name.data(), file_name.size());
            if (std::string{file_name.data()}.ends_with(ext)) {
                mz_zip_archive_file_stat stat{};
                mz_zip_reader_file_stat(&zip_ar, index, &stat);
                std::vector<u8> data(stat.m_uncomp_size);
                mz_zip_reader_extract_to_mem(&zip_ar, index, data.data(), data.size(), 0);
                func(std::move(data));
            }
        }
    } else {
        Storage::ForEachBlob(cache_path, type, func);
    }
}

size_t DataBase::CountBlobs(BlobType type) {
    if (!EmulatorSettings.IsPipelineCacheArchived()) {
        return Storage::CountBlobs(cache_path, type);
    }
    const auto& ext = GetBlobFileExtension(type);
    const auto num_files = mz_zip_reader_get_num_files(&zip_ar);
    size_t count{};
    for (u32 index = 0; index < num_files; ++index) {
        std::array<char, MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE> file_name{};
        mz_zip_reader_get_filename(&zip_ar, index, file_name.data(), file_name.size());
        if (std::string{file_name.data()}.ends_with(ext)) {
            ++count;
        }
    }
    return count;
}

bool DataBase::HasBlob(BlobType type, const std::string& name) {
    if (!opened) {
        return false;
    }
    if (!EmulatorSettings.IsPipelineCacheArchived()) {
        return Storage::HasBlob(cache_path, type, name);
    }
    std::filesystem::path path{name};
    path.replace_extension(GetBlobFileExtension(type));
    return mz_zip_reader_locate_file(&zip_ar, path.string().c_str(), nullptr, 0) >= 0;
}

// What is read from a cache directory by these: only files directly in it, not links, with a
// name of letters, digits and underscores, the blob type's extension, and no larger than such a
// blob is (a meta holds at most 16K words of user data besides a few short lists).
static constexpr size_t MaxBlobNameLength = 64;

static size_t MaxBlobSize(BlobType type) {
    switch (type) {
    case BlobType::ShaderMeta:
        return 128_KB;
    case BlobType::PipelineKey:
        return 64_KB;
    case BlobType::ShaderProfile:
        return 4_KB;
    case BlobType::ShaderBinary:
    default:
        return 64_MB;
    }
}

static bool IsBlobStem(const std::filesystem::path& stem) {
    const auto& name = stem.native();
    return !name.empty() && name.size() <= MaxBlobNameLength &&
           std::ranges::all_of(name, [](auto c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      c == '_';
           });
}

static std::optional<BlobType> BlobTypeOf(const std::filesystem::path& path) {
    for (const auto type : {BlobType::ShaderMeta, BlobType::ShaderBinary, BlobType::PipelineKey,
                            BlobType::ShaderProfile}) {
        if (path.extension() == std::filesystem::path{"." + GetBlobFileExtension(type)}) {
            return type;
        }
    }
    return std::nullopt;
}

static bool IsBlobFile(const std::filesystem::path& path, BlobType type) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec || !std::filesystem::is_regular_file(status) || BlobTypeOf(path) != type ||
        !IsBlobStem(path.stem())) {
        return false;
    }
    const auto size = std::filesystem::file_size(path, ec);
    return !ec && size <= MaxBlobSize(type);
}

static std::filesystem::path BlobPath(const std::filesystem::path& dir, BlobType type,
                                      const std::string& name) {
    auto path = dir / name;
    path.replace_extension(GetBlobFileExtension(type));
    return path;
}

template <typename T>
static void LoadBlobFile(const std::filesystem::path& path, BlobType type, std::vector<T>& data) {
    data.clear();
    if (!IsBlobFile(path, type)) {
        return;
    }
    using namespace Common::FS;
    const auto file = IOFile{path, FileAccessMode::Read};
    if (!file.IsOpen() || file.GetSize() % sizeof(T) != 0) {
        return;
    }
    data.resize(file.GetSize() / sizeof(T));
    if (file.Read(data) != data.size()) {
        data.clear();
    }
}

void LoadBlob(const std::filesystem::path& dir, BlobType type, const std::string& name,
              std::vector<u8>& data) {
    LoadBlobFile(BlobPath(dir, type, name), type, data);
}

void LoadBlob(const std::filesystem::path& dir, BlobType type, const std::string& name,
              std::vector<u32>& data) {
    LoadBlobFile(BlobPath(dir, type, name), type, data);
}

void ForEachBlob(const std::filesystem::path& dir, BlobType type,
                 const std::function<void(std::vector<u8>&& data)>& func) {
    std::error_code ec;
    for (std::filesystem::directory_iterator it{dir, ec}, end; !ec && it != end; it.increment(ec)) {
        std::vector<u8> data;
        LoadBlobFile(it->path(), type, data);
        if (!data.empty()) {
            func(std::move(data));
        }
    }
}

size_t CountBlobs(const std::filesystem::path& dir, BlobType type) {
    std::error_code ec;
    size_t count{};
    for (std::filesystem::directory_iterator it{dir, ec}, end; !ec && it != end; it.increment(ec)) {
        count += IsBlobFile(it->path(), type);
    }
    return count;
}

bool HasBlob(const std::filesystem::path& dir, BlobType type, const std::string& name) {
    return IsBlobFile(BlobPath(dir, type, name), type);
}

DirScan ScanBlobDir(const std::filesystem::path& dir, std::span<const BlobType> types,
                    size_t max_entries) {
    DirScan scan{};
    std::error_code ec;
    for (std::filesystem::directory_iterator it{dir, ec}, end; !ec && it != end; it.increment(ec)) {
        if (++scan.entries > max_entries) {
            break;
        }
        const auto type = BlobTypeOf(it->path());
        if (!type || std::ranges::find(types, *type) == types.end() ||
            !IsBlobFile(it->path(), *type)) {
            ++scan.rejected;
        }
    }
    scan.unreadable = static_cast<bool>(ec);
    return scan;
}

void DataBase::FinishPreload() {
    if (EmulatorSettings.IsPipelineCacheArchived()) {
        mz_zip_writer_init_from_reader(&zip_ar, cache_path.string().c_str());
        ar_is_read_only = false;
    }
}

} // namespace Storage
