// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstring>

namespace Core::Vr {

/// `value` as smooth bold digits, centred in a `side` x `side` picture: `coverage` gets one
/// byte a pixel, 0 (none) to 255 (all). False where it cannot (then draw something else).
bool RenderCountText(int value, unsigned side, unsigned char* coverage);

} // namespace Core::Vr
