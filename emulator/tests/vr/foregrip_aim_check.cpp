// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Core::Vr::ForegripAim, run by vr_checks.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>

#include "core/vr/foregrip_aim.h"

using Core::Vr::Quat;
using Core::Vr::ForegripAim;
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
constexpr double Frame = 1.0 / 90.0;

Quat About(float x, float y, float z, float degrees) {
    const float half = degrees * Pi / 360.0f;
    return {x * std::sin(half), y * std::sin(half), z * std::sin(half), std::cos(half)};
}

Quat Mul(const Quat& a, const Quat& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

/// Yaw about +Y, then pitch about +X, then roll about +Z, in degrees.
Quat YawPitchRoll(float yaw, float pitch, float roll) {
    return Mul(Mul(About(0, 1, 0, yaw), About(1, 0, 0, pitch)), About(0, 0, 1, roll));
}

Vec3 Forward(const Quat& q) {
    return Core::Vr::Rotate(q, Vec3{0.0f, 0.0f, -1.0f});
}

Vec3 Unit(const Vec3& v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / length, v.y / length, v.z / length};
}

// (atan2 rather than acos, which cannot tell apart angles below a few hundredths of a degree.)
float DegreesBetween(const Vec3& a, const Vec3& b) {
    const Vec3 c{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    const float sine = std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
    return std::atan2(sine, a.x * b.x + a.y * b.y + a.z * b.z) * 180.0f / Pi;
}

float DegreesBetween(const Quat& a, const Quat& b) {
    const Quat d = Mul(Quat{-a.x, -a.y, -a.z, a.w}, b);
    const float sine = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    return 2.0f * std::atan2(sine, std::abs(d.w)) * 180.0f / Pi;
}

bool Same(const Quat& a, const Quat& b) {
    return std::memcmp(&a, &b, sizeof(Quat)) == 0;
}

bool Finite(const Quat& q) {
    return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w);
}

/// Feeds the same hands for `seconds`, one update a frame; returns the last result.
struct Run {
    ForegripAim aim;
    double now = 0.0;

    Quat For(double seconds, const Quat& held, std::optional<Vec3> rear,
             std::optional<Vec3> front) {
        Quat result = aim.Update(now, held, rear, front);
        for (double t = Frame; t <= seconds + 1e-9; t += Frame) {
            now += Frame;
            result = aim.Update(now, held, rear, front);
        }
        return result;
    }
};

const Quat Ahead{};
const Vec3 Hand{0.0f, 0.0f, 0.0f};

void TakesHoldAndAimsAlongTheLine() {
    Run run;
    const Vec3 grip{0.10f, -0.05f, -0.28f};
    const Quat result = run.For(0.3, Ahead, Hand, grip);
    CHECK(run.aim.Holding());
    CHECK(run.aim.Blend() == 1.0f);
    CHECK(DegreesBetween(Forward(result), Unit(grip)) < 0.01f);
}

void FarHandChangesNothing() {
    Run run;
    const Quat held = YawPitchRoll(20, -10, 5);
    const Quat result = run.For(0.5, held, Hand, Vec3{0.30f, 0.0f, 0.0f});
    CHECK(!run.aim.Holding());
    CHECK(Same(result, held));
}

void StaysHeldWhileTheHandWanders() {
    Run run;
    run.For(0.3, Ahead, Hand, Vec3{0.0f, 0.0f, -0.30f});
    CHECK(run.aim.Holding());
    // 0.28 m from the foregrip: further than taking hold allows, nearer than letting go.
    const Vec3 wandered{0.28f, 0.0f, -0.30f};
    const Quat result = run.For(0.3, Ahead, Hand, wandered);
    CHECK(run.aim.Holding());
    // The line is 43 degrees to the side: the weapon turns towards it, no further than the most.
    CHECK(std::abs(DegreesBetween(Forward(result), Forward(Ahead)) - 30.0f) < 0.01f);
    CHECK(Forward(result).x > 0.0f && std::abs(Forward(result).y) < 1e-4f);

    Run fresh;
    fresh.For(0.3, Ahead, Hand, wandered);
    CHECK(!fresh.aim.Holding());
}

void NeverTurnsBeyondTheMost() {
    for (float side = -0.34f; side <= 0.34f; side += 0.02f) {
        for (float up = -0.34f; up <= 0.34f; up += 0.02f) {
            Run run;
            run.For(0.3, Ahead, Hand, Vec3{0.0f, 0.0f, -0.30f});
            const Quat result = run.For(0.3, Ahead, Hand, Vec3{side, up, -0.12f});
            CHECK(Finite(result));
            CHECK(DegreesBetween(Forward(result), Forward(Ahead)) < 30.01f);
        }
    }
}

void LetsGoBeyondTheReleaseDistance() {
    Run run;
    run.For(0.3, Ahead, Hand, Vec3{0.0f, 0.0f, -0.30f});
    const Quat result = run.For(0.3, Ahead, Hand, Vec3{0.0f, -0.40f, -0.30f});
    CHECK(!run.aim.Holding());
    CHECK(Same(result, Ahead));
}

