// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/vr/vr_runtime.h"

namespace Core::Vr {

/// Pulling the charging handle or a pistol's slide by hand, once a magazine has gone into a gun
/// with an empty chamber. Everything is measured in the gun hand's own frame, so a gun that moves
/// while it is pulled changes nothing: the free hand takes hold anywhere round the handle's travel
/// and has racked once it has come back far enough along the gun from where it took hold, however
/// it drifts off that line. No single frame decides: the grip counts as let go only after it has
/// stayed open a while, and the pull only once it has been far enough on two updates. A pull that
/// got far enough has racked even if the hand opens there or goes back.
class RackGesture {
public:
    struct Settings {
        /// Taken hold of within this of the handle's travel...
        float reach{0.09f};
        /// ...which runs from this far ahead of the handle to this far behind it.
        float ahead{0.05f};
        float behind{0.08f};
        /// Racked once pulled back this far.
        float full{0.045f};
        /// After that, the hand back within this of where it took hold lets the handle go.
        float home{0.02f};
        /// The grip takes hold from `squeeze` and lets go under `open`, once open for `grace`.
        float squeeze{0.5f};
        float open{0.3f};
        double grace{0.12};
        /// A squeeze made this long before the hand gets to the handle still takes hold.
        double early{0.3};
        /// Updates in a row the pull has to be far enough on.
        int full_updates{2};
    };

    enum class Event { None, Grabbed, Pulled, Released, Dropped };

    struct Result {
        Event event{Event::None};
        /// How far back from where it took hold, metres (0 while not holding).
        float pull{};
        bool holding{};
    };

    RackGesture() = default;
    explicit RackGesture(const Settings& settings_) : settings{settings_} {}

    /// Where the handle is and which way it is pulled (back, towards the stock), in the gun
    /// hand's frame.
    void SetHandle(const Vec3& point, const Vec3& back) {
        handle = point;
        const float length = std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z);
        if (length > 1e-4f) {
            axis = {back.x / length, back.y / length, back.z / length};
        }
    }

    Vec3 Handle() const {
        return handle;
    }
    Vec3 Axis() const {
        return axis;
    }

    /// How far the free hand (in the gun hand's frame) is from the handle's travel.
    float Reach(const Vec3& hand) const {
        const Vec3 a{handle.x - axis.x * settings.ahead, handle.y - axis.y * settings.ahead,
                     handle.z - axis.z * settings.ahead};
        const float span = settings.ahead + settings.behind;
        const Vec3 d{hand.x - a.x, hand.y - a.y, hand.z - a.z};
        const float t = std::clamp(d.x * axis.x + d.y * axis.y + d.z * axis.z, 0.0f, span);
        const Vec3 off{d.x - axis.x * t, d.y - axis.y * t, d.z - axis.z * t};
        return std::sqrt(off.x * off.x + off.y * off.y + off.z * off.z);
    }

    /// The free hand is where it takes hold of the handle.
    bool InReach(const Vec3& hand) const {
        return Reach(hand) <= settings.reach;
    }

    bool Holding() const {
        return holding;
    }

    /// `wanted`: a rack is needed; `hand`: the free hand in the gun hand's frame, if seen;
    /// `grip`: how far its grip is squeezed, 0 to 1 (0 when the squeeze is something else's).
    Result Update(double now, bool wanted, const std::optional<Vec3>& hand, float grip) {
        Result out;
        const bool squeezed = squeeze_was ? grip >= settings.open : grip >= settings.squeeze;
        if (squeezed && !squeeze_was) {
            pressed_at = now;
            press_used = false;
        }
        squeeze_was = squeezed;

        if (!holding) {
            if (wanted && squeezed && !press_used && hand && now - pressed_at <= settings.early &&
                InReach(*hand)) {
                holding = true;
                press_used = true;
                done = false;
                from = Along(*hand);
                far_updates = 0;
                open_since = -1.0;
                out.event = Event::Grabbed;
            }
            out.holding = holding;
            return out;
        }

        if (!wanted && !done) {
            holding = false;
            out.event = Event::Dropped;
            return out;
        }
        if (hand) {
            pull = Along(*hand) - from;
            if (!done) {
                far_updates = pull >= settings.full ? far_updates + 1 : 0;
                if (far_updates >= settings.full_updates) {
                    done = true;
                    out.event = Event::Pulled;
                }
            } else if (pull <= settings.home) {
                holding = false;
                out.event = Event::Released;
            }
        }
        if (holding) {
            if (squeezed) {
                open_since = -1.0;
            } else if (open_since < 0.0) {
                open_since = now;
            } else if (now - open_since >= settings.grace) {
                holding = false;
                if (out.event == Event::None) {
                    out.event = done ? Event::Released : Event::Dropped;
                }
            }
        }
        out.pull = holding ? pull : 0.0f;
        out.holding = holding;
        return out;
    }

    void Reset() {
        holding = false;
        done = false;
        squeeze_was = false;
        press_used = false;
        pressed_at = -1e9;
        open_since = -1.0;
        far_updates = 0;
        pull = 0.0f;
    }

private:
    float Along(const Vec3& hand) const {
        return hand.x * axis.x + hand.y * axis.y + hand.z * axis.z;
    }

    Settings settings;
    Vec3 handle{0.0f, 0.08f, 0.02f};
    Vec3 axis{0.0f, 0.0f, 1.0f};
    bool holding{};
    bool done{};
    bool squeeze_was{};
    bool press_used{};
    double pressed_at{-1e9};
    double open_since{-1.0};
    int far_updates{};
    float from{};
    float pull{};
};

} // namespace Core::Vr
