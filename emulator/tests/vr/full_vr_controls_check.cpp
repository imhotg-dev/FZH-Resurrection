// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Core::Vr::FullVr, run by vr_checks.

#include <cstdio>

#include "core/vr/full_vr_controls.h"

using namespace Core::Vr::FullVr;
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

bool Has(const Output& out, std::uint32_t button) {
    return (out.buttons & button) != 0;
}

Game Alive() {
    Game game;
    game.in_match = true;
    return game;
}

void ButtonsAreFixed() {
    Mapper m;
    Controls in;
    in.gun_lower = true;
    in.gun_upper = true;
    in.other_lower = true;
    in.other_upper = true;
    in.left_stick_click = true;
    in.right_stick_click = true;
    in.menu = true;
    in.gun_trigger = 0.8f;
    in.gun_grip = 1.0f;
    in.other_grip = 1.0f;
    const Output out = m.Update(0.0, in, Alive(), {});
    CHECK(out.buttons == (Cross | Square | R1 | Triangle | L3 | R3 | Options));
    CHECK(out.r2 == 0.8f);
    // Grips alone never press L1 or R1.
    CHECK(!Has(out, L1) && !Has(out, L2));
}

void StickDownCrouchesOnce() {
    Mapper m;
    Controls in;
    in.stick_y = -0.9f;
    const Output first = m.Update(0.0, in, Alive(), {});
    CHECK(Has(first, Circle));
    CHECK(first.stick_y == 0.0f && first.stick_x == 0.0f);
    CHECK(!Has(m.Update(0.2, in, Alive(), {}), Circle));
    CHECK(!Has(m.Update(5.0, in, Alive(), {}), Circle));
    // Back only part of the way: still the same push.
    in.stick_y = -0.4f;
    CHECK(!Has(m.Update(5.1, in, Alive(), {}), Circle));
    in.stick_y = -0.9f;
    CHECK(!Has(m.Update(5.2, in, Alive(), {}), Circle));
    // Back to the middle, then down again: a second press.
    in.stick_y = 0.0f;
    m.Update(5.3, in, Alive(), {});
    in.stick_y = -0.9f;
    CHECK(Has(m.Update(5.4, in, Alive(), {}), Circle));
}

void StickUpTogglesTheAttachment() {
    Mapper m;
    Controls in;
    Game game = Alive();
    game.utility = Dir::Left;
    in.stick_y = 0.9f;
    const Output out = m.Update(0.0, in, game, {});
    CHECK(Has(out, Left) && !Has(out, Up));
    CHECK(out.stick_y == 0.0f);
}

void StickSidewaysTurns() {
    Mapper m;
    Controls in;
    in.stick_x = 0.9f;
    in.stick_y = 0.2f;
    const Output out = m.Update(0.0, in, Alive(), {});
    CHECK(out.buttons == 0);
    CHECK(out.stick_x == 0.9f && out.stick_y == 0.0f);
}

void MenusKeepTheStick() {
    Mapper m;
    Controls in;
    in.stick_y = -0.9f;
    in.stick_x = 0.3f;
    const Output out = m.Update(0.0, in, Game{}, {});
    CHECK(!Has(out, Circle));
    CHECK(out.stick_y == -0.9f && out.stick_x == 0.3f);
}

void CamerasUseTheStick() {
    for (const bool eagle : {false, true}) {
        Mapper m;
        Controls in;
        Game game;
        game.in_match = eagle;
        game.eagle_eye = eagle;
        game.death_cam = !eagle;
        in.stick_x = -0.9f;
        Output out = m.Update(0.0, in, game, {});
        CHECK(Has(out, Left) && out.stick_x == 0.0f);
        in.stick_x = 0.0f;
        m.Update(0.5, in, game, {});
        in.stick_x = 0.9f;
        CHECK(Has(m.Update(1.0, in, game, {}), Right));
        in.stick_x = 0.0f;
        m.Update(1.5, in, game, {});
        in.stick_y = 0.9f;
        CHECK(Has(m.Update(2.0, in, game, {}), Up));
        in.stick_y = 0.0f;
        m.Update(2.5, in, game, {});
        in.stick_y = -0.9f;
        CHECK(Has(m.Update(3.0, in, game, {}), Circle));
        in.stick_y = 0.0f;
        in.gun_lower = true;
        out = m.Update(3.5, in, game, {});
        CHECK(Has(out, Down) && !Has(out, Cross));
    }
}

