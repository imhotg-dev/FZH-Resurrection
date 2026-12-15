// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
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

    /// The whole stream the program was found in, inflated: what the title's engine keeps before
    /// and after the code (the shader's register struct, its binary info...).
    struct Stream {
        std::vector<u8> bytes;
        u32 code_offset;
        u32 code_length;
    };
    std::optional<Stream> FindStream(u64 hash, Type type) const;

    /// Each program of the index, by hash then type.
    void ForEachProgram(const std::function<void(u64 hash, Type type)>& func) const;

    /// What the shader maps of the title's assets compiled a program as: the engine's shader type
    /// (BasePassPS, TShadowDepthVS...) and vertex factory type (FLocalVertexFactory..., "None"
    /// for global shaders). A program kept by many assets may have more than one; none when no
    /// asset that keeps it could be read so.
    struct Attribution {
        std::string_view shader_type;
        std::string_view vertex_factory;
    };
    std::vector<Attribution> Attributions(u64 hash) const;

    /// Changes whenever the pak files the index was made from change.
    u64 Identity() const;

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

    struct AttributionRecord {
        u64 hash;
        u32 shader_type;    ///< In names.
        u32 vertex_factory; ///< In names.
    };
    static_assert(sizeof(AttributionRecord) == 16);

    std::vector<PakFile> paks;
    std::vector<Record> records; ///< By hash, then type.
    std::vector<std::string> names;
    std::vector<AttributionRecord> attributions; ///< By hash.

    const Record* FindRecord(u64 hash, Type type, bool exact) const;
    std::optional<Stream> ReadStream(const Record& record) const;
};

} // namespace VideoCore
