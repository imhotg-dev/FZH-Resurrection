// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/vr/vr_runtime.h"

namespace Core::Vr {

/// Reloading by hand, as in VR shooters made for it: the title only has a reload button, so the
/// button is withheld and pressed for the player once the hand has done the work. The other
/// hand (not the one holding the weapon) pulls the magazine out of the weapon (grip squeezed by
/// the weapon, then pulled away), takes a fresh one from the chest (grip squeezed there and kept
/// squeezed) and pushes it into the weapon: only then is the reload button pressed. Let go of the
/// fresh magazine on the way and it is dropped: take another from the chest.
/// (The title still decides how much ammunition there is: a magazine thrown away half full is
/// refilled like any other.)
class ManualReload {
public:
    struct Settings {
        /// The other hand takes hold of the magazine within this distance of the weapon hand.
        float near_weapon{0.35f};
        /// ...and has pulled it out once this far from where it took hold.
        float pulled_out{0.10f};
        /// A fresh magazine has to come this far from the pouch before it can go in.
        float leave_chest{0.12f};
        /// The chest: this far below the head at least, and at most...
        float chest_below_min{0.15f};
        float chest_below_max{0.70f};
        /// ...and within this distance of it across.
        float chest_across{0.50f};
        /// The belt: below the chest down to this far below the head, within this across.
        float belt_below_max{1.05f};
        float belt_across{0.55f};
        /// The fresh magazine goes in within this distance of the weapon hand.
        float insert{0.15f}; // (no well learnt yet: a gun picked up mid-reload)
        /// A fresh magazine let go of within this distance of the weapon hand goes in.
        float let_go_insert{0.20f};
        /// With the weapon's turn known: a magazine goes in within this distance of where the
        /// last one was taken hold of on the weapon (its magazine well), and is dropped further
        /// off than `let_go_well` (17 Dec: the 30 cm round the weapon hand took in the chest).
        /// Squeezed at the front grip and pulled this far away still squeezed: magazine out.
        float grip_pulled_out{0.15f};
        /// With the magazine well known, a magazine is only taken within this distance of it.
        float pull_at_well{0.15f};
        /// The charging handle / slide, in the gun hand's own axes (+Y up, +Z back towards the
        /// player): taken within `rack_reach`, racked once pulled back `rack_pull`.
        Vec3 rack_spot{0.0f, 0.07f, 0.04f};
        float rack_reach{0.12f};
        float rack_pull{0.06f};
        /// Measured in the game (the magazine seen in the hand to its place on the gun): in
        /// within this, held; within `let_go_game_well` when let go.
        float game_well{0.08f};
        float let_go_game_well{0.20f}; // 17 Dec: a full one let go at 19 cm was lost
        float well{0.10f}; // (12 cm took a pistol's from passing by on the way up; 7 too few)
        float let_go_well{0.16f};
        /// For how long the reload button is held once it goes in.
        float press_for{0.30f};
        /// Where a grip counts as squeezed.
        float squeeze{0.5f};
    };

    enum class Stage { Loaded, Pulling, Empty, Carrying };

    /// What the hands are to feel this update.
    enum class Buzz { None, OtherHand, BothHands };

    struct Result {
        /// The title's reload button is to be pressed now.
        bool press{};
        /// The magazine that was pulled out went back in (no reload).
        bool returned{};
        /// The other hand's grip is reloading: the title is not to see it squeezed (it would
        /// throw a grenade).
        bool grip_taken{};
        Buzz buzz{Buzz::None};
        /// A fresh magazine was let go of: how far it last was from the weapon hand, metres
        /// (negative when none was), and whether that put it in.
        float let_go_at{-1.0f};
        bool let_go_in{};
        /// A fresh magazine went in while held: how far from the magazine well, metres.
        float in_at{-1.0f};
        /// The charging handle / slide was pulled.
        bool racked{};
        /// A squeeze while a rack was wanted: how far from the handle, metres.
        float rack_squeeze_at{-1.0f};
    };

    ManualReload() = default;
    explicit ManualReload(const Settings& settings_) : settings{settings_} {}

