// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/vr/vr_runtime.h"

namespace Core::Vr {

/// A rifle held in two hands points along the line from the hand on its grip to the hand on its
/// foregrip. The title knows one tracked weapon, so this turns the pose of the controller that
/// holds it: when the other hand comes near the foregrip (a point ahead along the controller's
/// aim) the weapon turns, by the smallest rotation, from where that controller points to the
/// line between the hands, which keeps the roll of the holding hand. Only the orientation
/// changes: where the weapon is stays where the holding hand puts it. For playing without the
/// full VR mode, whose hands take the grip themselves (FullVr::TwoHandAim).
class ForegripAim {
public:
    struct Settings {
        /// Metres ahead of the holding hand, along its aim, where the other hand takes hold.
        float foregrip{0.30f};
        /// The other hand takes hold within this distance of the foregrip...
        float grab{0.20f};
        /// ...and lets go beyond this one.
        float release{0.35f};
        /// Seconds for the weapon to turn fully to the line, or back.
        float fade{0.10f};
        /// The other hand has to stay at least this far ahead of the holding one, along its
        /// aim, for the line between them to say where the weapon points.
        float min_reach{0.10f};
        /// A hand out of sight for no longer than this keeps the hold (controllers close
        /// together hide each other from the headset now and then).
        float grace{0.20f};
        /// The most the weapon turns away from where the holding hand points it, degrees: the
        /// other hand steadies the aim, it does not swing the weapon round to the side.
        float most{30.0f};
        /// After a gap this long between two updates nothing of before is kept.
        float stale{0.50f};
    };

    ForegripAim() = default;
    explicit ForegripAim(const Settings& settings_) : settings{settings_} {}

    /// `seconds`: a clock that only goes forward. `held`: how the controller that holds the
    /// weapon is turned (its aim is -Z). `rear`, `front`: where the holding hand and the other
    /// hand hold, if seen. Returns how the weapon is to be turned instead of `held`.
    Quat Update(double seconds, const Quat& held, const std::optional<Vec3>& rear,
                const std::optional<Vec3>& front) {
        float dt = 0.0f;
        if (last_time) {
            dt = static_cast<float>(std::max(seconds - *last_time, 0.0));
            if (dt > settings.stale) {
                Reset();
                dt = 0.0f;
            }
        }
        last_time = seconds;

        const Quat q = Normalize(held);
        const Vec3 barrel = Rotate(q, Vec3{0.0f, 0.0f, -1.0f});
        if (rear && front) {
            unseen_for = 0.0f;
            const Vec3 span = Sub(*front, *rear);
            const Vec3 foregrip = Add(*rear, Scale(barrel, settings.foregrip));
            const float away = Length(Sub(*front, foregrip));
            const bool ahead = Dot(span, barrel) >= settings.min_reach;
            holding = ahead && away <= (holding ? settings.release : settings.grab);
            if (holding) {
                // Kept in the controller's own directions, so that a fade after losing sight of
                // the other hand turns with the holding hand.
                local_line = Rotate(Conjugate(q), Normalize(span));
            }
        } else if (holding) {
            unseen_for += dt;
            holding = unseen_for <= settings.grace;
        }

        const float step = settings.fade > 0.0f ? dt / settings.fade : 1.0f;
        ramp = std::clamp(holding ? ramp + step : ramp - step, 0.0f, 1.0f);
        if (ramp <= 0.0f) {
            return held;
        }
        const Vec3 line = Rotate(q, local_line);
        const Vec3 axis = Cross(barrel, line);
        const float sine = Length(axis);
        if (sine < 1e-6f) {
            return held;
        }
        const float angle =
            std::min(std::atan2(sine, Dot(barrel, line)), settings.most * 0.017453293f) * Blend();
        const float s = std::sin(angle * 0.5f) / sine;
        const Quat turn{axis.x * s, axis.y * s, axis.z * s, std::cos(angle * 0.5f)};
        return Normalize(Multiply(turn, q));
    }

    /// Whether the other hand holds the weapon now.
    bool Holding() const {
        return holding;
    }

    /// How far the weapon is turned to the line: 0 not at all, 1 fully.
    float Blend() const {
        return ramp * ramp * (3.0f - 2.0f * ramp);
    }

    void Reset() {
        holding = false;
        ramp = 0.0f;
        unseen_for = 0.0f;
        last_time.reset();
        local_line = {0.0f, 0.0f, -1.0f};
    }

private:
    static Vec3 Add(const Vec3& a, const Vec3& b) {
        return {a.x + b.x, a.y + b.y, a.z + b.z};
    }
    static Vec3 Sub(const Vec3& a, const Vec3& b) {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    }
    static Vec3 Scale(const Vec3& v, float s) {
        return {v.x * s, v.y * s, v.z * s};
    }
    static float Dot(const Vec3& a, const Vec3& b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }
    static Vec3 Cross(const Vec3& a, const Vec3& b) {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }
    static float Length(const Vec3& v) {
        return std::sqrt(Dot(v, v));
    }
    static Vec3 Normalize(const Vec3& v) {
        const float length = Length(v);
        return length > 1e-9f ? Scale(v, 1.0f / length) : Vec3{0.0f, 0.0f, -1.0f};
    }
    static Quat Normalize(const Quat& q) {
        return Core::Vr::Normalize(q);
    }
    static Quat Conjugate(const Quat& q) {
        return {-q.x, -q.y, -q.z, q.w};
    }
    static Quat Multiply(const Quat& a, const Quat& b) {
        return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
    }

    Settings settings;
    bool holding{};
    float ramp{};
    float unseen_for{};
    std::optional<double> last_time;
    Vec3 local_line{0.0f, 0.0f, -1.0f};
};

} // namespace Core::Vr
