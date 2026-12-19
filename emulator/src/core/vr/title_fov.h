// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>

#include "core/vr/vr_runtime.h"

namespace Core::Vr {

/// The widest half angle (65 degrees) the title is told to draw to on any side. The title draws
/// into a picture of the same size whatever it is told, so a flat projection much wider than
/// this leaves too few pixels for the middle; a headset that shows more is black beyond it.
constexpr float WidestTitleTangent = 2.1445069f;

/// The field of view the title is told of, from `base` (a PlayStation VR's or the host
/// headset's): made symmetric if asked, scaled, and kept within WidestTitleTangent.
inline Fov TitleFovFrom(Fov base, float scale, bool symmetric) {
    if (symmetric) {
        // Scaling asymmetric per-eye bounds also shrinks the binocular overlap: directions
        // visible on one eye's temple side become black on the other's nose side. Render an
        // encompassing, centred frustum in both eyes instead. At 100% it covers the entire
        // real headset; the compositor clips the extra area to the actual lens bounds.
        base.tan_out = base.tan_in = std::max(base.tan_out, base.tan_in);
        base.tan_top = base.tan_bottom = std::max(base.tan_top, base.tan_bottom);
    }
    const auto fit = [scale](float tangent) {
        return std::min(tangent * scale, WidestTitleTangent);
    };
    return {fit(base.tan_out), fit(base.tan_in), fit(base.tan_top), fit(base.tan_bottom)};
}

/// The view a flat picture meant for both eyes alike (a 2D screen) is shown over: as wide and
/// as high as `fov`, but centred. With an eye's own asymmetric view the picture would sit
/// towards the temple in each eye, and the two would not meet.
inline Fov CentredScreenFov(const Fov& fov) {
    const float across = 0.5f * (fov.tan_out + fov.tan_in);
    const float down = 0.5f * (fov.tan_top + fov.tan_bottom);
    return {across, across, down, down};
}

} // namespace Core::Vr
