// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "common/types.h"

namespace VideoCore {

/// Where the title's own files keep the code of each of its shader programs, by the hash the
/// emulator knows a program by (the shader_hash of its binary info). For titles made with
/// Unreal Engine 4 that keep their shaders zlib-compressed in the cooked assets of pak files
/// with stored entries; in any other title nothing is found.
class GameShaderIndex {
public:
    /// The shader types of the binary info, as found in the title's files.
    enum Type : u8 {
        Pixel = 0,
        Vertex = 1,
        Export = 2,
        Local = 3,
        Compute = 4,
        Geometry = 5,
        VertexCopy = 6,
        Hull = 7,
    };

    /// done and total in MiB of the title's files read.
    using Progress = std::function<void(u64 done, u64 total)>;

    /// Loads the index kept at index_path when it was made from the pak files the game folder
    /// has now; else makes it (reading every cooked asset) and keeps it there. False when the
    /// folder has no pak file this can read.
    bool Open(const std::filesystem::path& game_folder, const std::filesystem::path& index_path,
              const Progress& progress);

    /// The program's code as the emulator takes it from the title's memory: from its first
    /// instruction, binary info length bytes. Safe to call from more than one thread. Unless
    /// exact, a program found under one other type only is taken for this one.
    std::optional<std::vector<u32>> Find(u64 hash, Type type, bool exact = false) const;

    /// Whether Find would find the program, without reading it.
    bool Has(u64 hash, Type type, bool exact = false) const;

    size_t NumPrograms() const {
        return records.size();
    }

private:
    struct PakFile {
        std::filesystem::path path;
        std::string name; ///< Relative to the game folder.
        u64 size;
        s64 mtime;
    };

    struct Record {
        u64 hash;
        u64 offset; ///< Of the zlib stream, in the pak.
        u32 zlib_size;
        u32 code_offset; ///< In the inflated stream.
        u32 code_length;
        u32 size; ///< Of the inflated stream.
        u8 type;
        u8 pak;
        u8 pad[6];
    };
    static_assert(sizeof(Record) == 40);

    bool Load(const std::filesystem::path& index_path);
    void Build(const Progress& progress);
    void Save(const std::filesystem::path& index_path) const;

    std::vector<PakFile> paks;
    std::vector<Record> records; ///< By hash, then type.

    const Record* FindRecord(u64 hash, Type type, bool exact) const;
};

} // namespace VideoCore
