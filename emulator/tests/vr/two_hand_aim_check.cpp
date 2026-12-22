// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Core::Vr::FullVr::TwoHandAim, run by vr_checks.

#include <cmath>
#include <cstdio>

#include "core/vr/two_hand_aim.h"

using namespace Core::Vr::FullVr;
using Core::Vr::Pose;
using Core::Vr::Quat;
using Core::Vr::Vec3;

namespace {

int failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                    \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr float Pi = 3.14159265f;

Quat About(const Vec3& axis, float angle) {
    const float s = std::sin(angle * 0.5f);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle * 0.5f)};
}

/// The way the told gun points: the hand's turn, then the two-hand turn.
Vec3 Aim(const Pose& gun, const TwoHandAim::Result& r) {
    return Core::Vr::Rotate(Product(r.turn, gun.orientation), {0.0f, 0.0f, -1.0f});
}

float Angle(const Vec3& a, const Vec3& b) {
    return std::acos(std::clamp(Dot(a, b) / std::sqrt(Dot(a, a) * Dot(b, b)), -1.0f, 1.0f));
}

// The gun hand at shoulder height aims ahead (-Z); its gun's barrel 6 cm above the hand line, so
// the free hand on the handguard is not on the aim line: that offset must never turn the gun.
const Pose Gun{{0.2f, 1.4f, -0.3f}, {0.0f, 0.0f, 0.0f, 1.0f}};
const Vec3 Front{0.2f, 1.34f, -0.7f};

void TakingHoldChangesNothing() {
    TwoHandAim aim;
    TwoHandAim::Result r = aim.Update(0.0, Gun, Front, false);
    CHECK(r.blend == 0.0f);
    r = aim.Update(0.011, Gun, Front, true);
    CHECK(r.steering && Angle(Aim(Gun, r), {0.0f, 0.0f, -1.0f}) < 1e-3f);
    for (int i = 2; i < 30; ++i) {
        r = aim.Update(0.011 * i, Gun, Front, true);
    }
    CHECK(r.blend == 1.0f && Angle(Aim(Gun, r), {0.0f, 0.0f, -1.0f}) < 1e-3f);
}

void TheFreeHandSteers() {
    TwoHandAim aim;
    double t = 0.0;
    for (int i = 0; i < 30; ++i, t += 0.011) {
        aim.Update(t, Gun, Front, true);
    }
    // The free hand moves 10 degrees to the left round the gun hand: the gun follows by 10.
    const Vec3 arm = Minus(Front, Gun.position);
    const Quat left = About({0.0f, 1.0f, 0.0f}, 10.0f * Pi / 180.0f);
    const Vec3 moved = Plus(Gun.position, Core::Vr::Rotate(left, arm));
    TwoHandAim::Result r{};
    for (int i = 0; i < 30; ++i, t += 0.011) {
        r = aim.Update(t, Gun, moved, true);
    }
    // (The smallest turn of a line a little below the barrel leaves the barrel 0.22 degrees off a
    // pure turn about the vertical.)
    const Vec3 want = Core::Vr::Rotate(left, {0.0f, 0.0f, -1.0f});
    CHECK(Angle(Aim(Gun, r), want) < 0.5f * Pi / 180.0f);
    // The line between the hands is exactly where it was on the gun.
    const Vec3 rest = Minus(Front, Gun.position);
    const Vec3 line = Core::Vr::Rotate(Product(r.turn, Gun.orientation), rest);
    CHECK(Angle(line, Minus(moved, Gun.position)) < 0.05f * Pi / 180.0f);
    // And up: the gun pitches up with it.
    const Quat up = About({1.0f, 0.0f, 0.0f}, 8.0f * Pi / 180.0f);
    const Vec3 raised = Plus(Gun.position, Core::Vr::Rotate(up, arm));
    for (int i = 0; i < 30; ++i, t += 0.011) {
        r = aim.Update(t, Gun, raised, true);
    }
    CHECK(Angle(Aim(Gun, r), Core::Vr::Rotate(up, {0.0f, 0.0f, -1.0f})) < 0.2f * Pi / 180.0f);
    // The gun hand's roll stays its own: rolling the gun hand rolls the gun.
    Pose rolled = Gun;
    rolled.orientation = About({0.0f, 0.0f, -1.0f}, 30.0f * Pi / 180.0f);
    for (int i = 0; i < 30; ++i, t += 0.011) {
        r = aim.Update(t, rolled, raised, true);
    }
    const Vec3 top = Core::Vr::Rotate(Product(r.turn, rolled.orientation), {0.0f, 1.0f, 0.0f});
    CHECK(top.x > 0.4f);
}