    /// `seconds`: a clock that only goes forward. `weapon`, `other`: where the hand holding the
    /// weapon and the other hand hold, if seen; `head`: where the head is. `grip`: how far the
    /// other hand's grip is squeezed, 0 to 1. All in the same space, metres, +Y up.
    Result Update(double seconds, const std::optional<Vec3>& weapon,
                  const std::optional<Vec3>& other, const std::optional<Vec3>& head,
                  float grip) {
        Result result;
        const bool squeezed = grip >= settings.squeeze;
        const bool fresh = squeezed && !was_squeezed;
        was_squeezed = squeezed;
        result.press = seconds < press_until;
        if (!squeezed) {
            grip_taken = false;
            // (Only a release longer than a flicker: hands pressed together at a pistol's
            // handle make the grip dip.)
            if (seconds >= just_in_until) {
                need_release = false;
            }
        }

        if (!weapon || !other) {
            // Out of sight: nothing moves on, but a magazine let go of is still dropped.
            if (stage == Stage::Carrying && !squeezed) {
                LetGoOfFresh(seconds, result);
            } else if (stage == Stage::Pulling && !squeezed) {
                stage = Stage::Loaded;
            }
            result.grip_taken = grip_taken;
            return result;
        }
        const float to_weapon = Distance(*other, *weapon);
        // Where a magazine goes in: the magazine well learnt from the pull (turned with the
        // weapon), else near the weapon hand.
        const bool by_well = turn && well_known;
        float to_well = to_weapon;
        if (by_well) {
            const Vec3 w = Rotate(*turn, well_local);
            to_well = Distance(*other, Vec3{weapon->x + w.x, weapon->y + w.y, weapon->z + w.z});
        }
        // No well learnt for this gun (its magazine let go with the release button): anywhere
        // along under the gun from the gun hand to 30 cm forward (a pistol's handle to a
        // rifle's magazine well; the chest is behind).
        const bool along = turn && !well_known;
        if (along) {
            const Vec3 a = Rotate(*turn, Vec3{0.0f, -0.05f, 0.0f});
            const Vec3 ab = Rotate(*turn, Vec3{0.0f, 0.0f, -0.30f});
            const Vec3 ap{other->x - weapon->x - a.x, other->y - weapon->y - a.y,
                          other->z - weapon->z - a.z};
            const float t = std::clamp((ap.x * ab.x + ap.y * ab.y + ap.z * ab.z) / 0.09f, 0.0f,
                                       1.0f);
            to_well = Distance(ap, Vec3{t * ab.x, t * ab.y, t * ab.z});
        }
        float insert_at = (by_well || along) ? settings.well : settings.insert;
        let_go_limit = (by_well || along) ? settings.let_go_well : settings.let_go_insert;
        // Best of all: measured in the game, from the magazine the player sees in the hand to
        // where it goes on the gun (only while one is in the hand).
        if (game_well && (stage == Stage::Carrying || (stage == Stage::Empty && holding_pulled))) {
            to_well = *game_well;
            insert_at = settings.game_well;
            let_go_limit = settings.let_go_game_well;
        }

        // Over the shoulder (at head height or above, off the gun) is where grenades are, in
        // every stage but carrying a magazine (17 Dec: the chest and belt pouches sit where a
        // hand reached for grenades, so those squeezes picked up magazines).
        const bool at_shoulder = head && other->y >= head->y - 0.15f && !near_gun;
        if (fresh && at_shoulder && stage != Stage::Carrying) {
            result.grip_taken = false;
            return result;
        }

        // A squeeze at the chest is never a grenade (the pouches are there).
        if (fresh && head && AtChest(*other, *head)) {
            grip_taken = true;
        }

        // The charging handle / slide (17 Dec): wanted after a magazine went into a gun with an
        // empty chamber. A squeeze by the top of the gun, then the hand pulled back along it.
        if (stage == Stage::Loaded && needs_rack) {
            if (fresh && turn) {
                const Vec3 h = Rotate(*turn, settings.rack_spot);
                const Vec3 spot = rack_world ? *rack_world
                                             : Vec3{weapon->x + h.x, weapon->y + h.y,
                                                    weapon->z + h.z};
                result.rack_squeeze_at = Distance(*other, spot);
                if (Distance(*other, spot) <= settings.rack_reach) {
                    racking = true;
                    rack_from = Rotate(Conjugate(*turn), Vec3{other->x - weapon->x,
                                                              other->y - weapon->y,
                                                              other->z - weapon->z});
                    grip_taken = true;
                    result.buzz = Buzz::OtherHand;
                }
            }
            if (racking) {
                if (!squeezed || !turn) {
                    racking = false;
                } else {
                    const Vec3 now = Rotate(Conjugate(*turn), Vec3{other->x - weapon->x,
                                                                   other->y - weapon->y,
                                                                   other->z - weapon->z});
                    // Back along the gun (+Z of the controller is towards the player).
                    if (now.z - rack_from.z >= settings.rack_pull) {
                        racking = false;
                        result.racked = true;
                        result.buzz = Buzz::BothHands;
                    }
                }
                result.grip_taken = grip_taken;
                return result;
            }
        } else {
            racking = false;
        }

        switch (stage) {
        case Stage::Loaded:
            if (fresh && (on_front_grip || (to_weapon > settings.near_weapon && near_gun))) {
                // Holding the gun's front grip (or just short of it): a squeeze there does
                // nothing (no magazine, no grenade), unless the hand then pulls away still
                // squeezed: on some rifles the magazine is right by the front grip (17 Dec).
                grip_taken = true;
                grip_pull = pull_by_hand && seconds >= just_in_until && !need_release;
                grabbed_at = {other->x - weapon->x, other->y - weapon->y, other->z - weapon->z};
                if (turn) {
                    well_local = Rotate(Conjugate(*turn), grabbed_at);
                    well_known = true;
                }
            } else if (fresh && to_weapon <= settings.near_weapon &&
                       (seconds < unlocked_until || seconds < just_in_until || need_release)) {
                // Just let go of the front grip: this squeeze is the same press, not a pull.
                grip_taken = true;
            } else if (fresh && to_weapon <= settings.near_weapon &&
                       !pull_by_hand) {
                // (pull_by_hand is only set with the hand at the magazine the game shows, 17
                // Dec: no more guessing from a well learnt earlier.)
                // (Rifles, 17 Dec: the magazine is right by the front hand, so it only comes
                // out with B.)
                // Near the gun but away from its magazine well (17 Dec: reaching for the
                // rifle's front pulled its magazine out): nothing.
                grip_taken = true;
            } else if (fresh && to_weapon <= settings.near_weapon) {
                stage = Stage::Pulling;
                // Where the hand is on the weapon: moving the weapon about with both hands
                // (holding the front grip) is not pulling the magazine.
                grabbed_at = {other->x - weapon->x, other->y - weapon->y, other->z - weapon->z};
                if (turn) {
                    // Where the magazine sits, on the weapon itself (it turns with it).
                    well_local = Rotate(Conjugate(*turn), grabbed_at);
                    well_known = true;
                }
                grip_taken = true;
            }
            if (stage == Stage::Loaded && grip_pull) {
                if (!squeezed) {
                    grip_pull = false;
                } else if (GripPulledDown(*weapon, *other)) {
                    // Pulled the magazine out from by the front grip.
                    grip_pull = false;
                    stage = Stage::Empty;
                    result.buzz = Buzz::OtherHand;
                    holding_pulled = true;
                    grabbed_at = *other;
                    left_chest = false;
                }
            }
            break;
        case Stage::Pulling:
            if (!squeezed) {
                stage = Stage::Loaded;
            } else if (Distance({other->x - weapon->x, other->y - weapon->y,
                                 other->z - weapon->z},
                                grabbed_at) >= settings.pulled_out) {
                stage = Stage::Empty;
                result.buzz = Buzz::OtherHand;
                // Still held: it can go back in once it has been away from the gun.
                holding_pulled = true;
                grabbed_at = *other;
                left_chest = false;
            }
            break;
        case Stage::Empty:
            if (holding_pulled) {
                if (!squeezed && last_to_weapon >= 0.0f && last_to_weapon <= let_go_limit) {
                    // Let go right at the magazine well: back in (17 Dec: the Taylor's
                    // stayed in the hand, empty).
                    stage = Stage::Loaded;
                    just_in_until = seconds + 1.0;
                    need_release = true;
                    holding_pulled = false;
                    last_to_weapon = -1.0f;
                    result.returned = true;
                    result.buzz = Buzz::BothHands;
                    break;
                } else if (!squeezed) {
                    holding_pulled = false; // let go: it falls
                    last_to_weapon = -1.0f;
                } else {
                    last_to_weapon = to_well;
                    if (Distance(*other, grabbed_at) >= settings.leave_chest) {
                        left_chest = true;
                    }
                    if (left_chest && to_well <= insert_at) {
                        // The same magazine back in, with its rounds: no reload.
                        stage = Stage::Loaded;
                        just_in_until = seconds + 1.0; // (17 Dec: a pistol's went in and was pulled straight back out)
                need_release = true;
                        holding_pulled = false;
                        result.returned = true;
                        result.buzz = Buzz::BothHands;
                    }
                    break;
                }
            }
            if (fresh && head && (AtChest(*other, *head) || AtBelt(*other, *head))) {
                stage = Stage::Carrying;
                grabbed_at = *other;
                left_chest = false;
                grip_taken = true;
                result.buzz = Buzz::OtherHand;
            } else if (fresh) {
                // Mid-reload with the magazine out: a squeeze anywhere is reaching for a
                // magazine, never a grenade (17 Dec: squeezes just off the chest threw one).
                grip_taken = true;
            }
            break;
        case Stage::Carrying:
            // The chest is close to the weapon: the magazine has to come away from the
            // pouch before it can go in.
            if (Distance(*other, grabbed_at) >= settings.leave_chest) {
                left_chest = true;
            }
            last_to_weapon = to_well;
            if (!squeezed) {
                LetGoOfFresh(seconds, result);
            } else if (left_chest && to_well <= insert_at) {
                result.in_at = to_well;
                stage = Stage::Loaded;
                just_in_until = seconds + 1.0; // (17 Dec: a pistol's went in and was pulled straight back out)
                need_release = true;
                press_until = seconds + settings.press_for;
                result.press = true;
                result.buzz = Buzz::BothHands;
            }
            break;
        }
        result.grip_taken = grip_taken;
        return result;
    }

