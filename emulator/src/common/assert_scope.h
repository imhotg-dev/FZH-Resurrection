// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

namespace Common {

/// While one is alive on a thread, a failed ASSERT or an UNREACHABLE on that thread throws
/// std::runtime_error instead of stopping the emulator: for work on data from outside (a shader
/// pack) whose caller can drop what failed. An assertion in a noexcept function still ends the
/// process.
class ThrowOnAssert {
public:
    ThrowOnAssert();
    ~ThrowOnAssert();

    ThrowOnAssert(const ThrowOnAssert&) = delete;
    ThrowOnAssert& operator=(const ThrowOnAssert&) = delete;

    /// Whether one is alive on this thread: a C++ exception thrown there is expected (and caught).
    static bool Active();
};

} // namespace Common
