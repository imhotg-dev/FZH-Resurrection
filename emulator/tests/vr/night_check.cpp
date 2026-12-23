// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Core::Vr::Night, run by vr_checks.

#include <cstdio>
#include <optional>

#include "core/vr/night.h"

using Core::Vr::Vec3;
namespace Night = Core::Vr::Night;

namespace {

int failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                    \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

void Maps() {
    CHECK(Night::LookOf("L_Prepper", "", true, true).light == 0.0f);
    CHECK(Night::LookOf("L_Prepper", "L_Cargo", true, true).light == 0.0f);
    CHECK(Night::LookOf("L_Prepper", "L_Prepper,L_Cargo", true, true).light == 0.22f);
    CHECK(Night::LookOf("L_Cargo", "L_Prepper,L_Cargo", false, true).light == 0.22f);
    // Dark as the game has them, whatever the list says; no other map can be made night.
    CHECK(Night::LookOf("L_Docks", "", false, true).light == 1.0f);
    CHECK(Night::LookOf("L_Compound", "", false, true).light == 1.0f);
    CHECK(Night::LookOf("L_Social", "L_Social", true, true).light == 0.0f);
    CHECK(Night::LookOf("L_Bunker", "", true, true).points == 20.0f);
    CHECK(Night::LookOf("L_Docks", "", true, true).points == -10.0f);
    CHECK(Night::LookOf("L_Docks", "", true, false).points == 0.0f); // no goggles: as it is
    CHECK(Night::LookOf("L_Bunker", "", true, false).points == 20.0f);
    CHECK(Night::LookOf("L_Bunker", "", false, true).points == 0.0f);
    CHECK(Night::LookOf("?", "", true, true).points == 0.0f);
}

void Picture() {
    CHECK(Night::PictureOf(0.0f, false)[3] == 0.0f);
    CHECK(Night::PictureOf(1.0f, false)[3] == 0.0f); // dark already: left alone
    const auto moon = Night::PictureOf(0.22f, false);
    CHECK(moon[3] == 1.0f && moon[2] > moon[1] && moon[1] > moon[0] && moon[2] < 0.3f);
    CHECK(Night::PictureOf(1.0f, true)[3] == 2.0f);
    // The dark between a dark map's lamps is lifted more than on a map made night.
    CHECK(Night::PictureOf(1.0f, true)[1] < Night::PictureOf(0.22f, true)[1]);
    CHECK(Night::PictureOf(1.0f, true)[1] > 0.0f);
    for (unsigned i = 0; i < 3000; ++i) {
        const float a = Night::GrainOf(i), b = Night::GrainOf(i + 1);
        CHECK(a >= 0.0f && a < 1.0f && a != b);
    }
    CHECK(Night::PictureOf(0.22f, true)[0] > Night::PictureOf(1.0f, true)[0]);
}

void Hand() {
    const Vec3 eyes{0.0f, 1.6f, 0.0f};
    const Vec3 at_eyes{0.1f, 1.62f, -0.1f};
    const Vec3 chest{-0.1f, 1.40f, -0.1f};
    Night::GoggleHand hand;
    // A grip already held when it starts counts for nothing.
    CHECK(!hand.Update(1.0f, at_eyes, eyes, true).flipped);
    CHECK(!hand.Update(0.0f, at_eyes, eyes, true).owned);
    auto r = hand.Update(1.0f, at_eyes, eyes, true);
    CHECK(r.flipped && r.owned);
    // Held, also away from the head: once only, and still the goggles' squeeze.
    r = hand.Update(1.0f, chest, eyes, true);
    CHECK(!r.flipped && r.owned);
    CHECK(!hand.Update(0.0f, chest, eyes, true).owned);
    // At the chest, or squeezed elsewhere and brought up: not the goggles.
    r = hand.Update(1.0f, chest, eyes, true);
    CHECK(!r.flipped && !r.owned);
    r = hand.Update(1.0f, at_eyes, eyes, true);
    CHECK(!r.flipped && !r.owned);
    hand.Update(0.0f, at_eyes, eyes, true);
    // A day map or a full hand, or the hand not seen.
    CHECK(!hand.Update(1.0f, at_eyes, eyes, false).flipped);
    hand.Update(0.0f, at_eyes, eyes, true);
    CHECK(!hand.Update(1.0f, std::nullopt, eyes, true).flipped);
}

} // namespace

int NightChecks() {
    Maps();
    Picture();
    Hand();
    if (failures == 0) {
        std::printf("night checks passed\n");
    }
    return failures;
}