void LittleLagAndNoTremor() {
    TwoHandAim aim;
    double t = 0.0;
    for (int i = 0; i < 30; ++i, t += 0.011) {
        aim.Update(t, Gun, Front, true);
    }
    const Vec3 arm = Minus(Front, Gun.position);
    const Quat left = About({0.0f, 1.0f, 0.0f}, 10.0f * Pi / 180.0f);
    const Vec3 moved = Plus(Gun.position, Core::Vr::Rotate(left, arm));
    TwoHandAim::Result r{};
    // Within 3 frames (33 ms) most of a sudden move has come through.
    for (int i = 0; i < 3; ++i, t += 0.011) {
        r = aim.Update(t, Gun, moved, true);
    }
    CHECK(Angle(Aim(Gun, r), {0.0f, 0.0f, -1.0f}) > 7.0f * Pi / 180.0f);
    // A 2 mm tremor of the free hand moves the aim less than it would unsmoothed.
    for (int i = 0; i < 30; ++i, t += 0.011) {
        aim.Update(t, Gun, Front, true);
    }
    float worst = 0.0f;
    for (int i = 0; i < 60; ++i, t += 0.011) {
        const Vec3 shaken = Plus(Front, {(i % 2 == 0 ? 0.002f : -0.002f), 0.0f, 0.0f});
        r = aim.Update(t, Gun, shaken, true);
        worst = std::max(worst, Angle(Aim(Gun, r), {0.0f, 0.0f, -1.0f}));
    }
    CHECK(worst < std::atan(0.002f / 0.4f));
}

void LettingGoGlidesBack() {
    TwoHandAim aim;
    double t = 0.0;
    for (int i = 0; i < 30; ++i, t += 0.011) {
        aim.Update(t, Gun, Front, true);
    }
    const Vec3 arm = Minus(Front, Gun.position);
    const Quat left = About({0.0f, 1.0f, 0.0f}, 12.0f * Pi / 180.0f);
    const Vec3 moved = Plus(Gun.position, Core::Vr::Rotate(left, arm));
    TwoHandAim::Result r{};
    for (int i = 0; i < 30; ++i, t += 0.011) {
        r = aim.Update(t, Gun, moved, true);
    }
    float was = Angle(Aim(Gun, r), {0.0f, 0.0f, -1.0f});
    CHECK(was > 11.0f * Pi / 180.0f);
    // Let go: no step bigger than a fraction of the way back in any frame, and all of it back.
    float biggest = 0.0f;
    for (int i = 0; i < 30; ++i, t += 0.011) {
        r = aim.Update(t, Gun, moved, false);
        const float now = Angle(Aim(Gun, r), {0.0f, 0.0f, -1.0f});
        biggest = std::max(biggest, was - now);
        was = now;
    }
    CHECK(biggest < 2.5f * Pi / 180.0f);
    CHECK(was < 1e-3f && r.blend == 0.0f && !r.steering);
    // Taken again, the new place on the gun is kept: no jump.
    r = aim.Update(t, Gun, moved, true);
    CHECK(Angle(Aim(Gun, r), {0.0f, 0.0f, -1.0f}) < 1e-3f);
}

void TooCloseIsTheGunHandAlone() {
    TwoHandAim aim;
    double t = 0.0;
    const Vec3 near{0.2f, 1.36f, -0.38f};
    TwoHandAim::Result r{};
    for (int i = 0; i < 30; ++i, t += 0.011) {
        r = aim.Update(t, Gun, near, true);
    }
    CHECK(!r.steering && r.blend == 0.0f);
    // Unseen, the same.
    for (int i = 0; i < 30; ++i, t += 0.011) {
        r = aim.Update(t, Gun, std::nullopt, true);
    }
    CHECK(!r.steering && r.blend == 0.0f);
}

void TurnsAboutTheGunHand() {
    const Quat turn = About({0.0f, 1.0f, 0.0f}, Pi / 2.0f);
    const Pose pad{{0.2f, 1.4f, -0.77f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    const Pose out = TwoHandAim::TurnAbout(pad, turn, Gun.position);
    CHECK(std::abs(out.position.x - (0.2f - 0.47f)) < 1e-3f);
    CHECK(std::abs(out.position.z - (-0.3f)) < 1e-3f);
}

} // namespace

int TwoHandAimChecks() {
    TakingHoldChangesNothing();
    TheFreeHandSteers();
    LittleLagAndNoTremor();
    LettingGoGlidesBack();
    TooCloseIsTheGunHandAlone();
    TurnsAboutTheGunHand();
    if (failures != 0) {
        std::printf("two-hand aim: %d checks failed\n", failures);
        return 1;
    }
    std::printf("two-hand aim: all checks passed\n");
    return 0;
}
