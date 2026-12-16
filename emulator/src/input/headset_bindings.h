// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace Input {

/// Which of the headset controllers' inputs gives which of the gamepad's buttons. The two
/// controllers have eleven inputs and the gamepad eleven buttons besides its four directional
/// ones, so those are a combination: while the shift input is held, the right stick pushed to a
/// side is the directional button of that side and turns nothing. What the shift input is bound
/// to is then given by a short press of it alone, when it is let go. (The right stick's own
/// press as the shift keeps what it is bound to for as long as it is pressed and not pushed.)
class HeadsetBindings {
public:
    enum class In { RightA, RightB, LeftX, LeftY, LeftGrip, RightGrip, LeftTrigger, RightTrigger,
                    LeftStick, RightStick, Menu, Count };
    enum class Out { Cross, Circle, Square, Triangle, L1, R1, L2, R2, L3, R3, Options, Count };
    enum class Dir { None, Up, Down, Left, Right };

    static constexpr std::size_t NumIn = static_cast<std::size_t>(In::Count);
    static constexpr std::size_t NumOut = static_cast<std::size_t>(Out::Count);
    static constexpr std::array<std::string_view, NumIn> InNames{
        "a", "b", "x", "y", "lgrip", "rgrip", "ltrigger", "rtrigger", "lstick", "rstick", "menu"};
    static constexpr std::array<std::string_view, NumOut> OutNames{
        "cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "options"};

    /// An input counts as held from here on.
    static constexpr float Held = 0.5f;
    /// How far the stick has to go for a direction, and how near the middle it has to come
    /// back before the direction is let go.
    static constexpr float Far = 0.5f;
    static constexpr float Near = 0.3f;
    /// A shift input let go within this long, the stick not pushed meanwhile, was a press.
    static constexpr double Tap = 0.4;
    /// How long that press lasts for the title.
    static constexpr double Pulse = 0.12;

    struct State {
        /// 0 at rest to 1, by In.
        std::array<float, NumIn> in{};
        /// The right stick: -1 at its left end to 1 at its right, 1 pushed away.
        float stick_x{};
        float stick_y{};
    };

    struct Result {
        /// 0 at rest to 1, by Out.
        std::array<float, NumOut> out{};
        Dir dpad{Dir::None};
        /// The stick gives a direction or waits for one: it turns nothing.
        bool stick_taken{};
    };

    /// The bindings without the variables: A/B on the right are cross and square, X/Y on the
    /// left circle and triangle, the grips L1 and R1, the triggers L2 and R2, the sticks' presses
    /// L3 and R3, the menu button OPTIONS; the right stick's press is the shift.
    HeadsetBindings() {
        static constexpr std::array<In, NumOut> Defaults{
            In::RightA,    In::LeftX,      In::RightB,      In::LeftY,
            In::LeftGrip,  In::RightGrip,  In::LeftTrigger, In::RightTrigger,
            In::LeftStick, In::RightStick, In::Menu};
        for (std::size_t out = 0; out < NumOut; ++out) {
            bound[out][static_cast<std::size_t>(Defaults[out])] = true;
        }
        shift = In::RightStick;
    }

    /// `list`: "<button>=<input>" separated by commas, the names of OutNames and InNames; a
    /// button named once or more is bound to those inputs only, "<button>=none" to nothing, and
    /// one not named keeps its input. `shift_name`: an input, "none" for no directional buttons,
    /// or empty to keep the right stick's press. What is not understood is left out.
    static HeadsetBindings Parse(std::string_view list, std::string_view shift_name) {
        HeadsetBindings b;
        std::array<bool, NumOut> named{};
        while (!list.empty()) {
            const auto comma = list.find(',');
            const std::string_view item = Trim(list.substr(0, comma));
            list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
            const auto equals = item.find('=');
            if (equals == std::string_view::npos) {
                continue;
            }
            const auto out = Find(OutNames, Trim(item.substr(0, equals)));
            const std::string_view input = Trim(item.substr(equals + 1));
            const auto in = Find(InNames, input);
            if (!out || (!in && input != "none")) {
                continue;
            }
            if (!named[*out]) {
                named[*out] = true;
                b.bound[*out].fill(false);
            }
            if (in) {
                b.bound[*out][*in] = true;
            }
        }
        if (shift_name == "none") {
            b.shift.reset();
        } else if (const auto in = Find(InNames, Trim(shift_name))) {
            b.shift = static_cast<In>(*in);
        }
        return b;
    }

    static HeadsetBindings WithoutShift() {
        HeadsetBindings b;
        b.shift.reset();
        return b;
    }

    /// `seconds`: a clock that only goes forward.
    Result Update(double seconds, const State& state) {
        Result result;
        const float reach = std::max(std::abs(state.stick_x), std::abs(state.stick_y));
        const bool shifted = shift && state.in[static_cast<std::size_t>(*shift)] > Held;
        if (shifted) {
            if (!shift_held) {
                shift_held = true;
                shift_used = false;
                shift_since = seconds;
            }
            if (dir != Dir::None ? reach < Near : reach > Far) {
                dir = reach > Far ? Toward(state.stick_x, state.stick_y) : Dir::None;
            }
            shift_used = shift_used || dir != Dir::None;
            result.dpad = dir;
            result.stick_taken = Latched() || dir != Dir::None;
        } else {
            if (shift_held && Latched() && !shift_used && seconds - shift_since <= Tap) {
                pulse_until = seconds + Pulse;
            }
            shift_held = false;
            dir = Dir::None;
        }
        const bool pulse = seconds < pulse_until;
        for (std::size_t out = 0; out < NumOut; ++out) {
            float value = 0.0f;
            for (std::size_t in = 0; in < NumIn; ++in) {
                if (!bound[out][in]) {
                    continue;
                }
                if (shift && in == static_cast<std::size_t>(*shift)) {
                    if (Latched()) {
                        value = std::max(value, pulse ? 1.0f : 0.0f);
                        continue;
                    }
                    if (dir != Dir::None) {
                        continue;
                    }
                }
                value = std::max(value, state.in[in]);
            }
            result.out[out] = value;
        }
        return result;
    }

    void Reset() {
        shift_held = false;
        shift_used = false;
        dir = Dir::None;
        pulse_until = 0.0;
    }

    /// "cross=a, circle=x, ...; directional buttons: rgrip + right stick", for the log.
    std::string Describe() const {
        std::string text;
        for (std::size_t out = 0; out < NumOut; ++out) {
            text += text.empty() ? "" : ", ";
            text += OutNames[out];
            text += '=';
            bool any = false;
            for (std::size_t in = 0; in < NumIn; ++in) {
                if (bound[out][in]) {
                    text += any ? "+" : "";
                    text += InNames[in];
                    any = true;
                }
            }
            text += any ? "" : "none";
        }
        text += "; directional buttons: ";
        text += shift ? std::string{InNames[static_cast<std::size_t>(*shift)]} + " + right stick"
                      : std::string{"none"};
        return text;
    }

private:
    /// The shift holds back what it is bound to until it is let go; the right stick's own
    /// press does not.
    bool Latched() const {
        return shift && *shift != In::RightStick;
    }

    static Dir Toward(float x, float y) {
        if (std::abs(x) >= std::abs(y)) {
            return x > 0.0f ? Dir::Right : Dir::Left;
        }
        return y > 0.0f ? Dir::Up : Dir::Down;
    }

    static std::string_view Trim(std::string_view text) {
        while (!text.empty() && text.front() == ' ') {
            text.remove_prefix(1);
        }
        while (!text.empty() && text.back() == ' ') {
            text.remove_suffix(1);
        }
        return text;
    }

    template <std::size_t N>
    static std::optional<std::size_t> Find(const std::array<std::string_view, N>& names,
                                           std::string_view name) {
        const auto at = std::find(names.begin(), names.end(), name);
        return at == names.end() ? std::nullopt
                                 : std::optional<std::size_t>{at - names.begin()};
    }

    std::array<std::array<bool, NumIn>, NumOut> bound{};
    std::optional<In> shift;
    bool shift_held{};
    bool shift_used{};
    double shift_since{};
    double pulse_until{};
    Dir dir{Dir::None};
};

} // namespace Input
