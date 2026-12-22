// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <optional>

#include "core/vr/manual_reload.h"
#include "core/vr/rack_gesture.h"
#include "core/vr/vr_runtime.h"

namespace Core::Vr {

/// The full VR mode's reload by hand, between the hands and the game: the magazine out, a fresh one
/// from the pouch and in (ManualReload), the charging handle or slide (RackGesture), and what each
/// step tells the game (Libraries::Move's magazine events) and the player (a tick in a hand, a
/// sound). Fed once a frame, in a match with the mode's controls, by whatever tracks the hands.
class ReloadDriver {
public:
    struct Frame {
        double seconds{};
        /// Counts the player's characters (a new one starts loaded, with empty hands).
        unsigned life{};
        /// The gun is in the gun hand (phase 2's GunHold): reloading waits while it hangs.
        bool gun_held{};
        /// The gun hand's controller and the free hand, where seen.
        std::optional<Pose> gun_hand;
        /// How the gun is turned as the game is told it (-Z the muzzle, +Y its top).
        std::optional<Quat> gun_turn;
        std::optional<Vec3> other_hand;
        /// The free hand's grip, 0 to 1 (0 when the squeeze is the controls' own).
        float other_grip{};
        std::optional<Vec3> head;
        /// The magazine release (B for a right gun hand, Y for a left one) is held.
        bool release{};
        /// The free hand is right by the gun.
        bool near_gun{};
        /// The free arm holds the free hand on the gun's front grip.
        bool on_front_grip{};
        /// Where the spare magazines (a pump shotgun's shells) hang at the free hand's hip.
        std::optional<Vec3> pouch;
    };

    struct Pulse {
        bool gun_hand{};
        float amplitude{};
        long long nanoseconds{};
    };

    struct Output {
        /// The title's reload button is to be pressed this frame.
        bool press_reload{};
        std::array<Pulse, 4> pulses{};
        int pulse_count{};
    };

    explicit ReloadDriver(const ManualReload::Settings& settings) : reload{settings} {}

    /// Before the controls take the free hand's squeeze: whether it is the reload's this frame (a
    /// magazine out of the gun or in the hand, or the hand at the handle while a rack is wanted).
    bool FreeHandBusy(const Frame& frame) const;
    /// The free hand has a magazine in it, or is at the handle while a rack is wanted: it takes
    /// nothing else. (With the magazine only out of the gun, equipment can still be taken.)
    bool FreeHandCommitted(const Frame& frame) const;

    Output Update(const Frame& frame);

private:
    void Buzz(Output& out, bool gun_hand, float amplitude, long long nanoseconds) const;
    /// Where the handle is on the gun in the hand and which way it is pulled, in the gun hand's
    /// frame: learnt from the game's model while a rack is wanted, else the guess.
    void PlaceHandle(const Frame& frame);
    std::optional<Vec3> InGunFrame(const Frame& frame, const Vec3& point) const;
    /// The gun in the hand takes shells and has room, and the free hand is at the pouch.
    bool ShellAtPouch(const Frame& frame) const;

    ManualReload reload;
    RackGesture rack;
    unsigned life{};
    bool life_known{};
    bool release_was{};
    bool squeeze_was{};
    bool fresh_press{};
    bool was_pressing{};
    bool held_dropped{true};
    ManualReload::Stage last_stage{ManualReload::Stage::Loaded};
    ManualReload::Stage logged_stage{ManualReload::Stage::Loaded};
    bool wanted_was{};
    bool rack_squeeze{};
    bool at_pouch_was{};
    /// Per gun (its place in the character's weapons): the handle learnt from the game.
    struct Learnt {
        Vec3 at{};
        Vec3 back{0.0f, 0.0f, 1.0f};
        int samples{};
    };
    std::array<Learnt, 16> learnt{};
    std::optional<Vec3> gun_was;
    bool handle_from_game{};
};

} // namespace Core::Vr