void AHeldIntoTheCamerasWaits() {
    Mapper m;
    Controls in;
    in.gun_lower = true;
    CHECK(Has(m.Update(0.0, in, Alive(), {}), Cross));
    Game eagle = Alive();
    eagle.eagle_eye = true;
    CHECK(!Has(m.Update(0.1, in, eagle, {}), Down));
    in.gun_lower = false;
    m.Update(0.2, in, eagle, {});
    in.gun_lower = true;
    CHECK(Has(m.Update(0.3, in, eagle, {}), Down));
}

void KnockedDownStillTurns() {
    Mapper m;
    Controls in;
    in.stick_x = -0.8f;
    const Output out = m.Update(0.0, in, Alive(), {});
    CHECK(out.stick_x == -0.8f);
}

void EquipmentHeldThrownOrCancelled() {
    Mapper m;
    Controls in;
    Game game = Alive();
    Hands hands;
    hands.other_slot = 1;
    in.other_grip = 1.0f;
    Output out = m.Update(0.0, in, game, hands);
    CHECK(Has(out, L2) && !Has(out, L1) && out.other_grip_owned);
    // Out of the place it stays held; let go there it is thrown.
    hands.other_slot = -1;
    game.previewing = true;
    CHECK(Has(m.Update(1.0, in, game, hands), L2));
    in.other_grip = 0.0f;
    out = m.Update(1.1, in, game, hands);
    CHECK(!Has(out, L2) && !Has(out, Triangle));

    // Let go back in its place while the arc shows: triangle with the button still down, then
    // the button let go.
    in.other_grip = 1.0f;
    hands.other_slot = 0;
    game.previewing = false;
    CHECK(Has(m.Update(2.0, in, game, hands), L1));
    game.previewing = true;
    in.other_grip = 0.0f;
    out = m.Update(3.0, in, game, hands);
    CHECK(Has(out, L1) && Has(out, Triangle));
    out = m.Update(3.2, in, game, hands);
    CHECK(Has(out, L1) && !Has(out, Triangle));
    out = m.Update(3.5, in, game, hands);
    CHECK(!Has(out, L1) && !Has(out, Triangle));

    // Let go in its place without an arc (a tap): just let go.
    in.other_grip = 1.0f;
    game.previewing = false;
    m.Update(4.0, in, game, hands);
    in.other_grip = 0.0f;
    out = m.Update(4.05, in, game, hands);
    CHECK(!Has(out, L1) && !Has(out, Triangle));
}

void UnderbarrelTakesSlotZero() {
    Mapper m;
    Controls in;
    Game game = Alive();
    game.underbarrel = true;
    Hands hands;
    hands.other_slot = 0;
    in.other_grip = 1.0f;
    Output out = m.Update(0.0, in, game, hands);
    CHECK(!Has(out, L1) && out.other_grip_owned);
    in.other_grip = 0.0f;
    m.Update(0.5, in, game, hands);
    // Slot 1 still works.
    hands.other_slot = 1;
    in.other_grip = 1.0f;
    CHECK(Has(m.Update(1.0, in, game, hands), L2));
    in.other_grip = 0.0f;
    m.Update(1.5, in, game, hands);
    // On the front grip, the free trigger fires it.
    hands.other_slot = -1;
    hands.other_on_gun = true;
    in.other_grip = 1.0f;
    out = m.Update(2.0, in, game, hands);
    CHECK(!Has(out, L1) && !out.other_grip_owned);
    in.other_trigger = 1.0f;
    CHECK(Has(m.Update(2.1, in, game, hands), L1));
    in.other_trigger = 0.0f;
    CHECK(!Has(m.Update(2.2, in, game, hands), L1));
    // Without an underbarrel the trigger does nothing.
    game.underbarrel = false;
    in.other_trigger = 1.0f;
    CHECK(!Has(m.Update(2.3, in, game, hands), L1));
}

void DetonatorByTrigger() {
    Mapper m;
    Controls in;
    Game game = Alive();
    game.detonator_slot = 1;
    Hands hands;
    hands.other_slot = 1;
    in.other_grip = 1.0f;
    Output out = m.Update(0.0, in, game, hands);
    CHECK(!Has(out, L2) && m.OtherHold() == Mapper::Hold::Detonator);
    in.other_trigger = 1.0f;
    CHECK(Has(m.Update(1.0, in, game, hands), L2));
    CHECK(Has(m.Update(1.25, in, game, hands), L2));
    CHECK(!Has(m.Update(1.35, in, game, hands), L2));
    // Held on, it does not press again.
    CHECK(!Has(m.Update(2.0, in, game, hands), L2));
}

