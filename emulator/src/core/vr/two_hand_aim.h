// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/vr/full_vr_controls.h"

namespace Core::Vr::FullVr {

/// A long gun held in both hands (the free hand on its front grip) points where the two hands
/// point it: it turns about the gun hand so that the line from the gun hand to the free hand keeps
/// the place on the gun it had when the free hand took hold. Taking hold changes nothing at once;
/// moving the free hand then steers the gun, and the gun hand keeps its roll. Too close together
/// for a steady line, or let go, the gun goes back to the gun hand alone, gliding, never jumping.
class TwoHandAim {
public:
    static constexpr double BlendIn = 0.10;
    static constexpr double BlendOut = 0.15;
    /// The hands closer than this give no steady line.
    static constexpr float MinSpan = 0.15f;
    /// Time constant of the line's smoothing against tremor (a frame or two).
    static constexpr double Smooth = 0.02;

    struct Result {
        /// The turn to put on the gun as the gun hand alone would point it, about the gun hand.
        Quat turn{0.0f, 0.0f, 0.0f, 1.0f};
        /// 0 the gun hand alone, 1 the two hands.
        float blend{};
        /// The free hand steers the gun now (held, far enough out).
        bool steering{};
    };

    /// `gun`: how the gun hand points the gun (its -Z the muzzle) and where that hand is; `free`:
    /// the free hand, if seen; `holding`: it holds the front grip of a gun that is steered so.
    Result Update(double now, const Pose& gun, const std::optional<Vec3>& free, bool holding) {
        const double dt = known ? std::clamp(now - last, 0.0, 0.1) : 0.0;
        known = true;
        last = now;
        const Quat g = Normalize(gun.orientation);
        Vec3 span{};
        float length = 0.0f;
        if (free) {
            span = Minus(*free, gun.position);
            length = std::sqrt(Dot(span, span));
        }
        const bool steering = holding && free && length >= MinSpan;
        if (!holding) {
            engaged = false;
        }
        if (steering) {
            const Vec3 way = Times(span, 1.0f / length);
            if (!engaged) {
                engaged = true;
                rest = Rotate(Inverse(g), way);
                line = way;
            } else {
                const float k = static_cast<float>(1.0 - std::exp(-dt / Smooth));
                line = Unit(Plus(Times(line, 1.0f - k), Times(way, k)));
            }
            const Quat turn = Between(Rotate(g, rest), line);
            local = Normalize(Product(Inverse(g), Product(turn, g)));
        }
        const float step = static_cast<float>(dt / (steering ? BlendIn : BlendOut));
        blend = std::clamp(steering ? blend + step : blend - step, 0.0f, 1.0f);
        Result out;
        out.steering = steering;
        out.blend = blend * blend * (3.0f - 2.0f * blend);
        if (out.blend > 0.0f) {
            const Quat part = Partial(local, out.blend);
            out.turn = Normalize(Product(g, Product(part, Inverse(g))));
        }
        return out;
    }

    void Reset() {
        *this = TwoHandAim{};
    }

    /// A pose turned by `turn` about `pivot`.
    static Pose TurnAbout(const Pose& pose, const Quat& turn, const Vec3& pivot) {
        return {Plus(pivot, Rotate(turn, Minus(pose.position, pivot))),
                Normalize(Product(turn, pose.orientation))};
    }

private:
    static Vec3 Unit(const Vec3& v) {
        const float l = std::sqrt(Dot(v, v));
        return l > 1e-6f ? Times(v, 1.0f / l) : Vec3{0.0f, 0.0f, -1.0f};
    }
    /// The smallest turn that takes unit `a` to unit `b`.
    static Quat Between(const Vec3& a, const Vec3& b) {
        const Vec3 c = CrossProduct(a, b);
        const float w = 1.0f + Dot(a, b);
        if (w < 1e-5f) {
            return {0.0f, 0.0f, 0.0f, 1.0f};
        }
        return Normalize(Quat{c.x, c.y, c.z, w});
    }
    /// That much of a turn (0 none, 1 all of it).
    static Quat Partial(const Quat& q, float t) {
        Quat r = q;
        if (r.w < 0.0f) {
            r = {-r.x, -r.y, -r.z, -r.w};
        }
        const float s = 1.0f - t;
        return Normalize(Quat{r.x * t, r.y * t, r.z * t, s + r.w * t});
    }

    bool known{};
    double last{};
    bool engaged{};
    Vec3 rest{0.0f, 0.0f, -1.0f};
    Vec3 line{0.0f, 0.0f, -1.0f};
    Quat local{0.0f, 0.0f, 0.0f, 1.0f};
    float blend{};
};

} // namespace Core::Vr::FullVr