void FadesWithoutJumps() {
    Run run;
    const Quat held = YawPitchRoll(-30, 5, 10);
    const Vec3 at_grip = Core::Vr::Rotate(held, Vec3{0.12f, -0.08f, -0.26f});
    const Vec3 away = Core::Vr::Rotate(held, Vec3{0.0f, -0.6f, 0.0f});
    const float full = DegreesBetween(Forward(held), Unit(at_grip));
    // The turn per frame never exceeds the steepest part of the fade (smoothstep: 1.5 times
    // the even rate).
    const float limit = full * static_cast<float>(Frame / 0.10) * 1.5f + 0.01f;
    Quat previous = held;
    float largest = 0.0f;
    for (int frame = 0; frame < 120; ++frame) {
        const Vec3 other = frame < 60 ? at_grip : away;
        const Quat now = run.aim.Update(run.now, held, Hand, other);
        run.now += Frame;
        largest = std::max(largest, DegreesBetween(previous, now));
        previous = now;
    }
    CHECK(full > 20.0f);
    CHECK(largest <= limit);
    CHECK(largest > 0.0f);
    CHECK(Same(previous, held));
}

void KeepsTheRollOfTheHoldingHand() {
    for (const float roll : {0.0f, 35.0f, -70.0f}) {
        for (const float pitch : {12.0f, -20.0f}) {
            Run run;
            const Quat held = YawPitchRoll(25, 0, roll);
            // The other hand above or below the aim: the line differs only in pitch.
            const Vec3 line = Forward(YawPitchRoll(25, pitch, 0));
            const Vec3 grip{line.x * 0.3f, line.y * 0.3f, line.z * 0.3f};
            const Quat result = run.For(0.3, held, Hand, grip);
            CHECK(run.aim.Holding());
            CHECK(DegreesBetween(result, YawPitchRoll(25, pitch, roll)) < 0.05f);
        }
    }
}

void HandsAtOnePointDoNothing() {
    Run run;
    const Quat result = run.For(0.3, Ahead, Hand, Hand);
    CHECK(!run.aim.Holding());
    CHECK(Same(result, Ahead));
}

void HandBehindTheHoldingOneLetsGo() {
    Run run;
    run.For(0.3, Ahead, Hand, Vec3{0.0f, 0.0f, -0.30f});
    // Nearer the foregrip than letting go needs, but hardly ahead of the holding hand.
    const Quat result = run.For(0.3, Ahead, Hand, Vec3{0.0f, 0.12f, -0.05f});
    CHECK(!run.aim.Holding());
    CHECK(Finite(result));
    CHECK(Same(result, Ahead));
    // A hand right beside the holding one, never ahead: nothing to aim along.
    Run beside;
    const Quat side = beside.For(0.3, Ahead, Hand, Vec3{0.05f, 0.0f, 0.0f});
    CHECK(!beside.aim.Holding());
    CHECK(Same(side, Ahead));
}

void ShortLossKeepsTheHoldLongLossLetsGo() {
    Run run;
    const Vec3 grip{0.10f, 0.0f, -0.28f};
    run.For(0.3, Ahead, Hand, grip);
    // Out of sight briefly while the holding hand turns: the line turns with it.
    const Quat turned = YawPitchRoll(40, 0, 0);
    Quat result = run.For(0.1, turned, Hand, std::nullopt);
    CHECK(run.aim.Holding());
    CHECK(DegreesBetween(Forward(result), Core::Vr::Rotate(turned, Unit(grip))) < 0.01f);
    // The holding hand unseen counts the same.
    result = run.For(0.05, turned, std::nullopt, grip);
    CHECK(Finite(result));
    result = run.For(0.4, turned, Hand, std::nullopt);
    CHECK(!run.aim.Holding());
    CHECK(Same(result, turned));
}

void LongGapStartsAfresh() {
    Run run;
    const Vec3 grip{0.10f, 0.0f, -0.28f};
    run.For(0.3, Ahead, Hand, grip);
    CHECK(run.aim.Blend() == 1.0f);
    run.now += 2.0;
    // Still at the foregrip after the gap: taken again, but turning from the start.
    const Quat first = run.aim.Update(run.now, Ahead, Hand, grip);
    CHECK(run.aim.Holding());
    CHECK(Same(first, Ahead));
    run.now += Frame;
    const Quat second = run.aim.Update(run.now, Ahead, Hand, grip);
    CHECK(DegreesBetween(first, second) < 5.0f);
    // A clock that goes back is no time at all.
    const Quat back = run.aim.Update(run.now - 1.0, Ahead, Hand, grip);
    CHECK(DegreesBetween(second, back) < 0.001f);
}

void UnnormalizedInputIsTakenAsTurned() {
    Run run;
    const Quat held = YawPitchRoll(10, 10, 0);
    const Quat scaled{held.x * 2, held.y * 2, held.z * 2, held.w * 2};
    const Vec3 grip = Core::Vr::Rotate(held, Vec3{0.05f, 0.0f, -0.3f});
    const Quat result = run.For(0.3, scaled, Hand, grip);
    CHECK(run.aim.Holding());
    CHECK(DegreesBetween(Forward(result), Unit(grip)) < 0.01f);
}

} // namespace

int ForegripAimChecks() {
    TakesHoldAndAimsAlongTheLine();
    FarHandChangesNothing();
    StaysHeldWhileTheHandWanders();
    NeverTurnsBeyondTheMost();
    LetsGoBeyondTheReleaseDistance();
    FadesWithoutJumps();
    KeepsTheRollOfTheHoldingHand();
    HandsAtOnePointDoNothing();
    HandBehindTheHoldingOneLetsGo();
    ShortLossKeepsTheHoldLongLossLetsGo();
    LongGapStartsAfresh();
    UnnormalizedInputIsTakenAsTurned();
    if (failures != 0) {
        std::printf("foregrip aim: %d checks failed\n", failures);
        return 1;
    }
    std::printf("foregrip aim: all checks passed\n");
    return 0;
}
