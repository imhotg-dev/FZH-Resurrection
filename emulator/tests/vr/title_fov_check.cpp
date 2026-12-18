// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of Core::Vr::TitleFovFrom and CentredScreenFov, run by vr_checks.

#include <cmath>
#include <cstdio>

#include "core/vr/title_fov.h"

using Core::Vr::CentredScreenFov;
using Core::Vr::Fov;
using Core::Vr::TitleFovFrom;
using Core::Vr::WidestTitleTangent;

namespace {

int failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                    \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

float Tan(float degrees) {
    return std::tan(degrees * 3.14159265f / 180.0f);
}

bool Near(float a, float b, float within = 1e-4f) {
    return std::abs(a - b) <= within;
}

bool Same(const Fov& a, const Fov& b) {
    return Near(a.tan_out, b.tan_out) && Near(a.tan_in, b.tan_in) && Near(a.tan_top, b.tan_top) &&
           Near(a.tan_bottom, b.tan_bottom);
}

// What a Quest 3 under Virtual Desktop reported (out, in, up, down): 54/40/44/55 degrees.
const Fov Quest3{Tan(54.0f), Tan(40.0f), Tan(44.0f), Tan(55.0f)};

void PlayStationVrIsToldAsItIs() {
    const Fov psvr{};
    CHECK(Same(TitleFovFrom(psvr, 1.0f, false), psvr));
}

void HeadsetIsToldAsItIs() {
    CHECK(Same(TitleFovFrom(Quest3, 1.0f, false), Quest3));
}

void ScalesEverySide() {
    const Fov told = TitleFovFrom(Quest3, 0.8f, false);
    CHECK(Near(told.tan_out, Quest3.tan_out * 0.8f));
    CHECK(Near(told.tan_in, Quest3.tan_in * 0.8f));
    CHECK(Near(told.tan_top, Quest3.tan_top * 0.8f));
    CHECK(Near(told.tan_bottom, Quest3.tan_bottom * 0.8f));
}

void SymmetricEnclosesBothEyes() {
    // The standalone Quest's choice: 85% of the symmetric envelope, which its logs show as
    // 1.1699 across and 1.2139 up and down.
    const Fov told = TitleFovFrom(Quest3, 0.85f, true);
    CHECK(Near(told.tan_out, 1.1699f));
    CHECK(Near(told.tan_in, 1.1699f));
    CHECK(Near(told.tan_top, 1.2139f));
    CHECK(Near(told.tan_bottom, 1.2139f));
}

void VeryWideHeadsetIsHeldBack() {
    const Fov wide{Tan(80.0f), Tan(50.0f), Tan(70.0f), Tan(60.0f)};
    const Fov told = TitleFovFrom(wide, 1.0f, false);
    CHECK(told.tan_out == WidestTitleTangent);
    CHECK(Near(told.tan_in, Tan(50.0f)));
    CHECK(told.tan_top == WidestTitleTangent);
    CHECK(Near(told.tan_bottom, Tan(60.0f)));
    CHECK(Near(std::atan(WidestTitleTangent) * 180.0f / 3.14159265f, 65.0f, 1e-3f));
}

void ScaleIsHeldBackToo() {
    const Fov told = TitleFovFrom(Fov{}, 2.0f, false);
    CHECK(told.tan_out == WidestTitleTangent);
    CHECK(told.tan_bottom == WidestTitleTangent);
}

void ScreenIsCentredAndAsLarge() {
    const Fov screen = CentredScreenFov(Quest3);
    CHECK(screen.tan_out == screen.tan_in);
    CHECK(screen.tan_top == screen.tan_bottom);
    CHECK(Near(screen.tan_out + screen.tan_in, Quest3.tan_out + Quest3.tan_in));
    CHECK(Near(screen.tan_top + screen.tan_bottom, Quest3.tan_top + Quest3.tan_bottom));
    // The middle of the picture straight ahead in either eye: uv 0.5 at tangent 0.
    const float offset = screen.tan_out / (screen.tan_out + screen.tan_in);
    CHECK(Near(offset, 0.5f));
}

} // namespace

int TitleFovChecks() {
    PlayStationVrIsToldAsItIs();
    HeadsetIsToldAsItIs();
    ScalesEverySide();
    SymmetricEnclosesBothEyes();
    VeryWideHeadsetIsHeldBack();
    ScaleIsHeldBackToo();
    ScreenIsCentredAndAsLarge();
    if (failures != 0) {
        std::printf("title field of view: %d checks failed\n", failures);
        return 1;
    }
    std::printf("title field of view: all checks passed\n");
    return 0;
}
