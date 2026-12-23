// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace Core::Vr {

/// Short mechanical sounds for what the hands do to the gun in the full VR mode: taking hold of
/// the handle (the game has no sound for it), and the others only for a gun whose own sound
/// cannot be played (see Libraries::Move::PlayGunSound), and the night vision goggles going down
/// and up. Made here and mixed into the game's main
/// audio output, so they are heard by this player only.
enum class Cue : std::uint32_t {
    HandleTaken,
    HandleBack,
    HandleForward,
    MagazineSeated,
    GogglesDown,
    GogglesUp,
    Count
};

/// The sounds themselves: each a few clicks, every click a decaying tone with a little noise.
/// Pure: `Start` a cue, then `Render` adds what plays next into interleaved float samples.
class CueSynth {
public:
    void Start(Cue cue) {
        for (Voice& v : voices) {
            if (v.cue == Cue::Count) {
                v = {cue, 0.0};
                return;
            }
        }
        voices[0] = {cue, 0.0};
    }

    bool Playing() const {
        for (const Voice& v : voices) {
            if (v.cue != Cue::Count) {
                return true;
            }
        }
        return false;
    }

    /// Adds `frames` frames into `out` (`channels` interleaved, at `rate` Hz), to the first two
    /// channels only (front left and right in every layout).
    void Render(float* out, std::uint32_t frames, std::uint32_t channels, std::uint32_t rate) {
        if (channels == 0 || rate == 0) {
            return;
        }
        const double step = 1.0 / static_cast<double>(rate);
        const std::uint32_t used = channels >= 2 ? 2 : 1;
        for (Voice& v : voices) {
            if (v.cue == Cue::Count) {
                continue;
            }
            const Shape& s = Shapes[static_cast<std::uint32_t>(v.cue)];
            for (std::uint32_t f = 0; f < frames; ++f) {
                const float sample = Sample(s, v.t);
                for (std::uint32_t c = 0; c < used; ++c) {
                    out[f * channels + c] += sample;
                }
                v.t += step;
            }
            if (v.t >= s.length) {
                v.cue = Cue::Count;
            }
        }
    }

    /// Seconds a cue lasts.
    static double Length(Cue cue) {
        return Shapes[static_cast<std::uint32_t>(cue)].length;
    }

    /// The loudest a cue gets (no sample of one is further from 0).
    static float Peak(Cue cue) {
        const Shape& s = Shapes[static_cast<std::uint32_t>(cue)];
        float peak = 0.0f;
        for (const Click& c : s.clicks) {
            peak += c.level * (1.0f + c.noise);
        }
        return peak;
    }

private:
    struct Click {
        double at;     // seconds from the start
        float tone;    // Hz
        float decay;   // seconds to fall to a third
        float level;
        float noise;   // share of noise on top of the tone
    };
    struct Shape {
        double length;
        std::array<Click, 3> clicks;
    };
    static constexpr std::array<Shape, 6> Shapes{{
        {0.06, {{{0.0, 3200.0f, 0.004f, 0.10f, 0.5f}, {}, {}}}},
        {0.12, {{{0.0, 1400.0f, 0.010f, 0.18f, 0.8f}, {0.05, 2400.0f, 0.006f, 0.12f, 0.6f}, {}}}},
        {0.14, {{{0.0, 900.0f, 0.018f, 0.22f, 0.6f}, {0.012, 2600.0f, 0.008f, 0.14f, 0.5f}, {}}}},
        {0.16,
         {{{0.0, 180.0f, 0.025f, 0.16f, 0.2f},
           {0.004, 2200.0f, 0.010f, 0.16f, 0.6f},
           {0.05, 2800.0f, 0.006f, 0.10f, 0.6f}}}},
        {0.20,
         {{{0.0, 1100.0f, 0.008f, 0.16f, 0.7f},
           {0.03, 1900.0f, 0.030f, 0.09f, 0.0f},
           {0.09, 3100.0f, 0.022f, 0.09f, 0.0f}}}},
        {0.20,
         {{{0.0, 3100.0f, 0.020f, 0.08f, 0.0f},
           {0.05, 1900.0f, 0.025f, 0.08f, 0.0f},
           {0.12, 900.0f, 0.010f, 0.16f, 0.7f}}}},
    }};

    static float Sample(const Shape& s, double t) {
        float sum = 0.0f;
        for (const Click& c : s.clicks) {
            if (c.level <= 0.0f || t < c.at) {
                continue;
            }
            const double u = t - c.at;
            const float envelope = c.level * std::exp(-static_cast<float>(u) / c.decay);
            const float tone = std::sin(static_cast<float>(6.283185307179586 * c.tone * u));
            sum += envelope * (tone + c.noise * Noise(u));
        }
        return sum;
    }

    /// The same noise for every play: from the sample's time, between -1 and 1.
    static float Noise(double t) {
        std::uint32_t x = static_cast<std::uint32_t>(t * 48000.0) * 2654435761u;
        x ^= x >> 15;
        x *= 2246822519u;
        x ^= x >> 13;
        return static_cast<float>(x & 0xffff) / 32767.5f - 1.0f;
    }

    struct Voice {
        Cue cue{Cue::Count};
        double t{};
    };
    std::array<Voice, 4> voices{};
};

namespace Cues {
/// Plays a cue (any thread). Heard once an audio output takes it (see Mix).
void Play(Cue cue);
/// Adds what the cues play into one audio port's float output: the first port to call takes
/// them all, until it is released.
void Mix(const void* port, float* samples, std::uint32_t frames, std::uint32_t channels,
         std::uint32_t rate);
void Release(const void* port);
} // namespace Cues

} // namespace Core::Vr