    Stage GetStage() const {
        return stage;
    }

    /// Which gun is in the hands: each has its own magazine well (17 Dec: the pistol used the
    /// Taylor's, 34-47 cm off, and could not be reloaded).
    void SetWeapon(unsigned index) {
        if (index >= Wells || index == weapon_index) {
            return;
        }
        if (weapon_index < Wells) {
            wells[weapon_index] = well_local;
            wells_known[weapon_index] = well_known;
        }
        weapon_index = index;
        well_local = wells[index];
        well_known = wells_known[index];
    }

    /// The pouch had no spare magazine: the hand is empty again.
    void NoFreshMagazine() {
        if (stage == Stage::Carrying) {
            stage = Stage::Empty;
            holding_pulled = false;
        }
    }

    /// The magazine release button: a loaded weapon's magazine drops out (not into the hand).
    /// False when there is none to release.
    bool ReleaseMagazine(const std::optional<Vec3>& into_hand_at = std::nullopt) {
        if (stage != Stage::Loaded) {
            return false;
        }
        stage = Stage::Empty;
        grip_pull = false;
        // 17 Dec: with the other hand squeezed at the magazine, it drops into that hand (to
        // look at its rounds, or put it back), as a pulled one does.
        holding_pulled = into_hand_at.has_value();
        if (into_hand_at) {
            grabbed_at = *into_hand_at;
            // It can go straight back in (17 Dec: brought to 2 cm of the well, it stayed in
            // the hand: it had to go 12 cm from where it was caught first).
            left_chest = true;
            last_to_weapon = -1.0f;
        }
        return true;
    }

