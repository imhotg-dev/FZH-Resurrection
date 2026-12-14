// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <ctime>
#include <string>

namespace Common {

/// Local wall-clock time, so the logs of different players can be lined up.
inline std::string TimeOfDay() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buffer[16];
    return std::strftime(buffer, sizeof(buffer), "%H:%M:%S", &tm) != 0 ? buffer : "";
}

} // namespace Common
