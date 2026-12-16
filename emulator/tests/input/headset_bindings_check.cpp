// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Input::HeadsetBindings. A plain program, so that it builds with the emulator and
// needs nothing else: it prints each failed check and exits with 1 if there was one.

#include <cstdio>

#include "input/headset_bindings.h"

using Input::HeadsetBindings;
using In = HeadsetBindings::In;
using Out = HeadsetBindings::Out;
using Dir = HeadsetBindings::Dir;

namespace {

int failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                    \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr double Frame = 1.0 / 90.0;

float& At(HeadsetBindings::State& state, In in) {
    return state.in[static_cast<std::size_t>(in)];
}

float Of(const HeadsetBindings::Result& result, Out out) {
    return result.out[static_cast<std::size_t>(out)];
}

void DefaultsAreTheFixedLayout() {
    HeadsetBindings b;
    HeadsetBindings::State s;
    At(s, In::RightA) = 1.0f;
    At(s, In::LeftY) = 1.0f;
    At(s, In::RightTrigger) = 0.3f;
    const auto r = b.Update(0.0, s);
    CHECK(Of(r, Out::Cross) == 1.0f && Of(r, Out::Triangle) == 1.0f);
    CHECK(Of(r, Out::R2) == 0.3f);
    CHECK(Of(r, Out::Circle) == 0.0f && Of(r, Out::Square) == 0.0f && Of(r, Out::L2) == 0.0f);
    CHECK(r.dpad == Dir::None && !r.stick_taken);
}

void TheRightSticksPressAsShiftKeepsItsButtonUntilPushed() {
    HeadsetBindings b;
    HeadsetBindings::State s;
    At(s, In::RightStick) = 1.0f;
    auto r = b.Update(0.0, s);
    CHECK(Of(r, Out::R3) == 1.0f && r.dpad == Dir::None && !r.stick_taken);
    s.stick_y = 0.9f;
    r = b.Update(Frame, s);
    CHECK(Of(r, Out::R3) == 0.0f && r.dpad == Dir::Up && r.stick_taken);
    // The direction stays until the stick is back near the middle.
    s.stick_y = 0.4f;
    s.stick_x = 0.45f;
    r = b.Update(2 * Frame, s);
    CHECK(r.dpad == Dir::Up);
    s.stick_y = 0.0f;
    s.stick_x = 0.1f;
    r = b.Update(3 * Frame, s);
    CHECK(r.dpad == Dir::None && Of(r, Out::R3) == 1.0f);
}

void AGripAsShiftGivesDirectionsAndNoButtonWhileHeld() {
    auto b = HeadsetBindings::Parse("", "rgrip");
    HeadsetBindings::State s;
    At(s, In::RightGrip) = 1.0f;
    auto r = b.Update(0.0, s);
    CHECK(Of(r, Out::R1) == 0.0f && r.dpad == Dir::None && r.stick_taken);
    s.stick_x = -0.8f;
    r = b.Update(0.1, s);
    CHECK(r.dpad == Dir::Left && Of(r, Out::R1) == 0.0f);
    s.stick_x = 0.0f;
    r = b.Update(0.2, s);
    CHECK(r.dpad == Dir::None && r.stick_taken);
    s.stick_y = -0.8f;
    r = b.Update(0.3, s);
    CHECK(r.dpad == Dir::Down);
    // Let go after a direction: no press of what the grip is bound to.
    s = {};
    r = b.Update(0.35, s);
    CHECK(Of(r, Out::R1) == 0.0f && r.dpad == Dir::None && !r.stick_taken);
    r = b.Update(0.4, s);
    CHECK(Of(r, Out::R1) == 0.0f);
}

void AShortPressOfTheShiftIsItsButton() {
    auto b = HeadsetBindings::Parse("", "rgrip");
    HeadsetBindings::State s;
    At(s, In::RightGrip) = 1.0f;
    b.Update(1.0, s);
    b.Update(1.2, s);
    s = {};
    auto r = b.Update(1.25, s);
    CHECK(Of(r, Out::R1) == 1.0f);
    r = b.Update(1.25 + HeadsetBindings::Pulse - 0.01, s);
    CHECK(Of(r, Out::R1) == 1.0f);
    r = b.Update(1.25 + HeadsetBindings::Pulse + 0.01, s);
    CHECK(Of(r, Out::R1) == 0.0f);
    // Held for long and let go: nothing.
    At(s, In::RightGrip) = 1.0f;
    b.Update(3.0, s);
    b.Update(3.0 + HeadsetBindings::Tap + 0.1, s);
    s = {};
    r = b.Update(3.0 + HeadsetBindings::Tap + 0.2, s);
    CHECK(Of(r, Out::R1) == 0.0f);
}

void ParsedBindingsReplaceMoveAndClear() {
    auto b = HeadsetBindings::Parse(" cross=b, square = a ,r1=none,l1=lgrip,l1=y,bogus=a,r2=nothing",
                                    "none");
    HeadsetBindings::State s;
    At(s, In::RightB) = 1.0f;
    At(s, In::RightGrip) = 1.0f;
    At(s, In::LeftY) = 1.0f;
    At(s, In::RightTrigger) = 1.0f;
    At(s, In::RightStick) = 1.0f;
    s.stick_x = 1.0f;
    const auto r = b.Update(0.0, s);
    CHECK(Of(r, Out::Cross) == 1.0f && Of(r, Out::Square) == 0.0f);
    CHECK(Of(r, Out::R1) == 0.0f);
    // Two inputs for one button, and that input's own button still follows it.
    CHECK(Of(r, Out::L1) == 1.0f && Of(r, Out::Triangle) == 1.0f);
    // What is not understood keeps the input it had.
    CHECK(Of(r, Out::R2) == 1.0f);
    // Without a shift: no directions, the stick's press is its button and the stick turns.
    CHECK(r.dpad == Dir::None && !r.stick_taken && Of(r, Out::R3) == 1.0f);
}

void AnotherInputBoundToTheShiftsButtonStillPresses() {
    auto b = HeadsetBindings::Parse("r1=rgrip,r1=y", "rgrip");
    HeadsetBindings::State s;
    At(s, In::RightGrip) = 1.0f;
    At(s, In::LeftY) = 1.0f;
    const auto r = b.Update(0.0, s);
    CHECK(Of(r, Out::R1) == 1.0f);
}

void ResetForgetsTheHold() {
    auto b = HeadsetBindings::Parse("", "rgrip");
    HeadsetBindings::State s;
    At(s, In::RightGrip) = 1.0f;
    b.Update(0.0, s);
    b.Reset();
    s = {};
    const auto r = b.Update(0.1, s);
    CHECK(Of(r, Out::R1) == 0.0f);
    CHECK(HeadsetBindings::Parse("", "rgrip").Describe().find("directional buttons: rgrip") !=
          std::string::npos);
}

} // namespace

int main() {
    DefaultsAreTheFixedLayout();
    TheRightSticksPressAsShiftKeepsItsButtonUntilPushed();
    AGripAsShiftGivesDirectionsAndNoButtonWhileHeld();
    AShortPressOfTheShiftIsItsButton();
    ParsedBindingsReplaceMoveAndClear();
    AnotherInputBoundToTheShiftsButtonStillPresses();
    ResetForgetsTheHold();
    if (failures != 0) {
        std::printf("headset bindings: %d checks failed\n", failures);
        return 1;
    }
    std::printf("headset bindings: all checks passed\n");
    return 0;
}
