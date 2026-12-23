// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>

#include "common/logging/log.h"
#include "core/libraries/move/move.h"
#include "core/vr/full_vr_controls.h"
#include "core/vr/reload_driver.h"
#include "core/vr/vr_cues.h"

namespace Core::Vr {

namespace {

using FullVr::Distance;
using FullVr::Inverse;
using FullVr::Minus;
using FullVr::Plus;
using FullVr::Times;
using Mag = Libraries::Move::MagazineEvent;

constexpr std::array<const char*, 4> Stages{"magazine in", "taking the magazine out",
                                            "magazine out", "fresh magazine in hand"};

/// Where the handle is guessed until the game's model has said (above the gun hand and a little
/// behind it, in the gun's axes as the game is told them: +Y its top, +Z its back).
constexpr Vec3 RifleHandle{0.0f, 0.09f, 0.02f};
constexpr Vec3 PistolHandle{0.0f, 0.07f, 0.03f};
/// The game's spot is taken only while the gun hand moves less than this between frames (it was
/// read a game frame earlier), and only this near the hand (bench 22 Dec: a SPAS's pump is 51 cm
/// ahead of it; with 30 cm it was never taken and the rack was guessed above the grip).
constexpr float Still = 0.01f;
constexpr float Near = 0.60f;
constexpr int Samples = 3;

} // namespace

void ReloadDriver::Buzz(Output& out, bool gun_hand, float amplitude, long long nanoseconds) const {
    if (out.pulse_count < static_cast<int>(out.pulses.size())) {
        out.pulses[out.pulse_count++] = {gun_hand, amplitude, nanoseconds};
    }
}

std::optional<Vec3> ReloadDriver::InGunFrame(const Frame& frame, const Vec3& point) const {
    if (!frame.gun_hand) {
        return std::nullopt;
    }
    return Rotate(Inverse(frame.gun_hand->orientation), Minus(point, frame.gun_hand->position));
}

bool ReloadDriver::ShellAtPouch(const Frame& frame) const {
    if (!frame.gun_held || !frame.other_hand || !Libraries::Move::ShellsWanted()) {
        return false;
    }
    if (frame.pouch &&
        Distance(*frame.other_hand, *frame.pouch) <= FullVr::BodyPlaces::ShellsReach) {
        return true;
    }
    // Anywhere at the hips too: a player who looks down at the pouch bends, and the place worked
    // out from the head goes astray (bench 22 Dec: the hand at the pouch, the head turned down 75
    // degrees, was 0.2 m "off" it and the squeeze took nothing).
    if (!frame.head) {
        return false;
    }
    const float below = frame.head->y - frame.other_hand->y;
    const float dx = frame.other_hand->x - frame.head->x;
    const float dz = frame.other_hand->z - frame.head->z;
    return below >= FullVr::BodyPlaces::HipsBelow &&
           std::sqrt(dx * dx + dz * dz) <= FullVr::BodyPlaces::HipsAcross;
}

bool ReloadDriver::FreeHandBusy(const Frame& frame) const {
    if (reload.GetStage() != ManualReload::Stage::Loaded || reload.HoldingPulled()) {
        return true;
    }
    if (!frame.gun_held) {
        return false;
    }
    if (rack.Holding() || ShellAtPouch(frame)) {
        return true;
    }
    if (!Libraries::Move::NeedsRack() || !frame.other_hand) {
        return false;
    }
    const auto hand = InGunFrame(frame, *frame.other_hand);
    return hand && rack.InReach(*hand);
}

bool ReloadDriver::FreeHandCommitted(const Frame& frame) const {
    if (reload.GetStage() == ManualReload::Stage::Carrying || reload.HoldingPulled()) {
        return true;
    }
    if (!frame.gun_held) {
        return false;
    }
    if (rack.Holding()) {
        return true;
    }
    if (!Libraries::Move::NeedsRack() || !frame.other_hand) {
        return false;
    }
    const auto hand = InGunFrame(frame, *frame.other_hand);
    return hand && rack.InReach(*hand);
}

void ReloadDriver::PlaceHandle(const Frame& frame) {
    Learnt& l = learnt[std::min(Libraries::Move::HeldGunIndex(), 15u)];
    const bool still = frame.gun_hand && gun_was &&
                       Distance(frame.gun_hand->position, *gun_was) < Still;
    gun_was = frame.gun_hand ? std::optional<Vec3>{frame.gun_hand->position} : std::nullopt;
    float at[3], axis[3];
    if (still && Libraries::Move::RackPartSpot(at, axis)) {
        const Vec3 a{at[0], at[1], at[2]};
        const Vec3 b{axis[0], axis[1], axis[2]};
        if (std::sqrt(FullVr::Dot(a, a)) <= Near && std::abs(FullVr::Dot(b, b) - 1.0f) < 0.1f) {
            const float k = l.samples == 0 ? 1.0f : 0.2f;
            l.at = Plus(Times(l.at, 1.0f - k), Times(a, k));
            const Vec3 back = Plus(Times(l.back, 1.0f - k), Times(b, k));
            const float length = std::sqrt(FullVr::Dot(back, back));
            if (length > 1e-3f) {
                l.back = Times(back, 1.0f / length);
            }
            ++l.samples;
        }
    }
    if (l.samples >= Samples) {
        rack.SetHandle(l.at, l.back);
        handle_from_game = true;
        return;
    }
    handle_from_game = false;
    if (!frame.gun_hand) {
        return;
    }
    const FullVr::Game game = Libraries::Move::ModeGame();
    const bool pistol = game.weapon >= 0 && game.weapon == game.pistol;
    const Quat told = frame.gun_turn.value_or(frame.gun_hand->orientation);
    const Quat back = Inverse(frame.gun_hand->orientation);
    rack.SetHandle(Rotate(back, Rotate(told, pistol ? PistolHandle : RifleHandle)),
                   Rotate(back, Rotate(told, Vec3{0.0f, 0.0f, 1.0f})));
}

ReloadDriver::Output ReloadDriver::Update(const Frame& frame) {
    Output out;
    const double seconds = frame.seconds;
    if (!life_known || frame.life != life) {
        // A new character has a loaded gun and nothing in its hands.
        life_known = true;
        life = frame.life;
        reload.Reset();
        rack.Reset();
        learnt = {};
        rack_squeeze = false;
    }
    if (!frame.gun_held) {
        // Reloading needs the gun in the hand: meanwhile the reload waits where it is, and the
        // magazine release does nothing.
        release_was = frame.release;
        return out;
    }
    const auto magazine_at = [&]() -> std::optional<Vec3> {
        float spot[3];
        if (!frame.gun_hand || !Libraries::Move::MagazineSpot(spot)) {
            return std::nullopt;
        }
        return Plus(frame.gun_hand->position,
                    Rotate(frame.gun_hand->orientation, Vec3{spot[0], spot[1], spot[2]}));
    };

    if (frame.release && !release_was) {
        // With the other hand squeezed at the magazine (not locked on the front grip), it drops
        // into that hand (17 Dec, G: to see its rounds).
        std::optional<Vec3> catch_at;
        float to_mag = -1.0f;
        if (const auto mag = magazine_at(); mag && frame.other_hand) {
            to_mag = Distance(*frame.other_hand, *mag);
            // (17 Dec: a hand on the magazine read 17-22 cm from its top.)
            if (frame.other_grip >= 0.5f && !frame.on_front_grip && to_mag <= 0.26f) {
                catch_at = *frame.other_hand;
            }
        }
        if (reload.ReleaseMagazine(catch_at)) {
            if (!catch_at) {
                Libraries::Move::RequestEjectMagazine();
            }
            LOG_INFO(Core_Vr,
                     "Manual reload: magazine released with the button ({}; the other hand "
                     "{:.2f} m from it, grip {:.1f})",
                     catch_at ? "into the hand" : "dropped", to_mag, frame.other_grip);
        }
    }
    release_was = frame.release;

    reload.SetOnFrontGrip(frame.on_front_grip, seconds);
    reload.SetNearGun(frame.near_gun);
    reload.SetWeaponTurn(frame.gun_hand ? std::optional<Quat>{frame.gun_hand->orientation}
                                        : std::nullopt);
    reload.SetWeapon(Libraries::Move::HeldGunIndex());
    const bool pressed = frame.other_grip >= 0.5f && !squeeze_was;
    squeeze_was = frame.other_grip >= 0.5f;
    {
        // Every gun's magazine comes out with B; or (17 Dec, G: "just grip the magazine and pull
        // it out") with the hand nearer the magazine than the front grip, within 18 cm of its
        // middle, a squeeze there and a pull down.
        bool by_mag = false;
        float to_mag = -1.0f;
        if (const auto mag = magazine_at(); mag && frame.other_hand) {
            to_mag = Distance(*frame.other_hand, *mag);
            by_mag = !Libraries::Move::FreeHandOnFrontGrip() &&
                     ((Libraries::Move::HandNearerMagazine() && to_mag <= 0.18f) ||
                      to_mag <= FullVr::Mapper::MagazineTake);
        }
        Libraries::Move::SetHandToMagazine(to_mag);
        reload.SetPullByHand(by_mag);
        if (pressed) {
            LOG_INFO(Core_Vr,
                     "Manual reload: squeeze {:.2f} m from the magazine's middle ({}; on the "
                     "front grip: {})",
                     to_mag, by_mag ? "can pull it" : "not for pulling",
                     Libraries::Move::FreeHandOnFrontGrip());
        }
    }
    const float game_cm = Libraries::Move::MagazineToWellCm();
    if (Libraries::Move::TakePouchEmpty()) {
        reload.NoFreshMagazine();
        LOG_INFO(Core_Vr, "Manual reload: no spare magazines left in the pouch");
    }
    reload.SetGameWell(game_cm >= 0.0f ? std::optional<float>{game_cm / 100.0f} : std::nullopt);
    {
        // A pump shotgun's shells: taken at the pouch with the gun still loaded (a tick says the
        // hand is there).
        const bool at_pouch = ShellAtPouch(frame);
        reload.SetShellFromPouch(at_pouch);
        if (at_pouch && !at_pouch_was && reload.GetStage() == ManualReload::Stage::Loaded) {
            Buzz(out, false, 0.3f, 20'000'000);
            LOG_INFO(Core_Vr, "Manual reload: the free hand is at the shells ({:.2f} m from them)",
                     Distance(*frame.other_hand, *frame.pouch));
        }
        at_pouch_was = at_pouch;
    }

    // The charging handle or slide.
    PlaceHandle(frame);
    const bool wanted = Libraries::Move::NeedsRack();
    if (wanted != wanted_was) {
        wanted_was = wanted;
        const Vec3 h = rack.Handle();
        const Vec3 a = rack.Axis();
        if (wanted) {
            LOG_INFO(Core_Vr,
                     "Manual reload: a rack is wanted; the handle is at ({:.2f} {:.2f} {:.2f}) "
                     "from the gun hand, pulled along ({:.2f} {:.2f} {:.2f}) ({})",
                     h.x, h.y, h.z, a.x, a.y, a.z,
                     handle_from_game ? "from the gun's model" : "guessed");
        } else {
            LOG_INFO(Core_Vr, "Manual reload: no rack wanted now");
        }
    }
    const std::optional<Vec3> hand =
        frame.other_hand ? InGunFrame(frame, *frame.other_hand) : std::nullopt;
    const RackGesture::Result racked = rack.Update(seconds, wanted, hand, frame.other_grip);
    switch (racked.event) {
    case RackGesture::Event::Grabbed:
        rack_squeeze = true;
        Buzz(out, false, 0.35f, 20'000'000);
        Cues::Play(Cue::HandleTaken);
        LOG_INFO(Core_Vr, "Manual reload: handle taken ({:.2f} m from its travel, {})",
                 hand ? rack.Reach(*hand) : -1.0f,
                 handle_from_game ? "the gun's model" : "the guess");
        break;
    case RackGesture::Event::Pulled:
        Libraries::Move::SendMagazineEvent(Mag::Rack);
        Buzz(out, false, 0.9f, 60'000'000);
        Buzz(out, true, 0.6f, 40'000'000);
        Libraries::Move::PlayGunSound(GunSound::HandleBack);
        LOG_INFO(Core_Vr, "Manual reload: handle pulled back {:.3f} m: racked", racked.pull);
        break;
    case RackGesture::Event::Released:
        Buzz(out, false, 0.5f, 30'000'000);
        Libraries::Move::PlayGunSound(GunSound::HandleForward);
        LOG_INFO(Core_Vr, "Manual reload: handle let go");
        break;
    case RackGesture::Event::Dropped:
        LOG_INFO(Core_Vr, "Manual reload: handle let go before it was pulled back far enough");
        break;
    case RackGesture::Event::None:
        if (pressed && wanted && hand && !rack.Holding()) {
            LOG_INFO(Core_Vr, "Manual reload: squeeze {:.2f} m from the handle's travel (not "
                              "taken)",
                     rack.Reach(*hand));
        }
        break;
    }
    // A squeeze that took the handle stays the handle's until let go: the magazine part does not
    // see it.
    if (frame.other_grip < 0.3f) {
        rack_squeeze = false;
    }
    const float reload_grip = rack_squeeze || rack.Holding() ? 0.0f : frame.other_grip;

    const std::optional<Vec3> gun_at =
        frame.gun_hand ? std::optional<Vec3>{frame.gun_hand->position} : std::nullopt;
    const auto done = reload.Update(seconds, gun_at, frame.other_hand, frame.head, reload_grip);
    if (done.let_go_at >= 0.0f) {
        LOG_INFO(Core_Vr,
                 "Manual reload: pouch magazine let go {:.2f} m from the gun's magazine well ({})",
                 done.let_go_at, done.let_go_in ? "counted as in" : "dropped");
    }
    if (done.in_at >= 0.0f) {
        LOG_INFO(Core_Vr, "Manual reload: pouch magazine in at {:.2f} m from the gun's magazine well",
                 done.in_at);
    }
    // A magazine from the pouch already in the hand goes in by itself: the game's reload is not
    // pressed (it would take another spare one).
    if (done.press && !was_pressing) {
        fresh_press = Libraries::Move::FreshMagazineInHand();
    }
    was_pressing = done.press;
    out.press_reload = done.press && !fresh_press;

    const auto stage = reload.GetStage();
    // The magazine in the free hand (17 Dec): the pulled one goes into the hand and drops when
    // the hand lets go; one from the pouch appears in the hand and goes into the gun.
    const bool hand_squeezed = reload_grip >= 0.5f;
    if (stage == ManualReload::Stage::Empty && (last_stage == ManualReload::Stage::Pulling ||
                                                last_stage == ManualReload::Stage::Loaded)) {
        Libraries::Move::PlayGunSound(GunSound::MagazineOut);
    }
    if (stage == ManualReload::Stage::Empty &&
        (last_stage == ManualReload::Stage::Pulling || last_stage == ManualReload::Stage::Loaded) &&
        reload.HoldingPulled()) {
        Libraries::Move::SendMagazineEvent(Mag::Hold);
        held_dropped = false;
    }
    if (stage == ManualReload::Stage::Empty && !hand_squeezed && !held_dropped) {
        Libraries::Move::SendMagazineEvent(Mag::Drop);
        held_dropped = true;
    }
    if (stage == ManualReload::Stage::Carrying && (last_stage == ManualReload::Stage::Empty ||
                                                   last_stage == ManualReload::Stage::Loaded)) {
        Libraries::Move::SendMagazineEvent(Mag::Fresh);
        held_dropped = true;
    }
    if (stage == ManualReload::Stage::Empty && last_stage == ManualReload::Stage::Carrying) {
        Libraries::Move::SendMagazineEvent(Mag::Drop); // let go on the way
    }
    if (stage == ManualReload::Stage::Loaded && last_stage == ManualReload::Stage::Carrying) {
        Libraries::Move::SendMagazineEvent(Mag::Insert);
        if (fresh_press) {
            // Snapped into the well (the game's own reload, when pressed, plays its own sounds).
            Libraries::Move::PlayGunSound(GunSound::MagazineIn);
        }
    }
    if (done.returned) {
        Libraries::Move::SendMagazineEvent(Mag::Return);
        Libraries::Move::PlayGunSound(GunSound::MagazineIn);
        held_dropped = true;
    } else if (stage == ManualReload::Stage::Loaded && last_stage == ManualReload::Stage::Empty &&
               !held_dropped) {
        // Loaded again some other way with one still in the hand: it goes (17 Dec: the
        // Taylor's stayed in the hand, empty, and would not drop).
        Libraries::Move::SendMagazineEvent(Mag::Drop);
        held_dropped = true;
    }
    if (stage == ManualReload::Stage::Pulling && last_stage == ManualReload::Stage::Loaded) {
        Libraries::Move::LearnMagazineHere();
    }
    last_stage = stage;

    if (pressed) {
        // For tuning: how far the hands are apart, and from the head, at each squeeze.
        if (gun_at && frame.other_hand) {
            LOG_INFO(Core_Vr,
                     "Manual reload: grip squeezed {:.2f} m from the weapon hand, {:.2f} m below "
                     "the head ({}){}",
                     Distance(*frame.other_hand, *gun_at),
                     frame.head ? frame.head->y - frame.other_hand->y : 0.0f,
                     Stages[static_cast<size_t>(stage)],
                     rack_squeeze ? ", on the handle" : (done.grip_taken ? ", kept from the game" : ""));
        } else {
            LOG_INFO(Core_Vr, "Manual reload: grip squeezed, a hand not seen");
        }
    }
    if (done.buzz != ManualReload::Buzz::None) {
        Buzz(out, false, 0.6f, 60'000'000);
        if (done.buzz == ManualReload::Buzz::BothHands) {
            Buzz(out, true, 0.8f, 90'000'000);
        }
    }
    if (stage != logged_stage) {
        logged_stage = stage;
        LOG_INFO(Core_Vr, "Manual reload: {}{}", Stages[static_cast<size_t>(stage)],
                 out.press_reload ? " (reload pressed)" : "");
    }
    return out;
}

} // namespace Core::Vr
