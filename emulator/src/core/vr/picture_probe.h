// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <iterator>
#include <string>
#include <string_view>

#include <fmt/format.h>

#include "common/logging/log.h"
#include "common/types.h"

namespace Core::Vr {

/// SHADPS4_FRAME_STATS: a grid of points of each picture of the title's eyes (both side by side),
/// read back from the GPU, to tell when the pictures go dark and how.
namespace PictureProbe {

using Clock = std::chrono::steady_clock;

constexpr u32 Columns = 16;
constexpr u32 Rows = 9;
constexpr u32 Points = Columns * Rows;
constexpr u32 Stride = Points * 4;

inline bool Enabled() {
    static const bool enabled = [] {
        const char* value = std::getenv("SHADPS4_FRAME_STATS");
        return value != nullptr && value[0] != 0 && value[0] != '0';
    }();
    return enabled;
}

/// Where point `index` is in a picture of `width` by `height` holding both eyes side by side:
/// half the columns in each eye, over the middle 60% of it either way, clear of the corners a
/// headset's lenses hide, which titles leave black.
inline std::pair<s32, s32> Point(u32 index, u32 width, u32 height) {
    constexpr u32 EyeColumns = Columns / 2;
    const u32 column = index % Columns;
    const u32 row = index / Columns;
    const u32 eye_width = width / 2;
    const float u =
        0.2f + 0.6f * (static_cast<float>(column % EyeColumns) + 0.5f) / EyeColumns;
    const float v = 0.2f + 0.6f * (static_cast<float>(row) + 0.5f) / Rows;
    return {static_cast<s32>((column / EyeColumns) * eye_width + static_cast<u32>(u * eye_width)),
            static_cast<s32>(v * static_cast<float>(height))};
}

/// When the renderer first drew what the series are about (the first decal of a map), in
/// steady-clock nanoseconds; 0 if not yet.
inline std::atomic<s64> g_event_ns{0};

inline void MarkEvent() {
    s64 expected = 0;
    g_event_ns.compare_exchange_strong(
        expected,
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch())
            .count());
}

inline Clock::time_point EventTime() {
    const s64 ns = g_event_ns.load(std::memory_order_relaxed);
    return ns == 0 ? Clock::time_point{}
                   : Clock::time_point{std::chrono::duration_cast<Clock::duration>(
                         std::chrono::nanoseconds{ns})};
}

/// The pictures one after the other: runs of mostly black ones, ones far darker than those just
/// before, and the pictures around each mark (a trigger pull, the first decal).
class Series {
public:
    explicit Series(std::string_view name_) : name{name_} {}

