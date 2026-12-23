// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Core::Vr::FullVr, run by vr_checks.

#include <cmath>
#include <cstdio>

#include "core/vr/full_vr_controls.h"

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
    hands.other_cancel_slot = 0;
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
    // Mid-reload with nothing in the hand, a place on the body still gives its equipment; with a
    // magazine in the hand it does not.
    in.other_grip = 0.0f;
    m.Update(1.3, in, game, hands);
    hands.other_slot = 1;
    in.other_grip = 1.0f;
    CHECK(Has(m.Update(1.4, in, game, hands), L2));
    in.other_grip = 0.0f;
    m.Update(1.5, in, game, hands);
    m.Update(3.0, in, game, hands);
    hands.other_committed = true;
    in.other_grip = 1.0f;
    CHECK(!Has(m.Update(3.1, in, game, hands), L2));
    hands.other_committed = false;
    hands.other_slot = -1;
    in.other_grip = 0.0f;
    m.Update(3.2, in, game, hands);
    // The gun hand's grip too, with the gun hanging.
    Mapper g;
    Controls gun;
    gun.gun_grip = 1.0f;
    Hands slung;
    slung.gun_held = false;
    CHECK(Has(g.Update(0.0, gun, game, slung), Cross));
    CHECK(g.GunHandWhy() == Why::Interact);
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

bool Near(float a, float b, float within = 1e-3f) {
    return std::abs(a - b) <= within;
}

bool Near(const Vec3& a, const Vec3& b, float within = 1e-3f) {
    return Distance(a, b) <= within;
}

// Standing, eyes at 1.70 m, looking ahead (-Z).
const Vec3 Eyes{0.0f, 1.70f, 0.0f};

Body Upright(bool gun_right, float facing = 0.0f) {
    return BodyPlaces::From(Eyes, {}, facing, gun_right);
}

void PlacesAreMirrored() {
    const Body right = Upright(true);
    const Body left = Upright(false);
    // The neck's base, from the operator's eyes.
    CHECK(Near(right.neck, {0.0f, 1.521f, 0.111f}));
    const Vec3 left_chest{-0.15f, 1.40f, -0.02f};
    const Vec3 right_chest{0.15f, 1.40f, -0.02f};
    CHECK(BodyPlaces::SlotAt(left_chest, right) == 0);
    CHECK(BodyPlaces::SlotAt(right_chest, right) == 1);
    CHECK(BodyPlaces::SlotAt(left_chest, left) == 1);
    CHECK(BodyPlaces::SlotAt(right_chest, left) == 0);
    // In front of the face is neither (23 Dec), nor is the gun hand's shoulder.
    CHECK(BodyPlaces::SlotAt({0.0f, 1.60f, -0.10f}, right) == -1);
    CHECK(BodyPlaces::SlotAt(right.At({0.20f, -0.02f, 0.10f}), right) == -1);
    // They turn with the body: facing +X (a quarter turn to the right), slot 0 is to the north.
    const Body east = Upright(true, -1.5707963f);
    CHECK(Near(east.forward, {1.0f, 0.0f, 0.0f}));
    CHECK(BodyPlaces::SlotAt(east.At(BodyPlaces::Slots[0]), east) == 0);
    CHECK(east.At(BodyPlaces::Slots[0]).z - east.neck.z < -0.1f);
    // The pistol at the gun hand's hip, the magazines at the other.
    CHECK(right.At(BodyPlaces::Holster).x > 0.2f && left.At(BodyPlaces::Holster).x < -0.2f);
    CHECK(right.At(BodyPlaces::Magazines).x < -0.2f && left.At(BodyPlaces::Magazines).x > 0.2f);
}