    /// The magazine that was pulled out is still held.
    bool HoldingPulled() const {
        return holding_pulled;
    }

    /// The game's own distance from the magazine in the hand to its place on the gun, metres
    /// (none when not known).
    void SetGameWell(const std::optional<float>& metres) {
        game_well = metres;
    }

    /// Whether the left hand can pull this gun's magazine out (pistols); if not, only B does.
    void SetPullByHand(bool allowed) {
        pull_by_hand = allowed;
    }

    /// The gun waits to be racked (its chamber is empty).
    void SetNeedsRack(bool needed) {
        needs_rack = needed;
    }

    /// Where this gun's charging handle / slide is (17 Dec: the first guess sat at the wrist,
    /// on its right; the rifle's handle is up by its ammo counter).
    void SetRackSpot(const Vec3& spot) {
        settings.rack_spot = spot;
    }

    /// Where the gun's own charging handle / slide is, found in the game (none: the guess).
    void SetRackWorld(const std::optional<Vec3>& spot) {
        rack_world = spot;
    }

    /// Where the charging handle / slide is, from the gun hand, in its own axes.
    Vec3 RackSpot() const {
        return settings.rack_spot;
    }

    /// How the weapon hand is turned this update (none when not seen).
    void SetWeaponTurn(const std::optional<Quat>& weapon_turn) {
        turn = weapon_turn;
    }

