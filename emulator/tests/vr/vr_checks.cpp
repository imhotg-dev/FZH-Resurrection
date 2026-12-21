// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// The checks of the VR helpers that need no headset, in one plain program: each prints its failed
// checks, and the program exits with 1 if there was one.

int TitleFovChecks();
int MoveDirectionChecks();
int FullVrControlsChecks();
int ManualReloadChecks();
int TwoHandAimChecks();

int main() {
    const int title_fov = TitleFovChecks();
    const int move_direction = MoveDirectionChecks();
    const int full_vr = FullVrControlsChecks();
    const int manual_reload = ManualReloadChecks();
    const int two_hand_aim = TwoHandAimChecks();
    return title_fov | move_direction | full_vr | manual_reload | two_hand_aim;
}