void AfterlifeHoldsL1() {
    Mapper m;
    Controls in;
    Game game;
    game.death_cam = true;
    in.other_grip = 1.0f;
    CHECK(Has(m.Update(0.0, in, game, {}), L1));
    in.other_grip = 0.0f;
    CHECK(!Has(m.Update(0.5, in, game, {}), L1));
}

void InteractByGrip() {
    Mapper m;
    Controls in;
    Game game = Alive();
    game.interact_focus = true;
    Hands hands;
    in.other_grip = 1.0f;
    CHECK(Has(m.Update(0.0, in, game, hands), Cross));
    // Held on after the focus goes: still held until let go.
    game.interact_focus = false;
    CHECK(Has(m.Update(0.5, in, game, hands), Cross));
    in.other_grip = 0.0f;
    CHECK(!Has(m.Update(0.6, in, game, hands), Cross));
    // Not on the gun, not mid-reload.
    game.interact_focus = true;
    hands.other_on_gun = true;
    in.other_grip = 1.0f;
    CHECK(!Has(m.Update(1.0, in, game, hands), Cross));
    in.other_grip = 0.0f;
    m.Update(1.1, in, game, hands);
    hands.other_on_gun = false;
    hands.other_busy = true;
    in.other_grip = 1.0f;
    const Output out = m.Update(1.2, in, game, hands);
    CHECK(!Has(out, Cross) && !out.other_grip_owned);
    // The gun hand's grip too.
    Mapper g;
    Controls gun;
    gun.gun_grip = 1.0f;
    CHECK(Has(g.Update(0.0, gun, game, {}), Cross));
}

void NothingOutsideAMatch() {
    Mapper m;
    Controls in;
    Hands hands;
    hands.other_slot = 0;
    in.other_grip = 1.0f;
    in.other_trigger = 1.0f;
    const Output out = m.Update(0.0, in, Game{}, hands);
    CHECK(!Has(out, L1) && !Has(out, L2) && !out.other_grip_owned);
}

void PlacesAreMirrored() {
    const BodyPlaces places;
    const Vec3 head{0.0f, 1.6f, 0.0f};
    const Vec3 facing{0.0f, 0.0f, -1.0f};
    const Vec3 left_chest{-0.21f, 1.27f, -0.05f};
    const Vec3 right_chest{0.21f, 1.27f, -0.05f};
    CHECK(places.SlotAt(left_chest, head, facing, true) == 0);
    CHECK(places.SlotAt(right_chest, head, facing, true) == 1);
    CHECK(places.SlotAt(left_chest, head, facing, false) == 1);
    CHECK(places.SlotAt(right_chest, head, facing, false) == 0);
    // The chest magazines in the middle (36 cm below, 8 cm apart) are in neither.
    for (const float x : {-0.10f, -0.08f, 0.0f, 0.08f, 0.10f}) {
        CHECK(places.SlotAt({x, 1.24f, -0.07f}, head, facing, true) == -1);
    }
    // They turn with the body.
    const Vec3 east{1.0f, 0.0f, 0.0f};
    CHECK(places.SlotAt({0.05f, 1.27f, -0.21f}, head, east, true) == 0);
}

void EnteringAPlaceTicks() {
    Mapper m;
    Controls in;
    Hands hands;
    CHECK(!m.Update(0.0, in, Alive(), hands).place_entered);
    hands.other_slot = 0;
    CHECK(m.Update(0.1, in, Alive(), hands).place_entered);
    CHECK(!m.Update(0.2, in, Alive(), hands).place_entered);
    Game underbarrel = Alive();
    underbarrel.underbarrel = true;
    hands.other_slot = -1;
    m.Update(0.3, in, underbarrel, hands);
    hands.other_slot = 0;
    CHECK(!m.Update(0.4, in, underbarrel, hands).place_entered);
}

} // namespace

int FullVrControlsChecks() {
    ButtonsAreFixed();
    StickDownCrouchesOnce();
    StickUpTogglesTheAttachment();
    StickSidewaysTurns();
    MenusKeepTheStick();
    CamerasUseTheStick();
    AHeldIntoTheCamerasWaits();
    KnockedDownStillTurns();
    EquipmentHeldThrownOrCancelled();
    UnderbarrelTakesSlotZero();
    DetonatorByTrigger();
    AfterlifeHoldsL1();
    InteractByGrip();
    NothingOutsideAMatch();
    PlacesAreMirrored();
    EnteringAPlaceTicks();
    if (failures != 0) {
        std::printf("full VR controls: %d checks failed\n", failures);
        return 1;
    }
    std::printf("full VR controls: all checks passed\n");
    return 0;
}
