// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <optional>
#include <string_view>

#include "core/vr/full_vr_controls.h"

/// Firewall Zero Hour's maps by night, and night vision goggles for the dark ones. Only the
/// picture this player is shown changes: nothing of it reaches the game or the other players.
namespace Core::Vr::Night {

/// How a map is shown.
struct Look {
    /// Brightness points on top of the player's (the launcher's Brightness, in percent).
    float points{};
    /// How dark the map is: 0 a day map, 1 dark as the game has it, between them the share of its
    /// light a day map keeps at night.
    float light{};
};

/// `night_maps` are the day maps played at night, their names joined by commas; `balance` evens
/// out the maps that are much darker or lighter than the others. No map is made darker without the
/// `goggles` to see by (live, 23 Dec, Docks: the enemies could hardly be made out).
inline Look LookOf(std::string_view map, std::string_view night_maps, bool balance, bool goggles) {
    struct Entry {
        std::string_view map;
        float value;
    };
    static constexpr std::array<Entry, 7> Points{{{"L_Embassy", 20.0f},
                                                  {"L_Bunker", 20.0f},
                                                  {"L_Gauntlet", 20.0f},
                                                  {"L_Warehouse", 18.0f},
                                                  {"L_Containment", 20.0f},
                                                  {"L_Hangar", 3.0f},
                                                  {"L_Docks", -10.0f}}};
    static constexpr std::array<std::string_view, 2> Dark{"L_Docks", "L_Compound"};
    static constexpr std::array<Entry, 2> ByNight{{{"L_Prepper", 0.22f}, {"L_Cargo", 0.22f}}};
    Look look;
    if (balance) {
        for (const Entry& e : Points) {
            if (e.map == map && (e.value > 0.0f || goggles)) {
                look.points = e.value;
            }
        }
    }
    if (std::find(Dark.begin(), Dark.end(), map) != Dark.end()) {
        look.light = 1.0f;
    }
    for (const Entry& e : ByNight) {
        if (e.map != map) {
            continue;
        }
        for (std::string_view rest = night_maps; !rest.empty();) {
            const size_t comma = rest.find(',');
            if (rest.substr(0, comma) == map) {
                look.light = e.value;
            }
            rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        }
    }
    return look;
}

/// What the picture's shader is given (`night` in post_process.frag): w 0 leaves the picture
/// alone, 1 multiplies it by rgb with most of its colour taken out (moonlight), 2 shows the light
/// times x, to the power y (the lower, the more the darkest parts are lifted), in green (the
/// goggles), z moving their grain (GrainOf).
inline std::array<float, 4> PictureOf(float light, bool goggles) {
    if (goggles) {
        constexpr float Brightness = 0.6f;
        const float gain = light > 0.0f && light < 1.0f ? 0.8f / std::max(light, 0.1f) : 2.5f;
        // A map the game has dark is nearly black between its lamps: more of the dark is lifted
        // there (live, 23 Dec, Docks: only the lamps turned green).
        const float power = light >= 1.0f ? 0.45f : 0.75f;
        return {gain * Brightness, power, 0.0f, 2.0f};
    }
    if (light > 0.0f && light < 1.0f) {
        return {light * 0.85f, light * 0.95f, light * 1.25f, 1.0f};
    }
    return {1.0f, 1.0f, 1.0f, 0.0f};
}

/// Where the goggles' grain is on the `picture`-th picture: 0 to 1, far from the last one's.
inline float GrainOf(unsigned picture) {
    return static_cast<float>((picture % 1024u) * 619u % 1024u) / 1024.0f;
}

/// The free hand flips the goggles down and up: a squeeze that starts at the eyes.
class GoggleHand {
public:
    /// How near the eyes, and how far below them at most (metres): not the chest's places.
    static constexpr float Reach = 0.25f;
    static constexpr float Below = 0.12f;
    static constexpr float Squeezed = 0.5f;

    struct Result {
        bool flipped{};
        /// This squeeze is the goggles', until it is let go: nothing else is to see it.
        bool owned{};
    };

    /// `can`: the goggles can be used here and the hand is empty.
    Result Update(float grip, const std::optional<Vec3>& hand, const std::optional<Vec3>& eyes,
                  bool can) {
        Result result;
        const bool squeezed = grip >= Squeezed;
        if (squeezed && !was_squeezed && can && hand && eyes &&
            FullVr::Distance(*hand, *eyes) < Reach && hand->y - eyes->y > -Below) {
            result.flipped = true;
            owned = true;
        }
        if (!squeezed) {
            owned = false;
        }
        was_squeezed = squeezed;
        result.owned = owned;
        return result;
    }

    void Reset() {
        was_squeezed = true; // a grip held on the way in is not a new squeeze
        owned = false;
    }

private:
    bool was_squeezed{true};
    bool owned{};
};

/// The map in play and the goggles, for the picture: written where the game's world is known
/// (move.cpp) and where the hands are (openxr_host.cpp), read where the picture is shown.
inline std::atomic<float> g_map_points{0.0f};
inline std::atomic<float> g_map_light{0.0f};
inline std::atomic<bool> g_goggles{false};

} // namespace Core::Vr::Night
