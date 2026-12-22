// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Core::Vr::RackGesture, ManualReload's magazine going in, Core::Vr::CueSynth and the
// choice of the game's own gun sounds, run by vr_checks.

#include <cmath>
#include <cstdio>
#include <string_view>
#include <utility>
#include <vector>

#include "core/vr/full_vr_controls.h"
#include "core/vr/gun_sounds.h"
#include "core/vr/manual_reload.h"
#include "core/vr/rack_gesture.h"
#include "core/vr/vr_cues.h"

using Core::Vr::Cue;
using Core::Vr::CueSynth;
using Core::Vr::ManualReload;
using Core::Vr::Pose;
using Core::Vr::Quat;
using Core::Vr::RackGesture;
using Core::Vr::Vec3;
namespace FullVr = Core::Vr::FullVr;

namespace {

int failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                    \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr double Frame = 1.0 / 72.0;

Quat About(const Vec3& axis, float degrees) {
    const float half = degrees * 3.14159265f / 360.0f;
    const float s = std::sin(half);
    return Core::Vr::Normalize({axis.x * s, axis.y * s, axis.z * s, std::cos(half)});
}

/// The free hand as the gun hand's frame sees it.
Vec3 Local(const Pose& gun, const Vec3& hand) {
    return Core::Vr::Rotate(FullVr::Inverse(gun.orientation), FullVr::Minus(hand, gun.position));
}
Vec3 World(const Pose& gun, const Vec3& local) {
    return FullVr::Plus(gun.position, Core::Vr::Rotate(gun.orientation, local));
}

/// A rifle's handle 9 cm above the gun hand, 2 cm behind it, pulled straight back (+Z).
RackGesture Rifle() {
    RackGesture rack;
    rack.SetHandle({0.0f, 0.09f, 0.02f}, {0.0f, 0.0f, 1.0f});
    return rack;
}

struct Run {
    int pulled{};
    int released{};
    int dropped{};
    int grabbed{};
};

/// One rack by script: the hand taken from `from` (gun frame) back `distance` along `way` in
/// `seconds`, the grip shaped by `grip(t)`, the gun moved by `gun(t)`; `hold` seconds there.
template <typename Grip, typename Gun>
Run Rack(RackGesture& rack, double& now, const Vec3& from, const Vec3& way, float distance,
         double seconds, double hold, Grip grip, Gun gun) {
    Run run;
    const auto step = [&](const Vec3& local, float g, double t) {
        const Pose p = gun(t);
        const auto r = rack.Update(now, true, Local(p, World(p, local)), g);
        run.grabbed += r.event == RackGesture::Event::Grabbed;
        run.pulled += r.event == RackGesture::Event::Pulled;
        run.released += r.event == RackGesture::Event::Released;
        run.dropped += r.event == RackGesture::Event::Dropped;
        now += Frame;
    };
    for (double t = 0.0; t < 0.1; t += Frame) {
        step(from, 0.0f, t);
    }
    double t = 0.0;
    for (; t <= seconds; t += Frame) {
        const float k = static_cast<float>(t / seconds);
        step(FullVr::Plus(from, FullVr::Times(way, distance * k)), grip(t), t);
    }
    for (double u = 0.0; u < hold; u += Frame, t += Frame) {
        step(FullVr::Plus(from, FullVr::Times(way, distance)), grip(t), t);
    }
    for (double u = 0.0; u < 0.3; u += Frame, t += Frame) {
        step(FullVr::Plus(from, FullVr::Times(way, distance)), 0.0f, t);
    }
    return run;
}

const auto Firm = [](double) { return 1.0f; };
const auto Still = [](double) { return Pose{}; };

void TakenAnywhereRoundTheHandle() {
    // Every place within the handle's reach takes it: over, beside, behind and ahead of it.
    const std::vector<Vec3> grabs{{0.0f, 0.09f, 0.02f},  {0.06f, 0.09f, 0.02f},
                                  {-0.06f, 0.12f, 0.0f}, {0.0f, 0.17f, 0.05f},
                                  {0.0f, 0.06f, 0.09f},  {0.0f, 0.10f, -0.025f},
                                  {0.05f, 0.05f, 0.05f}};
    for (const Vec3& at : grabs) {
        RackGesture rack = Rifle();
        double now = 0.0;
        const Run run = Rack(rack, now, at, {0.0f, 0.0f, 1.0f}, 0.07f, 0.25, 0.1, Firm, Still);
        CHECK(run.grabbed == 1 && run.pulled == 1);
    }
    // Further off it is not the handle.
    RackGesture rack = Rifle();
    double now = 0.0;
    const Run far = Rack(rack, now, {0.0f, 0.22f, 0.02f}, {0.0f, 0.0f, 1.0f}, 0.07f, 0.25, 0.1,
                         Firm, Still);
    CHECK(far.grabbed == 0 && far.pulled == 0);
    CHECK(rack.InReach({0.08f, 0.09f, 0.02f}));
    CHECK(!rack.InReach({0.0f, -0.05f, -0.25f})); // the front grip
}

void ASqueezeAMomentEarlyTakesIt() {
    // Closing the hand just before it gets there.
    RackGesture rack = Rifle();
    double now = 0.0;
    rack.Update(now, true, Vec3{0.0f, 0.09f, -0.20f}, 1.0f);
    now += 0.2;
    CHECK(rack.Update(now, true, Vec3{0.0f, 0.09f, 0.0f}, 1.0f).event ==
          RackGesture::Event::Grabbed);
    // A squeeze held for long (carrying something) does not.
    RackGesture held = Rifle();
    now = 0.0;
    held.Update(now, true, Vec3{0.0f, -0.3f, 0.0f}, 1.0f);
    now += 1.0;
    CHECK(held.Update(now, true, Vec3{0.0f, 0.09f, 0.0f}, 1.0f).event ==
          RackGesture::Event::None);
    // Nor anything while no rack is wanted.
    RackGesture idle = Rifle();
    CHECK(idle.Update(0.0, false, Vec3{0.0f, 0.09f, 0.0f}, 1.0f).event ==
          RackGesture::Event::None);
}

void AGripThatDipsKeepsHold() {
    // 21 Dec: the grip read under 0.5 for a frame or two during a pull, and each dip let go.
    RackGesture rack = Rifle();
    double now = 0.0;
    const auto dipping = [](double t) {
        const int frame = static_cast<int>(t / Frame);
        return frame % 7 == 3 ? 0.42f : (frame % 11 == 5 ? 0.1f : 0.8f);
    };
    const Run run =
        Rack(rack, now, {0.0f, 0.09f, 0.02f}, {0.0f, 0.0f, 1.0f}, 0.07f, 0.4, 0.1, dipping, Still);
    CHECK(run.grabbed == 1 && run.pulled == 1 && run.dropped == 0);
}

void PulledAlongTheGunNotTheController() {
    // The gun's axis leans 55 degrees from the controller's (the grip pose's +Z runs through the
    // fist): a pull along the gun racks; the same pull straight back along the controller does
    // not reach far enough along the gun.
    const Vec3 back = Core::Vr::Rotate(About({1.0f, 0.0f, 0.0f}, 55.0f), {0.0f, 0.0f, 1.0f});
    RackGesture rack;
    rack.SetHandle({0.0f, 0.10f, 0.0f}, back);
    double now = 0.0;
    CHECK(Rack(rack, now, {0.0f, 0.10f, 0.0f}, back, 0.06f, 0.25, 0.1, Firm, Still).pulled == 1);
    RackGesture again;
    again.SetHandle({0.0f, 0.10f, 0.0f}, back);
    now = 0.0;
    CHECK(Rack(again, now, {0.0f, 0.10f, 0.0f}, {0.0f, 0.0f, 1.0f}, 0.06f, 0.25, 0.1, Firm, Still)
              .pulled == 0);
}

void TheGunMovingDoesNotMatter() {
    // The hand still in the room, the gun pushed forward (a pistol racked by pushing it away),
    // turning as it goes.
    RackGesture rack;
    rack.SetHandle({0.0f, 0.07f, 0.03f}, {0.0f, 0.0f, 1.0f});
    double now = 0.0;
    const Pose start{{0.2f, 1.1f, -0.3f}, About({0.0f, 1.0f, 0.0f}, 30.0f)};
    const Vec3 hand = World(start, {0.0f, 0.07f, 0.03f});
    Run run;
    for (int i = 0; i < 60; ++i) {
        const float k = std::min(1.0f, static_cast<float>(i) / 30.0f);
        const Pose gun{World(start, {0.0f, 0.0f, -0.07f * k}),
                       Core::Vr::Normalize(FullVr::Product(start.orientation,
                                                           About({0.0f, 0.0f, 1.0f}, 20.0f * k)))};
        const auto r = rack.Update(now, true, Local(gun, hand), i < 45 ? 1.0f : 0.0f);
        run.grabbed += r.event == RackGesture::Event::Grabbed;
        run.pulled += r.event == RackGesture::Event::Pulled;
        run.released += r.event == RackGesture::Event::Released;
        now += Frame;
    }
    CHECK(run.grabbed == 1 && run.pulled == 1 && run.released == 1);
    // And the pull is the same however the gun hand is turned in the room.
    for (float degrees : {0.0f, 90.0f, 180.0f, -120.0f}) {
        RackGesture turned = Rifle();
        double t0 = 0.0;
        const Pose gun{{0.0f, 1.0f, 0.0f}, About({0.3f, 0.9f, 0.3f}, degrees)};
        const auto at = [&](double) { return gun; };
        CHECK(Rack(turned, t0, {0.0f, 0.09f, 0.02f}, {0.0f, 0.0f, 1.0f}, 0.07f, 0.25, 0.1, Firm, at)
                  .pulled == 1);
    }
}

void AHandDriftingOffTheLineStillRacks() {
    RackGesture rack = Rifle();
    double now = 0.0;
    // Back 6 cm while drifting 8 cm to the side and 6 cm up.
    const Vec3 way = FullVr::Times(Vec3{0.08f, 0.06f, 0.06f}, 1.0f / 0.06f);
    const Run run = Rack(rack, now, {0.0f, 0.09f, 0.02f}, way, 0.06f, 0.3, 0.1, Firm, Still);
    CHECK(run.pulled == 1);
}

void NoSingleFrameDecides() {
    // A tracking jump for one frame does not rack.
    RackGesture rack = Rifle();
    double now = 0.0;
    rack.Update(now, true, Vec3{0.0f, 0.09f, 0.02f}, 1.0f);
    now += Frame;
    CHECK(rack.Holding());
    CHECK(rack.Update(now, true, Vec3{0.0f, 0.09f, 0.12f}, 1.0f).event ==
          RackGesture::Event::None);
    now += Frame;
    CHECK(rack.Update(now, true, Vec3{0.0f, 0.09f, 0.03f}, 1.0f).event ==
          RackGesture::Event::None);
    // Nor does a grip open for one frame let go.
    now += Frame;
    rack.Update(now, true, Vec3{0.0f, 0.09f, 0.03f}, 0.0f);
    now += Frame;
    rack.Update(now, true, Vec3{0.0f, 0.09f, 0.03f}, 1.0f);
    CHECK(rack.Holding());
    // The hand lost for a moment keeps hold too, and the pull goes on from where it was.
    for (int i = 0; i < 10; ++i) {
        now += Frame;
        rack.Update(now, true, std::nullopt, 1.0f);
    }
    CHECK(rack.Holding());
    now += Frame;
    rack.Update(now, true, Vec3{0.0f, 0.09f, 0.08f}, 1.0f);
    now += Frame;
    CHECK(rack.Update(now, true, Vec3{0.0f, 0.09f, 0.08f}, 1.0f).event ==
          RackGesture::Event::Pulled);
}

void FarEnoughStaysRackedWhateverTheHandDoes() {
    // Let go right at full pull: racked, then let go.
    RackGesture rack = Rifle();
    double now = 0.0;
    Run run;
    const auto step = [&](float z, float grip) {
        const auto r = rack.Update(now, true, Vec3{0.0f, 0.09f, z}, grip);
        run.pulled += r.event == RackGesture::Event::Pulled;
        run.released += r.event == RackGesture::Event::Released;
        run.dropped += r.event == RackGesture::Event::Dropped;
        now += Frame;
    };
    step(0.02f, 1.0f);
    step(0.04f, 1.0f);
    step(0.066f, 1.0f);
    for (int i = 0; i < 20; ++i) {
        step(0.067f, 0.0f);
    }
    CHECK(run.pulled == 1 && run.released == 1 && run.dropped == 0);
    // Or back to where it took hold, still squeezed: racked, then the handle goes forward.
    RackGesture back = Rifle();
    now = 0.0;
    int pulled = 0, released = 0;
    for (float z : {0.02f, 0.05f, 0.07f, 0.075f, 0.05f, 0.03f, 0.02f}) {
        const auto r = back.Update(now, true, Vec3{0.0f, 0.09f, z}, 1.0f);
        pulled += r.event == RackGesture::Event::Pulled;
        released += r.event == RackGesture::Event::Released;
        now += Frame;
    }
    CHECK(pulled == 1 && released == 1 && !back.Holding());
    // Let go short of it: nothing, and it can be taken again.
    RackGesture short_of = Rifle();
    now = 0.0;
    const Run early = Rack(short_of, now, {0.0f, 0.09f, 0.02f}, {0.0f, 0.0f, 1.0f}, 0.03f, 0.2,
                           0.05, Firm, Still);
    CHECK(early.pulled == 0 && early.dropped == 1 && !short_of.Holding());
    CHECK(Rack(short_of, now, {0.0f, 0.09f, 0.02f}, {0.0f, 0.0f, 1.0f}, 0.07f, 0.2, 0.05, Firm,
               Still)
              .pulled == 1);
}

void TwentyRacksOfEveryKind() {
    // Grab points across the reach, quick and slow pulls, drift, grips that dip, a gun that
    // moves: all of them rack.
    std::uint32_t seed = 12345;
    const auto random = [&](float lo, float hi) {
        seed = seed * 1664525u + 1013904223u;
        return lo + (hi - lo) * static_cast<float>(seed >> 8) / 16777216.0f;
    };
    int racked = 0;
    for (int i = 0; i < 20; ++i) {
        RackGesture rack = Rifle();
        double now = 0.0;
        const Vec3 at{random(-0.06f, 0.06f), 0.09f + random(-0.05f, 0.05f),
                      0.02f + random(-0.04f, 0.06f)};
        const Vec3 way{random(-0.6f, 0.6f), random(-0.4f, 0.6f), 1.0f};
        const float distance = random(0.055f, 0.10f);
        const double seconds = random(0.08f, 0.6f);
        const float dip = random(0.1f, 0.45f);
        const int period = 4 + i % 5;
        const auto grip = [&](double t) {
            return static_cast<int>(t / Frame) % period == 1 ? dip : 0.9f;
        };
        const Pose base{{random(-0.3f, 0.3f), 1.0f, -0.3f},
                        About({random(-1.0f, 1.0f), 1.0f, random(-1.0f, 1.0f)}, random(-90, 90))};
        const float sway = random(0.0f, 0.04f);
        const auto gun = [&](double t) {
            return Pose{World(base, {sway * std::sin(static_cast<float>(t) * 9.0f), 0.0f, 0.0f}),
                        base.orientation};
        };
        racked += Rack(rack, now, at, way, distance, seconds, random(0.0f, 0.2f), grip, gun).pulled;
    }
    CHECK(racked == 20);
}

void AMagazineGoesInGenerously() {
    // A fresh magazine from the pouch, held 11.5 cm from its place on the gun as the game
    // measures it: in. At 13 cm: not yet.
    for (const float at : {0.115f, 0.13f}) {
        ManualReload reload;
        const Vec3 gun{0.2f, 1.2f, -0.4f};
        const Vec3 head{0.0f, 1.6f, 0.0f};
        reload.ReleaseMagazine();
        double now = 0.0;
        reload.Update(now, gun, Vec3{-0.2f, 0.95f, -0.05f}, head, 0.0f);
        now += Frame;
        CHECK(reload.Update(now, gun, Vec3{-0.2f, 0.95f, -0.05f}, head, 1.0f).buzz ==
              ManualReload::Buzz::OtherHand);
        CHECK(reload.GetStage() == ManualReload::Stage::Carrying);
        bool in = false;
        reload.SetGameWell(0.30f);
        for (int i = 0; i < 20; ++i) {
            now += Frame;
            in = in || reload.Update(now, gun, Vec3{0.1f, 1.1f, -0.4f}, head, 1.0f).press;
        }
        CHECK(!in);
        reload.SetGameWell(at);
        now += Frame;
        const auto r = reload.Update(now, gun, Vec3{0.15f, 1.15f, -0.4f}, head, 1.0f);
        CHECK(r.press == (at < 0.12f));
        CHECK((r.buzz == ManualReload::Buzz::BothHands) == (at < 0.12f));
    }
}

void AShellIsTakenWithTheGunLoaded() {
    const Vec3 gun{0.2f, 1.2f, -0.4f};
    const Vec3 head{0.0f, 1.6f, 0.0f};
    const Vec3 hip{-0.2f, 0.85f, 0.0f};
    // A squeeze at the hip with the gun loaded: nothing, unless the gun takes shells there.
    for (const bool shells : {false, true}) {
        ManualReload reload;
        double now = 0.0;
        reload.SetShellFromPouch(shells);
        reload.Update(now, gun, hip, head, 0.0f);
        now += Frame;
        const auto r = reload.Update(now, gun, hip, head, 1.0f);
        CHECK((reload.GetStage() == ManualReload::Stage::Carrying) == shells);
        CHECK((r.buzz == ManualReload::Buzz::OtherHand) == shells);
        CHECK(r.grip_taken == shells);
        if (!shells) {
            continue;
        }
        // Away from the hip it no longer matters, and the shell goes in at the loading port.
        reload.SetShellFromPouch(false);
        reload.SetGameWell(0.30f);
        for (int i = 0; i < 10; ++i) {
            now += Frame;
            CHECK(!reload.Update(now, gun, Vec3{0.1f, 1.1f, -0.4f}, head, 1.0f).press);
        }
        reload.SetGameWell(0.08f);
        now += Frame;
        CHECK(reload.Update(now, gun, Vec3{0.15f, 1.15f, -0.4f}, head, 1.0f).press);
        CHECK(reload.GetStage() == ManualReload::Stage::Loaded);
    }
    // Let go on the way, the shell falls; the next comes from the hip as a magazine would.
    ManualReload reload;
    double now = 0.0;
    reload.SetShellFromPouch(true);
    reload.Update(now, gun, hip, head, 0.0f);
    now += Frame;
    reload.Update(now, gun, hip, head, 1.0f);
    reload.SetShellFromPouch(false);
    reload.SetGameWell(0.40f);
    now += Frame;
    reload.Update(now, gun, Vec3{-0.1f, 1.0f, -0.3f}, head, 1.0f);
    now += Frame;
    CHECK(!reload.Update(now, gun, Vec3{-0.1f, 1.0f, -0.3f}, head, 0.0f).let_go_in);
    CHECK(reload.GetStage() == ManualReload::Stage::Empty);
    now += Frame;
    reload.Update(now, gun, hip, head, 1.0f);
    CHECK(reload.GetStage() == ManualReload::Stage::Carrying);
}

void CuesAreShortAndQuiet() {
    for (std::uint32_t c = 0; c < static_cast<std::uint32_t>(Cue::Count); ++c) {
        const Cue cue = static_cast<Cue>(c);
        CHECK(CueSynth::Length(cue) <= 0.2);
        CHECK(CueSynth::Peak(cue) <= 0.7f);
        CueSynth synth;
        synth.Start(cue);
        std::vector<float> out(2 * 48000 / 4, 0.0f);
        synth.Render(out.data(), 48000 / 4, 2, 48000);
        float loudest = 0.0f;
        bool finite = true;
        for (float v : out) {
            loudest = std::max(loudest, std::abs(v));
            finite = finite && std::isfinite(v);
        }
        CHECK(finite && loudest > 0.01f && loudest <= CueSynth::Peak(cue));
        CHECK(!synth.Playing());
    }
    // Only the first two of eight channels hear it.
    CueSynth synth;
    synth.Start(Cue::MagazineSeated);
    std::vector<float> eight(8 * 512, 0.0f);
    synth.Render(eight.data(), 512, 8, 48000);
    bool others_silent = true;
    for (size_t i = 0; i < eight.size(); ++i) {
        others_silent = others_silent && (i % 8 < 2 || eight[i] == 0.0f);
    }
    CHECK(others_silent);
}

// The events of the guns' reload animations as the 1.83 pak has them (time in seconds, name; the
// handle is the event's place in the list).
using Event = Core::Vr::ReloadEvent<int>;
using Choice = Core::Vr::GunSoundChoice<int>;
using Core::Vr::GunSound;

std::vector<Event> Events(std::initializer_list<std::pair<float, std::string_view>> list,
                          int first = 0) {
    std::vector<Event> events;
    for (const auto& [at, name] : list) {
        events.push_back({at, name, first++});
    }
    return events;
}

std::string_view Chosen(const Choice& choice, GunSound sound) {
    const auto pick = choice.Of(sound);
    return pick ? pick->name : std::string_view{};
}

void EveryGunHasTheGamesOwnSounds() {
    using Core::Vr::KindOfEvent;
    CHECK(KindOfEvent("WE_sfx_USP_Bolt_Clip_In")->sound == GunSound::MagazineIn);
    CHECK(KindOfEvent("WE_sfx_USP_Bolt_Clip_Out")->sound == GunSound::MagazineOut);
    CHECK(KindOfEvent("WE_sfx_MP5_Bolt_Open")->sound == GunSound::HandleBack);
    CHECK(KindOfEvent("WE_Sfx_SPAS_Slide_Forward")->sound == GunSound::HandleForward);
    CHECK(KindOfEvent("WE_SFX_M15_Bolt_Stop_Slap")->rank == 1);
    CHECK(!KindOfEvent("WE_sfx_Rifle_Mag_Impact_Concrete"));
    CHECK(!KindOfEvent("WE_Sfx_Python_Push_Button_Clip"));

    // M15: its reload has all four; the one from empty only slaps the bolt stop.
    Choice m15;
    m15.Offer(Events({{0.058f, "WE_sfx_m15_Clip_Out"},
                      {0.712f, "WE_sfx_m15_Clip_In"},
                      {1.566f, "WE_sfx_m15_Bolt_Forward"},
                      {1.335f, "WE_sfx_m15_Bolt_Back"}}));
    m15.Offer(Events({{0.08f, "WE_sfx_m15_Clip_Out"},
                      {0.718f, "WE_sfx_m15_Clip_In"},
                      {1.331f, "WE_SFX_M15_Bolt_Stop_Slap"}},
                     10));
    CHECK(Chosen(m15, GunSound::MagazineOut) == "WE_sfx_m15_Clip_Out");
    CHECK(m15.Of(GunSound::MagazineOut)->animation == 0);
    CHECK(Chosen(m15, GunSound::MagazineIn) == "WE_sfx_m15_Clip_In");
    CHECK(Chosen(m15, GunSound::HandleBack) == "WE_sfx_m15_Bolt_Back");
    CHECK(Chosen(m15, GunSound::HandleForward) == "WE_sfx_m15_Bolt_Forward");
    CHECK(m15.Of(GunSound::HandleForward)->handle == 2);

    // MP5: open, close, magazine in, close again: the handle is the first open and close.
    Choice mp5;
    mp5.Offer(Events({{0.099f, "WE_sfx_MP5_Clip_Out"},
                      {0.463f, "WE_sfx_MP5_Bolt_Open"},
                      {0.664f, "WE_sfx_MP5_Bolt_Close"},
                      {1.365f, "WE_sfx_MP5_Clip_In"},
                      {1.701f, "WE_sfx_MP5_Bolt_Close"}}));
    CHECK(Chosen(mp5, GunSound::HandleBack) == "WE_sfx_MP5_Bolt_Open");
    CHECK(mp5.Of(GunSound::HandleForward)->handle == 2);

    // FN P90: close, open, close: forward is the close after the open.
    Choice p90;
    p90.Offer(Events({{0.466f, "WE_sfx_MP5_Clip_Out"},
                      {1.339f, "WE_sfx_MP5_Clip_In"},
                      {1.671f, "WE_sfx_MP5_Bolt_Close"},
                      {2.051f, "WE_sfx_MP5_Bolt_Open"},
                      {2.156f, "WE_sfx_MP5_Bolt_Close"}}));
    CHECK(p90.Of(GunSound::HandleForward)->handle == 4);

    // M1A: the bolt released with the magazine out comes before the handle's pull and release.
    Choice m1a;
    m1a.Offer(Events({{0.047f, "WE_sfx_m15_Clip_Out"},
                      {0.968f, "WE_sfx_USP_Bolt_Forward"},
                      {1.227f, "WE_sfx_m15_Clip_In"},
                      {1.765f, "WE_sfx_m15_Bolt_Back"},
                      {1.965f, "WE_sfx_m15_Bolt_Forward"}}));
    CHECK(Chosen(m1a, GunSound::HandleForward) == "WE_sfx_m15_Bolt_Forward");

    // Colt 1911: only its reload from empty pulls the slide; the pair comes from there.
    Choice colt;
    colt.Offer(Events({{0.167f, "WE_sfx_Deagle_Clip_Out"},
                       {0.704f, "WE_sfx_USP_Bolt_Forward"},
                       {0.959f, "WE_sfx_Deagle_Clip_In"}}));
    colt.Offer(Events({{0.166f, "WE_sfx_Deagle_Clip_Out"},
                       {0.729f, "WE_sfx_USP_Bolt_Back"},
                       {0.954f, "WE_sfx_Deagle_Clip_In"},
                       {1.533f, "WE_sfx_Deagle_Bolt_Forward"}},
                      10));
    CHECK(Chosen(colt, GunSound::HandleBack) == "WE_sfx_USP_Bolt_Back");
    CHECK(Chosen(colt, GunSound::HandleForward) == "WE_sfx_Deagle_Bolt_Forward");
    CHECK(colt.Of(GunSound::MagazineIn)->animation == 0);

    // Sten: no handle in its reload, none paired anywhere but in the one from empty.
    Choice sten;
    sten.Offer(Events({{0.237f, "WE_sfx_MP5_Clip_Out"}, {1.254f, "WE_sfx_AK47_Clip_In"}}));
    sten.Offer(Events({{0.239f, "WE_sfx_MP5_Clip_Out"},
                       {1.255f, "WE_sfx_AK47_Clip_In"},
                       {1.829f, "WE_sfx_MP5_Bolt_Open"},
                       {2.004f, "WE_sfx_MP5_Bolt_Close"}},
                      10));
    CHECK(Chosen(sten, GunSound::HandleBack) == "WE_sfx_MP5_Bolt_Open");
    CHECK(sten.Of(GunSound::HandleForward)->handle == 13);

    // SPAS: a shell for a magazine, the pump from the reload's end; nothing for magazine out.
    Choice spas;
    spas.Offer(Events({{0.9f, "WE_SFX_SingleShotGunShell_Load"}}));
    spas.Offer(Events({{0.506f, "WE_SFX_SingleShotGunShell_Load"}}, 10));
    spas.Offer(Events({{0.733f, "WE_Sfx_SPAS_Slide_Back"}, {0.83f, "WE_Sfx_SPAS_Slide_Forward"}},
                      20));
    CHECK(!spas.Of(GunSound::MagazineOut));
    CHECK(spas.Of(GunSound::MagazineIn)->handle == 0);
    CHECK(Chosen(spas, GunSound::HandleBack) == "WE_Sfx_SPAS_Slide_Back");
    CHECK(Chosen(spas, GunSound::HandleForward) == "WE_Sfx_SPAS_Slide_Forward");

    // Honey Badger from empty alone: no handle pulled, the bolt stop for forward.
    Choice badger;
    badger.Offer(Events({{0.134f, "WE_sfx_AK47_Clip_Out"},
                         {0.832f, "WE_sfx_AK47_Clip_In"},
                         {1.271f, "WE_SFX_M15_Bolt_Stop_Slap"}}));
    CHECK(!badger.Of(GunSound::HandleBack));
    CHECK(Chosen(badger, GunSound::HandleForward) == "WE_SFX_M15_Bolt_Stop_Slap");

    // Python: the revolver's rounds out and in; no handle.
    Choice python;
    python.Offer(Events({{0.14f, "WE_Sfx_Python_Cylinder_Open"},
                         {0.53f, "WE_Sfx_Python_Push_Button_Clip"},
                         {0.685f, "WE_Sfx_Python_Cylinder_Empty"},
                         {1.345f, "WE_Sfx_Python_Cylinder_Load"},
                         {1.921f, "WE_Sfx_Python_Cylinder_Close"}}));
    CHECK(Chosen(python, GunSound::MagazineOut) == "WE_Sfx_Python_Cylinder_Empty");
    CHECK(Chosen(python, GunSound::MagazineIn) == "WE_Sfx_Python_Cylinder_Load");
    CHECK(!python.Of(GunSound::HandleBack) && !python.Of(GunSound::HandleForward));

    // Nothing offered: nothing chosen.
    Choice none;
    none.Offer({});
    for (std::uint32_t s = 0; s < static_cast<std::uint32_t>(GunSound::Count); ++s) {
        CHECK(!none.Of(static_cast<GunSound>(s)));
    }
}

} // namespace

int ManualReloadChecks() {
    TakenAnywhereRoundTheHandle();
    ASqueezeAMomentEarlyTakesIt();
    AGripThatDipsKeepsHold();
    PulledAlongTheGunNotTheController();
    TheGunMovingDoesNotMatter();
    AHandDriftingOffTheLineStillRacks();
    NoSingleFrameDecides();
    FarEnoughStaysRackedWhateverTheHandDoes();
    TwentyRacksOfEveryKind();
    AMagazineGoesInGenerously();
    AShellIsTakenWithTheGunLoaded();
    CuesAreShortAndQuiet();
    EveryGunHasTheGamesOwnSounds();
    if (failures != 0) {
        std::printf("manual reload: %d checks failed\n", failures);
        return 1;
    }
    std::printf("manual reload: all checks passed\n");
    return 0;
}
