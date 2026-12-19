// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Core::Vr::MoveDirection, run by vr_checks.

#include <cmath>
#include <cstdio>

#include "core/vr/move_direction.h"

using Core::Vr::Quat;
namespace Move = Core::Vr::MoveDirection;
using Move::Follow;
using Move::Stick;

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

float Radians(float degrees) {
    return degrees * Pi / 180.0f;
}

bool Near(float a, float b, float within = 1e-4f) {
    return std::abs(a - b) <= within;
}

Quat About(float x, float y, float z, float degrees) {
    const float half = Radians(degrees) * 0.5f;
    return {x * std::sin(half), y * std::sin(half), z * std::sin(half), std::cos(half)};
}

Quat Mul(const Quat& a, const Quat& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

/// Yaw about +Y (to the left), then pitch about +X (up), then roll about +Z, in degrees.
Quat YawPitchRoll(float yaw, float pitch, float roll = 0.0f) {
    return Mul(Mul(About(0, 1, 0, yaw), About(1, 0, 0, pitch)), About(0, 0, 1, roll));
}

/// What the title makes of a stick, past its dead zone on each axis.
Stick Seen(Stick stick) {
    return {Move::PastDeadZone(stick.x, Move::DeadZone),
            Move::PastDeadZone(stick.y, Move::DeadZone)};
}

/// The direction the title walks for a stick, as a heading (left of the stick's forward).
float WalkHeading(Stick stick) {
    const Stick seen = Seen(stick);
    return std::atan2(-seen.x, seen.y);
}

float Speed(Stick stick) {
    const Stick seen = Seen(stick);
    return std::hypot(seen.x, seen.y);
}

float Wrapped(float angle) {
    return angle - 2.0f * Pi * std::round(angle / (2.0f * Pi));
}

void ParsesTheSetting() {
    CHECK(Move::Parse("head", Follow::Weapon) == Follow::Head);
    CHECK(Move::Parse("weapon", Follow::Head) == Follow::Weapon);
    CHECK(Move::Parse("hand", Follow::Head) == Follow::Weapon);
    CHECK(Move::Parse("", Follow::Weapon) == Follow::Weapon);
    CHECK(Move::Parse("sideways", Follow::Weapon) == Follow::Weapon);
}

void HeadingsCountToTheLeft() {
    CHECK(Near(*Move::WeaponHeading({}), 0.0f));
    CHECK(Near(*Move::WeaponHeading(YawPitchRoll(90, 0)), Radians(90)));
    CHECK(Near(*Move::WeaponHeading(YawPitchRoll(-30, 20, 40)), Radians(-30)));
    CHECK(Near(*Move::HeadHeading(YawPitchRoll(45, -30, 10)), Radians(45), 1e-3f));
    CHECK(Near(std::abs(*Move::HeadHeading(YawPitchRoll(180, 0))), Pi));
}

void HeadLookingStraightDownStillFacesAWay() {
    CHECK(!Move::WeaponHeading(YawPitchRoll(60, -90)));
    const auto down = Move::HeadHeading(YawPitchRoll(60, -90));
    CHECK(down && Near(*down, Radians(60), 1e-3f));
    const auto up = Move::HeadHeading(YawPitchRoll(-120, 89.5f));
    CHECK(up && Near(*up, Radians(-120), 1e-2f));
}

void NoTurnLeavesTheStickAsItIs() {
    const Stick stick{0.13f, -0.71f};
    const Stick same = Move::Turn(stick, 0.0f);
    CHECK(same.x == stick.x && same.y == stick.y);
}

void TurnsTheWalkByTheAngle() {
    for (const float degrees : {-170.0f, -90.0f, -35.0f, 10.0f, 45.0f, 90.0f, 135.0f, 180.0f}) {
        for (const Stick stick : {Stick{0.0f, 1.0f}, Stick{0.6f, 0.3f}, Stick{-0.5f, -0.5f},
                                  Stick{0.0f, 0.4f}}) {
            const Stick turned = Move::Turn(stick, Radians(degrees));
            CHECK(Near(Wrapped(WalkHeading(turned) - WalkHeading(stick) - Radians(degrees)), 0.0f,
                       1e-3f));
            CHECK(Near(Speed(turned), Speed(stick), 1e-3f));
            CHECK(std::abs(turned.x) <= 1.0f && std::abs(turned.y) <= 1.0f);
        }
    }
}

void PushForwardTurnedLeftPushesLeft() {
    const Stick turned = Move::Turn({0.0f, 1.0f}, Radians(90));
    CHECK(Near(turned.x, -1.0f) && Near(turned.y, 0.0f));
}

void AWeakPushStillWalksWhenTurned() {
    // Past the dead zone on one axis, but at 45 degrees inside it on both if only turned.
    const Stick stick{0.0f, 0.32f};
    CHECK(Speed(stick) > 0.0f);
    const Stick turned = Move::Turn(stick, Radians(45));
    CHECK(Near(Speed(turned), Speed(stick), 1e-3f));
}

void ARestingStickStaysAtRest() {
    for (const Stick stick : {Stick{0.0f, 0.0f}, Stick{0.1f, -0.2f}}) {
        const Stick turned = Move::Turn(stick, Radians(70));
        CHECK(Speed(turned) == 0.0f);
    }
}

void ACornerIsHeldWithinTheSquare() {
    const Stick turned = Move::Turn({1.0f, 1.0f}, Radians(45));
    CHECK(Near(turned.x, 0.0f) && Near(turned.y, 1.0f));
}

void CorrectionIsHeadMinusWeapon() {
    const Quat head = YawPitchRoll(30, -10);
    const Quat weapon = YawPitchRoll(-60, 5, 20);
    const auto left = Move::Correction(Follow::Head, Follow::Weapon, head, weapon);
    CHECK(left && Near(*left, Radians(90), 1e-3f));
    const auto back = Move::Correction(Follow::Weapon, Follow::Head, head, weapon);
    CHECK(back && Near(*back, Radians(-90), 1e-3f));
    CHECK(!Move::Correction(Follow::Weapon, Follow::Weapon, head, weapon));
    CHECK(!Move::Correction(Follow::Head, Follow::Head, head, weapon));
}

void CorrectionTakesTheShortWayRound() {
    const auto left = Move::Correction(Follow::Head, Follow::Weapon, YawPitchRoll(170, 0),
                                       YawPitchRoll(-170, 0));
    CHECK(left && Near(*left, Radians(-20), 1e-3f));
}

void WeaponPointingStraightDownTurnsNothing() {
    CHECK(!Move::Correction(Follow::Head, Follow::Weapon, {}, YawPitchRoll(0, -90)));
}

void TurningTheWholePlayerChangesNothing() {
    // A snap turn, or a reset of the view, turns head and weapon alike.
    const Quat head = YawPitchRoll(20, 0);
    const Quat weapon = YawPitchRoll(-40, -15);
    const Quat turn = About(0, 1, 0, 30);
    const auto before = Move::Correction(Follow::Head, Follow::Weapon, head, weapon);
    const auto after =
        Move::Correction(Follow::Head, Follow::Weapon, Mul(turn, head), Mul(turn, weapon));
    CHECK(before && after && Near(*before, *after, 1e-3f));
}

} // namespace

int MoveDirectionChecks() {
    ParsesTheSetting();
    HeadingsCountToTheLeft();
    HeadLookingStraightDownStillFacesAWay();
    NoTurnLeavesTheStickAsItIs();
    TurnsTheWalkByTheAngle();
    PushForwardTurnedLeftPushesLeft();
    AWeakPushStillWalksWhenTurned();
    ARestingStickStaysAtRest();
    ACornerIsHeldWithinTheSquare();
    CorrectionIsHeadMinusWeapon();
    CorrectionTakesTheShortWayRound();
    WeaponPointingStraightDownTurnsNothing();
    TurningTheWholePlayerChangesNothing();
    if (failures != 0) {
        std::printf("move direction: %d checks failed\n", failures);
        return 1;
    }
    std::printf("move direction: all checks passed\n");
    return 0;
}