// The owner's rule: equipment slots never overlap the slung rifle, with either gun hand. Measured
// in the room on each mirrored body, from each slot's ball to the rifle's rod and its magazine.
void SlotsClearTheSlungRifle() {
    for (const bool gun_right : {true, false}) {
        const Body body = Upright(gun_right, 0.3f);
        const Vec3 stock = body.At(BodyPlaces::RifleAt(BodyPlaces::RifleStock));
        const Vec3 muzzle = body.At(BodyPlaces::RifleAt(BodyPlaces::RifleMuzzle));
        const Vec3 well = body.At(BodyPlaces::RifleAt(BodyPlaces::RifleWell));
        const Vec3 magazine = body.At(BodyPlaces::RifleMagazineEnd());
        for (int slot = 0; slot < 2; ++slot) {
            const Vec3 at = body.At(BodyPlaces::Slots[slot]);
            const float rod = SegmentDistance(at, stock, muzzle) - BodyPlaces::RifleRadius;
            const float mag = SegmentDistance(at, well, magazine) - BodyPlaces::RifleMagazineRadius;
            const float gap = std::min(rod, mag) - BodyPlaces::SlotRadius;
            CHECK(gap > 0.02f);
            CHECK(Near(gap, BodyPlaces::RifleClearance(BodyPlaces::Slots[slot],
                                                       BodyPlaces::SlotRadius)));
        }
        // 10.6 and 2.2 cm.
        CHECK(Near(BodyPlaces::RifleClearance(BodyPlaces::Slots[0], BodyPlaces::SlotRadius), 0.106f,
                   0.002f));
        CHECK(Near(BodyPlaces::RifleClearance(BodyPlaces::Slots[1], BodyPlaces::SlotRadius), 0.022f,
                   0.002f));
        // Nor the pistol's grab, nor the magazines. (The breastbone's slot and the rifle's grab
        // meet: the gun hand has the nearer one there, never both.)
        for (int slot = 0; slot < 2; ++slot) {
            const Vec3 at = body.At(BodyPlaces::Slots[slot]);
            CHECK(BodyPlaces::GunHandSlotAt(at, body) == slot);
            CHECK(Distance(at, body.At(BodyPlaces::Holster)) >
                  BodyPlaces::SlotRadius + BodyPlaces::HolsterGrab);
            CHECK(Distance(at, body.At(BodyPlaces::Magazines)) >
                  BodyPlaces::SlotRadius + BodyPlaces::MagazinesRadius);
            // (The free hand's wider reach into a slot never meets its reach for shells.)
            CHECK(Distance(at, body.At(BodyPlaces::Magazines)) >
                  BodyPlaces::FreeHandSlotRadius + BodyPlaces::SlotKeep + BodyPlaces::ShellsReach);
            CHECK(!BodyPlaces::GrabAt(at, body));
        }
        const Vec3 grip = body.At(BodyPlaces::RifleAt(0.0f));
        const Vec3 bag = body.At(BodyPlaces::Slots[1]);
        const auto between = [&](float t) { return Plus(Times(grip, 1.0f - t), Times(bag, t)); };
        CHECK(BodyPlaces::GunHandSlotAt(grip, body) == -1 && BodyPlaces::GrabAt(grip, body));
        CHECK(BodyPlaces::GunHandSlotAt(between(0.45f), body) == -1);
        CHECK(BodyPlaces::GunHandSlotAt(between(0.45f), body, 1) == -1);
        CHECK(BodyPlaces::GunHandSlotAt(between(0.55f), body) == 1);
        // The two grabs of the gun hand, the slots and the magazines are apart.
        CHECK(Distance(BodyPlaces::RifleAt(0.0f), BodyPlaces::Holster) > 0.25f);
        CHECK(Distance(BodyPlaces::Slots[0], BodyPlaces::Slots[1]) >
              2.0f * BodyPlaces::SlotRadius);
        CHECK(Distance(BodyPlaces::Magazines, BodyPlaces::Holster) > 0.4f);
    }
}

void SlungPoses() {
    // A turn made from three axes gives them back.
    const Vec3 x{0.0f, 0.0f, -1.0f}, y{0.0f, 1.0f, 0.0f}, z{1.0f, 0.0f, 0.0f};
    const Quat q = FromAxes(x, y, z);
    CHECK(Near(Rotate(q, {1.0f, 0.0f, 0.0f}), x) && Near(Rotate(q, {0.0f, 1.0f, 0.0f}), y) &&
          Near(Rotate(q, {0.0f, 0.0f, 1.0f}), z));
    for (const bool gun_right : {true, false}) {
        const Body body = Upright(gun_right);
        const float free_side = gun_right ? -1.0f : 1.0f;
        const Pose rifle = BodyPlaces::Slung(BodyPlaces::Weapon::Rifle, body);
        const Vec3 muzzle = Rotate(rifle.orientation, {0.0f, 0.0f, -1.0f});
        CHECK(Near(rifle.position, body.At(BodyPlaces::RifleAt(0.0f))));
        CHECK(muzzle.y < -0.4f && muzzle.x * free_side > 0.8f);
        CHECK(Rotate(rifle.orientation, {0.0f, 1.0f, 0.0f}).y > 0.8f);
        const Pose pistol = BodyPlaces::Slung(BodyPlaces::Weapon::Pistol, body);
        CHECK(Near(pistol.position, body.At(BodyPlaces::Holster)));
        CHECK(Rotate(pistol.orientation, {0.0f, 0.0f, -1.0f}).y < -0.95f);
        CHECK(Rotate(pistol.orientation, {0.0f, 1.0f, 0.0f}).z < -0.95f);
        // The rifle hangs in front of the belly, its grip on the gun hand's side.
        CHECK(rifle.position.x * free_side < -0.05f && rifle.position.z < 0.0f);
    }
    // Looking down at the hip moves the eyes, not the neck the places hang from.
    const Quat down{-0.5f, 0.0f, 0.0f, 0.8660254f};
    const Vec3 eyes_down = Plus(Upright(true).neck, Rotate(down, Times(BodyPlaces::EyesToNeck, -1.0f)));
    CHECK(Near(BodyPlaces::From(eyes_down, down, 0.0f, true).neck, Upright(true).neck));
}

