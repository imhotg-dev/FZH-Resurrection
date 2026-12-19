// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

namespace Input {

/// The PlayStation VR Aim controller (054c:0bb2) paired with the PC by Bluetooth. SDL does not
/// know it as a gamepad, so it is read here: its buttons, sticks and triggers play the first
/// player's controller, and its motion sensors turn it in the game, held at the place before
/// the player where a controller that nothing locates is held (on a PS4 the camera placed it
/// by its light). The PS button pressed and let go takes the way it points for straight ahead.
/// SHADPS4_AIM=0 leaves it alone. SHADPS4_AIM_AXES says which of its own axes is the pad's
/// right, up and towards the player, e.g. "x y z" or "-y z x".
void StartPsvrAim();

/// The Aim is connected and being read.
bool PsvrAimConnected();

/// The PS button was tapped since the last call (straight ahead set anew).
bool PsvrAimTakeRecenter();

/// A headset controller strapped to the Aim turns and places the gun: the Aim's own motion
/// sensors are then kept from the title, which would turn the gun by them as well.
void SetPsvrAimStrapped(bool strapped);

} // namespace Input
