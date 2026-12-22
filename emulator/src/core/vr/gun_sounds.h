// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace Core::Vr {

/// What the hands do to the gun in the full VR mode that the game has a sound of its own for. The
/// game posts these sounds from its guns' reload animations (Wwise events on the gun's model, one
/// per action: in the 1.83 pak WE_sfx_m15_Clip_Out, WE_sfx_m15_Clip_In, WE_sfx_m15_Bolt_Back,
/// WE_sfx_m15_Bolt_Forward, the MP5's _Bolt_Open and _Bolt_Close, the pump guns'
/// WE_Sfx_SPAS_Slide_Back and _Slide_Forward, the shotguns' WE_SFX_SingleShotGunShell_Load...).
enum class GunSound : std::uint32_t { MagazineOut, MagazineIn, HandleBack, HandleForward, Count };

constexpr std::array<const char*, 4> GunSoundNames{"magazine out", "magazine in", "handle back",
                                                   "handle forward"};

/// Which sound an event of a reload animation is, by its name, and how good a match (0 best): a
/// bolt release after the last shot stands for the handle going forward only when there is
/// nothing better, a shell or a revolver's rounds for a magazine.
struct EventKind {
    GunSound sound;
    int rank;
};

inline std::optional<EventKind> KindOfEvent(std::string_view name) {
    const auto has = [&](std::string_view part) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
        return std::search(name.begin(), name.end(), part.begin(), part.end(),
                           [&](char a, char b) { return lower(a) == b; }) != name.end();
    };
    // (Checked first: the USP's are WE_sfx_USP_Bolt_Clip_In and _Clip_Out.)
    if (has("clip_out")) {
        return EventKind{GunSound::MagazineOut, 0};
    }
    if (has("clip_in")) {
        return EventKind{GunSound::MagazineIn, 0};
    }
    if (has("cylinder_empty")) {
        return EventKind{GunSound::MagazineOut, 1};
    }
    if (has("shell_load") || has("cylinder_load")) {
        return EventKind{GunSound::MagazineIn, 1};
    }
    if (has("bolt_back") || has("bolt_open") || has("slide_back")) {
        return EventKind{GunSound::HandleBack, 0};
    }
    if (has("bolt_forward") || has("bolt_close") || has("slide_forward")) {
        return EventKind{GunSound::HandleForward, 0};
    }
    if (has("bolt_stop")) {
        return EventKind{GunSound::HandleForward, 1};
    }
    return std::nullopt;
}

/// One sound event of a reload animation: when it is posted (seconds into the animation), its
/// name, and what plays it.
template <typename Handle>
struct ReloadEvent {
    float at{};
    std::string_view name;
    Handle handle{};
};

/// The sounds a gun's reload animations give each action, offered one animation at a time (the
/// reload first, then the one from empty, then a shotgun's loops and end). Each action takes the
/// best match, the earlier animation and event first. The handle's two come as a pair from one
/// animation, forward being the first after back (the M1A's reload releases its bolt with the
/// magazine out, then pulls and lets go of the handle; the FN P90 closes, opens and closes it),
/// unless no animation has both.
template <typename Handle>
class GunSoundChoice {
public:
    struct Pick {
        Handle handle{};
        std::string_view name;
        int animation{};
        float at{};
    };

    void Offer(std::vector<ReloadEvent<Handle>> events) {
        const int animation = animations++;
        std::stable_sort(events.begin(), events.end(),
                         [](const auto& a, const auto& b) { return a.at < b.at; });
        std::optional<size_t> back;
        std::optional<size_t> forward;
        for (size_t i = 0; i < events.size(); ++i) {
            const auto kind = KindOfEvent(events[i].name);
            if (!kind) {
                continue;
            }
            const auto s = static_cast<std::uint32_t>(kind->sound);
            if (!loose[s] || kind->rank < loose_rank[s]) {
                loose[s] = Pick{events[i].handle, events[i].name, animation, events[i].at};
                loose_rank[s] = kind->rank;
            }
            if (kind->sound == GunSound::HandleBack && !back) {
                back = i;
            } else if (kind->sound == GunSound::HandleForward && back && !forward) {
                forward = i;
            }
        }
        if (back && forward && !paired) {
            paired = true;
            picks[static_cast<std::uint32_t>(GunSound::HandleBack)] =
                Pick{events[*back].handle, events[*back].name, animation, events[*back].at};
            picks[static_cast<std::uint32_t>(GunSound::HandleForward)] = Pick{
                events[*forward].handle, events[*forward].name, animation, events[*forward].at};
        }
    }

    std::optional<Pick> Of(GunSound sound) const {
        const auto s = static_cast<std::uint32_t>(sound);
        const bool handle = sound == GunSound::HandleBack || sound == GunSound::HandleForward;
        return handle && paired ? picks[s] : loose[s];
    }

private:
    int animations{};
    bool paired{};
    std::array<std::optional<Pick>, 4> picks{};
    std::array<std::optional<Pick>, 4> loose{};
    std::array<int, 4> loose_rank{};
};

} // namespace Core::Vr
