// SPDX-FileCopyrightText: Copyright 2025-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <string_view>
#include <spdlog/common.h>
#include <spdlog/details/log_msg.h>
#include <spdlog/formatter.h>
#include <spdlog/sinks/base_sink.h>

namespace Common::Log {
static constexpr unsigned long long UNLIMITED_SIZE = 0;

/*
 * File sink with two files as target: main and session. The session file keeps its first
 * size_limit bytes and, after that, only critical lines (the launcher watches it for them).
 * Everything later goes to "<session>.tail.txt", which is moved to "<session>.tail.old.txt"
 * and started again at a quarter of the limit: the start and the last part of a long session.
 */
class LogFileSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    explicit LogFileSink(const spdlog::filename_t& main_filename, bool truncate = false,
                         unsigned long long size_limit = UNLIMITED_SIZE)
        : _size_limit{size_limit} {
        main_file_helper_.open(main_filename, truncate);
    }

    void OpenSession(const spdlog::filename_t& filename, bool truncate,
                     unsigned long long size_limit) {
        std::lock_guard lock(this->mutex_);
        _size_limit = size_limit;
        _current_size = 0;
        _tail_size = 0;
        tail_file_helper_.close();
        _tail_open = false;
        session_file_helper_.open(filename, truncate);
        const std::filesystem::path path{filename};
        _tail_path = path.parent_path() / (path.stem().string() + ".tail.txt");
        _tail_old_path = path.parent_path() / (path.stem().string() + ".tail.old.txt");
        if (truncate) {
            std::error_code ec;
            std::filesystem::remove(_tail_path, ec);
            std::filesystem::remove(_tail_old_path, ec);
        }
    }

    spdlog::details::file_helper main_file_helper_;
    spdlog::details::file_helper session_file_helper_;

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        spdlog::memory_buf_t formatted;
        this->formatter_->format(msg, formatted);

        if (session_file_helper_.filename().empty()) {
            // always log in the main file, it shouldnt be too big
            main_file_helper_.write(formatted);
            return;
        }
        if (_size_limit == UNLIMITED_SIZE || _current_size < _size_limit) {
            session_file_helper_.write(formatted);
            _current_size += formatted.size();
            return;
        }
        if (msg.log_level == spdlog::level::critical) {
            session_file_helper_.write(formatted);
        }
        WriteTail(formatted);
    }

    void flush_() override {
        main_file_helper_.flush();
        session_file_helper_.flush();
        if (_tail_open) {
            tail_file_helper_.flush();
        }
    }

private:
    void WriteTail(const spdlog::memory_buf_t& formatted) {
        if (!_tail_open) {
            const std::string note = fmt::format(
                "[Log] <Info> Log size limit of {} bytes reached: later lines are in {} (and "
                "{}), critical ones here too\n",
                _size_limit, _tail_path.filename().string(), _tail_old_path.filename().string());
            spdlog::memory_buf_t buffer;
            buffer.append(note.data(), note.data() + note.size());
            session_file_helper_.write(buffer);
            session_file_helper_.flush();
            tail_file_helper_.open(_tail_path.string(), true);
            _tail_open = true;
        } else if (_tail_size >= _size_limit / 4) {
            tail_file_helper_.close();
            std::error_code ec;
            std::filesystem::rename(_tail_path, _tail_old_path, ec);
            tail_file_helper_.open(_tail_path.string(), true);
            _tail_size = 0;
        }
        tail_file_helper_.write(formatted);
        _tail_size += formatted.size();
    }

    spdlog::details::file_helper tail_file_helper_;
    std::filesystem::path _tail_path;
    std::filesystem::path _tail_old_path;
    unsigned long long _size_limit;
    unsigned long long _current_size = 0;
    unsigned long long _tail_size = 0;
    bool _tail_open = false;
};
} // namespace Common::Log
