// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>

#include "common/logging/log.h"
#include "core/vr/vr_cues.h"

namespace Core::Vr::Cues {

namespace {
std::atomic<std::uint32_t> waiting{0};
std::atomic<const void*> owner{nullptr};
CueSynth synth; // only the owning port's thread touches it
constexpr std::array<const char*, 6> Names{"handle taken",    "handle back",  "handle forward",
                                           "magazine seated", "goggles down", "goggles up"};
} // namespace

void Play(Cue cue) {
    waiting.fetch_or(1u << static_cast<std::uint32_t>(cue));
}

void Mix(const void* port, float* samples, std::uint32_t frames, std::uint32_t channels,
         std::uint32_t rate) {
    const void* expected = nullptr;
    if (owner.load() != port && !owner.compare_exchange_strong(expected, port)) {
        return;
    }
    const std::uint32_t started = waiting.exchange(0);
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(Cue::Count); ++i) {
        if ((started & (1u << i)) != 0) {
            synth.Start(static_cast<Cue>(i));
            LOG_INFO(Core_Vr, "Sound: {} played ({} channels at {} Hz)", Names[i], channels, rate);
        }
    }
    if (synth.Playing()) {
        synth.Render(samples, frames, channels, rate);
    }
}

void Release(const void* port) {
    const void* expected = port;
    owner.compare_exchange_strong(expected, nullptr);
}

} // namespace Core::Vr::Cues
