// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/vr/vr_runtime.h"

namespace Core::Vr {

/// The full VR mode's controls (the launcher's VR controls switch, SHADPS4_VR_FULL_MODE=1): a fixed
/// scheme in place of the button map. Hands do the actions and buttons do little: the free hand's
/// grip takes equipment from places on the body, interacts and holds the detonator; the right stick
/// crouches and toggles the weapon's attachment; in the death cam and Eagle Eye it switches cameras.
/// Pure: what the controllers, the game and the hands' places say in, the game's buttons out.
namespace FullVr {

/// The gamepad's buttons as this layer gives them (the host turns them into its own).
enum Button : std::uint32_t {
    Cross = 1u << 0,
    Circle = 1u << 1,
    Square = 1u << 2,
    Triangle = 1u << 3,
    L1 = 1u << 4,
    R1 = 1u << 5,
    L2 = 1u << 6,
    L3 = 1u << 7,
    R3 = 1u << 8,
    Options = 1u << 9,
    Up = 1u << 10,
    Down = 1u << 11,
    Left = 1u << 12,
    Right = 1u << 13,
};

enum class Dir { None, Up, Down, Left, Right };

inline std::uint32_t DpadButton(Dir dir) {
    switch (dir) {
    case Dir::Up:
        return Up;
    case Dir::Down:
        return Down;
    case Dir::Left:
        return Left;
    case Dir::Right:
        return Right;
    default:
        return 0;
    }
}

/// The controllers, by the hand that holds the gun and the other one (the "gun hand" is the
/// emulator's pad hand: right unless set to the left, and then every button is mirrored).
struct Controls {
    bool gun_lower{};   // A for a right gun hand, X for a left one
    bool gun_upper{};   // B, or Y
    bool other_lower{}; // X, or A
    bool other_upper{}; // Y, or B
    float gun_grip{};
    float other_grip{};
    float gun_trigger{};
    float other_trigger{};
    /// The walking stick's click (L3): the left stick's, the right one's for a left gun hand.
    bool left_stick_click{};
    /// The turning stick's click (R3): the right stick's, or the left one's.
    bool right_stick_click{};
    bool menu{};
    /// The turning stick (the right one, the left one for a left gun hand; its directions are not
    /// mirrored): -1 left to 1 right, 1 pushed away.
    float stick_x{};
    float stick_y{};
};

/// The two controllers as the headset has them, before the hands are given their roles.
struct Headset {
    bool a{}, b{}, x{}, y{};
    float left_grip{}, right_grip{}, left_trigger{}, right_trigger{};
    bool left_stick_click{}, right_stick_click{}, menu{};
    float left_x{}, left_y{}, right_x{}, right_y{};
};

/// The headset's controllers by the hand that holds the gun, and the stick that walks (in a match
/// with the mode's controls). A right gun hand: A Cross, B the magazine release, X R1, Y Triangle,
/// the right trigger fires, the right grip holds the gun; the left stick walks and its click runs,
/// the right stick turns. A left gun hand is its mirror image: X and Y are the gun hand's, A and B
/// the free hand's, the left trigger and grip are the gun's, the right stick walks and the left one
/// turns (the player's free hand moves, as in the other hand's case).
struct ByHand {
    Controls controls;
    float walk_x{};
    float walk_y{};
    bool walk_click{};
};
inline ByHand ToHands(const Headset& h, bool right_gun) {
    ByHand out;
    Controls& c = out.controls;
    c.gun_lower = right_gun ? h.a : h.x;
    c.gun_upper = right_gun ? h.b : h.y;
    c.other_lower = right_gun ? h.x : h.a;
    c.other_upper = right_gun ? h.y : h.b;
    c.gun_grip = right_gun ? h.right_grip : h.left_grip;
    c.other_grip = right_gun ? h.left_grip : h.right_grip;
    c.gun_trigger = right_gun ? h.right_trigger : h.left_trigger;
    c.other_trigger = right_gun ? h.left_trigger : h.right_trigger;
    c.left_stick_click = right_gun ? h.left_stick_click : h.right_stick_click;
    c.right_stick_click = right_gun ? h.right_stick_click : h.left_stick_click;
    c.menu = h.menu;
    c.stick_x = right_gun ? h.right_x : h.left_x;
    c.stick_y = right_gun ? h.right_y : h.left_y;
    out.walk_x = right_gun ? h.left_x : h.right_x;
    out.walk_y = right_gun ? h.left_y : h.right_y;
    out.walk_click = c.left_stick_click;
    return out;
}

/// What the game says this frame (read from the player's own character and controller).
struct Game {
    /// The player's own character is known and alive: the mode's in-match controls apply.
    bool in_match{};
    /// No character, watching the others (the controller's death cam).
    bool death_cam{};
    /// Hacked into a camera (Eagle Eye perk), alive.
    bool eagle_eye{};
    /// The game shows its throw arc or placement ghost.
    bool previewing{};
    /// The slot whose placed C4 waits to be set off, -1 for none.
    int detonator_slot{-1};
    /// The gun in hand has an underbarrel weapon: the game gives L1 to it, not to slot 0.
    bool underbarrel{};
    /// One of the character's interact components has something in focus.
    bool interact_focus{};
    /// The pause menu is open over the match: it takes the classic bindings, as every menu does.
    bool menu_open{};
    /// The d-pad direction that toggles the gun's attachment.
    Dir utility{Dir::Up};
    /// The character's weapons, the equipped one and the pistol among them (-1: not known).
    int weapons{};
    int weapon{-1};
    int pistol{-1};
    /// Counts the player's characters: each new one (a spawn, a new map) starts with the gun slung.
    unsigned life{};
};

/// The scheme is the mode's in a match and in the death cam. Elsewhere (menus, the lobby, the
/// loadout, loading) the classic bindings and the d-pad shift play, exactly as with the mode off.
inline bool SchemeApplies(const Game& game) {
    return (game.in_match || game.death_cam) && !game.menu_open;
}

/// Where the hands are this frame.
struct Hands {
    /// The equipment slot whose place on the body the free hand is in, -1 for none.
    int other_slot{-1};
    /// The slot the free hand is in by the places' own size (its reach to take is wider): only
    /// let go there is equipment put back, so that it can be placed or thrown close to the chest.
    int other_cancel_slot{-1};
    /// The same for the gun hand, while the gun hangs (it can take equipment then too).
    int gun_slot{-1};
    /// The free hand is on the gun (its front grip, or right by it).
    bool other_on_gun{};
    /// How far the free hand is from where the gun in the hand is held with the other hand (its
    /// handguard, see FrontGrip), metres: a squeeze within Mapper::FrontTake takes the front grip.
    float other_front_distance{1e9f};
    /// How far the free hand is from the middle of the gun's magazine, metres: nearer it than the
    /// front grip, the squeeze is the reload's (a magazine pulled out by hand).
    float other_magazine_distance{1e9f};
    /// The manual reload has the free hand (a magazine out of the gun or in the hand, or the hand
    /// at the charging handle while a rack is wanted).
    bool other_busy{};
    /// The free hand holds a magazine or the gun's charging handle: it takes nothing from a place
    /// on the body. (Busy without that, the magazine out of the gun, equipment can still be taken.)
    bool other_committed{};
    /// The gun hand may interact (no gun in it, and away from where the guns hang).
    bool gun_free{true};
    /// The gun is in the gun hand: the trigger fires only then (see GunHold).
    bool gun_held{true};
};

struct Output {
    std::uint32_t buttons{};
    /// The fire trigger, 0 to 1.
    float r2{};
    /// The right stick as the game is to see it (0 is the middle).
    float stick_x{};
    float stick_y{};
    /// The free hand's squeeze is this layer's: the manual reload is not to see it.
    bool other_grip_owned{};
    /// The free hand has just come into a usable place on the body (a tick in that hand).
    bool place_entered{};
    /// The same for the gun hand.
    bool gun_place_entered{};
    /// The free hand holds the gun's front grip (taken this update: `front_taken`, let go:
    /// `front_let_go`).
    bool front_grip{};
    bool front_taken{};
    bool front_let_go{};
    /// The hand that holds equipment out (or the detonator) is the gun hand.
    bool equipment_in_gun_hand{};
    /// A fresh squeeze of that hand this update (see Mapper::OtherWhy, GunHandWhy).
    bool other_pressed{};
    bool gun_pressed{};
};

/// Why a squeeze went where it went, for the log: one per fresh squeeze of either hand.
enum class Why {
    None,
    NotInMatch,
    Reload,
    Place,
    Underbarrel,
    Detonator,
    OtherHandHasEquipment,
    FrontGrip,
    Interact,
    NothingToInteract,
    OnTheGun,
    Magazine,
    GunInHand,
    Weapon,
    Afterlife,
};

inline const char* WhyText(Why why) {
    switch (why) {
    case Why::NotInMatch:
        return "not in a match";
    case Why::Reload:
        return "the reload has the hand";
    case Why::Place:
        return "in an equipment place";
    case Why::Underbarrel:
        return "slot 0 is the underbarrel's";
    case Why::Detonator:
        return "the slot holds the detonator";
    case Why::OtherHandHasEquipment:
        return "the other hand holds equipment";
    case Why::FrontGrip:
        return "on the gun's front grip";
    case Why::Interact:
        return "something to interact with";
    case Why::NothingToInteract:
        return "nothing else there, nothing in focus: interact all the same";
    case Why::OnTheGun:
        return "by the gun, not at its front grip";
    case Why::Magazine:
        return "by the gun's magazine (the reload's)";
    case Why::Weapon:
        return "at a weapon (the gun hold's)";
    case Why::GunInHand:
        return "the grip holds the gun";
    case Why::Afterlife:
        return "dead (Afterlife)";
    default:
        return "-";
    }
}

inline Vec3 Plus(const Vec3& a, const Vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline Vec3 Minus(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline Vec3 Times(const Vec3& a, float k) {
    return {a.x * k, a.y * k, a.z * k};
}
inline float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline Vec3 CrossProduct(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float Distance(const Vec3& a, const Vec3& b) {
    const Vec3 d = Minus(a, b);
    return std::sqrt(Dot(d, d));
}
/// From a point to the segment from `a` to `b`.
inline float SegmentDistance(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 ab = Minus(b, a);
    const float t = std::clamp(Dot(Minus(p, a), ab) / std::max(Dot(ab, ab), 1e-9f), 0.0f, 1.0f);
    return Distance(p, Plus(a, Times(ab, t)));
}
inline Quat Product(const Quat& a, const Quat& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat Inverse(const Quat& q) {
    return {-q.x, -q.y, -q.z, q.w};
}
/// The turn that takes +X, +Y, +Z to the given unit axes (a right-handed set).
inline Quat FromAxes(const Vec3& x, const Vec3& y, const Vec3& z) {
    const float trace = x.x + y.y + z.z;
    Quat q;
    if (trace > 0.0f) {
        const float s = 0.5f / std::sqrt(trace + 1.0f);
        q = {(y.z - z.y) * s, (z.x - x.z) * s, (x.y - y.x) * s, 0.25f / s};
    } else if (x.x > y.y && x.x > z.z) {
        const float s = 2.0f * std::sqrt(1.0f + x.x - y.y - z.z);
        q = {0.25f * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
    } else if (y.y > z.z) {
        const float s = 2.0f * std::sqrt(1.0f + y.y - x.x - z.z);
        q = {(y.x + x.y) / s, 0.25f * s, (z.y + y.z) / s, (z.x - x.z) / s};
    } else {
        const float s = 2.0f * std::sqrt(1.0f + z.z - x.x - y.y);
        q = {(z.x + x.z) / s, (z.y + y.z) / s, 0.25f * s, (x.y - y.x) / s};
    }
    return Normalize(q);
}
/// The turn that takes an object's own forward and up (not parallel, any length) to `forward` and
/// `up`: forward exactly, up as near as it can.
inline Quat AlignTurn(const Vec3& own_forward, const Vec3& own_up, const Vec3& forward,
                      const Vec3& up) {
    const auto basis = [](const Vec3& f, const Vec3& u) {
        const Vec3 x = Times(f, 1.0f / std::sqrt(Dot(f, f)));
        Vec3 z = Minus(u, Times(x, Dot(u, x)));
        z = Times(z, 1.0f / std::sqrt(Dot(z, z)));
        return FromAxes(x, CrossProduct(z, x), z);
    };
    return Normalize(Product(basis(forward, up), Inverse(basis(own_forward, own_up))));
}
/// A controller's grip as the drawn hand shows it: closed from Close, open again below Open, so a
/// grip held half way does not flicker.
struct Squeeze {
    static constexpr float Close = 0.55f;
    static constexpr float Open = 0.35f;
    bool closed{};
    bool Update(float grip) {
        closed = closed ? grip > Open : grip >= Close;
        return closed;
    }
};
/// How much a free arm of the body is stretched so that it reaches as far as the male body's: the
/// game's DefaultMeshArmLength is 58 on the male body and 56 on the female one (cm; their meshes'
/// arms measure 60.3 and 57.9 from shoulder to wrist). Never shortened, at most 10% longer; 1 for
/// a length that is not a body's.
inline float ArmReach(float arm_length) {
    constexpr float Male = 58.0f;
    if (!(arm_length > 30.0f && arm_length < 120.0f)) {
        return 1.0f;
    }
    return std::clamp(Male / arm_length, 1.0f, 1.1f);
}
/// Between two poses: `t` 0 is `a`, 1 is `b`.
inline Pose Between(const Pose& a, const Pose& b, float t) {
    Quat q = b.orientation;
    if (a.orientation.x * q.x + a.orientation.y * q.y + a.orientation.z * q.z +
            a.orientation.w * q.w <
        0.0f) {
        q = {-q.x, -q.y, -q.z, -q.w};
    }
    const float s = 1.0f - t;
    return {Plus(Times(a.position, s), Times(b.position, t)),
            Normalize({a.orientation.x * s + q.x * t, a.orientation.y * s + q.y * t,
                       a.orientation.z * s + q.z * t, a.orientation.w * s + q.w * t})};
}

/// Which way a head looks along the ground, radians about +Y (0 looks along -Z, positive to the
/// left). Looking far down or up, the head's top says it instead of its nose.
inline float HeadYaw(const Quat& head) {
    const Vec3 fwd = Rotate(head, {0.0f, 0.0f, -1.0f});
    const Vec3 top = Rotate(head, {0.0f, 1.0f, 0.0f});
    const float k = fwd.y <= 0.0f ? 1.0f : -1.0f;
    return std::atan2(-(fwd.x + k * top.x), -(fwd.z + k * top.z));
}

/// The player's real body, as the places hang from it: the base of the neck, and the way the
/// chest faces along the ground. Every place is given toward the gun hand's side, up and forward,
/// so a left gun hand mirrors them all.
struct Body {
    Vec3 neck;
    Vec3 forward{0.0f, 0.0f, -1.0f};
    Vec3 side{1.0f, 0.0f, 0.0f};

    Vec3 Way(const Vec3& local) const {
        return Plus(Plus(Times(side, local.x), Times(Vec3{0.0f, 1.0f, 0.0f}, local.y)),
                    Times(forward, local.z));
    }
    Vec3 At(const Vec3& local) const {
        return Plus(neck, Way(local));
    }
};

/// The places on the body, from the reference pose of SKEL_M_178cm, the skeleton of every player
/// character (male and female meshes alike), read from the pak by
/// anteprime-visore/operatore-posizioni.py, which draws them. Metres from the base of the neck
/// (c_neck_a): toward the gun hand's side, up, forward. The operator's eyes are 17.9 cm above and
/// 11.1 cm in front of it; the chest bone 18.7 cm below it, the pelvis 57.9 cm below, the clavicles
/// 7.7 cm below and 5.5 cm out, the shoulder joints 16.1 cm out, the hip joints 10.2 cm out. The
/// skeleton is used at its own size (178 cm) for every player; the places are generous instead.
struct BodyPlaces {
    /// From the eyes to the base of the neck, in the head's own axes (down and back).
    static constexpr Vec3 EyesToNeck{0.0f, -0.179f, 0.111f};

    enum class Weapon { Rifle, Pistol };

    /// The rifle hangs flat across the front of the belly and lower chest, its grip on the gun
    /// hand's side, its muzzle down toward the free hand's hip, 25 degrees below level: 85 cm long
    /// (stock 30 cm behind the grip, muzzle 55 cm ahead), as thick as a 5 cm round rod, its
    /// magazine 20 cm long (3.5 cm round) hanging from 8 cm ahead of the grip.
    static constexpr Vec3 RifleCentre{0.0f, -0.40f, 0.18f};
    static constexpr float RifleTilt = 0.4363323f;
    static constexpr float RifleGripFromCentre = -0.125f;
    static constexpr float RifleStock = -0.30f;
    static constexpr float RifleMuzzle = 0.55f;
    static constexpr float RifleRadius = 0.05f;
    static constexpr float RifleWell = 0.08f;
    static constexpr float RifleMagazine = 0.20f;
    static constexpr float RifleMagazineRadius = 0.035f;
    /// The gun hand takes the rifle within this of its grip.
    static constexpr float RifleGrab = 0.15f;
    /// The pistol's grip at the gun hand's side, muzzle down, a little forward; taken within this.
    /// High enough to reach sitting down (live, 23 Dec: at the hip, 58 cm down and taken within
    /// 14 cm, four of five tries missed it by 2 to 11 cm).
    static constexpr Vec3 Holster{0.28f, -0.46f, 0.03f};
    static constexpr float HolsterGrab = 0.22f;
    /// The spare magazines at the free hand's hip.
    static constexpr Vec3 Magazines{-0.21f, -0.56f, 0.06f};
    static constexpr float MagazinesRadius = 0.12f;
    /// A gun loaded a shell at a time takes one from there with the gun still loaded: a squeeze
    /// of the free hand within this of the place (as wide as its reach into a slot).
    static constexpr float ShellsReach = 0.18f;
    /// ... or anywhere at the hips: this far below the eyes, this near the body.
    static constexpr float HipsBelow = 0.45f;
    static constexpr float HipsAcross = 0.50f;
    /// Equipment slot 0 on the chest on the free hand's side, slot 1 beside it at the breastbone:
    /// taken within SlotRadius, and a hand already in one stays in it to SlotRadius + SlotKeep.
    /// (Live, 23 Dec: 8 cm below the neck they floated beside the player's face.)
    static constexpr Vec3 Slots[2]{{-0.17f, -0.175f, 0.17f}, {0.07f, -0.155f, 0.17f}};
    static constexpr float SlotRadius = 0.12f;
    /// The free hand takes no weapon from the body, so its reach into a slot is wider (live, 21
    /// Dec: 25 of its squeezes landed 12 to 20 cm from a slot, against 22 inside).
    static constexpr float FreeHandSlotRadius = 0.18f;
    static constexpr float SlotKeep = 0.04f;

    /// The body from the eyes, the head's turn and the chest's heading (see Facing).
    static Body From(const Vec3& eyes, const Quat& head, float facing_yaw, bool gun_right) {
        Body body;
        body.neck = Plus(eyes, Rotate(head, EyesToNeck));
        body.forward = {-std::sin(facing_yaw), 0.0f, -std::cos(facing_yaw)};
        const Vec3 right{std::cos(facing_yaw), 0.0f, -std::sin(facing_yaw)};
        body.side = gun_right ? right : Times(right, -1.0f);
        return body;
    }

    static Vec3 RifleWay() {
        return {-std::cos(RifleTilt), -std::sin(RifleTilt), 0.0f};
    }
    /// A point along the slung rifle, from its grip (+ toward the muzzle), on the body.
    static Vec3 RifleAt(float along) {
        const Vec3 d = RifleWay();
        return Plus(RifleCentre, Times(d, RifleGripFromCentre + along));
    }
    static Vec3 RifleMagazineEnd() {
        const Vec3 under{std::sin(RifleTilt), -std::cos(RifleTilt), 0.0f};
        return Plus(RifleAt(RifleWell), Times(under, RifleMagazine));
    }
    /// How far a ball of `radius` at `at` (on the body) keeps off the slung rifle: negative when
    /// they touch.
    static float RifleClearance(const Vec3& at, float radius) {
        const float rod =
            SegmentDistance(at, RifleAt(RifleStock), RifleAt(RifleMuzzle)) - RifleRadius;
        const float magazine =
            SegmentDistance(at, RifleAt(RifleWell), RifleMagazineEnd()) - RifleMagazineRadius;
        return std::min(rod, magazine) - radius;
    }

    /// The slot nearer `hand` and how far its place is.
    static std::pair<int, float> NearestSlot(const Vec3& hand, const Body& body) {
        const float d0 = Distance(hand, body.At(Slots[0]));
        const float d1 = Distance(hand, body.At(Slots[1]));
        return d0 <= d1 ? std::pair{0, d0} : std::pair{1, d1};
    }

    /// The slot whose place `hand` is in, -1 for none; `was`, the slot it was in, holds it a
    /// little further out.
    static int SlotAt(const Vec3& hand, const Body& body, int was = -1,
                      float radius = SlotRadius) {
        const auto [slot, distance] = NearestSlot(hand, body);
        return distance <= radius + (slot == was ? SlotKeep : 0.0f) ? slot : -1;
    }

    /// The weapon whose place the gun hand is at (the nearer one where both reach), none if neither.
    static std::optional<Weapon> GrabAt(const Vec3& hand, const Body& body) {
        const float rifle = Distance(hand, body.At(RifleAt(0.0f)));
        const float pistol = Distance(hand, body.At(Holster));
        if (rifle <= RifleGrab && (pistol > HolsterGrab || rifle <= pistol)) {
            return Weapon::Rifle;
        }
        if (pistol <= HolsterGrab) {
            return Weapon::Pistol;
        }
        return std::nullopt;
    }

    /// SlotAt for the gun hand, which takes weapons too: where a slot and a weapon both reach it,
    /// the nearer one has it.
    static int GunHandSlotAt(const Vec3& hand, const Body& body, int was = -1) {
        const int slot = SlotAt(hand, body, was);
        if (const auto weapon = GrabAt(hand, body); slot >= 0 && weapon) {
            const Vec3 at = *weapon == Weapon::Rifle ? RifleAt(0.0f) : Holster;
            if (Distance(hand, body.At(at)) < Distance(hand, body.At(Slots[slot]))) {
                return -1;
            }
        }
        return slot;
    }

    /// Where the gun hand's controller would be holding the weapon where it hangs, as the game is
    /// told it (its -Z the muzzle, its +Y the top of the gun).
    static Pose Slung(Weapon weapon, const Body& body) {
        Vec3 grip, muzzle, top;
        if (weapon == Weapon::Rifle) {
            grip = RifleAt(0.0f);
            muzzle = RifleWay();
            top = {-std::sin(RifleTilt), std::cos(RifleTilt), 0.0f};
        } else {
            // Muzzle down, 10 degrees forward; the top of the slide faces forward.
            grip = Holster;
            muzzle = {0.0f, -0.9848078f, 0.1736482f};
            top = {0.0f, 0.1736482f, 0.9848078f};
        }
        const Vec3 z = Times(body.Way(muzzle), -1.0f);
        const Vec3 y = body.Way(top);
        return {body.At(grip), FromAxes(CrossProduct(y, z), y, z)};
    }
};

/// Where the free hand holds the gun in the gun hand: along a rifle's handguard, from `RifleFrom`
/// to `RifleTo` ahead of the gun hand along the barrel the game shows; round a pistol's grip.
struct FrontGrip {
    static constexpr float RifleFrom = 0.15f;
    static constexpr float RifleTo = 0.60f;
    static constexpr float PistolFrom = -0.05f;
    static constexpr float PistolTo = 0.10f;

    /// How far `free` is from that stretch: `gun_hand` is the gun hand, `barrel` the unit way the
    /// gun points.
    static float Distance(const Vec3& free, const Vec3& gun_hand, const Vec3& barrel, bool pistol) {
        const float from = pistol ? PistolFrom : RifleFrom;
        const float to = pistol ? PistolTo : RifleTo;
        return SegmentDistance(free, Plus(gun_hand, Times(barrel, from)),
                               Plus(gun_hand, Times(barrel, to)));
    }
};

/// The way the chest faces along the ground, from the head: it follows the head once that has
/// turned more than `Lag` away, and settles on the head's way while the head is about level (a
/// head looking down at the body, to take something, does not turn it).
class Facing {
public:
    // (Live, 21 Dec, a player who stands and turns on their feet: with 40 degrees of lag and 3 s
    // to settle the places stayed behind the body after each turn.)
    static constexpr float Lag = 0.45f;
    static constexpr double Settle = 1.0;
    static constexpr float Level = 0.42f;

    float Update(double now, const Quat& head) {
        const float yaw = HeadYaw(head);
        if (!known) {
            known = true;
            body = yaw;
            last = now;
            return body;
        }
        const double dt = std::clamp(now - last, 0.0, 0.1);
        last = now;
        float off = Wrap(yaw - body);
        if (std::abs(off) > Lag) {
            body = Wrap(body + off - (off > 0.0f ? Lag : -Lag));
            off = Wrap(yaw - body);
        }
        if (std::abs(Rotate(head, {0.0f, 0.0f, -1.0f}).y) < Level) {
            body = Wrap(body + off * static_cast<float>(std::min(1.0, dt / Settle)));
        }
        return body;
    }

    void Reset() {
        known = false;
    }

private:
    static float Wrap(float a) {
        constexpr float Pi = 3.14159265f;
        while (a > Pi) {
            a -= 2.0f * Pi;
        }
        while (a < -Pi) {
            a += 2.0f * Pi;
        }
        return a;
    }

    bool known{};
    float body{};
    double last{};
};

/// The scheme itself. `Update` once a frame with a clock that only goes forward.
class Mapper {
public:
    /// A grip or trigger counts as squeezed from here, and as let go under `Open`.
    static constexpr float Held = 0.5f;
    static constexpr float Open = 0.35f;
    /// The stick counts as pushed past `Far`, and back once under `Near`.
    static constexpr float Far = 0.6f;
    static constexpr float Near = 0.3f;
    /// How long a press made by the stick lasts for the game.
    static constexpr double Pulse = 0.12;
    /// A detonator's trigger presses the slot's button this long (the game wants over 0.18 s).
    static constexpr double Detonate = 0.3;
    /// A cancelled item's button stays down this long after the cancel, so the game takes the
    /// cancel before the release (a release first would throw it).
    static constexpr double CancelHold = 0.4;

    /// The free hand takes the front grip within `FrontTake` of it (see Hands) and keeps it while
    /// squeezed up to `FrontKeep` away.
    static constexpr float FrontTake = 0.12f;
    static constexpr float FrontKeep = 0.30f;
    /// A squeeze within this of the gun's magazine is the reload's: it pulls the magazine out.
    static constexpr float MagazineTake = 0.12f;
    /// With the grip lock on, two squeezes of the front grip this close together keep the hand
    /// there without the squeeze; the next squeeze ends it.
    static constexpr double DoubleSqueeze = 0.4;

    void SetGripLock(bool on) {
        grip_lock = on;
    }
    bool FrontGripLocked() const {
        return front_locked;
    }

    enum class Hold {
        None,
        Equipment,
        Cancelling,
        Detonator,
        Blocked,
        Interact,
        Afterlife,
        FrontGrip
    };

    Output Update(double now, const Controls& in, const Game& game, const Hands& hands) {
        Output out;
        const bool camera = game.death_cam || game.eagle_eye;

        // Buttons that are always what they are.
        if (in.gun_upper) {
            out.buttons |= Square;
        }
        if (in.other_lower) {
            out.buttons |= R1;
        }
        if (in.other_upper) {
            out.buttons |= Triangle;
        }
        if (in.left_stick_click) {
            out.buttons |= L3;
        }
        if (in.right_stick_click) {
            out.buttons |= R3;
        }
        if (in.menu) {
            out.buttons |= Options;
        }
        out.r2 = hands.gun_held ? in.gun_trigger : 0.0f;

        // A: cross, or the next objective's camera (d-pad down) while watching; a press that
        // was already held when the cameras came stays unused until let go.
        if (camera != was_camera) {
            a_spent = in.gun_lower;
            was_camera = camera;
        }
        if (!in.gun_lower) {
            a_spent = false;
        }
        if (in.gun_lower && !a_spent) {
            out.buttons |= camera ? Down : Cross;
        }

        Stick(now, in, game, camera, out);
        OtherHand(now, in, game, hands, out);
        GunHand(now, in, game, hands, camera, out);
        Buttons(now, out);
        return out;
    }

    /// Back to nothing held and nothing pressed (the scheme stops applying).
    void Reset() {
        *this = Mapper{};
    }

    Hold OtherHold() const {
        return other.hold;
    }
    Hold GunHandHold() const {
        return gun.hold;
    }
    /// The slot of the equipment held out (by either hand), or of the last one.
    int HeldSlot() const {
        return HoldsItem(gun.hold) ? gun.slot : other.slot;
    }
    /// Why the last fresh squeeze of each hand went where it went.
    Why OtherWhy() const {
        return other.why;
    }
    Why GunHandWhy() const {
        return gun.why;
    }

private:
    bool grip_lock{};
    bool front_locked{};
    double front_squeezed_at{-1e9};

    struct HandState {
        bool grip_was{};
        bool trigger_was{};
        bool owned{};
        int last_place{-1};
        Hold hold{Hold::None};
        int slot{0};
        double cancel_from{};
        double detonate_until{};
        Why why{Why::None};
    };

    static bool Squeezed(float value, bool was) {
        return was ? value >= Open : value >= Held;
    }
    static bool HoldsItem(Hold hold) {
        return hold == Hold::Equipment || hold == Hold::Cancelling || hold == Hold::Detonator;
    }

    void Stick(double now, const Controls& in, const Game& game, bool camera, Output& out) {
        if (!game.in_match && !camera) {
            // Menus and the lobby: the stick is the game's, as without the mode.
            out.stick_x = in.stick_x;
            out.stick_y = in.stick_y;
            stick_dir = Dir::None;
            pulse_until = 0.0;
            return;
        }
        const float ax = std::abs(in.stick_x), ay = std::abs(in.stick_y);
        if (stick_dir == Dir::None) {
            if (std::max(ax, ay) > Far) {
                Dir dir = ay >= ax ? (in.stick_y > 0.0f ? Dir::Up : Dir::Down)
                                   : (in.stick_x > 0.0f ? Dir::Right : Dir::Left);
                // Alive, a push to a side turns and presses nothing.
                if (!camera && (dir == Dir::Left || dir == Dir::Right)) {
                    dir = Dir::None;
                }
                if (dir != Dir::None) {
                    stick_dir = dir;
                    pulse_until = now + Pulse;
                    if (dir == Dir::Down) {
                        pulse_buttons = Circle;
                    } else if (camera) {
                        pulse_buttons = DpadButton(dir);
                    } else {
                        pulse_buttons = DpadButton(game.utility);
                    }
                }
            }
        } else if (std::max(ax, ay) < Near) {
            stick_dir = Dir::None;
        }
        if (now < pulse_until) {
            out.buttons |= pulse_buttons;
        }
        // The stick turns only alive, and not while it is held up or down. Its up and down never
        // reach the game.
        out.stick_x = !camera && stick_dir == Dir::None ? in.stick_x : 0.0f;
        out.stick_y = 0.0f;
    }

    /// A squeeze in an equipment place: the slot's item, unless the game has given that slot to
    /// something else.
    static void TakeFromPlace(HandState& hand, int place, const Game& game) {
        hand.slot = place;
        if (place == 0 && game.underbarrel) {
            hand.hold = Hold::Blocked;
            hand.why = Why::Underbarrel;
        } else if (game.detonator_slot == place) {
            hand.hold = Hold::Detonator;
            hand.detonate_until = 0.0;
            hand.why = Why::Detonator;
        } else {
            hand.hold = Hold::Equipment;
            hand.why = Why::Place;
        }
    }

    /// What a hand that holds something does this update: let go, cancel, set off.
    static void Tend(HandState& hand, double now, bool let_go, bool trigger_pressed, int place,
                     const Game& game) {
        switch (hand.hold) {
        case Hold::Equipment:
            if (let_go) {
                if (place == hand.slot && game.previewing) {
                    hand.hold = Hold::Cancelling;
                    hand.cancel_from = now;
                } else {
                    hand.hold = Hold::None;
                }
            } else if (!game.in_match || game.death_cam) {
                hand.hold = Hold::None;
            }
            break;
        case Hold::Cancelling:
            if (now - hand.cancel_from >= CancelHold) {
                hand.hold = Hold::None;
            }
            break;
        case Hold::Detonator:
            if (let_go || !game.in_match || game.death_cam) {
                hand.hold = Hold::None;
            } else if (trigger_pressed && now >= hand.detonate_until &&
                       game.detonator_slot == hand.slot) {
                hand.detonate_until = now + Detonate;
            }
            break;
        case Hold::Blocked:
        case Hold::Interact:
        case Hold::Afterlife:
        case Hold::FrontGrip:
            if (let_go) {
                hand.hold = Hold::None;
            }
            break;
        case Hold::None:
            break;
        }
    }

    void OtherHand(double now, const Controls& in, const Game& game, const Hands& hands,
                   Output& out) {
        HandState& hand = other;
        const bool squeezed = Squeezed(in.other_grip, hand.grip_was);
        const bool pressed = squeezed && !hand.grip_was;
        const bool let_go = !squeezed && hand.grip_was;
        hand.grip_was = squeezed;
        const bool trigger = Squeezed(in.other_trigger, hand.trigger_was);
        const bool trigger_pressed = trigger && !hand.trigger_was;
        hand.trigger_was = trigger;
        out.other_pressed = pressed;

        const int usable_slot =
            hands.other_slot == 0 && game.underbarrel ? -1 : hands.other_slot;
        if (usable_slot >= 0 && usable_slot != hand.last_place && hand.hold == Hold::None &&
            game.in_match && !hands.other_busy) {
            out.place_entered = true;
        }
        hand.last_place = usable_slot;

        const bool was_front = hand.hold == Hold::FrontGrip;
        if (pressed && hand.hold == Hold::None) {
            if (game.death_cam) {
                hand.hold = Hold::Afterlife;
                hand.why = Why::Afterlife;
            } else if (!game.in_match) {
                hand.why = Why::NotInMatch;
            } else if (hands.other_slot >= 0 && !hands.other_committed) {
                if (HoldsItem(gun.hold)) {
                    hand.why = Why::OtherHandHasEquipment;
                } else {
                    TakeFromPlace(hand, hands.other_slot, game);
                }
            } else if (hands.other_busy) {
                hand.why = Why::Reload;
            } else if (hands.gun_held && hands.other_front_distance <= FrontTake &&
                       hands.other_front_distance <= hands.other_magazine_distance) {
                hand.hold = Hold::FrontGrip;
                hand.why = Why::FrontGrip;
            } else if (hands.gun_held && hands.other_magazine_distance <= MagazineTake) {
                // (Live, 23 Dec: five squeezes 3 to 7 cm from the magazine interacted instead.)
                hand.why = Why::Magazine;
            } else if (hands.other_on_gun) {
                hand.why = hands.other_magazine_distance < hands.other_front_distance
                               ? Why::Magazine
                               : Why::OnTheGun;
            } else {
                // With nothing else there the grip interacts, whether or not the game has
                // something in focus this frame (live, 21 Dec: the focus came and went within a
                // second by doors and door blockers, and 61 of 68 squeezes found none).
                hand.hold = Hold::Interact;
                hand.why = game.interact_focus ? Why::Interact : Why::NothingToInteract;
            }
        }
        if (pressed && hand.hold == Hold::FrontGrip) {
            if (front_locked) {
                front_locked = false;
                front_squeezed_at = -1e9;
            } else {
                front_locked = grip_lock && now - front_squeezed_at <= DoubleSqueeze;
                front_squeezed_at = now;
            }
        }
        Tend(hand, now, let_go && !front_locked, trigger_pressed, hands.other_cancel_slot, game);
        if (hand.hold == Hold::FrontGrip &&
            (!hands.gun_held || !game.in_match || hands.other_front_distance > FrontKeep)) {
            hand.hold = Hold::None;
        }
        front_locked = front_locked && hand.hold == Hold::FrontGrip;
        out.front_grip = hand.hold == Hold::FrontGrip;
        out.front_taken = out.front_grip && !was_front;
        out.front_let_go = was_front && !out.front_grip;

        // The underbarrel: the free hand's trigger with that hand on the gun.
        if (game.in_match && game.underbarrel && trigger &&
            (out.front_grip || (hand.hold == Hold::None && hands.other_on_gun))) {
            out.buttons |= L1;
        }
        // A squeeze this layer took stays its own until let go, whatever it became meanwhile (a
        // hand on the front grip pulls no magazine out).
        if (pressed) {
            hand.owned = hand.hold != Hold::None;
        }
        if (!squeezed) {
            hand.owned = false;
        }
        out.other_grip_owned = hand.hold != Hold::None || hand.owned;
    }

    void GunHand(double now, const Controls& in, const Game& game, const Hands& hands,
                 bool camera, Output& out) {
        HandState& hand = gun;
        const bool squeezed = Squeezed(in.gun_grip, hand.grip_was);
        const bool pressed = squeezed && !hand.grip_was;
        const bool let_go = !squeezed && hand.grip_was;
        hand.grip_was = squeezed;
        const bool trigger = Squeezed(in.gun_trigger, hand.trigger_was);
        const bool trigger_pressed = trigger && !hand.trigger_was;
        hand.trigger_was = trigger;
        out.gun_pressed = pressed;

        const int place = hands.gun_held ? -1 : hands.gun_slot;
        const int usable_slot = place == 0 && game.underbarrel ? -1 : place;
        if (usable_slot >= 0 && usable_slot != hand.last_place && hand.hold == Hold::None &&
            game.in_match) {
            out.gun_place_entered = true;
        }
        hand.last_place = usable_slot;

        if (pressed && hand.hold == Hold::None) {
            if (!game.in_match || camera) {
                hand.why = Why::NotInMatch;
            } else if (hands.gun_held) {
                hand.why = Why::GunInHand;
            } else if (place >= 0) {
                if (HoldsItem(other.hold)) {
                    hand.why = Why::OtherHandHasEquipment;
                } else {
                    TakeFromPlace(hand, place, game);
                }
            } else if (!hands.gun_free) {
                hand.why = Why::Weapon;
            } else {
                // With nothing else there the grip interacts, whether or not the game has
                // something in focus this frame (live, 21 Dec: the focus came and went within a
                // second by doors and door blockers, and 61 of 68 squeezes found none).
                hand.hold = Hold::Interact;
                hand.why = game.interact_focus ? Why::Interact : Why::NothingToInteract;
            }
        }
        Tend(hand, now, let_go, trigger_pressed, place, game);
    }

    void Buttons(double now, Output& out) {
        for (const HandState* hand : {&other, &gun}) {
            const std::uint32_t slot_button = hand->slot == 0 ? L1 : L2;
            switch (hand->hold) {
            case Hold::Equipment:
                out.buttons |= slot_button;
                break;
            case Hold::Cancelling:
                out.buttons |= slot_button;
                if (now - hand->cancel_from < Pulse) {
                    out.buttons |= Triangle;
                }
                break;
            case Hold::Detonator:
                if (now < hand->detonate_until) {
                    out.buttons |= slot_button;
                }
                break;
            case Hold::Interact:
                out.buttons |= Cross;
                break;
            case Hold::Afterlife:
                out.buttons |= L1;
                break;
            default:
                break;
            }
        }
        out.equipment_in_gun_hand = HoldsItem(gun.hold);
    }

    Dir stick_dir{Dir::None};
    double pulse_until{};
    std::uint32_t pulse_buttons{};
    bool was_camera{};
    bool a_spent{};
    HandState other;
    HandState gun;
};

/// The gun hand's grip holds the gun. Let go, the gun hangs where it belongs (the rifle across
/// the chest, the pistol in its holster) and does not fire; a squeeze with the hand at it takes it
/// again. A squeeze at the other weapon's place presses the game's own swap (Triangle) and holds
/// that weapon once the game has it in hand (on a guest, once the server says so). The host tells
/// the game the gun is where `Result::blend` puts it, between where it hangs and the hand.
class GunHold {
public:
    /// The grip takes hold from `Grab` and lets go under `Release`, and only once it has stayed
    /// open for `Grace` (a hand that slips, or a controller lost for a moment, keeps the gun).
    static constexpr float Grab = 0.6f;
    static constexpr float Release = 0.3f;
    static constexpr double Grace = 0.25;
    /// How long the gun takes from where it hangs to the hand, and back.
    static constexpr double BlendIn = 0.12;
    static constexpr double BlendOut = 0.25;
    /// A swap the game has not made by then is given up.
    static constexpr double SwapWait = 2.5;
    static constexpr double Press = 0.12;

    using Weapon = BodyPlaces::Weapon;

    struct Result {
        /// The gun is in the hand: it fires.
        bool held{};
        /// 0 where it hangs, 1 in the hand.
        float blend{};
        /// Where the equipped weapon hangs.
        Weapon hangs{Weapon::Rifle};
        /// The game's swap is to be pressed now.
        bool triangle{};
        /// The gun hand holds nothing and is not at a weapon: its squeeze may interact.
        bool gun_free{true};
        /// This update: the gun was taken, let go, or the hand came to a weapon it can take.
        bool grabbed{};
        bool let_go{};
        bool place_entered{};
    };

    /// `hand`: the gun hand's controller, if seen; `body`: the body, if the head is.
    Result Update(double now, float grip, const std::optional<Vec3>& hand,
                  const std::optional<Body>& body, const Game& game) {
        Result out;
        const double dt = std::clamp(now - last, 0.0, 0.1);
        last = now;
        const bool squeezed = squeeze_was ? grip >= Release : grip >= Grab;
        const bool pressed = squeezed && !squeeze_was;
        squeeze_was = squeezed;

        if (!game.in_match || game.life != life) {
            // A new character (or none): the gun starts where it hangs.
            const bool was_held = state == State::Held;
            life = game.life;
            state = State::Slung;
            blend = 0.0f;
            press_until = 0.0;
            open_since = -1.0;
            out.let_go = was_held;
        }
        const Weapon equipped = KindOf(game, game.weapon);
        std::optional<Weapon> at;
        if (hand && body) {
            at = BodyPlaces::GrabAt(*hand, *body);
        }

        switch (state) {
        case State::Slung:
            if (pressed && at && game.in_match) {
                if (*at == equipped) {
                    state = State::Held;
                    out.grabbed = true;
                } else if (CanSwap(game)) {
                    state = State::Swapping;
                    target = *at;
                    sends = 1;
                    sent_from = game.weapon;
                    sent_at = now;
                    press_until = now + Press;
                }
            }
            break;
        case State::Swapping:
            if (equipped == target) {
                state = squeezed ? State::Held : State::Slung;
                out.grabbed = squeezed;
            } else if (game.weapon >= 0 && game.weapon != sent_from && sends < game.weapons - 1) {
                // The game moved on to a third weapon: once more.
                ++sends;
                sent_from = game.weapon;
                sent_at = now;
                press_until = now + Press;
            } else if (now - sent_at > SwapWait) {
                state = State::Slung;
            }
            break;
        case State::Held:
            if (squeezed) {
                open_since = -1.0;
            } else if (open_since < 0.0) {
                open_since = now;
            } else if (now - open_since >= Grace) {
                state = State::Slung;
                open_since = -1.0;
                out.let_go = true;
            }
            break;
        }

        const float step = static_cast<float>(dt / (state == State::Held ? BlendIn : BlendOut));
        blend = state == State::Held ? std::min(1.0f, blend + step) : std::max(0.0f, blend - step);
        const bool slung = state == State::Slung;
        out.place_entered = slung && at.has_value() && at != was_at;
        was_at = slung ? at : std::nullopt;
        out.held = state == State::Held;
        out.blend = blend;
        out.hangs = equipped;
        out.triangle = now < press_until;
        out.gun_free = slung && !at.has_value();
        return out;
    }

    bool Swapping() const {
        return state == State::Swapping;
    }

private:
    enum class State { Slung, Held, Swapping };

    static Weapon KindOf(const Game& game, int index) {
        return index >= 0 && index == game.pistol ? Weapon::Pistol : Weapon::Rifle;
    }
    /// The game swaps only between known weapons, and Triangle while equipment is showing its arc
    /// or ghost would cancel that instead.
    static bool CanSwap(const Game& game) {
        return game.weapons >= 2 && game.pistol >= 0 && game.weapon >= 0 && !game.previewing;
    }

    State state{State::Slung};
    unsigned life{};
    bool squeeze_was{};
    float blend{};
    double last{};
    double open_since{-1.0};
    double press_until{};
    Weapon target{Weapon::Rifle};
    int sends{};
    int sent_from{-1};
    double sent_at{};
    std::optional<Weapon> was_at;
};

} // namespace FullVr

} // namespace Core::Vr