    /// The other hand is on the weapon's front grip (the free arm has it there).
    void SetOnFrontGrip(bool on, double seconds) {
        if (on_front_grip && !on) {
            unlocked_until = seconds + 0.6;
        }
        on_front_grip = on;
    }

    /// The other hand is right by the gun (a squeeze there is never a grenade).
    void SetNearGun(bool on) {
        near_gun = on;
    }

    void Reset() {
        stage = Stage::Loaded;
        was_squeezed = false;
        grip_taken = false;
        holding_pulled = false;
        grip_pull = false;
        need_release = false;
        press_until = 0.0;
    }

private:
    bool AtChest(const Vec3& hand, const Vec3& head) const {
        const float below = head.y - hand.y;
        const float dx = hand.x - head.x;
        const float dz = hand.z - head.z;
        return below >= settings.chest_below_min && below <= settings.chest_below_max &&
               std::sqrt(dx * dx + dz * dz) <= settings.chest_across;
    }
    /// The belt pouches: lower down, at the hips (only used with the magazine out, so a squeeze
    /// there otherwise stays the game's).
    bool AtBelt(const Vec3& hand, const Vec3& head) const {
        const float below = head.y - hand.y;
        const float dx = hand.x - head.x;
        const float dz = hand.z - head.z;
        return below > settings.chest_below_max && below <= settings.belt_below_max &&
               std::sqrt(dx * dx + dz * dz) <= settings.belt_across;
    }

    /// The fresh magazine is let go of. Right at the weapon hand (as at a pistol's handle,
    /// where the two controllers meet, the hand opens or tracking slips as it pushes up: 17
    /// Dec, four pistol magazines dropped) that is it going in; anywhere else it falls.
    void LetGoOfFresh(double seconds, Result& result) {
        result.let_go_at = last_to_weapon;
        // (Letting go is deliberate: no need to have come away from the pouch first. 17 Dec:
        // let go 5 cm from the well and still dropped, the well being near the pouch.)
        if (last_to_weapon >= 0.0f && last_to_weapon <= let_go_limit) {
            stage = Stage::Loaded;
            just_in_until = seconds + 1.0; // (17 Dec: a pistol's went in and was pulled straight back out)
                need_release = true;
            press_until = seconds + settings.press_for;
            result.press = true;
            result.buzz = Buzz::BothHands;
            result.let_go_in = true;
        } else {
            stage = Stage::Empty;
        }
        last_to_weapon = -1.0f;
    }

    /// From a squeeze at the front grip: the hand has gone down from the gun (its own down,
    /// -Y of the controller), as a magazine comes out, not just about with it (17 Dec: holding
    /// the Taylor's front, its magazine came out just after going in).
    bool GripPulledDown(const Vec3& weapon, const Vec3& other) const {
        const Vec3 now{other.x - weapon.x, other.y - weapon.y, other.z - weapon.z};
        const Vec3 moved{now.x - grabbed_at.x, now.y - grabbed_at.y, now.z - grabbed_at.z};
        if (!turn) {
            return moved.y <= -settings.grip_pulled_out;
        }
        const Vec3 local = Rotate(Conjugate(*turn), moved);
        return local.y <= -settings.grip_pulled_out &&
               std::abs(local.y) >= std::sqrt(local.x * local.x + local.z * local.z);
    }

    static float Distance(const Vec3& a, const Vec3& b) {
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float dz = a.z - b.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    Settings settings;
    Stage stage{Stage::Loaded};
    bool was_squeezed{};
    bool grip_taken{};
    bool left_chest{};
    bool on_front_grip{};
    bool near_gun{};
    bool holding_pulled{};
    double unlocked_until{};
    float last_to_weapon{-1.0f};
    float let_go_limit{0.20f};
    std::optional<Quat> turn;
    std::optional<float> game_well;
    bool needs_rack{};
    std::optional<Vec3> rack_world;
    bool pull_by_hand{true};
    bool racking{};
    Vec3 rack_from{};
    Vec3 well_local{};
    bool well_known{};
    static constexpr unsigned Wells = 16;
    Vec3 wells[Wells]{};
    bool wells_known[Wells]{};
    unsigned weapon_index{Wells};
    bool grip_pull{};
    double just_in_until{};
    bool need_release{}; // in just now: no pull until the grip has been let go
    Vec3 grabbed_at{};
    double press_until{};
};

} // namespace Core::Vr
