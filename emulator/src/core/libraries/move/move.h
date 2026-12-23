// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdio>
#include "common/types.h"
#include "core/libraries/system/userservice.h"
#include "core/vr/full_vr_controls.h"
#include "core/vr/gun_sounds.h"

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

/// The full VR mode is on (SHADPS4_VR_FULL_MODE=1): free left arm, manual reload, equipment from
/// the body and the fixed controls (Core::Vr::FullVr). Off, nothing of it is installed.
bool FullModeWanted();
/// The character's arm update is hooked (SHADPS4_VR_FULL_MODE or SHADPS4_VR_DUST is "1", or a mod
/// goes by the map in play: MapLooksWanted): it needs both controllers' places every frame.
bool ArmHookWanted();
/// Night vision goggles (SHADPS4_VR_NIGHT_VISION=1), in the full VR mode only: the free hand puts
/// them on.
bool GogglesWanted();
/// Something goes by the map in play: the goggles, day maps at night (SHADPS4_VR_NIGHT_MAPS, their
/// names joined by commas) or evened out brightness (SHADPS4_VR_MAP_BRIGHTNESS=1).
bool MapLooksWanted();
/// The gun is in the right hand: SHADPS4_XR_PAD_HAND (the launcher's gun hand) does not start with
/// "l". The full VR mode mirrors every place, arm and button for a left gun hand.
bool GunHandRight();

/// The full VR mode's view of the game this frame, read on the game's own thread; nothing (not in
/// a match) when it has not been read lately.
Core::Vr::FullVr::Game ModeGame();
/// A hand holds a grenade or a placeable out (its slot's button held): which slot, and whether
/// it is the gun hand (the gun hanging) rather than the free hand; it is thrown from that hand.
void SetEquipmentHeld(bool held, int slot = -1, bool gun_hand = false);
/// The detonator of the C4 placed from `slot` is in a hand (-1: in none), the gun hand or the
/// free one: the game has no model for it, so a small lit block stands for it, at the slot's place
/// on the chest while the C4 waits and in that hand while held.
void SetDetonatorHeld(int slot, bool gun_hand);
/// The full VR mode's controls have the free hand on the gun's front grip (FullVr::Mapper): the
/// free arm draws it there.
void SetFrontGripTaken(bool taken);
/// How far each controller's grip is squeezed (0 to 1), the free hand's and the gun hand's: the
/// drawn hands close as they do and open when let go.
void SetHandSqueeze(float free_hand, float gun_hand);
/// How the chest is turned from the head along the ground (radians, positive to the left; see
/// Core::Vr::FullVr::Facing), and which hand holds the gun: the spare magazines hang at the other
/// hand's hip.
void SetBodyTurn(float from_head, bool gun_right);

/// For the full VR mode: what the pretend Move controller reports, from the headset's
/// free-hand controller. `accel` in g and `gyro` in radians a second, in the controller's own axes.
void SetHostState(const float accel[3], const float gyro[3], u16 buttons, u16 trigger);

/// Manual reload with the free arm: the magazine was pulled out, so have the game drop its own
/// magazine from the player's weapon (done on the game's thread at its next arm update).
void RequestEjectMagazine();

/// From the free hand's controller to where the game draws that hand, in the headset's space
/// (metres): the game places it from its own gun hand, which sits off the gun controller. False
/// when not known lately.
bool SeenFreeHandShift(float out[3]);

/// The gun hangs with its arm all the way free of it: the game's own gun is hidden (a copy is
/// shown where it hangs), so the game can be told it is held ready.
bool GunArmFree();

/// The free arm has the free hand on the weapon's front grip.
bool FreeHandOnFrontGrip();
/// The free hand is nearer the gun's magazine than its front grip.
bool HandNearerMagazine();

/// A reload just started with the free hand where it is: that is the bottom of the magazine.
void LearnMagazineHere();

/// What the free hand did with a magazine, for the game's magazine actors.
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

/// While a rack is wanted: where the gun's own charging handle / slide is, and the way it is
/// pulled (unit, towards the gun's back), from the gun controller in its own axes (metres).
/// False when not known.
bool RackPartSpot(float out[3], float axis[3]);
/// Where the held gun's magazine is, from the gun controller in its own axes (metres), if known.
bool MagazineSpot(float out[3]);
/// How far the free hand is from the gun's magazine (metres, -1 unknown): nearer it than the
/// front grip, the hand does not take the grip.
void SetHandToMagazine(float metres);

/// Once: the last reach to the pouch found no spare magazine.
bool TakePouchEmpty();

/// The gun in the hands loads shells (a pump shotgun) and has room for more, with spares left: a
/// shell is taken from the pouch with the gun still loaded.
bool ShellsWanted();

/// A magazine from the pouch is in the hand: putting it in needs no reload press.
bool FreshMagazineInHand();

/// Which of the player's guns is in the hands (its place in the pawn's Weapons).
u32 HeldGunIndex();

/// How far the magazine in the free hand is, in the game, from where it goes on the gun, in
/// game units (cm); negative when none is in the hand or it cannot be told.
float MagazineToWellCm();

/// The left controller's grip button is held (a firm hold on the front grip).
void SetLeftGripHeld(bool held);

/// The hands did this to the held gun: the game plays its own sound for it, the one that gun's
/// reload animations post (on the game's thread, at its next arm update), or the synthesised
/// cue where the game has none for that gun.
void PlayGunSound(Core::Vr::GunSound sound);
} // namespace Libraries::Move