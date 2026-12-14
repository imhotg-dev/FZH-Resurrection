// SPDX-FileCopyrightText: Copyright 2025 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/path_util.h"
#include "common/singleton.h"
#include "common/types.h"

#include <functional>
#include <span>
#include <thread>
#include <vector>

namespace Storage {

enum class BlobType : u32 {
    ShaderMeta,
    ShaderBinary,
    PipelineKey,
    ShaderProfile,
};

class DataBase {
public:
    static DataBase& Instance() {
        return *Common::Singleton<DataBase>::Instance();
    }

    void Open();
    void Close();
    [[nodiscard]] bool IsOpened() const {
        return opened;
    }
    void FinishPreload();

    bool Save(BlobType type, const std::string& name, std::vector<u8>&& data);
    bool Save(BlobType type, const std::string& name, std::vector<u32>&& data);

    void Load(BlobType type, const std::string& name, std::vector<u8>& data);
    void Load(BlobType type, const std::string& name, std::vector<u32>& data);

    void ForEachBlob(BlobType type, const std::function<void(std::vector<u8>&& data)>& func);
    [[nodiscard]] size_t CountBlobs(BlobType type);
    [[nodiscard]] bool HasBlob(BlobType type, const std::string& name);

    /// Where the cache is, in directory mode: <cache>/<serial>.
    [[nodiscard]] const std::filesystem::path& GetPath() const {
        return cache_path;
    }

private:
    std::jthread io_worker{};
    std::filesystem::path cache_path{};
    bool opened{};
};

// The same for a cache directory other than the open one (a shader pack being imported). It is
// read only.
void LoadBlob(const std::filesystem::path& dir, BlobType type, const std::string& name,
              std::vector<u8>& data);
void LoadBlob(const std::filesystem::path& dir, BlobType type, const std::string& name,
              std::vector<u32>& data);
void ForEachBlob(const std::filesystem::path& dir, BlobType type,
                 const std::function<void(std::vector<u8>&& data)>& func);
[[nodiscard]] size_t CountBlobs(const std::filesystem::path& dir, BlobType type);
[[nodiscard]] bool HasBlob(const std::filesystem::path& dir, BlobType type,
                           const std::string& name);

/// What a look through a cache directory found: its entries (counted up to one past
/// max_entries), those of them the functions above do not read or that are of none of types,
/// and whether the directory could not be read to the end.
struct DirScan {
    size_t entries{};
    size_t rejected{};
    bool unreadable{};
};
[[nodiscard]] DirScan ScanBlobDir(const std::filesystem::path& dir, std::span<const BlobType> types,
                                  size_t max_entries);

} // namespace Storage
