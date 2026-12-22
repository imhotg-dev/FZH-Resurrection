// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

#include <SDL3/SDL_hidapi.h>

#include "common/logging/log.h"
#include "common/singleton.h"
#include "core/libraries/pad/pad.h"
#include "core/vr/vr_runtime.h"
#include "input/controller.h"
#include "input/pad_source.h"
#include "input/psvr_aim.h"

namespace Input {

namespace {

using Libraries::Pad::OrbisPadButtonDataOffset;
using OPBDO = OrbisPadButtonDataOffset;

constexpr unsigned short Vendor = 0x054c;
constexpr unsigned short Product = 0x0bb2;

std::atomic<bool> connected{false};
std::atomic<bool> recenter{false};
std::atomic<bool> strapped{false};

// One axis of the pad's frame: which of the Aim's own axes it is, and which way.
struct AxisPick {
    int from = 0;
    float sign = 1.0f;
};

std::array<AxisPick, 3> ReadAxes() {
    std::array<AxisPick, 3> axes{AxisPick{0, 1.0f}, AxisPick{1, 1.0f}, AxisPick{2, 1.0f}};
    const char* value = std::getenv("SHADPS4_AIM_AXES");
    if (value == nullptr) {
        return axes;
    }
    std::istringstream in{value};
    std::string word;
    for (int i = 0; i < 3 && in >> word; ++i) {
        float sign = 1.0f;
        if (!word.empty() && (word[0] == '-' || word[0] == '+')) {
            sign = word[0] == '-' ? -1.0f : 1.0f;
            word.erase(0, 1);
        }
        if (word == "x" || word == "y" || word == "z") {
            axes[i] = {word[0] - 'x', sign};
        }
    }
    return axes;
}

s16 S16(const u8* p) {
    return static_cast<s16>(static_cast<u16>(p[0]) | (static_cast<u16>(p[1]) << 8));
}

// The report the Aim sends once asked for its calibration (like a DualShock 4 over Bluetooth):
// id 0x11, then from byte 3 the sticks, buttons and triggers in a DualShock 4's order, and two
// places for motion samples (bytes 12 and 26: a 2-byte time, the gyroscope's three axes, the
// accelerometer's three), the later one always filled, the earlier one when two came at once.
struct Reading {
    std::array<int, 6> axes{128, 128, 128, 128, 0, 0};
    OPBDO buttons{};
    bool ps = false;
    bool touchpad = false;
    std::array<s16, 3> gyro{};
    std::array<s16, 3> accel{};
};

bool Parse(const u8* data, int length, Reading& out) {
    if (length < 40 || data[0] != 0x11) {
        return false;
    }
    const u8* d = data + 3;
    out.axes = {d[0], d[1], d[2], d[3], d[7], d[8]};
    u32 b = 0;
    switch (d[4] & 0x0f) {
    case 0: b |= u32(OPBDO::Up); break;
    case 1: b |= u32(OPBDO::Up) | u32(OPBDO::Right); break;
    case 2: b |= u32(OPBDO::Right); break;
    case 3: b |= u32(OPBDO::Right) | u32(OPBDO::Down); break;
    case 4: b |= u32(OPBDO::Down); break;
    case 5: b |= u32(OPBDO::Down) | u32(OPBDO::Left); break;
    case 6: b |= u32(OPBDO::Left); break;
    case 7: b |= u32(OPBDO::Left) | u32(OPBDO::Up); break;
    default: break;
    }
    if (d[4] & 0x10) b |= u32(OPBDO::Square);
    if (d[4] & 0x20) b |= u32(OPBDO::Cross);
    if (d[4] & 0x40) b |= u32(OPBDO::Circle);
    if (d[4] & 0x80) b |= u32(OPBDO::Triangle);
    if (d[5] & 0x01) b |= u32(OPBDO::L1);
    if (d[5] & 0x02) b |= u32(OPBDO::R1);
    if (d[5] & 0x04) b |= u32(OPBDO::L2);
    if (d[5] & 0x08) b |= u32(OPBDO::R2);
    // 0x10 is SHARE, which a title never sees.
    if (d[5] & 0x20) b |= u32(OPBDO::Options);
    if (d[5] & 0x40) b |= u32(OPBDO::L3);
    if (d[5] & 0x80) b |= u32(OPBDO::R3);
    out.ps = (d[6] & 0x01) != 0;
    out.touchpad = (d[6] & 0x02) != 0;
    if (out.touchpad) b |= u32(OPBDO::TouchPad);
    out.buttons = static_cast<OPBDO>(b);
    const u8* m = data + 26;
    for (int i = 0; i < 3; ++i) {
        out.gyro[i] = S16(m + 2 + 2 * i);
        out.accel[i] = S16(m + 8 + 2 * i);
    }
    return true;
}

void Run() {
    using Clock = std::chrono::steady_clock;
    const auto axes = ReadAxes();
    // The accelerometer says about 4100 for one g (4250 measured on 19 Dec); the gyroscope is
    // taken to be a DualShock 4's, 16.4 a degree per second, until measured.
    static constexpr float AccelPerG = 4250.0f;
    static constexpr float GyroPerDegree = 16.4f;
    static constexpr float Radian = 3.14159265f / 180.0f;
    if (SDL_hid_init() != 0) {
        LOG_WARNING(Input, "PS VR Aim: the HID library would not start: {}", SDL_GetError());
        return;
    }
    bool told_missing = false;
    while (true) {
        SDL_hid_device* device = SDL_hid_open(Vendor, Product, nullptr);
        if (device == nullptr) {
            if (!told_missing) {
                told_missing = true;
                LOG_INFO(Input, "PS VR Aim: not connected (it is looked for every few seconds)");
            }
            std::this_thread::sleep_for(std::chrono::seconds{3});
            continue;
        }
        told_missing = false;
        // Asking for the calibration has it send its full reports, with the motion sensors.
        {
            u8 feature[64]{};
            feature[0] = 0x02;
            const int got = SDL_hid_get_feature_report(device, feature, sizeof(feature));
            LOG_INFO(Input, "PS VR Aim connected ({} bytes of calibration); axes {}{} {}{} {}{}",
                     got, axes[0].sign < 0 ? "-" : "", char('x' + axes[0].from),
                     axes[1].sign < 0 ? "-" : "", char('x' + axes[1].from),
                     axes[2].sign < 0 ? "-" : "", char('x' + axes[2].from));
        }
        connected = true;
        auto* controllers = Common::Singleton<Input::GameControllers>::Instance();
        auto* const first = (*controllers)[0];
        if (first->accel_poll_rate == 0.0f) {
            first->accel_poll_rate = 250.0f;
        }
        if (first->gyro_poll_rate == 0.0f) {
            first->gyro_poll_rate = 250.0f;
        }
        auto& vr = Core::Vr::Runtime::Instance();
        u8 data[600];
        Reading was{};
        bool ps_held = false;
        bool playing = false;
        auto last_report = Clock::now();
        auto last_log = Clock::time_point{};
        auto last_sent = Clock::time_point{};
        while (true) {
            const int got = SDL_hid_read_timeout(device, data, sizeof(data), 500);
            if (got < 0) {
                LOG_INFO(Input, "PS VR Aim: disconnected");
                break;
            }
            const auto now = Clock::now();
            if (got == 0) {
                if (now - last_report > std::chrono::seconds{5}) {
                    LOG_INFO(Input, "PS VR Aim: silent for 5 s, opening it again");
                    break;
                }
                continue;
            }
            Reading r;
            if (!Parse(data, got, r)) {
                continue;
            }
            last_report = now;

            // Motion: in the pad's frame (+X right, +Y up out of the face, +Z towards the player).
            float gyro[3];
            float accel[3];
            for (int i = 0; i < 3; ++i) {
                gyro[i] = axes[i].sign * r.gyro[axes[i].from] / GyroPerDegree * Radian;
                accel[i] = axes[i].sign * r.accel[axes[i].from] / AccelPerG * 9.81f;
            }
            // (With a controller strapped on, the title gets nothing from these, as with the
            // headset's controllers alone: 19 Dec, G: drift, "gone all sideways".)
            if (strapped) {
                static constexpr float Still[3]{0.0f, 0.0f, 0.0f};
                static constexpr float Level[3]{0.0f, 9.81f, 0.0f};
                first->UpdateGyro(Still);
                first->UpdateAcceleration(Level);
                first->accel_poll_rate = 0.0f;
            } else {
                first->UpdateGyro(gyro);
                first->UpdateAcceleration(accel);
                first->accel_poll_rate = 250.0f;
            }
            vr.UpdatePadGyro({gyro[0], gyro[1], gyro[2]});
            vr.UpdatePadAcceleration({accel[0], accel[1], accel[2]});

            // Used: a button pressed, a stick pushed far or a trigger pulled. Then it plays, and
            // the headset's controllers are left aside until they are used.
            const auto far = [](int v) { return std::abs(v - 128) > 64; };
            const bool used = (u32(r.buttons) & ~u32(was.buttons)) != 0 ||
                              (far(r.axes[0]) && !far(was.axes[0])) ||
                              (far(r.axes[1]) && !far(was.axes[1])) ||
                              (far(r.axes[2]) && !far(was.axes[2])) ||
                              (far(r.axes[3]) && !far(was.axes[3])) ||
                              (r.axes[5] > 128 && was.axes[5] <= 128);
            if (used) {
                const double seconds =
                    std::chrono::duration<double>(now.time_since_epoch()).count();
                if (FirstPadSource().GamepadUsed(seconds) || !playing) {
                    first->SetHeadsetPlays(false);
                    if (!playing) {
                        LOG_INFO(Input, "PS VR Aim used: it plays, the headset's controllers are "
                                        "left aside until they are used");
                    }
                }
                playing = true;
            }
            // (Sent when something changed, and now and then: it says 400 times a second.)
            const bool changed = r.buttons != was.buttons || r.axes != was.axes;
            if (playing && !first->HeadsetPlays() &&
                (changed || now - last_sent > std::chrono::milliseconds{50})) {
                last_sent = now;
                first->ApplyRemoteState(r.buttons, r.axes, false, 0.5f, 0.5f);
            } else if (first->HeadsetPlays()) {
                playing = false;
            }

            // PS pressed and let go: where it points now is straight ahead.
            if (r.ps && !ps_held) {
                ps_held = true;
            } else if (!r.ps && ps_held) {
                ps_held = false;
                vr.ResetPadYaw();
                recenter = true;
                LOG_INFO(Input, "PS VR Aim: PS button, straight ahead is where it points now");
            }

            if (now - last_log > std::chrono::seconds{2}) {
                last_log = now;
                LOG_INFO(Input,
                         "PS VR Aim: buttons {:#x}{}, sticks {} {} {} {}, triggers {} {}, raw gyro "
                         "{} {} {}, raw accel {} {} {}",
                         u32(r.buttons), r.ps ? " PS" : "", r.axes[0], r.axes[1], r.axes[2],
                         r.axes[3], r.axes[4], r.axes[5], r.gyro[0], r.gyro[1], r.gyro[2],
                         r.accel[0], r.accel[1], r.accel[2]);
            }
            was = r;
        }
        connected = false;
        SDL_hid_close(device);
        std::this_thread::sleep_for(std::chrono::seconds{1});
    }
}

} // namespace

void StartPsvrAim() {
    const char* value = std::getenv("SHADPS4_AIM");
    if (value == nullptr || value[0] != '1') { // off unless SHADPS4_AIM=1 (PS VR Aim owners)
        return;
    }
    static std::once_flag once;
    std::call_once(once, [] { std::thread{Run}.detach(); });
}

bool PsvrAimConnected() {
    return connected.load(std::memory_order_relaxed);
}

bool PsvrAimTakeRecenter() {
    return recenter.exchange(false);
}

void SetPsvrAimStrapped(bool value) {
    strapped = value;
}

} // namespace Input
