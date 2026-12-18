// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

#include "core/vr/vr_runtime.h"

namespace Core::Vr {

/// Which way the left stick walks the player. Firewall Zero Hour walks along the direction of
/// the weapon in VR (its character's bControllerRelativeMovement); a player who wants to walk
/// where they look gets the stick turned, before the title sees it, by the angle between the
/// two along the ground. Headings are in radians about +Y, positive to the left, 0 along -Z.
namespace MoveDirection {

enum class Follow { Weapon, Head };

/// "head" follows the head; anything else, `fallback`.
inline Follow Parse(std::string_view text, Follow fallback) {
    if (text == "head") {
        return Follow::Head;
    }
    if (text == "weapon" || text == "hand") {
        return Follow::Weapon;
    }
    return fallback;
}

/// Where a weapon points along the ground, the way the title flattens its direction; nothing
/// when it points nearly straight up or down.
inline std::optional<float> WeaponHeading(const Quat& orientation) {
    const Vec3 forward = Rotate(orientation, {0.0f, 0.0f, -1.0f});
    if (forward.x * forward.x + forward.z * forward.z < 0.01f) {
        return std::nullopt;
    }
    return std::atan2(-forward.x, -forward.z);
}

/// Which way a head faces along the ground, also while it looks steeply up or down: its
/// right-hand side still points along the ground then (as in YawOnly).
inline std::optional<float> HeadHeading(const Quat& orientation) {
    const Vec3 forward = Rotate(orientation, {0.0f, 0.0f, -1.0f});
    if (forward.x * forward.x + forward.z * forward.z >= 0.25f) {
        return std::atan2(-forward.x, -forward.z);
    }
    const Vec3 right = Rotate(orientation, {1.0f, 0.0f, 0.0f});
    if (right.x * right.x + right.z * right.z < 0.01f) {
        return std::nullopt;
    }
    return std::atan2(-right.z, right.x);
}

inline std::optional<float> Heading(Follow follow, const Quat& orientation) {
    return follow == Follow::Head ? HeadHeading(orientation) : WeaponHeading(orientation);
}

struct Stick {
    float x; ///< To the right, -1 to 1.
    float y; ///< Away from the player, -1 to 1.
};

/// The title's dead zone on each axis of the stick (Gamepad_LeftX and Gamepad_LeftY in its
/// DefaultInput.ini): within it an axis counts as 0, beyond it what is left is stretched to 1.
constexpr float DeadZone = 0.25f;

inline float PastDeadZone(float value, float dead_zone) {
    const float size = std::abs(value);
    if (size <= dead_zone) {
        return 0.0f;
    }
    return std::copysign((std::min(size, 1.0f) - dead_zone) / (1.0f - dead_zone), value);
}

inline float BeforeDeadZone(float value, float dead_zone) {
    if (std::abs(value) < 1e-5f) {
        return 0.0f;
    }
    return std::copysign(dead_zone + std::abs(value) * (1.0f - dead_zone), value);
}

/// The stick that walks the title `left` radians to the left of where `stick` would: what the
/// title makes of it past its dead zone is turned, held within the stick's square, and given
/// back as the stick that makes that. No turn gives the stick back as it is.
inline Stick Turn(Stick stick, float left, float dead_zone = DeadZone) {
    if (left == 0.0f) {
        return stick;
    }
    const float x = PastDeadZone(stick.x, dead_zone);
    const float y = PastDeadZone(stick.y, dead_zone);
    const float c = std::cos(left);
    const float s = std::sin(left);
    float turned_x = x * c - y * s;
    float turned_y = x * s + y * c;
    const float largest = std::max(std::abs(turned_x), std::abs(turned_y));
    if (largest > 1.0f) {
        turned_x /= largest;
        turned_y /= largest;
    }
    return {BeforeDeadZone(turned_x, dead_zone), BeforeDeadZone(turned_y, dead_zone)};
}

/// The angle to turn the stick by so that it walks along `wanted` where the title walks along
/// `reference`, given how the head and the weapon are turned (in one space); nothing to turn
/// when they are the same, or when either faces no way along the ground.
inline std::optional<float> Correction(Follow wanted, Follow reference, const Quat& head,
                                       const Quat& weapon) {
    if (wanted == reference) {
        return std::nullopt;
    }
    const auto to = Heading(wanted, wanted == Follow::Head ? head : weapon);
    const auto from = Heading(reference, reference == Follow::Head ? head : weapon);
    if (!to || !from) {
        return std::nullopt;
    }
    constexpr float Pi = 3.14159265f;
    float angle = *to - *from;
    angle -= 2.0f * Pi * std::round(angle / (2.0f * Pi));
    return angle;
}

} // namespace MoveDirection

} // namespace Core::Vr