    /// `texels`: the Points RGBA8 points of the picture made at `at`; `mark`: the latest mark,
    /// if any; `eligible`: whether a new series may start (the picture is being looked at).
    void Note(const u8* texels, Clock::time_point at, Clock::time_point mark, bool eligible) {
        u32 dark = 0;
        u32 zero = 0;
        u32 sum = 0;
        for (u32 i = 0; i < Points; ++i) {
            const u8* texel = texels + i * 4;
            const u8 peak = std::max({texel[0], texel[1], texel[2]});
            dark += peak < 16 ? 1 : 0;
            zero += peak == 0 ? 1 : 0;
            sum += peak;
        }
        const float mean = static_cast<float>(sum) / Points;
        const auto since_mark = [&](Clock::time_point t) {
            return mark == Clock::time_point{}
                       ? -1.0
                       : std::chrono::duration<double, std::milli>(t - mark).count();
        };
        if (dark * 10 >= Points * 6) {
            if (dark_frames == 0) {
                dark_since = at;
                dark_worst = 0;
                zero_worst = 0;
                mean_before = last_mean;
                ++dark_events;
                if (dark_events <= 200) {
                    LOG_INFO(Core_Vr,
                             "{}: Dark picture #{}: {} of {} points black ({} at exactly zero), "
                             "{} the picture before; brightness {:.0f} after {:.0f}; the mark "
                             "{:.0f} ms before (-1: none)",
                             name, dark_events, dark, Points, zero, last_dark, mean, last_mean,
                             since_mark(at));
                }
            }
            ++dark_frames;
            dark_worst = std::max(dark_worst, dark);
            zero_worst = std::max(zero_worst, zero);
        } else if (dark_frames != 0) {
            if (dark_events <= 200) {
                LOG_INFO(Core_Vr,
                         "{}: Dark picture #{} over: {} pictures in {:.0f} ms, at worst {} "
                         "points black and {} at exactly zero; brightness {:.0f} before, {:.0f} "
                         "after",
                         name, dark_events, dark_frames,
                         std::chrono::duration<double, std::milli>(at - dark_since).count(),
                         dark_worst, zero_worst, mean_before, mean);
            }
            dark_frames = 0;
        }
        last_dark = dark;
        last_mean = mean;

        if (recent_count >= DipWindow && dips_logged < 200) {
            float average = 0.0f;
            for (const Sample& sample : recent) {
                average += sample.mean;
            }
            average /= DipWindow;
            if (average >= 8.0f && mean * 2.0f < average) {
                ++dips_logged;
                LOG_INFO(Core_Vr,
                         "{}: Darker picture: brightness {:.0f} against {:.0f} over the {} "
                         "before, {} of {} points black ({} at exactly zero); the mark {:.0f} ms "
                         "before (-1: none)",
                         name, mean, average, DipWindow, dark, Points, zero, since_mark(at));
            }
        }

        const Sample sample{at, mean, dark, zero};
        const auto entry = [&](const Sample& s) {
            fmt::format_to(std::back_inserter(series_text), " {:+.0f}:{:.0f}/{}/{}",
                           std::chrono::duration<double, std::milli>(s.at - series_mark).count(),
                           s.mean, s.dark, s.zero);
        };
        if (series_left == 0 && mark != Clock::time_point{} && mark != series_mark &&
            at >= mark && eligible && series_logged < MaxSeries &&
            (last_series_mark == Clock::time_point{} ||
             mark - last_series_mark >= std::chrono::seconds{1})) {
            series_mark = mark;
            series_left = SamplesAfter;
            series_text.clear();
            for (u32 i = std::min({recent_count, DipWindow, SamplesBefore}); i > 0; --i) {
                entry(recent[(recent_count - i) % DipWindow]);
            }
            series_text += " |";
        }
        if (mark != Clock::time_point{} && at >= mark) {
            last_series_mark = std::max(last_series_mark, mark);
        }
        if (series_left != 0) {
            entry(sample);
            if (--series_left == 0) {
                ++series_logged;
                LOG_INFO(Core_Vr,
                         "{}: Pictures around mark #{} (ms from the mark: brightness/points "
                         "black/points at zero, of {}):{}",
                         name, series_logged, Points, series_text);
            }
        }
        recent[recent_count % DipWindow] = sample;
        ++recent_count;
    }

private:
    struct Sample {
        Clock::time_point at;
        float mean;
        u32 dark;
        u32 zero;
    };
    static constexpr u32 SamplesBefore = 5;
    static constexpr u32 SamplesAfter = 90;
    static constexpr u32 MaxSeries = 40;
    static constexpr u32 DipWindow = 10;

    std::string_view name;
    Clock::time_point dark_since;
    u32 dark_frames{};
    u32 dark_worst{};
    u32 zero_worst{};
    u32 dark_events{};
    u32 last_dark{};
    float last_mean{};
    float mean_before{};
    std::array<Sample, DipWindow> recent{};
    u32 recent_count{};
    u32 dips_logged{};
    Clock::time_point series_mark;
    Clock::time_point last_series_mark;
    std::string series_text;
    u32 series_left{};
    u32 series_logged{};
};

} // namespace PictureProbe

} // namespace Core::Vr
