// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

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
    bool left_stick_click{};
    bool right_stick_click{};
    bool menu{};
    /// The right stick (it is not mirrored): -1 left to 1 right, 1 pushed away.
    float stick_x{};
    float stick_y{};
};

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
    /// The d-pad direction that toggles the gun's attachment.
    Dir utility{Dir::Up};
};

/// Where the hands are this frame.
struct Hands {
    /// The equipment slot whose place on the body the free hand is in, -1 for none.
    int other_slot{-1};
    /// The free hand is on the gun (its front grip, or right by it).
    bool other_on_gun{};
    /// The manual reload has the free hand (a magazine out of the gun or in the hand).
    bool other_busy{};
    /// The gun hand may interact (it does not hold the gun by its grip yet).
    bool gun_free{true};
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
};

/// Where each equipment slot sits on the body, for now: one each side of the chest, from the head
/// and the way the body faces, off the chest magazines in its middle (36 cm below the eyes, 16 cm
/// wide). Slot 0 is on the free hand's side, slot 1 on the gun hand's. Metres, +Y up.
struct BodyPlaces {
    float below{0.33f};
    float across{0.21f};
    float forward{0.05f};
    float radius{0.09f};

    /// `facing`: the body's forward, along the ground.
    Vec3 Centre(int slot, const Vec3& head, const Vec3& facing, bool gun_right) const {
        const float len = std::sqrt(facing.x * facing.x + facing.z * facing.z);
        const Vec3 fwd = len > 1e-4f ? Vec3{facing.x / len, 0.0f, facing.z / len}
                                     : Vec3{0.0f, 0.0f, -1.0f};
        const Vec3 right{-fwd.z, 0.0f, fwd.x};
        const bool on_right = (slot == 0) != gun_right;
        const float side = on_right ? across : -across;
        return {head.x + right.x * side + fwd.x * forward, head.y - below,
                head.z + right.z * side + fwd.z * forward};
    }

    /// The slot whose place `hand` is in, -1 for none.
    int SlotAt(const Vec3& hand, const Vec3& head, const Vec3& facing, bool gun_right) const {
        for (int slot = 0; slot < 2; ++slot) {
            const Vec3 c = Centre(slot, head, facing, gun_right);
            const float dx = hand.x - c.x, dy = hand.y - c.y, dz = hand.z - c.z;
            if (dx * dx + dy * dy + dz * dz <= radius * radius) {
                return slot;
            }
        }
        return -1;
    }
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

    enum class Hold { None, Equipment, Cancelling, Detonator, Blocked, Interact, Afterlife };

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
        out.r2 = in.gun_trigger;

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
        GunHand(in, game, hands, camera, out);
        return out;
    }

    Hold OtherHold() const {
        return hold;
    }
    int HeldSlot() const {
        return slot;
    }

private:
    static bool Squeezed(float value, bool was) {
        return was ? value >= Open : value >= Held;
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

    void OtherHand(double now, const Controls& in, const Game& game, const Hands& hands,
                   Output& out) {
        const bool squeezed = Squeezed(in.other_grip, grip_was);
        const bool pressed = squeezed && !grip_was;
        const bool let_go = !squeezed && grip_was;
        grip_was = squeezed;
        const bool trigger = Squeezed(in.other_trigger, trigger_was);
        const bool trigger_pressed = trigger && !trigger_was;
        trigger_was = trigger;

        const int usable_slot =
            hands.other_slot == 0 && game.underbarrel ? -1 : hands.other_slot;
        if (usable_slot >= 0 && usable_slot != last_place && hold == Hold::None &&
            game.in_match && !hands.other_busy) {
            out.place_entered = true;
        }
        last_place = usable_slot;

        if (pressed && hold == Hold::None) {
            if (game.death_cam) {
                hold = Hold::Afterlife;
            } else if (!game.in_match || hands.other_busy) {
                // The reload's, or nothing of ours.
            } else if (hands.other_slot >= 0) {
                slot = hands.other_slot;
                if (slot == 0 && game.underbarrel) {
                    hold = Hold::Blocked;
                } else if (game.detonator_slot == slot) {
                    hold = Hold::Detonator;
                    detonate_until = 0.0;
                } else {
                    hold = Hold::Equipment;
                }
            } else if (!hands.other_on_gun && game.interact_focus) {
                hold = Hold::Interact;
            }
        }

        switch (hold) {
        case Hold::Equipment:
            if (let_go) {
                if (hands.other_slot == slot && game.previewing) {
                    hold = Hold::Cancelling;
                    cancel_from = now;
                } else {
                    hold = Hold::None;
                }
            } else if (!game.in_match || game.death_cam) {
                hold = Hold::None;
            }
            break;
        case Hold::Cancelling:
            if (now - cancel_from >= CancelHold) {
                hold = Hold::None;
            }
            break;
        case Hold::Detonator:
            if (let_go || !game.in_match || game.death_cam) {
                hold = Hold::None;
            } else if (trigger_pressed && now >= detonate_until && game.detonator_slot == slot) {
                detonate_until = now + Detonate;
            }
            break;
        case Hold::Blocked:
        case Hold::Interact:
        case Hold::Afterlife:
            if (let_go) {
                hold = Hold::None;
            }
            break;
        case Hold::None:
            break;
        }

        const std::uint32_t slot_button = slot == 0 ? L1 : L2;
        switch (hold) {
        case Hold::Equipment:
            out.buttons |= slot_button;
            break;
        case Hold::Cancelling:
            out.buttons |= slot_button;
            if (now - cancel_from < Pulse) {
                out.buttons |= Triangle;
            }
            break;
        case Hold::Detonator:
            if (now < detonate_until) {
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
        // The underbarrel: the free hand's trigger with that hand on the gun.
        if (hold == Hold::None && game.in_match && game.underbarrel && hands.other_on_gun &&
            trigger) {
            out.buttons |= L1;
        }
        // A squeeze this layer took stays its own until let go, whatever it became meanwhile.
        if (pressed) {
            owned_squeeze = hold != Hold::None;
        }
        if (!squeezed) {
            owned_squeeze = false;
        }
        out.other_grip_owned = hold != Hold::None || owned_squeeze;
    }

    void GunHand(const Controls& in, const Game& game, const Hands& hands, bool camera,
                 Output& out) {
        const bool squeezed = Squeezed(in.gun_grip, gun_grip_was);
        if (squeezed && !gun_grip_was) {
            gun_interact = game.in_match && !camera && hands.gun_free && game.interact_focus;
        }
        if (!squeezed) {
            gun_interact = false;
        }
        gun_grip_was = squeezed;
        if (gun_interact) {
            out.buttons |= Cross;
        }
    }

    Dir stick_dir{Dir::None};
    double pulse_until{};
    std::uint32_t pulse_buttons{};
    bool was_camera{};
    bool a_spent{};
    bool grip_was{};
    bool trigger_was{};
    bool owned_squeeze{};
    int last_place{-1};
    Hold hold{Hold::None};
    int slot{0};
    double cancel_from{};
    double detonate_until{};
    bool gun_grip_was{};
    bool gun_interact{};
};

} // namespace FullVr

} // namespace Core::Vr
