// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdio>
#include "common/types.h"
#include "core/libraries/system/userservice.h"

namespace Core::Loader {
class SymbolsResolver;
}

namespace Libraries::Move {

struct OrbisMoveDeviceInfo {
    float sphere_radius;
    float accelerometer_offset[3];
};

struct OrbisMoveButtonData {
    u16 button_data;
    u16 trigger_data;
};

struct OrbisMoveExtensionPortData {
    u16 status;
    u16 digital0;
    u16 digital1;
    u16 analog_right_x;
    u16 analog_right_y;
    u16 analog_left_x;
    u16 analog_left_y;
    unsigned char custom[5];
};

struct OrbisMoveData {
    float accelerometer[3];
    float gyro[3];
    OrbisMoveButtonData button_data;
    OrbisMoveExtensionPortData extension_data;
    s64 timestamp;
    s32 count;
    float temperature;
};

void RegisterLib(Core::Loader::SymbolsResolver* sym);

/// A tuning file (grip_shift.txt, nade_rot.txt, ...) in the folder SHADPS4_VR_TUNING_DIR names,
/// opened with `mode`. nullptr when that variable is unset or empty (no tuning file is read or
/// written, the built-in values apply) or when the file cannot be opened.
std::FILE* OpenTuningFile(const char* name, const char* mode = "r");

/// The character's arm update is hooked (SHADPS4_VR_FREE_ARM, SHADPS4_VR_MANUAL_RELOAD or
/// SHADPS4_VR_DUST is "1"): it needs both controllers' places every frame.
bool ArmHookWanted();
/// Grenades are taken with the directional buttons and thrown from the left hand
/// (SHADPS4_VR_HAND_GRENADES=1 with SHADPS4_VR_FREE_ARM=1).
bool HandGrenadesWanted();

/// For SHADPS4_VR_FREE_ARM: what the pretend Move controller reports, from the headset's
/// left controller. `accel` in g and `gyro` in radians a second, in the controller's own axes.
void SetHostState(const float accel[3], const float gyro[3], u16 buttons, u16 trigger);

/// Manual reload with the free arm: the magazine was pulled out, so have the game drop its own
/// magazine from the player's weapon (done on the game's thread at its next arm update).
void RequestEjectMagazine();

/// The free arm has the left hand on the weapon's front grip.
bool LeftHandOnFrontGrip();
/// A grenade is in hand (taken over the shoulder, not yet thrown): the gun is hidden meanwhile.
void SetGrenadeHeld(bool held);
bool TakeGrenadeCancel();
/// The second equipment slot (flash, smoke) is the one taken over the shoulder.
void SetGrenadeTactical(bool tactical);
/// The left hand is locked onto the front grip (squeezed on).
bool FrontGripLocked();
/// The left hand is nearer the gun's magazine than its front grip.
bool HandNearerMagazine();

/// A reload just started with the left hand where it is: that is the bottom of the magazine.
void LearnMagazineHere();

/// What the left hand did with a magazine, for the game's magazine actors.
enum class MagazineEvent : int {
    None = 0,
    Hold = 1,   // pulled out of the gun: into the hand
    Drop = 2,   // the hand let go of it: it falls
    Fresh = 3,  // taken from the pouch: a new one in the hand
    Insert = 4, // pushed into the gun
    Return = 5, // the one pulled out pushed back in (keeps its rounds)
    Rack = 6,   // the charging handle / slide pulled: a round in the chamber
};
void SendMagazineEvent(MagazineEvent event);

/// A magazine went into a gun with an empty chamber: it fires once racked (Rack event).
bool NeedsRack();

/// While a rack is wanted: where the gun's own charging handle / slide is, from the head in
/// the head's own axes (metres). False when not known (then a guessed spot is used).
bool RackPartSpot(float out[3]);
/// Where the held gun's magazine is, from the head in the head's axes (metres), if known.
bool MagazineSpot(float out[3]);
/// How far the left hand is from the gun's magazine (metres, -1 unknown): nearer it than the
/// front grip, the hand does not take the grip.
void SetHandToMagazine(float metres);
/// The rounds in the magazine in the left hand, or -1 with none.
s32 HandMagazineRounds();

/// Once: the last reach to the pouch found no spare magazine.
bool TakePouchEmpty();

/// A magazine from the pouch is in the hand: putting it in needs no reload press.
bool FreshMagazineInHand();

/// Which of the player's guns is in the hands (its place in the pawn's Weapons).
u32 HeldGunIndex();

/// How far the magazine in the left hand is, in the game, from where it goes on the gun, in
/// game units (cm); negative when none is in the hand or it cannot be told.
float MagazineToWellCm();

/// The left controller's grip button is held (a firm hold on the front grip).
void SetLeftGripHeld(bool held);

/// 1: the hand just locked onto the front grip, 2: just let go of it, 0: neither (once each).
int TakeGripBuzz();

/// The left hand is on or right by the gun (a squeeze there is never a grenade).
bool LeftHandNearGun();
} // namespace Libraries::Move