void FacingFollowsTheHead() {
    const auto yawed = [](float yaw) {
        return Quat{0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
    };
    Facing facing;
    CHECK(Near(facing.Update(0.0, {}), 0.0f));
    CHECK(Near(HeadYaw(yawed(1.0f)), 1.0f));
    // A glance aside does not turn the body at once...
    CHECK(Near(facing.Update(0.01, yawed(0.4f)), 0.0f, 0.01f));
    // ...a turn further than the lag drags it along...
    CHECK(Near(facing.Update(0.02, yawed(1.5f)), 1.5f - Facing::Lag, 0.02f));
    // ...and it settles on the head's way while the head stays level.
    double t = 0.02;
    for (int i = 0; i < 1200; ++i) {
        t += 1.0 / 60.0;
        facing.Update(t, yawed(1.5f));
    }
    CHECK(Near(facing.Update(t + 0.01, yawed(1.5f)), 1.5f, 0.01f));
    // Looking far down at the body, a little aside, does not turn it.
    const Quat look_down = Product(yawed(1.2f), Quat{-0.6427876f, 0.0f, 0.0f, 0.7660444f});
    CHECK(Near(HeadYaw(look_down), 1.2f));
    for (int i = 0; i < 300; ++i) {
        t += 1.0 / 60.0;
        facing.Update(t, look_down);
    }
    CHECK(Near(facing.Update(t + 0.01, look_down), 1.5f, 0.02f));
}

Game Armed(int weapon) {
    Game game = Alive();
    game.weapons = 2;
    game.weapon = weapon;
    game.pistol = 1;
    return game;
}

void GunStartsSlungAndIsTakenAtItsPlace() {
    for (const bool gun_right : {true, false}) {
        GunHold hold;
        const Body body = Upright(gun_right);
        const Vec3 rifle_grip = body.At(BodyPlaces::RifleAt(0.0f));
        const Vec3 away = body.At({0.5f, 0.0f, 0.4f});
        Game game = Armed(0);
        auto r = hold.Update(0.0, 0.0f, away, body, game);
        CHECK(!r.held && r.blend == 0.0f && r.gun_free && r.hangs == GunHold::Weapon::Rifle);
        // A squeeze away from it holds nothing (and leaves the hand free to interact).
        r = hold.Update(0.1, 1.0f, away, body, game);
        CHECK(!r.held && r.gun_free);
        hold.Update(0.2, 0.0f, away, body, game);
        // At the rifle's grip, before the squeeze: a tick, and no interacting there.
        r = hold.Update(0.3, 0.0f, rifle_grip, body, game);
        CHECK(r.place_entered && !r.gun_free && !r.held);
        // 12 cm off the grip still takes it.
        r = hold.Update(0.4, 1.0f, Plus(rifle_grip, {0.0f, 0.12f, 0.0f}), body, game);
        CHECK(r.held && r.grabbed && !r.gun_free && !r.triangle);
        r = hold.Update(0.6, 1.0f, away, body, game);
        CHECK(r.held && r.blend == 1.0f);
        // The grip eases off to half, or slips for a moment with the hand out of sight: held.
        r = hold.Update(0.65, 0.45f, away, body, game);
        CHECK(r.held);
        r = hold.Update(0.7, 0.0f, std::nullopt, body, game);
        CHECK(r.held);
        r = hold.Update(0.8, 1.0f, away, body, game);
        CHECK(r.held && r.blend == 1.0f);
        // Let go for good: back where it hangs, over a quarter of a second.
        hold.Update(1.0, 0.1f, away, body, game);
        r = hold.Update(1.3, 0.1f, away, body, game);
        CHECK(!r.held && r.let_go && r.blend > 0.0f);
        r = hold.Update(1.4, 0.1f, away, body, game);
        r = hold.Update(1.5, 0.1f, away, body, game);
        r = hold.Update(1.6, 0.1f, away, body, game);
        CHECK(r.blend == 0.0f);
        // A squeeze already held when the hand comes to the gun is not a grab.
        hold.Update(2.0, 1.0f, away, body, game);
        CHECK(!hold.Update(2.1, 1.0f, rifle_grip, body, game).held);
        hold.Update(2.2, 0.0f, rifle_grip, body, game);
        CHECK(hold.Update(2.3, 1.0f, rifle_grip, body, game).held);
        // A new character: slung again.
        game.life = 1;
        r = hold.Update(2.4, 1.0f, rifle_grip, body, game);
        CHECK(!r.held && r.blend == 0.0f);
        // Outside a match nothing is taken.
        hold.Update(2.5, 0.0f, rifle_grip, body, Game{});
        CHECK(!hold.Update(2.6, 1.0f, rifle_grip, body, Game{}).held);
    }
}

void WeaponsAreSwappedAtTheirPlaces() {
    for (const bool gun_right : {true, false}) {
        GunHold hold;
        const Body body = Upright(gun_right);
        const Vec3 holster = body.At(BodyPlaces::Holster);
        const Vec3 rifle_grip = body.At(BodyPlaces::RifleAt(0.0f));
        Game game = Armed(0);
        hold.Update(0.0, 0.0f, holster, body, game);
        // The rifle is equipped: a squeeze at the holster asks the game for the next weapon once.
        auto r = hold.Update(0.1, 1.0f, holster, body, game);
        CHECK(r.triangle && !r.held && hold.Swapping());
        r = hold.Update(0.2, 1.0f, holster, body, game);
        CHECK(!r.held);
        int presses = 0;
        double t = 0.2;
        bool was = r.triangle;
        // A guest waits for the server: no second press meanwhile.
        for (int i = 0; i < 60; ++i) {
            t += 1.0 / 60.0;
            r = hold.Update(t, 1.0f, holster, body, game);
            presses += r.triangle && !was ? 1 : 0;
            was = r.triangle;
        }
        CHECK(presses == 0 && !r.held);
        game.weapon = 1;
        r = hold.Update(t + 0.02, 1.0f, holster, body, game);
        CHECK(r.held && r.grabbed && r.hangs == GunHold::Weapon::Pistol && !hold.Swapping());
        // Let go, the pistol hangs at the holster; the rifle is taken at the chest the same way.
        for (int i = 1; i <= 30; ++i) {
            r = hold.Update(t + 0.02 + i * 0.02, 0.0f, holster, body, game);
        }
        CHECK(!r.held);
        t += 1.0;
        hold.Update(t, 0.0f, rifle_grip, body, game);
        r = hold.Update(t + 0.02, 1.0f, rifle_grip, body, game);
        CHECK(r.triangle && !r.held);
        // Let go before the game swaps: the swap still goes through, the gun stays slung.
        r = hold.Update(t + 0.1, 0.0f, rifle_grip, body, game);
        game.weapon = 0;
        r = hold.Update(t + 0.2, 0.0f, rifle_grip, body, game);
        CHECK(!r.held && !hold.Swapping() && r.hangs == GunHold::Weapon::Rifle);
        // A swap the game never makes is given up, and only one press was made.
        t += 1.0;
        hold.Update(t, 0.0f, holster, body, game);
        r = hold.Update(t + 0.02, 1.0f, holster, body, game);
        CHECK(r.triangle);
        r = hold.Update(t + 0.02 + GunHold::SwapWait + 0.1, 1.0f, holster, body, game);
        CHECK(!r.held && !r.triangle && !hold.Swapping());
        // Never while equipment shows its arc or ghost (Triangle would cancel it).
        hold.Update(t + 3.0, 0.0f, holster, body, game);
        game.previewing = true;
        r = hold.Update(t + 3.1, 1.0f, holster, body, game);
        CHECK(!r.triangle && !hold.Swapping());
        // Nor without a known pistol.
        game.previewing = false;
        game.pistol = -1;
        hold.Update(t + 3.2, 0.0f, holster, body, game);
        CHECK(!hold.Update(t + 3.3, 1.0f, holster, body, game).triangle);
    }
}

void TriggerOnlyWithTheGunHeld() {
    Mapper m;
    Controls in;
    in.gun_trigger = 1.0f;
    Hands hands;
    hands.gun_held = false;
    CHECK(m.Update(0.0, in, Alive(), hands).r2 == 0.0f);
    hands.gun_held = true;
    CHECK(m.Update(0.1, in, Alive(), hands).r2 == 1.0f);
    // The gun hand at its gun does not interact with its squeeze.
    Game game = Alive();
    game.interact_focus = true;
    hands.gun_free = false;
    in.gun_grip = 1.0f;
    CHECK(!Has(m.Update(0.2, in, game, hands), Cross));
}

void SlotsHoldTheHandALittleFurther() {
    const Body body = Upright(true);
    const Vec3 centre = body.At(BodyPlaces::Slots[0]);
    const Vec3 out{0.0f, 0.0f, -1.0f};
    const Vec3 edge = Plus(centre, Times(out, BodyPlaces::SlotRadius + 0.02f));
    CHECK(BodyPlaces::SlotAt(edge, body) == -1);
    CHECK(BodyPlaces::SlotAt(edge, body, 0) == 0);
    CHECK(BodyPlaces::SlotAt(Plus(centre, Times(out, BodyPlaces::SlotRadius + 0.05f)), body, 0) ==
          -1);
    const auto [slot, distance] = BodyPlaces::NearestSlot(edge, body);
    CHECK(slot == 0 && Near(distance, BodyPlaces::SlotRadius + 0.02f));
}

// The owner's case (21 Dec): the rifle stays in the gun hand, the free hand takes and throws
// equipment from both places, with something to interact with in focus all the while.
void FreeHandTakesEquipmentWithTheRifleHeld() {
    Mapper m;
    Controls in;
    Game game = Alive();
    game.interact_focus = true;
    Hands hands;
    hands.gun_held = true;
    in.gun_grip = 1.0f;
    in.gun_trigger = 1.0f;
    for (int slot = 0; slot < 2; ++slot) {
        const double t = slot * 10.0;
        hands.other_slot = slot;
        in.other_grip = 1.0f;
        Output out = m.Update(t, in, game, hands);
        CHECK(Has(out, slot == 0 ? L1 : L2) && !Has(out, Cross) && out.other_grip_owned);
        CHECK(m.OtherWhy() == Why::Place && out.r2 == 1.0f && !out.equipment_in_gun_hand);
        hands.other_slot = -1;
        game.previewing = true;
        CHECK(Has(m.Update(t + 1.0, in, game, hands), slot == 0 ? L1 : L2));
        in.other_grip = 0.0f;
        out = m.Update(t + 1.1, in, game, hands);
        CHECK(!Has(out, L1) && !Has(out, L2) && !Has(out, Triangle) && out.r2 == 1.0f);
        game.previewing = false;
    }
    // A detonator in slot 1 with the rifle held: grabbed, set off by the free hand's trigger.
    game.detonator_slot = 1;
    hands.other_slot = 1;
    in.other_grip = 1.0f;
    m.Update(30.0, in, game, hands);
    CHECK(m.OtherHold() == Mapper::Hold::Detonator && m.OtherWhy() == Why::Detonator);
    in.other_trigger = 1.0f;
    const Output out = m.Update(30.1, in, game, hands);
    CHECK(Has(out, L2) && out.r2 == 1.0f);
}

void MagazineBeforeInteract() {
    Mapper m;
    Controls in;
    Game game = Alive();
    game.interact_focus = true;
    Hands hands;
    // The hand on the magazine, not counted as on the gun: still the reload's, never a Cross.
    hands.other_magazine_distance = 0.05f;
    hands.other_front_distance = 0.10f;
    in.other_grip = 1.0f;
    Output out = m.Update(0.0, in, game, hands);
    CHECK(!out.front_grip && !Has(out, Cross) && !out.other_grip_owned);
    CHECK(m.OtherWhy() == Why::Magazine);
    // Away from it, or with the gun hanging, the squeeze interacts as before.
    for (const bool held : {true, false}) {
        in.other_grip = 0.0f;
        m.Update(1.0, in, game, hands);
        hands.gun_held = held;
        hands.other_magazine_distance = held ? 0.30f : 0.05f;
        hands.other_front_distance = 1e9f;
        in.other_grip = 1.0f;
        CHECK(Has(m.Update(2.0, in, game, hands), Cross));
    }
}

void FrontGripLocksOnADoubleSqueeze() {
    for (const bool lock : {false, true}) {
        Mapper m;
        m.SetGripLock(lock);
        Controls in;
        const Game game = Alive();
        Hands hands;
        hands.other_front_distance = 0.05f;
        const auto squeeze = [&](double now, float grip) {
            in.other_grip = grip;
            return m.Update(now, in, game, hands);
        };
        // Two slow squeezes never lock it.
        squeeze(0.0, 1.0f);
        CHECK(!squeeze(0.2, 0.0f).front_grip);
        squeeze(1.0, 1.0f);
        CHECK(!squeeze(1.1, 0.0f).front_grip);
        // Two quick ones do, with the option on.
        squeeze(1.3, 1.0f);
        CHECK(m.FrontGripLocked() == lock);
        Output out = squeeze(1.5, 0.0f);
        CHECK(out.front_grip == lock && out.other_grip_owned == lock);
        CHECK(squeeze(5.0, 0.0f).front_grip == lock);
        // One squeeze lets go.
        squeeze(6.0, 1.0f);
        CHECK(!m.FrontGripLocked());
        CHECK(!squeeze(6.2, 0.0f).front_grip);
        // So does taking the hand away, and letting go of the gun.
        for (const bool away : {true, false}) {
            const double t = away ? 10.0 : 20.0;
            squeeze(t, 1.0f);
            squeeze(t + 0.1, 0.0f);
            squeeze(t + 0.2, 1.0f);
            CHECK(squeeze(t + 0.3, 0.0f).front_grip == lock);
            (away ? hands.other_front_distance : hands.other_magazine_distance) =
                away ? 0.5f : 1e9f;
            hands.gun_held = away;
            CHECK(!squeeze(t + 0.4, 0.0f).front_grip && !m.FrontGripLocked());
            hands.other_front_distance = 0.05f;
            hands.gun_held = true;
            CHECK(!squeeze(t + 0.5, 0.0f).front_grip);
        }
    }
}

void FrontGripBeforeInteract() {
    Mapper m;
    Controls in;
    Game game = Alive();
    game.interact_focus = true;
    Hands hands;
    hands.other_front_distance = 0.08f;
    in.other_grip = 1.0f;
    Output out = m.Update(0.0, in, game, hands);
    CHECK(out.front_grip && out.front_taken && !Has(out, Cross) && out.other_grip_owned);
    CHECK(m.OtherWhy() == Why::FrontGrip);
    // Kept while squeezed as the hand slides along, let go past FrontKeep or when let go.
    hands.other_front_distance = 0.25f;
    out = m.Update(0.1, in, game, hands);
    CHECK(out.front_grip && !out.front_taken);
    hands.other_front_distance = 0.35f;
    out = m.Update(0.2, in, game, hands);
    CHECK(!out.front_grip && out.front_let_go);
    in.other_grip = 0.0f;
    m.Update(0.3, in, game, hands);
    hands.other_front_distance = 0.05f;
    in.other_grip = 1.0f;
    CHECK(m.Update(0.4, in, game, hands).front_grip);
    in.other_grip = 0.0f;
    out = m.Update(0.5, in, game, hands);
    CHECK(!out.front_grip && out.front_let_go);
    // Letting the gun go lets go of its front grip.
    in.other_grip = 1.0f;
    CHECK(m.Update(0.6, in, game, hands).front_grip);
    hands.gun_held = false;
    CHECK(!m.Update(0.7, in, game, hands).front_grip);
    // By the magazine it is the reload's; in a place, the place's.
    in.other_grip = 0.0f;
    hands.gun_held = true;
    m.Update(0.8, in, game, hands);
    hands.other_magazine_distance = 0.03f;
    hands.other_on_gun = true;
    in.other_grip = 1.0f;
    out = m.Update(0.9, in, game, hands);
    CHECK(!out.front_grip && !Has(out, Cross) && m.OtherWhy() == Why::Magazine);
    in.other_grip = 0.0f;
    m.Update(1.0, in, game, hands);
    hands.other_magazine_distance = 1e9f;
    hands.other_slot = 0;
    in.other_grip = 1.0f;
    out = m.Update(1.1, in, game, hands);
    CHECK(!out.front_grip && Has(out, L1));
    // The underbarrel fires from the front grip.
    in.other_grip = 0.0f;
    m.Update(1.2, in, game, hands);
    hands.other_slot = -1;
    game.underbarrel = true;
    in.other_grip = 1.0f;
    m.Update(1.3, in, game, hands);
    in.other_trigger = 1.0f;
    CHECK(Has(m.Update(1.4, in, game, hands), L1));
}

void GunHandTakesEquipmentWhileSlung() {
    Mapper m;
    Controls in;
    Game game = Alive();
    Hands hands;
    hands.gun_held = false;
    hands.gun_free = false;
    hands.gun_slot = 1;
    Output out = m.Update(0.0, in, game, hands);
    CHECK(out.gun_place_entered && !out.place_entered);
    in.gun_grip = 1.0f;
    out = m.Update(0.1, in, game, hands);
    CHECK(Has(out, L2) && out.equipment_in_gun_hand && m.GunHandWhy() == Why::Place);
    CHECK(m.HeldSlot() == 1 && out.r2 == 0.0f);
    // The free hand cannot take one meanwhile.
    hands.other_slot = 0;
    in.other_grip = 1.0f;
    out = m.Update(0.2, in, game, hands);
    CHECK(!Has(out, L1) && m.OtherWhy() == Why::OtherHandHasEquipment);
    // Let go away from the place: thrown.
    hands.gun_slot = -1;
    in.gun_grip = 0.0f;
    out = m.Update(0.3, in, game, hands);
    CHECK(!Has(out, L2) && !out.equipment_in_gun_hand);
    // With the gun in the hand, its grip takes nothing.
    in.other_grip = 0.0f;
    hands.other_slot = -1;
    m.Update(0.4, in, game, hands);
    hands.gun_held = true;
    hands.gun_slot = 1;
    in.gun_grip = 1.0f;
    out = m.Update(0.5, in, game, hands);
    CHECK(!Has(out, L2) && m.GunHandWhy() == Why::GunInHand && !out.gun_place_entered);
    // Each hand in turn, with the gun hanging.
    in.gun_grip = 0.0f;
    hands.gun_held = false;
    hands.gun_slot = -1;
    m.Update(0.6, in, game, hands);
    hands.other_slot = 1;
    in.other_grip = 1.0f;
    CHECK(Has(m.Update(0.7, in, game, hands), L2));
}

void WhyANothingSqueeze() {
    Mapper m;
    Controls in;
    in.other_grip = 1.0f;
    // Nothing in focus: the grip interacts all the same.
    CHECK(Has(m.Update(0.0, in, Alive(), {}), Cross));
    CHECK(m.OtherWhy() == Why::NothingToInteract);
    Hands busy;
    busy.other_busy = true;
    in.other_grip = 0.0f;
    m.Update(0.1, in, Alive(), busy);
    in.other_grip = 1.0f;
    m.Update(0.2, in, Alive(), busy);
    CHECK(m.OtherWhy() == Why::Reload);
}

void FrontGripStretch() {
    const Vec3 hand{0.0f, 1.2f, 0.0f};
    const Vec3 barrel{0.0f, 0.0f, -1.0f};
    CHECK(Near(FrontGrip::Distance({0.0f, 1.2f, -0.30f}, hand, barrel, false), 0.0f));
    CHECK(Near(FrontGrip::Distance({0.0f, 1.1f, -0.30f}, hand, barrel, false), 0.1f));
    // Not at the gun hand itself on a rifle; there on a pistol.
    CHECK(FrontGrip::Distance(hand, hand, barrel, false) > Mapper::FrontTake);
    CHECK(FrontGrip::Distance({0.0f, 1.13f, -0.02f}, hand, barrel, true) <= Mapper::FrontTake);
}

// A left gun hand is the right one's mirror image: each input of the other controller takes the
// role its twin had, the sticks swap (the free hand's walks), and the mode then presses the same
// buttons for the same roles.
void HandsSwapForALeftGunHand() {
    Headset right_handed;
    right_handed.a = true;
    right_handed.y = true;
    right_handed.right_grip = 0.9f;
    right_handed.left_grip = 0.2f;
    right_handed.right_trigger = 0.7f;
    right_handed.left_trigger = 0.1f;
    right_handed.left_stick_click = true;
    right_handed.menu = true;
    right_handed.left_x = 0.3f;
    right_handed.left_y = 0.6f;
    right_handed.right_x = -0.8f;
    right_handed.right_y = 0.0f;
    // The same hands in a mirror: A and X, B and Y, left and right swapped.
    Headset left_handed;
    left_handed.x = true;
    left_handed.b = true;
    left_handed.left_grip = 0.9f;
    left_handed.right_grip = 0.2f;
    left_handed.left_trigger = 0.7f;
    left_handed.right_trigger = 0.1f;
    left_handed.right_stick_click = true;
    left_handed.menu = true;
    left_handed.right_x = 0.3f;
    left_handed.right_y = 0.6f;
    left_handed.left_x = -0.8f;
    left_handed.left_y = 0.0f;
    const ByHand r = ToHands(right_handed, true);
    const ByHand l = ToHands(left_handed, false);
    for (const ByHand* h : {&r, &l}) {
        const Controls& c = h->controls;
        CHECK(c.gun_lower && !c.gun_upper && !c.other_lower && c.other_upper);
        CHECK(c.gun_grip == 0.9f && c.other_grip == 0.2f);
        CHECK(c.gun_trigger == 0.7f && c.other_trigger == 0.1f);
        CHECK(c.left_stick_click && !c.right_stick_click && h->walk_click && c.menu);
        CHECK(h->walk_x == 0.3f && h->walk_y == 0.6f);
        CHECK(c.stick_x == -0.8f && c.stick_y == 0.0f);
    }
    // So the mode presses the same: Cross (A, or X), Triangle (Y, or B), L3, fire.
    for (const ByHand* h : {&r, &l}) {
        Mapper m;
        const Output out = m.Update(0.0, h->controls, Alive(), {});
        CHECK(out.buttons == (Cross | Triangle | L3 | Options));
        CHECK(out.r2 == 0.7f && out.stick_x == -0.8f);
    }
    // A left gun hand's X is never R1, its A never Cross.
    Headset only_a;
    only_a.a = true;
    CHECK(ToHands(only_a, false).controls.other_lower && !ToHands(only_a, false).controls.gun_lower);
    // The turning stick's directions are not mirrored: pushed left it turns left with either hand.
    Headset left_push;
    left_push.left_x = -0.9f;
    CHECK(ToHands(left_push, false).controls.stick_x == -0.9f && ToHands(left_push, false).walk_x == 0.0f);
    // Each hand's drawn grip follows its own controller: the gun hand's grip is the left one.
    Squeeze gun_hand, free_hand;
    const ByHand squeezed = ToHands(left_handed, false);
    CHECK(gun_hand.Update(squeezed.controls.gun_grip) && !free_hand.Update(squeezed.controls.other_grip));
}

// Every place of a left gun hand is where the right gun hand's is, seen in a mirror (left and right
// swapped), and a weapon hangs there turned as the mirrored hand would hold it: its muzzle and its
// top mirrored, its turn a proper turn (no mirrored gun model is asked of the game).
void LeftPlacesAreTheMirrorImage() {
    const auto mirrored = [](const Vec3& v) { return Vec3{-v.x, v.y, v.z}; };
    const Body right = Upright(true);
    const Body left = Upright(false);
    for (const Vec3& place :
         {BodyPlaces::Slots[0], BodyPlaces::Slots[1], BodyPlaces::Holster, BodyPlaces::Magazines,
          BodyPlaces::RifleAt(0.0f), BodyPlaces::RifleAt(BodyPlaces::RifleMuzzle),
          BodyPlaces::RifleMagazineEnd()}) {
        CHECK(Near(left.At(place), mirrored(right.At(place))));
    }
    for (const auto weapon : {BodyPlaces::Weapon::Rifle, BodyPlaces::Weapon::Pistol}) {
        const Pose r = BodyPlaces::Slung(weapon, right);
        const Pose l = BodyPlaces::Slung(weapon, left);
        CHECK(Near(l.position, mirrored(r.position)));
        CHECK(Near(Rotate(l.orientation, {0.0f, 0.0f, -1.0f}),
                   mirrored(Rotate(r.orientation, {0.0f, 0.0f, -1.0f}))));
        CHECK(Near(Rotate(l.orientation, {0.0f, 1.0f, 0.0f}),
                   mirrored(Rotate(r.orientation, {0.0f, 1.0f, 0.0f}))));
        // A proper turn: its own side follows from its top and muzzle.
        const Vec3 side = Rotate(l.orientation, {1.0f, 0.0f, 0.0f});
        CHECK(Near(side, CrossProduct(Rotate(l.orientation, {0.0f, 1.0f, 0.0f}),
                                      Rotate(l.orientation, {0.0f, 0.0f, 1.0f}))));
    }
    // The slot nearer each hand is the same slot number on the mirrored body.
    const Vec3 hand{0.17f, 1.44f, -0.05f};
    CHECK(BodyPlaces::SlotAt(hand, right) == BodyPlaces::SlotAt(mirrored(hand), left));
    CHECK(BodyPlaces::GrabAt(right.At(BodyPlaces::Holster), right) ==
          BodyPlaces::GrabAt(mirrored(right.At(BodyPlaces::Holster)), left));
}

void SchemeOnlyInAMatch() {
    CHECK(!SchemeApplies(Game{}));
    CHECK(SchemeApplies(Alive()));
    Game dead;
    dead.death_cam = true;
    CHECK(SchemeApplies(dead));
    // Reset forgets a held item: nothing stays pressed when the scheme comes back.
    Mapper m;
    Controls in;
    Hands hands;
    hands.other_slot = 0;
    in.other_grip = 1.0f;
    CHECK(Has(m.Update(0.0, in, Alive(), hands), L1));
    m.Reset();
    in.other_grip = 0.0f;
    hands.other_slot = -1;
    CHECK(!Has(m.Update(1.0, in, Alive(), hands), L1) && m.OtherHold() == Mapper::Hold::None);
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

void AlignTurnTakesForwardAndUp() {
    const auto unit = [](Vec3 v) { return Times(v, 1.0f / std::sqrt(Dot(v, v))); };
    const auto near = [](Vec3 a, Vec3 b) { return Distance(a, b) < 1e-4f; };
    const Vec3 own_forward{2.0f, 0.0f, 0.3f}, own_up{0.1f, 0.0f, 1.0f};
    const Vec3 forward{0.0f, -3.0f, 0.0f}, up{1.0f, 0.4f, 0.2f};
    const Quat q = AlignTurn(own_forward, own_up, forward, up);
    CHECK(near(Core::Vr::Rotate(q, unit(own_forward)), unit(forward)));
    const Vec3 own_top = unit(Minus(own_up, Times(unit(own_forward), Dot(own_up, unit(own_forward)))));
    const Vec3 top = unit(Minus(up, Times(unit(forward), Dot(up, unit(forward)))));
    CHECK(near(Core::Vr::Rotate(q, own_top), top));
    const Quat same = AlignTurn(own_forward, own_up, own_forward, own_up);
    CHECK(std::abs(same.w) > 0.99999f);
}

void SqueezeClosesAndOpensWithGive() {
    Squeeze s;
    CHECK(!s.Update(0.0f));
    CHECK(!s.Update(0.5f));
    CHECK(s.Update(0.6f));
    CHECK(s.Update(0.4f));
    CHECK(!s.Update(0.3f));
    CHECK(!s.Update(0.5f));
    CHECK(s.Update(1.0f));
}

// A free arm reaches as far on the female body (DefaultMeshArmLength 56) as on the male one (58,
// left as it is); a longer arm is never shortened, and nothing sensible is not a body's length.
void ArmsReachAsFarOnEveryBody() {
    CHECK(Near(ArmReach(58.0f), 1.0f));
    CHECK(Near(ArmReach(56.0f), 58.0f / 56.0f));
    CHECK(Near(ArmReach(56.0f) * 57.9f, 60.0f, 0.1f));
    CHECK(Near(ArmReach(70.0f), 1.0f));
    CHECK(Near(ArmReach(40.0f), 1.1f));
    CHECK(Near(ArmReach(0.0f), 1.0f));
    CHECK(Near(ArmReach(-56.0f), 1.0f));
    CHECK(Near(ArmReach(std::nanf("")), 1.0f));
}

} // namespace

int FullVrControlsChecks() {
    AlignTurnTakesForwardAndUp();
    SqueezeClosesAndOpensWithGive();
    ArmsReachAsFarOnEveryBody();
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
    SlotsClearTheSlungRifle();
    SlungPoses();
    FacingFollowsTheHead();
    GunStartsSlungAndIsTakenAtItsPlace();
    WeaponsAreSwappedAtTheirPlaces();
    TriggerOnlyWithTheGunHeld();
    SchemeOnlyInAMatch();
    SlotsHoldTheHandALittleFurther();
    FreeHandTakesEquipmentWithTheRifleHeld();
    FrontGripBeforeInteract();
    MagazineBeforeInteract();
    FrontGripLocksOnADoubleSqueeze();
    GunHandTakesEquipmentWhileSlung();
    WhyANothingSqueeze();
    FrontGripStretch();
    HandsSwapForALeftGunHand();
    LeftPlacesAreTheMirrorImage();
    if (failures != 0) {
        std::printf("full VR controls: %d checks failed\n", failures);
        return 1;
    }
    std::printf("full VR controls: all checks passed\n");
    return 0;
}
