// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "common/logging/log.h"
#include "core/libraries/error_codes.h"
#include "core/libraries/libs.h"
#include "core/libraries/move/move.h"
#include "core/libraries/move/move_error.h"
#include "move.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#ifdef _MSC_VER
#include <intrin.h>
#include <windows.h>
#endif
#include "core/vr/night.h"
#include "core/vr/vr_cues.h"
#include "core/vr/vr_runtime.h"
#include <string_view>

namespace Libraries::Move {

static bool g_library_initialized = false;

std::FILE* OpenTuningFile(const char* name, const char* mode) {
    const char* dir = std::getenv("SHADPS4_VR_TUNING_DIR");
    if (dir == nullptr || dir[0] == '\0') {
        return nullptr;
    }
    const std::string path = std::string{dir} + "\\" + name;
    return std::fopen(path.c_str(), mode);
}

// The Firewall Zero Hour mods, each on only when its variable is "1" (the launcher sets them from
// its settings):
// - SHADPS4_VR_FULL_MODE: the full VR mode. The visible left arm follows the left controller (a
//   Move controller is then said to be connected, standing still: the left controller, see
//   vr_tracker.cpp), reloading is by hand and equipment is taken from the body and thrown from the
//   hand (the hands are watched in openxr_host.cpp, the controls are full_vr_controls.h), and
//   the view is raised when looking down (vr_runtime.cpp).
// - SHADPS4_VR_DUST: floating dust round the player.
static bool EnvOn(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] == '1';
}

bool FullModeWanted() {
    static const bool on = EnvOn("SHADPS4_VR_FULL_MODE");
    return on;
}

bool GunHandRight() {
    static const bool right = [] {
        const char* hand = std::getenv("SHADPS4_XR_PAD_HAND");
        return hand == nullptr || (hand[0] != 'l' && hand[0] != 'L');
    }();
    return right;
}

static bool DustWanted() {
    static const bool on = EnvOn("SHADPS4_VR_DUST");
    return on;
}

// The character's arm update is hooked for any of them: it is where the player's character, its gun
// and its world are known.
bool ArmHookWanted() {
    return FullModeWanted() || DustWanted() || MapLooksWanted();
}

static std::string_view NightMaps() {
    static const char* const value = std::getenv("SHADPS4_VR_NIGHT_MAPS");
    return value != nullptr ? std::string_view{value} : std::string_view{};
}

static bool MapBalanceWanted() {
    static const bool on = EnvOn("SHADPS4_VR_MAP_BRIGHTNESS");
    return on;
}

bool GogglesWanted() {
    static const bool on = FullModeWanted() && EnvOn("SHADPS4_VR_NIGHT_VISION");
    return on;
}

bool MapLooksWanted() {
    return GogglesWanted() || !NightMaps().empty() || MapBalanceWanted();
}

static std::mutex g_host_mutex;
static OrbisMoveData g_host_data = [] {
    OrbisMoveData d{};
    d.accelerometer[1] = 1.0f;
    d.temperature = 25.0f;
    return d;
}();

void SetHostState(const float accel[3], const float gyro[3], u16 buttons, u16 trigger) {
    std::scoped_lock lock{g_host_mutex};
    for (int i = 0; i < 3; ++i) {
        g_host_data.accelerometer[i] = accel[i];
        g_host_data.gyro[i] = gyro[i];
    }
    g_host_data.button_data.button_data = buttons;
    g_host_data.button_data.trigger_data = trigger;
}

static void HostState(OrbisMoveData* out) {
    static s32 count = 0;
    std::scoped_lock lock{g_host_mutex};
    *out = g_host_data;
    out->count = ++count;
    out->timestamp = static_cast<s64>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

static void Probe(const char* what, s32 a = 0, s32 b = 0, s32 c = 0) {
    static std::atomic<u32> counts[8]{};
    static constexpr const char* Names[8] = {"open",          "device info", "read latest",
                                             "read recent",   "extension",   "vibration",
                                             "light sphere",  "close"};
    for (u32 i = 0; i < 8; ++i) {
        if (std::string_view{Names[i]} == what) {
            const u32 n = ++counts[i];
            if (n <= 5 || n == 100 || n == 10000) {
                LOG_INFO(Lib_Move, "Move probe: {} called ({} times) {} {} {}", what, n, a, b, c);
            }
        }
    }
}

static void InstallArmPatch();

s32 PS4_SYSV_ABI sceMoveInit() {
    if (g_library_initialized) {
        return ORBIS_MOVE_ERROR_ALREADY_INIT;
    }
    LOG_WARNING(Lib_Move, "Move controllers are not supported yet");
    g_library_initialized = true;
    if (ArmHookWanted()) {
        InstallArmPatch();
    }
    return ORBIS_OK;
}

s32 PS4_SYSV_ABI sceMoveOpen(Libraries::UserService::OrbisUserServiceUserId user_id, s32 type,
                             s32 index) {
    LOG_DEBUG(Lib_Move, "called");
    Probe("open", user_id, type, index);
    LOG_INFO(Lib_Move, "Move probe: open index {} called from {}", index,
             __builtin_return_address(0));
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    // Even when no controllers are connected, this returns a proper handle.
    // Internal libSceVrTracker logic requires this handle to be different from other devices.
    static s32 handle = 0x30b0000;
    return handle += 0x100;
}

// ---- Firewall Zero Hour: the free arm follows the free controller ------------------------
//
// The character's animation (its update at 0x38534c0) asks the pawn for its FCTrackedData
// (the virtual at +0xc30, called at 0x385353c into a local at rbp-0x110) and places the
// arms from it. With a gun the game makes up the left hand from the gun and the gaze, so we
// hook just after that call: the call jumps to a few bytes we put in unused space at the end
// of the code, which make the original call and then call sceMoveGetDeviceInfo with a magic
// handle and the struct, and we write the real left hand into it.
//
// FCTrackedData (UE units, centimetres, X forward Y right Z up): HeadLocation 0x00,
// HeadRotation 0x0c (pitch, yaw, roll in degrees), LeftHandLocation 0x18, LeftHandRotation
// 0x24, RightHandLocation 0x68, RightHandRotation 0x74.

static constexpr s32 ArmMagic = 0x7FC0DE01;
static constexpr u64 ArmCallSite = 0x80385353cULL;
static constexpr u64 ArmCave = 0x804b7c000ULL;
static constexpr u64 DeviceInfoStub = 0x803b87fb0ULL;

// Second hook, later in the same update: where the left hand's blend is stored (+0x440 a
// switch, +0x44c and +0x450 two amounts, from the pawn's virtuals at +0xcd0 and +0xce0). The
// store of +0x44c at 0x38548f3 calls a few bytes that make it and then let us hold the blend
// (the right arm's target and amounts are stored after it, up to 0x38549d5).
static constexpr s32 BlendMagic = 0x7FC0DE02;
static constexpr u64 BlendSite = 0x8038548f3ULL;
static constexpr u64 BlendCave = 0x804b7c040ULL;
static std::atomic<u64> g_our_anim{};

// The character's two arms, as its FCTrackedData and its anim instance
// (FWPlayerCharacterAnimInstance, read from the game's reflection data) hold them: the hand's place
// and turn in the tracked data; the arm's IK target (turn, place), its IK switch and its two
// stretch amounts; the hand's pose (holding something, a sequence or a blend space, the blend space's
// first parameter). The gun is in the gun hand's arm: the right one, or the left one when the gun hand
// is the left (the game's own left-handed play, see KeepDominantHand; bench 21 Dec: the gun then
// hangs from LeftGrabSocket, the left hand plays the gun's trigger grip, the right one its support
// grip, and the right arm reaches for the gun with its own stretch).
struct Arm {
    const char* name;
    u32 data_place, data_turn;
    u32 target_turn, target_place, ik, upper_scale, lower_scale;
    u32 holding, is_blend_space, sequence, blend_space, blend_x;
};
static constexpr Arm LeftArm{"left", 0x18, 0x24, 0x410, 0x420, 0x440, 0x44c, 0x450,
                             0x5a5, 0x5a6, 0x5a8, 0x5b0, 0x5c0};
static constexpr Arm RightArm{"right", 0x68, 0x74, 0x460, 0x470, 0x490, 0x49c, 0x4a0,
                              0x5c9, 0x5ca, 0x5d0, 0x5d8, 0x5e8};
static const Arm& GunArm() {
    return GunHandRight() ? RightArm : LeftArm;
}
static const Arm& FreeArm() {
    return GunHandRight() ? LeftArm : RightArm;
}

// The free hand, worked out at the start of the update, put straight into the anim's own
// target later (test 19: writing it into the tracked-data struct never reached the target).
static std::mutex g_free_mutex;
static float g_free[3]{};
static Core::Vr::Quat g_free_rot{};      // the free hand's turn, in the anim's axes
// The two controllers' own turns, as the headset gives them (18 Dec: the arc's direction is the
// gun's aim turned by the turn from the gun controller to the free one).
static Core::Vr::Quat g_raw_free{0.0f, 0.0f, 0.0f, 1.0f};
static Core::Vr::Quat g_raw_gun{0.0f, 0.0f, 0.0f, 1.0f};
static bool g_raw_ok = false;
static bool g_arc_dir_ok = false;
static float g_arc_dir[3]{1.0f, 0.0f, 0.0f}; // the arc's direction, in the world
static float g_gun[3]{};               // the game's gun hand this frame
static Core::Vr::Quat g_gun_rot{};     // and its turn
static bool g_free_valid = false;
static bool g_grip_known = false;        // the gun's front grip, learnt from the game
static Core::Vr::Vec3 g_grip_local{};    // in the gun hand's own axes
static Core::Vr::Quat g_grip_rot_local{};
static bool g_snapped = false;
static std::atomic<float> g_arm_reach{1.0f}; // the free left arm's stretch (see TendArmReach)
static u64 g_hand_mag = 0; // the magazine in the left hand (see HandleMagazineEvents)
static std::atomic<float> g_hand_to_mag_m{-1.0f}; // the left hand to the gun's magazine
static std::atomic<bool> g_for_mag{false};        // the left hand is nearer the magazine

bool HandNearerMagazine() {
    return g_for_mag.load();
}
static std::atomic<float> g_game_head_z{0.0f};    // the game's head height (crouch shows here)

void SetHandToMagazine(float metres) {
    g_hand_to_mag_m.store(metres);
}
// The bottom of the magazine: learnt where the player's hand is when a reload starts (the game
// does not say where its magazine is), in the right hand's axes like the grip.
static std::atomic<bool> g_learn_magazine{false};
static std::atomic<bool> g_left_grip_held{false};
// The mode's controls took the front grip: the hand is put on it from further away than a hand
// that only came near it (the controls measured it along the gun the player sees).
static std::atomic<bool> g_grip_forced{false};
// How far the game's right arm follows the gun hand itself while the gun hangs (0 on the gun, 1 on
// the hand; see FreeRightArm). The arm leaves the gun only once the copy of the gun is shown where
// it hangs (see SlungGunCopy: `g_arm_wanted` asks for it, `g_arm_ready` says it is there).
static std::atomic<float> g_arm_free{0.0f};
static std::atomic<bool> g_arm_wanted{false};
static std::atomic<bool> g_arm_ready{false};
static u32 g_held_gun = 0;              // index in the pawn's Weapons of the gun in the hands
static bool g_mag_known = false;
static Core::Vr::Vec3 g_mag_local{};
static Core::Vr::Quat g_mag_rot_local{};
// The gun whose magazine is in the hand (it has none meanwhile).
static u64 g_parked_gun = 0;
// Where a magazine sits on its gun, in the gun mesh's own axes (game units, cm): taken from
// the magazine's world place (USceneComponent ComponentToWorld: rotation +0x180, place +0x190,
// size +0x1a0; K2_GetComponentLocation 0x1d28730 reads +0x190) before it goes to the hand.
static bool g_home_known = false;
static Core::Vr::Vec3 g_home_local{};
// How far the magazine in the hand is from that spot, cm (negative: none in the hand).
static std::atomic<float> g_mag_to_well_cm{-1.0f};

// The charging handle / slide (17 Dec): a gun whose magazine came out EMPTY has no round in the
// chamber, so after the next magazine goes in it does not fire until racked. Meanwhile that
// magazine sits on the gun but the gun has none (+0x478 empty, as while one is in the hand).
static bool g_chambered = true;
static u64 g_unracked_mag = 0;
static u64 g_unracked_gun = 0;
static u32 g_unracked_index = 0; // its place in the pawn's Weapons
static std::atomic<bool> g_needs_rack{false};
static std::atomic<bool> g_pouch_empty{false}; // the last reach to the pouch found none
// The gun in the hands loads shells (a pump shotgun: its reload's sound is a shell going in), and
// whether it has room for more with spares left (see ShellInHand).
static std::atomic<bool> g_tube_gun{false};
static std::atomic<bool> g_shells_wanted{false};
// Where the shell drawn in the hand has its middle, in the game (cm), while one is shown.
static std::optional<Core::Vr::Vec3> g_shell_middle;

static s32 GunRounds(u64 gun); // the rounds in its magazine (0 with none)
static s32 MagRounds(u64 mag); // the rounds in a magazine itself (17 Dec: the gun's count read 0 as it came out, and a full pistol asked for a rack)

struct WorldPlace {
    Core::Vr::Quat rot;
    Core::Vr::Vec3 pos;
    Core::Vr::Vec3 size;
};
static WorldPlace ReadWorld(u64 component) {
    const float* t = reinterpret_cast<const float*>(component + 0x180);
    return {{t[0], t[1], t[2], t[3]}, {t[4], t[5], t[6]}, {t[8], t[9], t[10]}};
}
static bool g_on_mag = false;

// Third hook, at the end of the update (0x3854cea, the store of +0x57e): the hand's pose
// flags are only final there.
static constexpr s32 EndMagic = 0x7FC0DE03;
static constexpr u64 EndSite = 0x803854ceaULL;
static constexpr u64 EndCave = 0x804b7c080ULL;

// Grenade hook (17 Dec night): the game recomputes the throw spot (pawn +0x1880) from the held
// gun's socket each frame while equipment is held (0x382ee20) and stores it right before the arc
// and the throw read it, so a spot set anywhere else is overwritten. Its last store (+0x18a0) is
// moved into a cave that then calls us with the pawn, and we put the left hand's spot in straight
// after the game's. (The same store at 0x382050b is in the Melee handler 0x381fc80, not in the
// grenade's path: it is left alone.)
static constexpr s32 GrenadeMagic = 0x7FC0DE04;
static constexpr u64 GrenadeSite = 0x80382f6f2ULL;
static constexpr u64 GrenadeCave = 0x804b7c100ULL;
// Grenade throw logging (18 Dec, logging only): ThrowEquipment (0x381f280) ends by calling the
// pawn's vt+0x1a68 (0x39ea990) with the pawn and xmm0-xmm3 (where from and which way). That
// table slot is pointed at a cave that hands us the pawn and the four registers, then jumps on
// to the game's own function unchanged.
static constexpr s32 ThrowMagic = 0x7FC0DE05;
static constexpr u64 ThrowCave = 0x804b7c140ULL;
static constexpr u64 ThrowTarget = 0x8039ea990ULL;

// Unreal's FRotator (pitch, yaw, roll in degrees) to its FQuat.
static Core::Vr::Quat FromRotator(float pitch, float yaw, float roll) {
    const float k = 3.14159265f / 360.0f;
    const float sp = std::sin(pitch * k), cp = std::cos(pitch * k);
    const float sy = std::sin(yaw * k), cy = std::cos(yaw * k);
    const float sr = std::sin(roll * k), cr = std::cos(roll * k);
    return {cr * sp * sy - sr * cp * cy, -cr * sp * cy - sr * cp * sy,
            cr * cp * sy - sr * sp * cy, cr * cp * cy + sr * sp * sy};
}

// A turn in tracker axes to the same turn in Unreal axes (the axes are mirrored).
static Core::Vr::Quat ToUnrealTurn(const Core::Vr::Quat& q) {
    return Core::Vr::Normalize({q.z, -q.x, -q.y, q.w});
}

static int ArmTurnStyle() {
    static const int style = [] {
        const char* value = std::getenv("SHADPS4_VR_ARM_TURN");
        return value == nullptr ? 1 : std::atoi(value); // 0 off, 1 same as right, 2 mirrored
    }();
    return style;
}

static bool WriteCode(u64 address, const u8* bytes, size_t size) {
    u8* at = reinterpret_cast<u8*>(address);
    DWORD old{};
    if (!VirtualProtect(at, size, PAGE_EXECUTE_READWRITE, &old)) {
        return false;
    }
    std::memcpy(at, bytes, size);
    VirtualProtect(at, size, old, &old);
    return true;
}

static void InstallArmPatch() {
    const u8* site = reinterpret_cast<const u8*>(ArmCallSite);
    const u8* blend_site = reinterpret_cast<const u8*>(BlendSite);
    const u8* cave = reinterpret_cast<const u8*>(ArmCave);
    static constexpr u8 Expected[6]{0xFF, 0x91, 0x30, 0x0C, 0x00, 0x00};
    static constexpr u8 BlendExpected[8]{0xC5, 0xFA, 0x11, 0x83, 0x4C, 0x04, 0x00, 0x00};
    if (std::memcmp(site, Expected, sizeof(Expected)) != 0 ||
        std::memcmp(blend_site, BlendExpected, sizeof(BlendExpected)) != 0) {
        LOG_WARNING(Lib_Move, "Free arm: the title's code is not as expected, not patched");
        return;
    }
    static constexpr u8 EndExpected[6]{0x88, 0x83, 0x7E, 0x05, 0x00, 0x00};
    if (std::memcmp(reinterpret_cast<const u8*>(EndSite), EndExpected, sizeof(EndExpected)) !=
        0) {
        LOG_WARNING(Lib_Move, "Free arm: the title's code is not as expected, not patched");
        return;
    }
    for (int i = 0; i < 192; ++i) {
        if (cave[i] != 0) {
            LOG_WARNING(Lib_Move, "Free arm: the spare space is in use, not patched");
            return;
        }
    }
    const auto rel = [](u64 from_end, u64 to) { return static_cast<s32>(to - from_end); };

    // Cave 1: the original GetTrackedData call, then ours with the struct and the anim
    // instance (rbx).
    std::vector<u8> code{
        0x48, 0x83, 0xEC, 0x08,                   // sub rsp, 8 (keep the stack aligned)
        0xFF, 0x91, 0x30, 0x0C, 0x00, 0x00,       // call [rcx+0xc30] (the original call)
        0x48, 0x8D, 0xB5, 0xF0, 0xFE, 0xFF, 0xFF, // lea rsi, [rbp-0x110]
        0x48, 0x89, 0xDA,                         // mov rdx, rbx
        0xBF, 0, 0, 0, 0,                         // mov edi, ArmMagic
        0xE8, 0, 0, 0, 0,                         // call sceMoveGetDeviceInfo
        0x48, 0x83, 0xC4, 0x08,                   // add rsp, 8
        0xC3};                                    // ret
    std::memcpy(&code[21], &ArmMagic, 4);
    const s32 to_stub = rel(ArmCave + 30, DeviceInfoStub);
    std::memcpy(&code[26], &to_stub, 4);
    u8 jump[6]{0xE8, 0, 0, 0, 0, 0x90};
    const s32 to_cave = rel(ArmCallSite + 5, ArmCave);
    std::memcpy(&jump[1], &to_cave, 4);

    // Cave 2: the original store, then ours with the anim instance.
    std::vector<u8> blend{
        0xC5, 0xFA, 0x11, 0x83, 0x4C, 0x04, 0x00, 0x00, // vmovss [rbx+0x44c], xmm0 (original)
        0x48, 0x83, 0xEC, 0x08,                         // sub rsp, 8
        0x48, 0x89, 0xDE,                               // mov rsi, rbx
        0xBF, 0, 0, 0, 0,                               // mov edi, BlendMagic
        0xE8, 0, 0, 0, 0,                               // call sceMoveGetDeviceInfo
        0x48, 0x83, 0xC4, 0x08,                         // add rsp, 8
        0xC3};                                          // ret
    std::memcpy(&blend[16], &BlendMagic, 4);
    const s32 blend_to_stub = rel(BlendCave + 25, DeviceInfoStub);
    std::memcpy(&blend[21], &blend_to_stub, 4);
    u8 blend_jump[8]{0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    const s32 to_blend = rel(BlendSite + 5, BlendCave);
    std::memcpy(&blend_jump[1], &to_blend, 4);

    // Cave 3: the original store, then ours with the anim instance.
    std::vector<u8> end{
        0x88, 0x83, 0x7E, 0x05, 0x00, 0x00, // mov [rbx+0x57e], al (original)
        0x48, 0x83, 0xEC, 0x08,             // sub rsp, 8
        0x48, 0x89, 0xDE,                   // mov rsi, rbx
        0xBF, 0, 0, 0, 0,                   // mov edi, EndMagic
        0xE8, 0, 0, 0, 0,                   // call sceMoveGetDeviceInfo
        0x48, 0x83, 0xC4, 0x08,             // add rsp, 8
        0xC3};                              // ret
    std::memcpy(&end[14], &EndMagic, 4);
    const s32 end_to_stub = rel(EndCave + 23, DeviceInfoStub);
    std::memcpy(&end[19], &end_to_stub, 4);
    u8 end_jump[6]{0xE8, 0, 0, 0, 0, 0x90};
    const s32 to_end = rel(EndSite + 5, EndCave);
    std::memcpy(&end_jump[1], &to_end, 4);

    // The blend hook places the left hand and tells the reload where the hand is against the gun;
    // the end hook opens or closes that hand. Both only for the full VR mode (dust needs neither).
    const bool mode = FullModeWanted();
    if (!WriteCode(ArmCave, code.data(), code.size()) ||
        (mode && !WriteCode(BlendCave, blend.data(), blend.size())) ||
        (mode && !WriteCode(EndCave, end.data(), end.size())) ||
        !WriteCode(ArmCallSite, jump, sizeof(jump)) ||
        (mode && !WriteCode(BlendSite, blend_jump, sizeof(blend_jump))) ||
        (mode && !WriteCode(EndSite, end_jump, sizeof(end_jump)))) {
        LOG_WARNING(Lib_Move, "Free arm: could not write the title's code");
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    LOG_INFO(Lib_Move, "Arm hook: hooked the character's arm placement{} (full VR mode {}, dust {})",
             mode ? ", blend, end" : "", mode, DustWanted());
    if (!mode) {
        return;
    }

    // The grenade throw spot hook (see GrenadeMagic).
    static constexpr u8 SpotStore[8]{0xC5, 0xF8, 0x11, 0x83, 0xA0, 0x18, 0x00, 0x00};
    bool spare = true;
    for (u64 a = GrenadeCave; a < GrenadeCave + 0x40; ++a) {
        spare = spare && *reinterpret_cast<const u8*>(a) == 0;
    }
    if (std::memcmp(reinterpret_cast<const u8*>(GrenadeSite), SpotStore, 8) != 0 || !spare) {
        LOG_WARNING(Lib_Move, "Grenade: the title's throw code is not as expected, not hooked");
        return;
    }
    std::vector<u8> spot{
        0xC5, 0xF8, 0x11, 0x83, 0xA0, 0x18, 0x00, 0x00, // vmovups [rbx+0x18a0], xmm0 (original)
        0x48, 0x83, 0xEC, 0x08,                         // sub rsp, 8
        0x48, 0x89, 0xDE,                               // mov rsi, rbx (the pawn)
        0xBF, 0, 0, 0, 0,                               // mov edi, GrenadeMagic
        0xE8, 0, 0, 0, 0,                               // call sceMoveGetDeviceInfo
        0x48, 0x83, 0xC4, 0x08,                         // add rsp, 8
        0xC3};                                          // ret
    std::memcpy(&spot[16], &GrenadeMagic, 4);
    const s32 spot_to_stub = rel(GrenadeCave + 25, DeviceInfoStub);
    std::memcpy(&spot[21], &spot_to_stub, 4);
    u8 spot_jump[8]{0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    const s32 to_spot = rel(GrenadeSite + 5, GrenadeCave);
    std::memcpy(&spot_jump[1], &to_spot, 4);
    if (!WriteCode(GrenadeCave, spot.data(), spot.size()) ||
        !WriteCode(GrenadeSite, spot_jump, sizeof(spot_jump))) {
        LOG_WARNING(Lib_Move, "Grenade: could not write the throw spot hook");
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    LOG_INFO(Lib_Move, "Grenade: hooked the game's throw spot store");
}

static bool Readable(u64 address, u64 length);
// Logging only (see ThrowMagic). 18 Dec: writing the pawn's table failed (read-only), so the
// call site itself (0x381f9de: mov rdi,r13; vmovaps xmm0,xmm9; vmovapd xmm1,xmm8; call r12, 14
// bytes, a jump target at its start only) becomes a call to a cave that does the same moves,
// saves the registers, tells us, puts them back and makes the game's own call.
static constexpr u64 ThrowSite = 0x80381f9deULL;
static void InstallThrowLog(u64 /*pawn*/) {
    static constexpr u8 SiteExpected[14]{0x4C, 0x89, 0xEF, 0xC5, 0x78, 0x29, 0xC8,
                                         0xC5, 0x79, 0x29, 0xC1, 0x41, 0xFF, 0xD4};
    if (std::memcmp(reinterpret_cast<const u8*>(ThrowSite), SiteExpected, 14) != 0) {
        LOG_WARNING(Lib_Move, "Grenade log: the throw code is not as expected, not hooked");
        return;
    }
    for (u64 a = ThrowCave; a < ThrowCave + 0xc0; ++a) {
        if (*reinterpret_cast<const u8*>(a) != 0) {
            LOG_WARNING(Lib_Move, "Grenade log: the spare space is in use, not hooked");
            return;
        }
    }
    std::vector<u8> c;
    const auto put = [&c](std::initializer_list<u8> b) { c.insert(c.end(), b); };
    const auto put32 = [&c](s32 v) {
        const u8* p = reinterpret_cast<const u8*>(&v);
        c.insert(c.end(), p, p + 4);
    };
    put({0x4C, 0x89, 0xEF});                   // mov rdi, r13       (the game's own moves)
    put({0xC5, 0x78, 0x29, 0xC8});             // vmovaps xmm0, xmm9
    put({0xC5, 0x79, 0x29, 0xC1});             // vmovapd xmm1, xmm8
    // Saved: xmm0-xmm5 at 0x00-0x5f (the three FVectors the throw is given: start, then two
    // more), rdi rsi rdx rcx at 0x60-0x7f. We may change the saved start before it goes back.
    put({0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00}); // sub rsp, 0x88 (keeps the stack aligned)
    put({0xC5, 0xF8, 0x11, 0x04, 0x24});             // vmovups [rsp], xmm0
    put({0xC5, 0xF8, 0x11, 0x4C, 0x24, 0x10});       // vmovups [rsp+0x10], xmm1
    put({0xC5, 0xF8, 0x11, 0x54, 0x24, 0x20});       // vmovups [rsp+0x20], xmm2
    put({0xC5, 0xF8, 0x11, 0x5C, 0x24, 0x30});       // vmovups [rsp+0x30], xmm3
    put({0xC5, 0xF8, 0x11, 0x64, 0x24, 0x40});       // vmovups [rsp+0x40], xmm4
    put({0xC5, 0xF8, 0x11, 0x6C, 0x24, 0x50});       // vmovups [rsp+0x50], xmm5
    put({0x48, 0x89, 0x7C, 0x24, 0x60});             // mov [rsp+0x60], rdi
    put({0x48, 0x89, 0x74, 0x24, 0x68});             // mov [rsp+0x68], rsi
    put({0x48, 0x89, 0x54, 0x24, 0x70});             // mov [rsp+0x70], rdx
    put({0x48, 0x89, 0x4C, 0x24, 0x78});             // mov [rsp+0x78], rcx
    put({0x48, 0x89, 0xE2});                         // mov rdx, rsp (the saved registers)
    put({0x48, 0x89, 0xFE});                         // mov rsi, rdi (the pawn)
    put({0xBF});                                     // mov edi, ThrowMagic
    put32(ThrowMagic);
    put({0xE8}); // call sceMoveGetDeviceInfo
    put32(static_cast<s32>(DeviceInfoStub - (ThrowCave + c.size() + 4)));
    put({0xC5, 0xF8, 0x10, 0x04, 0x24});             // vmovups xmm0, [rsp]
    put({0xC5, 0xF8, 0x10, 0x4C, 0x24, 0x10});       // vmovups xmm1, [rsp+0x10]
    put({0xC5, 0xF8, 0x10, 0x54, 0x24, 0x20});       // vmovups xmm2, [rsp+0x20]
    put({0xC5, 0xF8, 0x10, 0x5C, 0x24, 0x30});       // vmovups xmm3, [rsp+0x30]
    put({0xC5, 0xF8, 0x10, 0x64, 0x24, 0x40});       // vmovups xmm4, [rsp+0x40]
    put({0xC5, 0xF8, 0x10, 0x6C, 0x24, 0x50});       // vmovups xmm5, [rsp+0x50]
    put({0x48, 0x8B, 0x7C, 0x24, 0x60});             // mov rdi, [rsp+0x60]
    put({0x48, 0x8B, 0x74, 0x24, 0x68});             // mov rsi, [rsp+0x68]
    put({0x48, 0x8B, 0x54, 0x24, 0x70});             // mov rdx, [rsp+0x70]
    put({0x48, 0x8B, 0x4C, 0x24, 0x78});             // mov rcx, [rsp+0x78]
    put({0x48, 0x81, 0xC4, 0x88, 0x00, 0x00, 0x00}); // add rsp, 0x88
    put({0x48, 0x83, 0xEC, 0x08});             // sub rsp, 8 (aligned for the game's call)
    put({0x41, 0xFF, 0xD4});                   // call r12 (the game's own call)
    put({0x48, 0x83, 0xC4, 0x08});             // add rsp, 8
    put({0xC3});                               // ret
    u8 site[14]{0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    const s32 to_cave = static_cast<s32>(ThrowCave - (ThrowSite + 5));
    std::memcpy(&site[1], &to_cave, 4);
    if (c.size() > 0xc0 || !WriteCode(ThrowCave, c.data(), c.size()) ||
        !WriteCode(ThrowSite, site, sizeof(site))) {
        LOG_WARNING(Lib_Move, "Grenade log: could not write the hook");
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    LOG_INFO(Lib_Move, "Grenade log: hooked the throw call ({} bytes)", c.size());
}

// 18 Dec, version B: the arc (the throw preview, the same function that sets the throw spot)
// starts at a socket on the held item: 0x382f905 `call [rcx+0x400]` (the mesh's socket place,
// returned as x y in xmm0 and z in xmm1). The call becomes a call to a cave that makes the same
// call, then lets us put the left hand there instead. Same direction as before (the game's aim).
static constexpr s32 ArcMagic = 0x7FC0DE06;
static constexpr u64 ArcCave = 0x804b7c200ULL;
static constexpr u64 ArcSite = 0x80382f905ULL;
// The arc's direction: the next call, 0x382f943 `call [rcx+0x408]` (the socket's turn, an
// FRotator: pitch yaw in xmm0, roll in xmm1), the same way (18 Dec: the gun still steered the arc).
static constexpr s32 ArcDirMagic = 0x7FC0DE07;
static constexpr u64 ArcDirCave = 0x804b7c240ULL;
static constexpr u64 ArcDirSite = 0x80382f943ULL;
static void InstallArcHook(u64 site_at, u64 cave_at, u8 slot, s32 magic, const char* what) {
    const u8 SiteExpected[6]{0xFF, 0x91, slot, 0x04, 0x00, 0x00};
    if (std::memcmp(reinterpret_cast<const u8*>(site_at), SiteExpected, 6) != 0) {
        LOG_WARNING(Lib_Move, "Grenade arc: the arc {} code is not as expected, not hooked", what);
        return;
    }
    for (u64 a = cave_at; a < cave_at + 0x40; ++a) {
        if (*reinterpret_cast<const u8*>(a) != 0) {
            LOG_WARNING(Lib_Move, "Grenade arc: the spare space is in use, not hooked");
            return;
        }
    }
    std::vector<u8> c;
    const auto put = [&c](std::initializer_list<u8> b) { c.insert(c.end(), b); };
    const auto put32 = [&c](s32 v) {
        const u8* p = reinterpret_cast<const u8*>(&v);
        c.insert(c.end(), p, p + 4);
    };
    put({0x48, 0x83, 0xEC, 0x28});             // sub rsp, 0x28 (aligned for both calls)
    put({0xFF, 0x91, slot, 0x04, 0x00, 0x00}); // call [rcx+0x4xx] (the game's own call)
    put({0xC5, 0xF8, 0x13, 0x04, 0x24});       // vmovlps [rsp], xmm0   (x y)
    put({0xC5, 0xFA, 0x11, 0x4C, 0x24, 0x08}); // vmovss [rsp+8], xmm1  (z)
    put({0x48, 0x89, 0xDE});                   // mov rsi, rbx (the pawn)
    put({0x48, 0x89, 0xE2});                   // mov rdx, rsp (the three floats)
    put({0xBF});                               // mov edi, magic
    put32(magic);
    put({0xE8}); // call sceMoveGetDeviceInfo
    put32(static_cast<s32>(DeviceInfoStub - (cave_at + c.size() + 4)));
    put({0xC5, 0xFB, 0x10, 0x04, 0x24});       // vmovsd xmm0, [rsp]
    put({0xC5, 0xFA, 0x10, 0x4C, 0x24, 0x08}); // vmovss xmm1, [rsp+8]
    put({0x48, 0x83, 0xC4, 0x28});             // add rsp, 0x28
    put({0xC3});                               // ret
    u8 site[6]{0xE8, 0, 0, 0, 0, 0x90};
    const s32 to_cave = static_cast<s32>(cave_at - (site_at + 5));
    std::memcpy(&site[1], &to_cave, 4);
    if (c.size() > 0x40 || !WriteCode(cave_at, c.data(), c.size()) ||
        !WriteCode(site_at, site, sizeof(site))) {
        LOG_WARNING(Lib_Move, "Grenade arc: could not write the {} hook", what);
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    LOG_INFO(Lib_Move, "Grenade arc: hooked the arc {} ({} bytes)", what, c.size());
}
static void InstallArcStart() {
    InstallArcHook(ArcSite, ArcCave, 0x00, ArcMagic, "start");
    InstallArcHook(ArcDirSite, ArcDirCave, 0x08, ArcDirMagic, "direction");
}

static bool HoldBlend() {
    static const bool on = [] {
        const char* value = std::getenv("SHADPS4_VR_ARM_HOLD");
        // On unless turned off: only bDoLeftArmIK now (test 18 also held the arm scales).
        return value == nullptr || value[0] != '0';
    }();
    return on;
}

static bool SupportHandSpot(Core::Vr::Vec3& at, Core::Vr::Quat& rot);

// The free arm held on the free hand, with the game's own target, switch and stretch of that arm
// at hand. For a right gun hand it runs where the game stores the left arm's stretch (BlendSite);
// for a left one at the end of the update (EndSite), after the game has set the right arm, which it
// does after the left one.
static void HoldFreeArm(u8* anim) {
    if (anim == nullptr || reinterpret_cast<u64>(anim) != g_our_anim.load()) {
        return;
    }
    const Arm& arm = FreeArm();
    static std::atomic<u32> calls{};
    const u32 n = calls.fetch_add(1);
    float* amount_a = reinterpret_cast<float*>(anim + arm.upper_scale);
    float* amount_b = reinterpret_cast<float*>(anim + arm.lower_scale);
    if (n < 4 || n % 300 == 0) {
        LOG_INFO(Lib_Move, "Free arm: {} blend was switch {} amounts {:.2f} {:.2f}", arm.name,
                 anim[arm.ik], *amount_a, *amount_b);
    }
    if (HoldBlend()) {
        // The log showed the switch at 1 (with both amounts 1.0) only while the hand was on the
        // gun, and that is when the hand followed the controller: hold it there.
        anim[arm.ik] = 1; // bDoLeftArmIK / bDoRightArmIK: aim the arm at its hand's target
        std::lock_guard lock{g_free_mutex};
        if (g_free_valid) {
            float* target = reinterpret_cast<float*>(anim + arm.target_place);
            float* target_rot = reinterpret_cast<float*>(anim + arm.target_turn); // x y z w
            const Core::Vr::Quat right_back = Core::Vr::Conjugate(g_gun_rot);

            // Learn where the game puts the free hand on the gun: while the game itself has
            // the arm at full reach (both arm scales 1), its target is the front grip.
            // Learnt once per gun, then kept (17 Dec: crouched, the game's own arm pose moves
            // its target, so the grip spot moved and the hand kept slipping off it).
            // (17 Dec evening, G: the grip "has gone wrong": back to learning it all the time,
            // as in build 61 when it worked; the once-per-gun learning of build 64 is undone.)
            // (Not while the gun arm is off the gun: the game's gun hand is then not where
            // the gun is.)
            if (*amount_a < 1.02f && *amount_b < 1.02f && g_arm_free.load() == 0.0f) {
                const Core::Vr::Vec3 from_right{target[0] - g_gun[0], target[1] - g_gun[1],
                                                target[2] - g_gun[2]};
                g_grip_local = Core::Vr::Rotate(right_back, from_right);
                g_grip_rot_local = Core::Vr::Normalize(Core::Vr::Multiply(
                    right_back, {target_rot[0], target_rot[1], target_rot[2], target_rot[3]}));
                if (!g_grip_known) {
                    LOG_INFO(Lib_Move, "Free arm: learnt the gun's grip ({:.0f} {:.0f} {:.0f})",
                             g_grip_local.x, g_grip_local.y, g_grip_local.z);
                }
                g_grip_known = true;
            }
            {
                // For the crouched grip (17 Dec, G: crouched the hand sits left of the grip):
                // every 2 s, where the game's own target is now against the one learnt.
                static u32 tick = 0;
                if (g_grip_known && *amount_a < 1.02f && *amount_b < 1.02f && (tick++ % 120) == 0) {
                    const Core::Vr::Vec3 now = Core::Vr::Rotate(
                        right_back, {target[0] - g_gun[0], target[1] - g_gun[1],
                                     target[2] - g_gun[2]});
                    LOG_INFO(Lib_Move,
                             "Free arm: game's grip now ({:.0f} {:.0f} {:.0f}), learnt ({:.0f} "
                             "{:.0f} {:.0f})",
                             now.x, now.y, now.z, g_grip_local.x, g_grip_local.y, g_grip_local.z);
                }
            }

            // Snap onto the grip when our hand is close to it.
            bool snap = false;
            Core::Vr::Vec3 grip{};
            Core::Vr::Quat grip_rot{};
            if (g_grip_known) {
                // A shift of the front grip spot, x y z cm in the gun hand's axes, from
                // grip_shift.txt in the tuning folder (read every 2 s, so it can be tuned in
                // play). 17 Dec: on the rifle the hand sat to the left of the vertical grip.
                static Core::Vr::Vec3 shift{};
                static u32 shift_read = 0;
                if ((shift_read++ % 180) == 0) {
                    Core::Vr::Vec3 s{};
                    if (FILE* f = OpenTuningFile("grip_shift.txt")) {
                        if (std::fscanf(f, "%f %f %f", &s.x, &s.y, &s.z) != 3) {
                            s = {};
                        }
                        std::fclose(f);
                    }
                    if (s.x != shift.x || s.y != shift.y || s.z != shift.z) {
                        LOG_INFO(Lib_Move, "Free arm: front grip shifted by ({} {} {}) cm", s.x,
                                 s.y, s.z);
                    }
                    shift = s;
                }
                // Crouched (17 Dec, G: the hand is pulled back towards the player): the game's
                // head drops 20 cm or more below the highest seen lately. Then the spot goes
                // forward along the gun by grip_crouch.txt (x y z cm, gun hand's axes; read with
                // grip_shift.txt), 8 cm forward when there is no file.
                static float tall = 0.0f;
                static Core::Vr::Vec3 crouch_shift{0.0f, 0.0f, 0.0f}; // off unless the file says
                if ((shift_read % 180) == 1) {
                    if (FILE* f = OpenTuningFile("grip_crouch.txt")) {
                        Core::Vr::Vec3 c{};
                        if (std::fscanf(f, "%f %f %f", &c.x, &c.y, &c.z) == 3) {
                            crouch_shift = c;
                        }
                        std::fclose(f);
                    }
                }
                const float head_z = g_game_head_z.load();
                // By the head's own height (17 Dec: logs had it 148-174 standing, about 120
                // crouched; build 72's "highest seen" took 234 from the menu, so it was always
                // "crouched"). tall is only kept for the log.
                tall = head_z;
                const bool crouched = head_z > 60.0f && head_z < 136.0f;
                static bool was_crouched = false;
                if (crouched != was_crouched) {
                    was_crouched = crouched;
                    LOG_INFO(Lib_Move, "Free arm: {} (head {:.0f}, standing {:.0f})",
                             crouched ? "crouched, grip moved forward" : "standing again",
                             head_z, tall);
                }
                const Core::Vr::Vec3 c = crouched ? crouch_shift : Core::Vr::Vec3{};
                const Core::Vr::Vec3 off = Core::Vr::Rotate(
                    g_gun_rot, {g_grip_local.x + shift.x + c.x, g_grip_local.y + shift.y + c.y,
                                  g_grip_local.z + shift.z + c.z});
                grip = {g_gun[0] + off.x, g_gun[1] + off.y, g_gun[2] + off.z};
                grip_rot = Core::Vr::Normalize(Core::Vr::Multiply(g_gun_rot, g_grip_rot_local));
                // Taken by the mode's controls: the hand goes where the gun's own model puts the
                // support hand (its foregrip if one is fitted), not the spot learnt from the game.
                if (Core::Vr::Vec3 at{}; g_grip_forced.load()) {
                    Core::Vr::Quat turn{};
                    if (SupportHandSpot(at, turn)) {
                        // The socket's turn too: the gun's grip animation closes the hand round
                        // the grip from there.
                        grip = at;
                        grip_rot = turn;
                    }
                }
                const float dx = g_free[0] - grip.x, dy = g_free[1] - grip.y,
                            dz = g_free[2] - grip.z;
                const float away = std::sqrt(dx * dx + dy * dy + dz * dz);
                // A hand holding a magazine never takes the grip (17 Dec: bringing the pistol's
                // magazine back up, the hand went into the two-handed hold).
                const bool held = g_left_grip_held.load();
                // Nearer the magazine than the grip: the hand is for the magazine, not the grip
                // (17 Dec: reaching for the rifle's magazine, the front grip took the hand, so it
                // could not be pulled).
                const float to_mag_cm = g_hand_to_mag_m.load() * 100.0f;
                const bool for_mag = to_mag_cm >= 0.0f && to_mag_cm < away;
                g_for_mag.store(for_mag);
                // 17 Dec, G: "fix this grabbing the gun all the time": the hand only takes the
                // front grip while the grip button is held (taken within 14 cm, kept to 45 cm so
                // twisting the gun hand does not lose it), and lets go when it is let go.
                const bool forced = g_grip_forced.load();
                snap = g_hand_mag == 0 && held && (forced || !(for_mag && !g_snapped)) &&
                       away < (g_snapped || forced ? 45.0f : 14.0f);
                // (17 Dec, G: crouched "it takes a while to grab" and "it's soft": taken at 14
                // cm, was 10; kept to 20 cm, was 14.)
            }
            if (snap != g_snapped) {
                LOG_INFO(Lib_Move, "Free arm: {} the gun's grip", snap ? "took" : "let go of");
            }
            g_snapped = snap;
            // The magazine's bottom: learn it when a reload starts, then snap to it too.
            if (g_learn_magazine.exchange(false)) {
                const Core::Vr::Vec3 from_right{g_free[0] - g_gun[0], g_free[1] - g_gun[1],
                                                g_free[2] - g_gun[2]};
                g_mag_local = Core::Vr::Rotate(right_back, from_right);
                g_mag_rot_local = Core::Vr::Normalize(Core::Vr::Multiply(right_back, g_free_rot));
                if (!g_mag_known) {
                    LOG_INFO(Lib_Move, "Free arm: learnt the magazine ({:.0f} {:.0f} {:.0f})",
                             g_mag_local.x, g_mag_local.y, g_mag_local.z);
                }
                g_mag_known = true;
            }
            bool on_mag = false;
            Core::Vr::Vec3 mag{};
            Core::Vr::Quat mag_rot{};
            if (!snap && g_mag_known) {
                const Core::Vr::Vec3 off = Core::Vr::Rotate(g_gun_rot, g_mag_local);
                mag = {g_gun[0] + off.x, g_gun[1] + off.y, g_gun[2] + off.z};
                mag_rot = Core::Vr::Normalize(Core::Vr::Multiply(g_gun_rot, g_mag_rot_local));
                const float dx = g_free[0] - mag.x, dy = g_free[1] - mag.y,
                            dz = g_free[2] - mag.z;
                on_mag = std::sqrt(dx * dx + dy * dy + dz * dz) < (g_on_mag ? 12.0f : 8.0f);
            }
            if (on_mag != g_on_mag) {
                LOG_INFO(Lib_Move, "Free arm: {} the magazine", on_mag ? "on" : "off");
            }
            g_on_mag = on_mag;
            if (on_mag) {
                snap = true; // drawn like a hold, at the magazine
                grip = mag;
                grip_rot = mag_rot;
            }
            float where[3]{snap ? grip.x : g_free[0], snap ? grip.y : g_free[1],
                           snap ? grip.z : g_free[2]};
            if (!snap && g_grip_known) {
                // The gun as a solid rod from the gun hand to the front grip: a free hand is
                // kept on its surface instead of passing through it.
                constexpr float Radius = 7.0f;
                const Core::Vr::Vec3 off = Core::Vr::Rotate(g_gun_rot, g_grip_local);
                const float ax = off.x, ay = off.y, az = off.z;
                const float px = where[0] - g_gun[0], py = where[1] - g_gun[1],
                            pz = where[2] - g_gun[2];
                const float len2 = ax * ax + ay * ay + az * az;
                const float t = len2 > 1.0f
                                    ? std::clamp((px * ax + py * ay + pz * az) / len2, 0.0f, 1.0f)
                                    : 0.0f;
                const float dx = px - t * ax, dy = py - t * ay, dz = pz - t * az;
                const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (t > 0.05f && d < Radius && d > 0.01f) {
                    const float push = Radius / d;
                    where[0] = g_gun[0] + t * ax + dx * push;
                    where[1] = g_gun[1] + t * ay + dy * push;
                    where[2] = g_gun[2] + t * az + dz * push;
                }
            }
            // Smooth (17 Dec, G: reloading "very jerky"): taking or letting go of the grip, or
            // a jump of the hand's spot, glides over about a tenth of a second instead of
            // snapping. Small moves pass straight through, so the hand never lags in play.
            static float shown[3]{};
            static Core::Vr::Quat shown_rot{0.0f, 0.0f, 0.0f, 1.0f};
            static bool have_shown = false;
            static bool was_snap = false;
            static u32 glide = 0;
            if (snap != was_snap) {
                was_snap = snap;
                glide = 8; // frames
            }
            const float jump = std::sqrt((where[0] - shown[0]) * (where[0] - shown[0]) +
                                         (where[1] - shown[1]) * (where[1] - shown[1]) +
                                         (where[2] - shown[2]) * (where[2] - shown[2]));
            if (have_shown && jump > 6.0f && jump < 80.0f && glide == 0) {
                glide = 6;
            }
            const float k = (!have_shown || glide == 0) ? 1.0f : 0.35f;
            if (glide > 0) {
                --glide;
            }
            for (int i = 0; i < 3; ++i) {
                shown[i] += (where[i] - shown[i]) * k;
                target[i] = shown[i];
            }
            Core::Vr::Quat want_rot{target_rot[0], target_rot[1], target_rot[2], target_rot[3]};
            if (snap) {
                want_rot = grip_rot;
            } else if (ArmTurnStyle() != 0) {
                want_rot = g_free_rot;
            }
            if (!have_shown || k >= 1.0f) {
                shown_rot = want_rot;
            } else {
                // Nlerp along the short way.
                const float dot = shown_rot.x * want_rot.x + shown_rot.y * want_rot.y +
                                  shown_rot.z * want_rot.z + shown_rot.w * want_rot.w;
                const float s = dot < 0.0f ? -1.0f : 1.0f;
                shown_rot = Core::Vr::Normalize(
                    {shown_rot.x + (s * want_rot.x - shown_rot.x) * k,
                     shown_rot.y + (s * want_rot.y - shown_rot.y) * k,
                     shown_rot.z + (s * want_rot.z - shown_rot.z) * k,
                     shown_rot.w + (s * want_rot.w - shown_rot.w) * k});
            }
            have_shown = true;
            if (snap || ArmTurnStyle() != 0) {
                target_rot[0] = shown_rot.x;
                target_rot[1] = shown_rot.y;
                target_rot[2] = shown_rot.z;
                target_rot[3] = shown_rot.w;
            }
            // On the front grip the game's own stretch of the arm stays: it is what it works out to
            // reach this same spot in its own hold (bench 21 Dec: 1.2-1.7 and 1.05-1.2; held at 1.0
            // the hand stopped 5-10 cm short of the gun). Anywhere else, full reach: no stretching
            // beyond the male body's reach (a female body's shorter arms are made as long).
            if (!g_snapped) {
                *amount_a = g_arm_reach.load();
                *amount_b = g_arm_reach.load();
            }
        }
    }
}

static void HandPoses(u8* anim);

// End of the update: the free right arm of a left gun hand (see HoldFreeArm), then the hands'
// shapes, once the game has set its own (see HandPoses).
static void EndOfUpdate(u8* anim) {
    if (anim == nullptr || reinterpret_cast<u64>(anim) != g_our_anim.load() || !HoldBlend()) {
        return;
    }
    if (!GunHandRight()) {
        HoldFreeArm(anim);
    }
    std::lock_guard lock{g_free_mutex};
    if (g_free_valid) {
        HandPoses(anim);
    }
}

// The player's weapon, through the game's own code: the anim's weak pointer to its pawn
// (+0x4d0, resolved by 0x803df0 as the update itself does), the pawn's ActiveWeapon (+0xb90),
// and the weapon's virtuals EjectMagazine (+0xb50) and GetCurrentMagazineAmmo (+0xac0).
static std::atomic<bool> g_eject_wanted{false};

void RequestEjectMagazine() {
    g_eject_wanted.store(true);
}

// Magazine events from the hands, handled on the game's own thread (in the arm hook).
static std::mutex g_mag_events_mutex;
static std::vector<MagazineEvent> g_mag_events;
static std::atomic<bool> g_mag_events_waiting{false};

void SendMagazineEvent(MagazineEvent event) {
    std::lock_guard lock{g_mag_events_mutex};
    g_mag_events.push_back(event);
    g_mag_events_waiting.store(true);
}

void LearnMagazineHere() {
    g_learn_magazine.store(true);
}

void SetLeftGripHeld(bool held) {
    g_left_grip_held.store(held);
}

bool FreeHandOnFrontGrip() {
    std::lock_guard lock{g_free_mutex};
    return g_snapped;
}

static bool InTitleCode(u64 address);
static bool InTitleData(u64 address);
// The free hand holds a grenade or a placeable out (the full VR mode's equipment): the arc's
// direction is taken from that hand while it does.
static std::atomic<bool> g_equipment_held{false};
static std::atomic<int> g_equipment_slot{-1};
static std::atomic<bool> g_equipment_gun_hand{false};
// Which hand throws. The game throws about 0.2 s after the hand lets go (live, 23 Dec: by then the
// throw had gone back to the free hand while the arc had shown the gun hand), so the hand that held
// the item is kept for a second.
static s64 RackNowMs();
static std::atomic<bool> g_throw_gun_hand{false};
static std::atomic<s64> g_throw_let_go_ms{0};
static bool GunHandThrows() {
    return g_throw_gun_hand.load() &&
           (g_equipment_held.load() || RackNowMs() - g_throw_let_go_ms.load() < 1000);
}
void SetEquipmentHeld(bool held, int slot, bool gun_hand) {
    if (held) {
        g_throw_gun_hand.store(gun_hand);
        g_throw_let_go_ms.store(RackNowMs());
    }
    g_equipment_held.store(held);
    g_equipment_slot.store(held ? slot : -1);
    g_equipment_gun_hand.store(held && gun_hand);
}
static std::atomic<int> g_detonator_slot{-1};
static std::atomic<bool> g_detonator_gun_hand{false};
void SetDetonatorHeld(int slot, bool gun_hand) {
    g_detonator_slot.store(slot);
    g_detonator_gun_hand.store(gun_hand);
}
bool GunArmFree() {
    return g_arm_free.load() >= 1.0f;
}
void SetFrontGripTaken(bool taken) {
    g_left_grip_held.store(taken);
    g_grip_forced.store(taken);
}
static std::atomic<float> g_squeeze_free{0.0f};
static std::atomic<float> g_squeeze_gun{0.0f};
void SetHandSqueeze(float free_hand, float gun_hand) {
    g_squeeze_free.store(free_hand);
    g_squeeze_gun.store(gun_hand);
}

static std::atomic<float> g_body_turn{0.0f};
static std::atomic<bool> g_gun_right{GunHandRight()};
void SetBodyTurn(float from_head, bool gun_right) {
    g_body_turn.store(from_head);
    g_gun_right.store(gun_right);
}
// A game object kept from one frame to the next: its address, its class and (once the game has a
// weak pointer to it) its serial number, so that a later look can tell whether it is still the
// same live object (see StillThere).
struct Kept {
    u64 at{};
    u64 cls{};
    u32 serial{};
};
static Kept Keep(u64 object);
static bool StillThere(const Kept& kept);

// The hands' shapes. The character's anim instance (FWPlayerCharacterAnimInstance, read from the
// game's reflection data) draws each hand either closed round what it holds or as the open idle
// hand (ABS_B510_ph_L/R_idle), as bLeftHandHoldingObject (+0x5a5) and bRightHandHoldingObject
// (+0x5c9) say. Closed, the free hand plays its hand's sequence (LeftHandAnimSequence +0x5a8, or
// RightHandAnimSequence +0x5d0 for a left gun hand), which the game's update has just set from the
// gun in the hands: its support-hand grip for the foregrip fitted (the weapon's HandAnimData /
// GripAnimData); the gun hand plays the gun's trigger grip. Each hand is closed while its grip is
// squeezed or it holds something, open otherwise. The anim instance is this machine's own (it does
// not replicate), so other players see the hands as their game draws them.
static void HandPoses(u8* anim) {
    const Arm& free_arm = FreeArm();
    const Arm& gun_arm = GunArm();
    static Core::Vr::FullVr::Squeeze free_grip, gun_grip;
    const bool free_squeezed = free_grip.Update(g_squeeze_free.load());
    const bool gun_squeezed = gun_grip.Update(g_squeeze_gun.load());
    const bool equipment = g_equipment_held.load();
    const bool in_gun_hand = g_equipment_gun_hand.load();
    const char* left_why = g_snapped           ? "on the front grip"
                           : g_on_mag          ? "on the magazine"
                           : g_hand_mag != 0   ? "holding a magazine"
                           : equipment && !in_gun_hand ? "holding equipment"
                           : free_squeezed     ? "squeezed"
                                               : nullptr;
    // The grip the game last gave this hand, for a moment it gives none. (Under an underbarrel weapon
    // it is a blend space instead, bLeftHandIsBlendSpace +0x5a6 and LeftHandBlendSpace +0x5b0: the
    // hand on the underbarrel's grip, its trigger finger on the trigger.)
    static Kept last_grip{};
    const bool blend_space = anim[free_arm.is_blend_space] != 0;
    const u64 grip = *reinterpret_cast<const u64*>(
        anim + (blend_space ? free_arm.blend_space : free_arm.sequence));
    if (!blend_space && grip >= 0x1000000000ULL && grip != last_grip.at) {
        last_grip = Keep(grip);
    }
    bool left = left_why != nullptr;
    if (left && grip < 0x1000000000ULL) {
        if (!blend_space && StillThere(last_grip)) {
            *reinterpret_cast<u64*>(anim + free_arm.sequence) = last_grip.at;
        } else {
            left = false;
            left_why = "no grip known: open";
        }
    }
    anim[free_arm.holding] = left ? 1 : 0;
    static const char* left_was = "";
    if ((left_why == nullptr) != (left_was == nullptr) ||
        (left_why != nullptr && left_was != nullptr && std::strcmp(left_why, left_was) != 0)) {
        left_was = left_why;
        LOG_INFO(Lib_Move, "Hands: the {} hand is {} ({})", free_arm.name, left ? "closed" : "open",
                 left_why != nullptr ? left_why : "nothing held, grip let go");
    }
    // The gun hand only while the arm is off the gun (on it, the game closes it round the gun).
    if (g_arm_free.load() > 0.0f) {
        const bool right = gun_squeezed || (equipment && in_gun_hand);
        anim[gun_arm.holding] = right ? 1 : 0;
        if (right && anim[gun_arm.is_blend_space] != 0) {
            // The gun's trigger grip (a blend space) with the trigger in: a full fist.
            *reinterpret_cast<float*>(anim + gun_arm.blend_x) = 1.0f;
        }
        static int right_was = -1;
        if (static_cast<int>(right) != right_was) {
            right_was = right;
            LOG_INFO(Lib_Move, "Hands: the gun hand is {} (the gun hangs; {})",
                     right ? "closed" : "open",
                     equipment && in_gun_hand ? "holding equipment"
                     : gun_squeezed           ? "squeezed"
                                              : "grip let go");
        }
    }
}
// Counts the worlds (maps) and player characters seen by the arm hook: whatever was kept for an
// earlier one is dropped (see ForgetKeptObjects), and per-map work started again.
static u32 g_world_gen = 1;

static bool InTitleCode(u64 address) {
    return address >= 0x800000000ULL && address < 0x804b7c000ULL;
}
static bool InTitleData(u64 address) {
    return address >= 0x800000000ULL && address < 0x806000000ULL;
}

static s32 GunRounds(u64 gun) {
    using CallInt = s32(PS4_SYSV_ABI*)(u64);
    const u64 vt = *reinterpret_cast<const u64*>(gun);
    if (!InTitleData(vt)) {
        return 0;
    }
    const u64 fn = *reinterpret_cast<const u64*>(vt + 0xac0);
    return InTitleCode(fn) ? reinterpret_cast<CallInt>(fn)(gun) : 0;
}

// 19 Dec (G: the white glow stayed in front of the face after a match): only while the gun is
// still being looked after (TendWeapon stops when the match ends, leaving the flag set).
static std::atomic<s64> g_rack_stamp_ms{0};
static s64 RackNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
bool NeedsRack() {
    return g_needs_rack.load() && RackNowMs() - g_rack_stamp_ms.load() < 500;
}

bool TakePouchEmpty() {
    return g_pouch_empty.exchange(false);
}

bool ShellsWanted() {
    return g_shells_wanted.load() && RackNowMs() - g_rack_stamp_ms.load() < 500;
}

// The magazine in the left hand, with the game's own functions:
//   AActor::K2_AttachToComponent 0x1a10560 (this, parent, FName socket, loc, rot, scale rules,
//     weld), FName from text 0x5d7ea0 (out, TCHAR text (2-byte), 1 = add), the character's
//     left-hand prop bone "l_weapon_ue", the anim instance's outer (+0x20) = its mesh,
//   the gun's SpawnMagazine (vtable +0xb48), EjectMagazine (+0xb50), Magazine (+0x478),
//   AActor::K2_DestroyActor (vtable +0x2c8).
static u64 g_mag_home_parent = 0;
static u64 g_mag_home_socket = 0;
// A magazine from the pouch (SpawnMagazine) is in the hand: it goes in with no reload press.
static std::atomic<bool> g_fresh_in_hand{false};

bool FreshMagazineInHand() {
    return g_fresh_in_hand.load();
}

float MagazineToWellCm() {
    return g_mag_to_well_cm.load();
}

u32 HeldGunIndex() {
    return std::atomic_ref<u32>(g_held_gun).load(std::memory_order_relaxed);
}

static void HandleMagazineEvents(u64 anim, u64 gun) {
    std::vector<MagazineEvent> events;
    {
        std::lock_guard lock{g_mag_events_mutex};
        events.swap(g_mag_events);
        g_mag_events_waiting.store(false);
    }
    if (events.empty() || gun < 0x1000000000ULL) {
        return;
    }
    using Call = void(PS4_SYSV_ABI*)(u64);
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, s32);
    using Attach = bool(PS4_SYSV_ABI*)(u64, u64, u64, u32, u32, u32, u32);
    const u64 gun_vt = *reinterpret_cast<const u64*>(gun);
    const u64 spawn_fn = *reinterpret_cast<const u64*>(gun_vt + 0xb48);
    const u64 eject_fn = *reinterpret_cast<const u64*>(gun_vt + 0xb50);
    const u64 mesh = *reinterpret_cast<const u64*>(anim + 0x20);
    if (!InTitleCode(spawn_fn) || !InTitleCode(eject_fn) || mesh < 0x1000000000ULL ||
        !InTitleData(*reinterpret_cast<const u64*>(mesh))) {
        LOG_INFO(Lib_Move, "Free arm: magazine in hand: something looks wrong ({:#x} {:#x} {:#x})",
                 spawn_fn, eject_fn, mesh);
        return;
    }
    // The free hand's prop bone (l_weapon_ue; r_weapon_ue for a left gun hand, whose gun hangs
    // from LeftGrabSocket on l_weapon_ue).
    static u64 bone = 0;
    if (bone == 0) {
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(
            &bone, GunHandRight() ? u"l_weapon_ue" : u"r_weapon_ue", 1);
        LOG_INFO(Lib_Move, "Free arm: the {} hand's prop bone is name {:#x}", FreeArm().name, bone);
    }
    u64& magazine = *reinterpret_cast<u64*>(gun + 0x478);
    const auto to_hand = [&](u64 mag) {
        // Where it sat on the gun (its root's AttachParent +0x100, AttachSocketName +0x108),
        // to put it back there (17 Dec: the gun's root has no magazine socket: it went to the
        // back of the gun, sideways).
        if (const u64 mag_root = *reinterpret_cast<const u64*>(mag + 0x158); mag_root != 0) {
            g_mag_home_parent = *reinterpret_cast<const u64*>(mag_root + 0x100);
            g_mag_home_socket = *reinterpret_cast<const u64*>(mag_root + 0x108);
            LOG_INFO(Lib_Move, "Free arm: the magazine sat on {:#x} at socket name {:#x}",
                     g_mag_home_parent, g_mag_home_socket);
            if (g_mag_home_parent != 0) {
                const WorldPlace gun_w = ReadWorld(g_mag_home_parent);
                const WorldPlace mag_w = ReadWorld(mag_root);
                const Core::Vr::Vec3 d{mag_w.pos.x - gun_w.pos.x, mag_w.pos.y - gun_w.pos.y,
                                       mag_w.pos.z - gun_w.pos.z};
                const auto safe = [](float s) { return std::abs(s) > 1e-3f ? s : 1.0f; };
                const Core::Vr::Vec3 r =
                    Core::Vr::Rotate(Core::Vr::Conjugate(gun_w.rot), d);
                g_home_local = {r.x / safe(gun_w.size.x), r.y / safe(gun_w.size.y),
                                r.z / safe(gun_w.size.z)};
                g_home_known = true;
                LOG_INFO(Lib_Move,
                         "Free arm: magazine at ({:.0f} {:.0f} {:.0f}) on the gun at ({:.0f} {:.0f} "
                         "{:.0f}): {:.1f} {:.1f} {:.1f} in the gun's axes",
                         mag_w.pos.x, mag_w.pos.y, mag_w.pos.z, gun_w.pos.x, gun_w.pos.y,
                         gun_w.pos.z, g_home_local.x, g_home_local.y, g_home_local.z);
            }
        }
        // Snap to the bone (location and rotation), keep its size.
        const bool ok = reinterpret_cast<Attach>(0x801a10560ULL)(mag, mesh, bone, 2, 2, 1, 0);
        LOG_INFO(Lib_Move, "Free arm: magazine {:#x} into the {} hand ({})", mag, FreeArm().name,
                 ok ? "attached" : "not attached");
        if (ok) {
            g_hand_mag = mag;
            // How it sits in the hand (17 Dec: at an angle as attached): pitch yaw roll in
            // degrees from mag_rot.txt in the tuning folder, read each time so it can be
            // tuned between reloads.
            struct Rotator {
                float pitch, yaw, roll;
            };
            // Then, optionally, x y z in centimetres along the hand bone (17 Dec: it sat between
            // thumb and forefinger, not in the palm).
            // 18 Dec, tuned with G on the pistol: stood up (pitch 90) and slid 8 cm along its
            // length so it stands out of the palm, not through it. Used when there is no file.
            Rotator turn{90.0f, 0.0f, 0.0f};
            float shift[3]{-8.0f, 4.0f, 0.0f};
            if (FILE* f = OpenTuningFile("mag_rot.txt")) {
                if (std::fscanf(f, "%f %f %f", &turn.pitch, &turn.yaw, &turn.roll) != 3) {
                    turn = {};
                } else if (std::fscanf(f, "%f %f %f", &shift[0], &shift[1], &shift[2]) != 3) {
                    shift[0] = shift[1] = shift[2] = 0.0f;
                }
                std::fclose(f);
            }
            if (!GunHandRight()) {
                // The same hold in the right hand: r_weapon_ue is l_weapon_ue's mirror image with its
                // own X turned round (read from SKEL_M_178cm's reference pose), so the turn about X
                // stays, those about Y and Z and the shift along X change sign.
                turn.pitch = -turn.pitch;
                turn.yaw = -turn.yaw;
                shift[0] = -shift[0];
            }
            const u64 root = *reinterpret_cast<const u64*>(mag + 0x158);
            const bool shifted = shift[0] != 0.0f || shift[1] != 0.0f || shift[2] != 0.0f;
            bool moved = false;
            if (root != 0 && shifted) {
                // USceneComponent RelativeLocation (+0x15c, from the title's property record),
                // then RelativeRotation and RelativeScale3D after it. Only written when what is
                // there looks like a fresh snap: location 0 and size 1 (else the offset is not
                // what it is thought to be, and nothing is touched).
                float* rel = reinterpret_cast<float*>(root + 0x15c);
                const auto zero = [](float a) { return std::abs(a) < 0.01f; };
                const bool looks_right = zero(rel[0]) && zero(rel[1]) && zero(rel[2]) && std::abs(rel[6]) > 0.01f &&
                                         std::abs(rel[6]) < 100.0f;
                LOG_INFO(Lib_Move,
                         "Free arm: the magazine's relative place reads ({} {} {}) size ({} {} "
                         "{}){}",
                         rel[0], rel[1], rel[2], rel[6], rel[7], rel[8],
                         looks_right ? "" : ": not moved");
                if (looks_right) {
                    rel[0] = shift[0];
                    rel[1] = shift[1];
                    rel[2] = shift[2];
                    moved = true;
                }
            }
            if (root != 0 && (moved || turn.pitch != 0.0f || turn.yaw != 0.0f ||
                              turn.roll != 0.0f)) {
                using SetRotation = void(PS4_SYSV_ABI*)(u64, Rotator, bool, void*, u32);
                // (A nudge first, so the turn is never "unchanged" and the new place is taken
                // up with it.)
                Rotator nudge = turn;
                nudge.roll += 0.5f;
                reinterpret_cast<SetRotation>(0x801d2eb40ULL)(root, nudge, false, nullptr, 0);
                reinterpret_cast<SetRotation>(0x801d2eb40ULL)(root, turn, false, nullptr, 0);
                LOG_INFO(Lib_Move,
                         "Free arm: turned the magazine in hand by {} {} {}, moved {} {} {} cm",
                         turn.pitch, turn.yaw, turn.roll, shift[0], shift[1], shift[2]);
            }
        }
    };
    // While a magazine is in the hand the gun has none (+0x478 empty, as after the game's own
    // eject; its ammo getter checks for that): 17 Dec it fired, and showed 30 rounds, with the
    // magazine still in the hand.
    const auto park = [&] {
        if (g_hand_mag != 0 && magazine == g_hand_mag) {
            magazine = 0;
            g_parked_gun = gun;
            LOG_INFO(Lib_Move, "Free arm: the gun has no magazine while it is in the hand");
        }
    };
    // A gun not racked since its magazine was put in: that magazine is on it all the same.
    const auto take_unracked = [&] {
        if (magazine == 0 && g_unracked_mag != 0 && gun == g_unracked_gun) {
            magazine = g_unracked_mag;
            g_unracked_mag = 0;
            g_unracked_gun = 0;
            return true; // never racked: the chamber stays empty
        }
        return false;
    };
    // A magazine goes in: the gun has it, unless the chamber is empty (then after the rack).
    const auto load = [&](u64 mag) {
        if (g_chambered) {
            magazine = mag;
        } else {
            magazine = 0;
            g_unracked_mag = mag;
            g_unracked_gun = gun;
            g_unracked_index = g_held_gun;
            LOG_INFO(Lib_Move, "Free arm: magazine in, the chamber is empty: rack it");
        }
    };
    // How far a magazine just put on the gun is from where magazines sit on it, and what it is
    // fixed on: seen in place, not gone.
    const auto seated = [&](u64 mag) {
        const u64 root = Readable(mag, 0x160) ? *reinterpret_cast<const u64*>(mag + 0x158) : 0;
        if (root < 0x1000000000ULL || !Readable(root, 0x1b0) || !g_home_known ||
            g_mag_home_parent == 0) {
            LOG_INFO(Lib_Move, "Free arm: seated magazine {:#x}: its place is not known", mag);
            return;
        }
        const WorldPlace gun_w = ReadWorld(g_mag_home_parent);
        const WorldPlace mag_w = ReadWorld(root);
        const Core::Vr::Vec3 h = Core::Vr::Rotate(
            gun_w.rot, {g_home_local.x * gun_w.size.x, g_home_local.y * gun_w.size.y,
                        g_home_local.z * gun_w.size.z});
        const float dx = mag_w.pos.x - (gun_w.pos.x + h.x);
        const float dy = mag_w.pos.y - (gun_w.pos.y + h.y);
        const float dz = mag_w.pos.z - (gun_w.pos.z + h.z);
        LOG_INFO(Lib_Move,
                 "Free arm: seated magazine {:#x} is {:.1f} cm from its place in the gun, on "
                 "{:#x} (the gun's model {:#x}), size {:.2f}",
                 mag, std::sqrt(dx * dx + dy * dy + dz * dz),
                 *reinterpret_cast<const u64*>(root + 0x100), g_mag_home_parent, mag_w.size.x);
    };
    for (const MagazineEvent event : events) {
        switch (event) {
        case MagazineEvent::Hold:
            if (take_unracked()) {
                g_chambered = false;
            } else if (magazine != 0) {
                g_chambered = MagRounds(magazine) > 0; // a round stays in the chamber
            }
            if (magazine != 0) {
                to_hand(magazine);
                park();
            }
            break;
        case MagazineEvent::Rack:
            if (g_unracked_mag != 0 && gun == g_unracked_gun) {
                magazine = g_unracked_mag;
                g_unracked_mag = 0;
                g_unracked_gun = 0;
                g_chambered = true;
                LOG_INFO(Lib_Move, "Free arm: racked: ready to fire ({} rounds)",
                         GunRounds(gun));
            }
            break;
        case MagazineEvent::Return:
            if (g_hand_mag != 0 && (magazine == g_hand_mag || (magazine == 0 && gun == g_parked_gun))) {
                load(g_hand_mag); // the gun has it again
                // Back onto the gun's own magazine socket (+0x4a0 MagazineSocket), on the gun's
                // root (its mesh, +0x158 RootComponent).
                const u64 gun_root = g_mag_home_parent != 0
                                         ? g_mag_home_parent
                                         : *reinterpret_cast<const u64*>(gun + 0x158);
                const u64 socket = g_mag_home_parent != 0
                                       ? g_mag_home_socket
                                       : *reinterpret_cast<const u64*>(gun + 0x4a0);
                const bool ok = gun_root != 0 && reinterpret_cast<Attach>(0x801a10560ULL)(
                                                     g_hand_mag, gun_root, socket, 2, 2, 1, 0);
                LOG_INFO(Lib_Move, "Free arm: the magazine went back into the gun ({})",
                         ok ? "attached" : "not attached");
                seated(g_hand_mag);
            }
            g_hand_mag = 0;
            break;
        case MagazineEvent::Drop:
            if (g_hand_mag != 0 && (magazine == g_hand_mag || (magazine == 0 && gun == g_parked_gun))) {
                const u64 mag = g_hand_mag;
                magazine = mag; // the game's own eject lets it fall
                reinterpret_cast<Call>(eject_fn)(gun);
                // If it is still on the hand bone (17 Dec, pouch magazines: "dropped", still in
                // the hand, empty), it goes. (Putting it back on the gun before the eject, as
                // build 41 did, dropped two: 17 Dec.)
                const u64 mag_root = *reinterpret_cast<const u64*>(mag + 0x158);
                const bool stuck =
                    mag_root != 0 && *reinterpret_cast<const u64*>(mag_root + 0x100) == mesh;
                if (stuck) {
                    const u64 mag_vt = *reinterpret_cast<const u64*>(mag);
                    const u64 destroy_fn =
                        InTitleData(mag_vt) ? *reinterpret_cast<const u64*>(mag_vt + 0x2c8) : 0;
                    if (InTitleCode(destroy_fn)) {
                        reinterpret_cast<Call>(destroy_fn)(mag);
                    }
                }
                LOG_INFO(Lib_Move, "Free arm: the {} hand dropped the magazine{}", FreeArm().name,
                         stuck ? " (it stayed on the hand: removed)" : "");
                // The gun has none now (17 Dec: a dropped full pouch magazine still counted as
                // the gun's, so the next one thought a round was chambered and skipped the rack).
                magazine = 0;
            }
            g_hand_mag = 0;
            break;
        case MagazineEvent::Fresh:
            // SpawnMagazine takes one of the player's spare magazines and puts it on the gun;
            // from there it goes into the hand, and into the gun again on Insert, with no
            // reload press (build 33 also pressed reload: each reload cost two).
            if (take_unracked()) {
                g_chambered = false;
            } else if (magazine != 0) {
                g_chambered = MagRounds(magazine) > 0;
            }
            if (magazine != 0) {
                reinterpret_cast<Call>(eject_fn)(gun); // the old one falls first
            }
            reinterpret_cast<Call>(spawn_fn)(gun);
            {
                using CallInt = s32(PS4_SYSV_ABI*)(u64);
                const u64 ammo_fn = *reinterpret_cast<const u64*>(gun_vt + 0xac0);
                LOG_INFO(Lib_Move, "Free arm: a magazine from the pouch: {:#x} ({} rounds)",
                         magazine,
                         InTitleCode(ammo_fn) ? reinterpret_cast<CallInt>(ammo_fn)(gun) : -1);
            }
            g_fresh_in_hand = false;
            // 17 Dec: with no spares left the pouch gave nothing (0x0), yet the hand still
            // "carried" a magazine and pushed it in. Now the hand is told it is empty.
            g_pouch_empty = magazine == 0;
            if (magazine != 0) {
                to_hand(magazine); // also notes where it sat on the gun
                g_fresh_in_hand = g_hand_mag == magazine;
                park();
            }
            break;
        case MagazineEvent::Insert:
            if (g_fresh_in_hand && g_hand_mag != 0 &&
                (magazine == g_hand_mag || (magazine == 0 && gun == g_parked_gun)) && g_mag_home_parent != 0) {
                load(g_hand_mag); // the gun has it now, with its rounds (once racked)
                // The pouch magazine goes into the gun where magazines sit; no reload.
                const bool ok = reinterpret_cast<Attach>(0x801a10560ULL)(
                    g_hand_mag, g_mag_home_parent, g_mag_home_socket, 2, 2, 1, 0);
                LOG_INFO(Lib_Move, "Free arm: the pouch magazine went into the gun ({})",
                         ok ? "attached" : "not attached");
                seated(g_hand_mag);
                g_hand_mag = 0;
                g_fresh_in_hand = false;
                break;
            }
            g_fresh_in_hand = false;
            if (g_hand_mag != 0) {
                // The game's reload (pressed now) puts its own magazine in: this one goes.
                const u64 mag = g_hand_mag;
                g_hand_mag = 0;
                if (magazine == mag) {
                    magazine = 0;
                }
                const u64 mag_vt = *reinterpret_cast<const u64*>(mag);
                const u64 destroy_fn =
                    InTitleData(mag_vt) ? *reinterpret_cast<const u64*>(mag_vt + 0x2c8) : 0;
                if (InTitleCode(destroy_fn)) {
                    reinterpret_cast<Call>(destroy_fn)(mag);
                }
                LOG_INFO(Lib_Move, "Free arm: the magazine in hand went into the gun");
            }
            break;
        default:
            break;
        }
    }
}

// ---- The gun's own charging handle / slide (17 Dec) ----
// Every gun model names its moving part (read from the game's files): c_charging_handle_ue,
// c_cocking_handle_ue, c_slide_ue, c_handle_ue (pump), c_bolt_ue... Its resting place comes
// from the gun mesh asset's reference skeleton (FReferenceSkeleton: RawRefBoneInfo {FName,
// parent} then RawRefBonePose FTransforms), found by its first bone root_ue (parent -1).
static bool Readable(u64 address, u64 length) {
    if (address < 0x10000 || address > 0x7fffffffffffULL) {
        return false;
    }
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(reinterpret_cast<void*>(address), &info, sizeof(info)) == 0 ||
        info.State != MEM_COMMIT || (info.Protect & (PAGE_READWRITE | PAGE_READONLY)) == 0) {
        return false;
    }
    return address + length <= reinterpret_cast<u64>(info.BaseAddress) + info.RegionSize;
}

struct RackPart {
    u64 asset{};
    bool found{};
    Core::Vr::Vec3 local{}; // in the gun mesh's own space, cm
    u64 bone{};             // the moving part's bone name (FName), for the mark on it
    s32 kind{-1};           // which wanted name matched (3 = a pistol's slide)
    Core::Vr::Vec3 axis{1.0f, 0.0f, 0.0f}; // towards the muzzle, in the mesh's space
};
static std::array<RackPart, 16> g_rack_parts{};

// Game space to the tracker's: set each frame by PlaceLeftArm (the body mesh's world place,
// where the head is in it, the turn between the two spaces, and our head and gun controller).
struct SpaceMap {
    bool ok{};
    WorldPlace body{};
    Core::Vr::Vec3 head_ue{};
    float c{1.0f}, s{0.0f};
    Core::Vr::Vec3 head{};
    Core::Vr::Quat head_rot{0.0f, 0.0f, 0.0f, 1.0f};
    Core::Vr::Vec3 gun{};
    Core::Vr::Quat gun_rot{0.0f, 0.0f, 0.0f, 1.0f};
    Core::Vr::Vec3 gun_ue{}; // the game's gun hand, in the same space as head_ue
};
static SpaceMap g_map{};
static std::mutex g_rack_spot_mutex;
struct HandSpot {
    Core::Vr::Vec3 at;
    Core::Vr::Vec3 axis;
};
static std::optional<HandSpot> g_rack_spot;

bool RackPartSpot(float out[3], float axis[3]) {
    std::lock_guard lock{g_rack_spot_mutex};
    if (!g_rack_spot) {
        return false;
    }
    out[0] = g_rack_spot->at.x;
    out[1] = g_rack_spot->at.y;
    out[2] = g_rack_spot->at.z;
    axis[0] = g_rack_spot->axis.x;
    axis[1] = g_rack_spot->axis.y;
    axis[2] = g_rack_spot->axis.z;
    return true;
}

// The game's space (from the body mesh, scaled, as head_ue and gun_ue are given) to the
// tracker's axes: a way, not a place.
static Core::Vr::Vec3 StructToTracker(const Core::Vr::Vec3& s) {
    const float dx = g_map.c * s.x + g_map.s * s.y;
    const float dy = -g_map.s * s.x + g_map.c * s.y;
    return {dy / 100.0f, s.z / 100.0f, -dx / 100.0f};
}
static Core::Vr::Vec3 BodyLocal(const Core::Vr::Vec3& world) {
    const auto safe = [](float v) { return std::abs(v) > 1e-4f ? v : 1.0f; };
    const Core::Vr::Vec3 r = Core::Vr::Rotate(
        Core::Vr::Conjugate(g_map.body.rot),
        {world.x - g_map.body.pos.x, world.y - g_map.body.pos.y, world.z - g_map.body.pos.z});
    return {r.x / safe(g_map.body.size.x), r.y / safe(g_map.body.size.y),
            r.z / safe(g_map.body.size.z)};
}

// Where a point of the game's world is from the gun controller, in that controller's own axes
// (metres). Measured from the game's gun hand, as the free arm places the free hand from it
// (PlaceFreeArm): the player reaches for what they see relative to the gun in their hand. (Measured
// from the head instead, 21 Dec: every rack spot came out 16-18 cm off, as far as the game's gun
// is from the controller, and 73 of 78 squeezes at the handle were refused.)
static std::optional<Core::Vr::Vec3> FromGunHand(const Core::Vr::Vec3& world) {
    if (!g_map.ok) {
        return std::nullopt;
    }
    const Core::Vr::Vec3 b = BodyLocal(world);
    const Core::Vr::Vec3 t = StructToTracker(
        {b.x - g_map.gun_ue.x, b.y - g_map.gun_ue.y, b.z - g_map.gun_ue.z});
    return Core::Vr::Rotate(Core::Vr::Conjugate(g_map.gun_rot), t);
}
// A way in the game's world, in the gun controller's axes.
static Core::Vr::Vec3 WayFromGunHand(const Core::Vr::Vec3& world_way) {
    const auto safe = [](float v) { return std::abs(v) > 1e-4f ? v : 1.0f; };
    const Core::Vr::Vec3 r = Core::Vr::Rotate(Core::Vr::Conjugate(g_map.body.rot), world_way);
    const Core::Vr::Vec3 t = StructToTracker({r.x / safe(g_map.body.size.x),
                                              r.y / safe(g_map.body.size.y),
                                              r.z / safe(g_map.body.size.z)});
    return Core::Vr::Rotate(Core::Vr::Conjugate(g_map.gun_rot), t);
}

static std::optional<Core::Vr::Vec3> ToTracker(const Core::Vr::Vec3& world) {
    if (!g_map.ok) {
        return std::nullopt;
    }
    const auto safe = [](float v) { return std::abs(v) > 1e-4f ? v : 1.0f; };
    const Core::Vr::Vec3 r = Core::Vr::Rotate(
        Core::Vr::Conjugate(g_map.body.rot),
        {world.x - g_map.body.pos.x, world.y - g_map.body.pos.y, world.z - g_map.body.pos.z});
    const Core::Vr::Vec3 s{r.x / safe(g_map.body.size.x) - g_map.head_ue.x,
                           r.y / safe(g_map.body.size.y) - g_map.head_ue.y,
                           r.z / safe(g_map.body.size.z) - g_map.head_ue.z};
    const float dx = g_map.c * s.x + g_map.s * s.y;
    const float dy = -g_map.s * s.x + g_map.c * s.y;
    return Core::Vr::Vec3{g_map.head.x + dy / 100.0f, g_map.head.y + s.z / 100.0f,
                          g_map.head.z - dx / 100.0f};
}

static const RackPart* FindRackPart(u64 gun_mesh) {
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, s32);
    static u64 root_name = 0;
    static std::array<u64, 7> wanted{};
    static constexpr std::array<const char16_t*, 7> Wanted{
        u"c_charging_handle_ue", u"c_cocking_handle_ue", u"c_cocking_lever_ue", u"c_slide_ue",
        u"c_handle_ue",          u"c_charging_slide_ue", u"c_bolt_ue"};
    static u64 muzzle_name = 0;
    static u64 stock_name = 0;
    static std::array<u64, 2> hand_names{};
    if (root_name == 0) {
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&root_name, u"root_ue", 1);
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&muzzle_name, u"c_muzzleFlash_ue", 1);
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&stock_name, u"c_stock_ue", 1);
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&hand_names[0], u"l_supportHand_ue", 1);
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&hand_names[1], u"r_supportHand_ue", 1);
        for (size_t i = 0; i < Wanted.size(); ++i) {
            reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&wanted[i], Wanted[i], 1);
        }
    }
    if (!Readable(gun_mesh, 0xa00)) {
        return nullptr;
    }
    for (u64 off = 0x200; off < 0xa00; off += 8) {
        const u64 asset = *reinterpret_cast<const u64*>(gun_mesh + off);
        if (asset < 0x1000000000ULL || (asset & 7) != 0) {
            continue;
        }
        for (const RackPart& known : g_rack_parts) {
            if (known.asset == asset) {
                return &known;
            }
        }
        if (!Readable(asset, 0x600) || !InTitleData(*reinterpret_cast<const u64*>(asset))) {
            continue;
        }
        for (u64 q = 0x30; q < 0x5e0; q += 8) {
            const u64 info = *reinterpret_cast<const u64*>(asset + q);
            const s32 num = *reinterpret_cast<const s32*>(asset + q + 8);
            const s32 max = *reinterpret_cast<const s32*>(asset + q + 12);
            if (num < 2 || num > 200 || max < num || !Readable(info, u64(num) * 16) ||
                *reinterpret_cast<const u64*>(info) != root_name ||
                *reinterpret_cast<const s32*>(info + 8) != -1) {
                continue;
            }
            // Entries of 16 bytes (17 Dec: read as 12, the rifle's "handle" was another bone and
            // the pistol's slide was never matched); 12 kept in case.
            u64 stride = 0;
            for (const u64 st : {u64{16}, u64{12}}) {
                bool ok = true;
                for (s32 i = 1; i < num && ok; ++i) {
                    const s32 p = *reinterpret_cast<const s32*>(info + i * st + 8);
                    ok = p >= 0 && p < i;
                }
                if (ok) {
                    stride = st;
                    break;
                }
            }
            if (stride == 0) {
                continue;
            }
            const u64 pose = *reinterpret_cast<const u64*>(asset + q + 0x10);
            if (*reinterpret_cast<const s32*>(asset + q + 0x18) != num ||
                !Readable(pose, u64(num) * 0x30)) {
                continue;
            }
            const auto name_of = [&](s32 i) {
                return *reinterpret_cast<const u64*>(info + i * stride);
            };
            const auto parent_of = [&](s32 i) {
                return *reinterpret_cast<const s32*>(info + i * stride + 8);
            };
            const auto place_of = [&](s32 i) {
                const float* t = reinterpret_cast<const float*>(pose + i * 0x30);
                Core::Vr::Vec3 v{t[4], t[5], t[6]};
                for (s32 p = parent_of(i), guard = 0; p >= 0 && p < num && guard < 64;
                     p = parent_of(p), ++guard) {
                    const float* pt = reinterpret_cast<const float*>(pose + p * 0x30);
                    const Core::Vr::Vec3 r = Core::Vr::Rotate(
                        {pt[0], pt[1], pt[2], pt[3]}, {v.x * pt[8], v.y * pt[9], v.z * pt[10]});
                    v = {r.x + pt[4], r.y + pt[5], r.z + pt[6]};
                }
                return v;
            };
            RackPart part{.asset = asset};
            for (size_t w = 0; w < wanted.size() && !part.found; ++w) {
                for (s32 i = 0; i < num; ++i) {
                    if (name_of(i) != wanted[w]) {
                        continue;
                    }
                    Core::Vr::Vec3 v = place_of(i);
                    // Charging handles and slides are grabbed at the back of the gun (17 Dec:
                    // the X-75's handle bone sits by the ejection port; its handle is at the
                    // back). Back along the barrel (from the muzzle bone) to the gun's last bone,
                    // 2 cm short of it, at the same height.
                    if (muzzle_name != 0) {
                        for (s32 m = 0; m < num; ++m) {
                            if (name_of(m) != muzzle_name) {
                                continue;
                            }
                            const Core::Vr::Vec3 mz = place_of(m);
                            Core::Vr::Vec3 a{mz.x - v.x, mz.y - v.y, mz.z - v.z};
                            const float len = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
                            if (len < 1.0f) {
                                break;
                            }
                            a = {a.x / len, a.y / len, a.z / len};
                            part.axis = a;
                            if (w != 0 && w != 3) {
                                break;
                            }
                            float back = 0.0f; // furthest behind the part, along the barrel
                            for (s32 k = 0; k < num; ++k) {
                                // (Not the stock: the T handle sits in front of it.)
                                if (name_of(k) == hand_names[0] || name_of(k) == hand_names[1] ||
                                    name_of(k) == stock_name) {
                                    continue;
                                }
                                const Core::Vr::Vec3 b = place_of(k);
                                back = std::min(back, (b.x - v.x) * a.x + (b.y - v.y) * a.y +
                                                          (b.z - v.z) * a.z);
                            }
                            const float shift = std::clamp(back + 2.0f, -8.0f, 0.0f);
                            v = {v.x + a.x * shift, v.y + a.y * shift, v.z + a.z * shift};
                            LOG_INFO(Lib_Move,
                                     "Free arm: moved {:.1f} cm back along the gun, to its back end",
                                     -shift);
                            break;
                        }
                    }
                    if (std::abs(v.x) < 150.0f && std::abs(v.y) < 150.0f && std::abs(v.z) < 150.0f) {
                        part.found = true;
                        part.local = v;
                        part.bone = wanted[w];
                        part.kind = static_cast<s32>(w);
                        LOG_INFO(Lib_Move,
                                 "Free arm: the gun's moving part is bone {} of {} (wanted name {}), "
                                 "at {:.1f} {:.1f} {:.1f} cm on the gun",
                                 i, num, w, v.x, v.y, v.z);
                    }
                    break;
                }
            }
            if (!part.found) {
                std::string listed;
                for (s32 i = 0; i < num && i < 40; ++i) {
                    listed += fmt::format(" {:#x}", name_of(i));
                }
                std::string names;
                for (const u64 w : wanted) {
                    names += fmt::format(" {:#x}", w);
                }
                LOG_INFO(Lib_Move,
                         "Free arm: gun model {:#x} ({} bones) has no moving part known: bones{}; "
                         "wanted{}",
                         asset, num, listed, names);
            }
            for (RackPart& slot : g_rack_parts) {
                if (slot.asset == 0) {
                    slot = part;
                    return &slot;
                }
            }
            g_rack_parts[0] = part;
            return &g_rack_parts[0];
        }
    }
    return nullptr;
}

// Each frame while a rack is wanted: where the moving part is and which way it is pulled (towards
// the gun's back), from the gun controller in its own axes; used this near it (bench 22 Dec: a
// SPAS's pump is 51 cm ahead, and was guessed above the grip with 35 cm).
static constexpr float RackPartReach = 0.60f;
static void PlaceRackPart() {
    std::optional<HandSpot> spot;
    if (g_unracked_mag != 0 && g_unracked_gun != 0) {
        const u64 gun_mesh = g_mag_home_parent != 0
                                 ? g_mag_home_parent
                                 : *reinterpret_cast<const u64*>(g_unracked_gun + 0x158);
        static u64 last_mesh = 0;
        static u32 last_gen = 0;
        static const RackPart* part = nullptr;
        if (gun_mesh != last_mesh || last_gen != g_world_gen) {
            last_mesh = gun_mesh;
            last_gen = g_world_gen;
            part = FindRackPart(gun_mesh);
            if (part == nullptr) {
                LOG_INFO(Lib_Move, "Free arm: no gun model found on mesh {:#x}", gun_mesh);
            }
        }
        if (part != nullptr && part->found && Readable(gun_mesh, 0x1b0)) {
            const WorldPlace w = ReadWorld(gun_mesh);
            const Core::Vr::Vec3 r = Core::Vr::Rotate(
                w.rot, {part->local.x * w.size.x, part->local.y * w.size.y,
                        part->local.z * w.size.z});
            const auto at = FromGunHand({w.pos.x + r.x, w.pos.y + r.y, w.pos.z + r.z});
            const Core::Vr::Vec3 muzzle = WayFromGunHand(Core::Vr::Rotate(w.rot, part->axis));
            const float len = std::sqrt(muzzle.x * muzzle.x + muzzle.y * muzzle.y +
                                        muzzle.z * muzzle.z);
            if (at) {
                const float off = std::sqrt(at->x * at->x + at->y * at->y + at->z * at->z);
                static u32 logged = 0;
                if ((logged++ % 90) == 0) {
                    LOG_INFO(Lib_Move,
                             "Free arm: moving part at ({:.2f} {:.2f} {:.2f}) from the gun "
                             "controller, pulled along ({:.2f} {:.2f} {:.2f}){}",
                             at->x, at->y, at->z, -muzzle.x / std::max(len, 1e-4f),
                             -muzzle.y / std::max(len, 1e-4f), -muzzle.z / std::max(len, 1e-4f),
                             off > RackPartReach || len < 1e-4f ? ": not used" : "");
                }
                if (off <= RackPartReach && len >= 1e-4f) {
                    spot = HandSpot{*at, {-muzzle.x / len, -muzzle.y / len, -muzzle.z / len}};
                }
            }
        }
    }
    std::lock_guard lock{g_rack_spot_mutex};
    g_rack_spot = spot;
}

// The spare magazines, seen on the chest (17 Dec, G: "the main thing after this test is the
// magazines. On the chest."). Look-only copies of the held gun's magazine, made the way the
// game makes one (SpawnActor with the gun's magazine class, fixed on with AttachToComponent,
// collision off), one per spare up to 3, where the pouch reach takes one (the free hand's hip since
// the slung rifle took the chest).
// They cost no ammo; with fewer spares the rest shrink to nothing.
struct ChestMags {
    u64 cls{};
    std::array<u64, 3> mags{};
};
static std::array<ChestMags, 4> g_chest_mags{};
static u64 g_chest_world = 0;
static u64 g_held_gun_ptr = 0;
static s32 g_mag_capacity = 30;

// The tracker space back to the game's (ToTracker turned round).
static std::optional<Core::Vr::Vec3> ToWorld(const Core::Vr::Vec3& t);

// Grenade step 2 (17 Dec): the throw starts from the left hand. The game throws from
// ThrowEquipmentRelativeTransform (pawn +0x1880) on top of the pawn's mesh (+0xc10 when vt+0xc98
// says 1, +0xc08 when 0), seen in its ThrowEquipment (0x381f280); measured 17 Dec it sat 35 cm
// out along the gun. Each frame its place is set to the left hand, in that mesh's own space, so
// the arc and the throw come from the hand. grenade_hand.txt "0" turns it off.
static std::atomic<u64> g_grenade_pawn{0};
// The left hand, as last placed on the game thread (the grenade hooks run on it too).
static Core::Vr::Vec3 g_last_left_hand{};
static bool g_have_left_hand = false;
static void PlaceGrenadeSpot(const Core::Vr::Vec3& left_hand_tracker) {
    static u32 frame = 0;
    static bool on = true;
    if ((frame++ % 180) == 0) {
        on = true;
        if (FILE* f = OpenTuningFile("grenade_hand.txt")) {
            int v = 1;
            if (std::fscanf(f, "%d", &v) == 1) {
                on = v != 0;
            }
            std::fclose(f);
        }
    }
    const u64 pawn = g_grenade_pawn.load();
    if (pawn < 0x1000000000ULL || !Readable(pawn, 0x18e0)) {
        return;
    }
    {
        // The game's own spot, kept from before we ever touch it, and put back when off.
        static u64 kept_for = 0;
        static float kept[3]{};
        float* place = reinterpret_cast<float*>(pawn + 0x1890);
        if (kept_for != pawn && std::isfinite(place[0]) && std::isfinite(place[1]) &&
            std::isfinite(place[2])) {
            kept_for = pawn;
            kept[0] = place[0];
            kept[1] = place[1];
            kept[2] = place[2];
        }
        if (!on) {
            // The game puts its own spot back each time it recomputes it (the hooks), so off
            // means simply leaving it alone.
            return;
        }
    }
    const u64 vt = *reinterpret_cast<const u64*>(pawn);
    if (!Readable(vt + 0xc98, 8)) {
        return;
    }
    using IsFirst = u8(PS4_SYSV_ABI*)(u64);
    const u8 first = reinterpret_cast<IsFirst>(*reinterpret_cast<const u64*>(vt + 0xc98))(pawn);
    const u64 mesh = first == 1 ? *reinterpret_cast<const u64*>(pawn + 0xc10)
                     : first == 0 ? *reinterpret_cast<const u64*>(pawn + 0xc08)
                                  : 0;
    if (mesh < 0x1000000000ULL || !Readable(mesh, 8)) {
        return;
    }
    const auto world = ToWorld(left_hand_tracker);
    if (!world) {
        return;
    }
    // Its place as the game's ThrowEquipment gets it: the object's vt+0x660(out transform,
    // object) (build 69 read +0x180 as if it were a component, and got NaN).
    const u64 mvt = *reinterpret_cast<const u64*>(mesh);
    if (mvt < 0x800000000ULL || !Readable(mvt + 0x660, 8)) {
        return;
    }
    alignas(16) float xf[12]{};
    using GetXf = void(PS4_SYSV_ABI*)(float*, u64);
    reinterpret_cast<GetXf>(*reinterpret_cast<const u64*>(mvt + 0x660))(xf, mesh);
    const WorldPlace m{{xf[0], xf[1], xf[2], xf[3]}, {xf[4], xf[5], xf[6]}, {xf[8], xf[9], xf[10]}};
    const auto safe = [](float v) { return std::abs(v) > 1e-4f ? v : 1.0f; };
    const Core::Vr::Vec3 r = Core::Vr::Rotate(
        Core::Vr::Conjugate(m.rot), {world->x - m.pos.x, world->y - m.pos.y, world->z - m.pos.z});
    float* place = reinterpret_cast<float*>(pawn + 0x1890);
    const float was[3] = {place[0], place[1], place[2]};
    const float want[3] = {r.x / safe(m.size.x), r.y / safe(m.size.y), r.z / safe(m.size.z)};
    // Never a broken number, never further than 1.5 m (17 Dec, build 69: the mesh read gave NaN,
    // and the game never rewrites the spot, so the throw was left broken until a restart).
    const bool good = std::isfinite(want[0]) && std::isfinite(want[1]) &&
                      std::isfinite(want[2]) &&
                      want[0] * want[0] + want[1] * want[1] + want[2] * want[2] < 150.0f * 150.0f;
    if (!good) {
        if ((frame % 120) == 1) {
            LOG_INFO(Lib_Move,
                     "Grenade: left hand spot not usable ({} {} {}); mesh {:#x} at ({:.0f} {:.0f} "
                     "{:.0f}) turn ({:.2f} {:.2f} {:.2f} {:.2f}) size ({:.2f} {:.2f} {:.2f})",
                     want[0], want[1], want[2], mesh, m.pos.x, m.pos.y, m.pos.z, m.rot.x, m.rot.y,
                     m.rot.z, m.rot.w, m.size.x, m.size.y, m.size.z);
        }
        return;
    }
    place[0] = want[0];
    place[1] = want[1];
    place[2] = want[2];
    if ((frame % 120) == 1) {
        if (const auto at = ToTracker(m.pos)) {
            LOG_INFO(Lib_Move, "Grenade: the throw is measured from ({:.2f} {:.2f} {:.2f}) m off "
                               "the gun hand",
                     at->x - g_map.gun.x, at->y - g_map.gun.y, at->z - g_map.gun.z);
        }
        LOG_INFO(Lib_Move,
                 "Grenade: throw spot set to the left hand ({:.1f} {:.1f} {:.1f}), the game had "
                 "({:.1f} {:.1f} {:.1f}) (mesh {})",
                 place[0], place[1], place[2], was[0], was[1], was[2], first);
    }
}

static std::optional<Core::Vr::Vec3> ToWorld(const Core::Vr::Vec3& t) {
    if (!g_map.ok) {
        return std::nullopt;
    }
    const float dy = (t.x - g_map.head.x) * 100.0f;
    const float sz = (t.y - g_map.head.y) * 100.0f;
    const float dx = -(t.z - g_map.head.z) * 100.0f;
    const float sx = g_map.c * dx - g_map.s * dy;
    const float sy = g_map.s * dx + g_map.c * dy;
    const Core::Vr::Vec3 r{(sx + g_map.head_ue.x) * g_map.body.size.x,
                           (sy + g_map.head_ue.y) * g_map.body.size.y,
                           (sz + g_map.head_ue.z) * g_map.body.size.z};
    const Core::Vr::Vec3 w = Core::Vr::Rotate(g_map.body.rot, r);
    return Core::Vr::Vec3{g_map.body.pos.x + w.x, g_map.body.pos.y + w.y, g_map.body.pos.z + w.z};
}

// The rounds in a magazine actor (its vt+0x5e8, as the gun's GetCurrentMagazineAmmo reads it).
static s32 MagRounds(u64 mag) {
    using CallInt = s32(PS4_SYSV_ABI*)(u64);
    if (mag < 0x1000000000ULL || !Readable(mag, 0x10) ||
        !InTitleData(*reinterpret_cast<const u64*>(mag))) {
        return -1;
    }
    const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(mag) + 0x5e8);
    return InTitleCode(fn) ? reinterpret_cast<CallInt>(fn)(mag) : -1;
}

static std::optional<Core::Vr::Vec3> g_mag_spot; // under g_rack_spot_mutex

bool MagazineSpot(float out[3]) {
    std::lock_guard lock{g_rack_spot_mutex};
    if (!g_mag_spot) {
        return false;
    }
    out[0] = g_mag_spot->x;
    out[1] = g_mag_spot->y;
    out[2] = g_mag_spot->z;
    return true;
}

// Each frame: where the held gun's magazine is (from the gun controller, in its axes, as the rack
// spot), so B can drop it into a hand there.
static void TendHandMagazine() {
    std::optional<Core::Vr::Vec3> spot;
    const u64 gun = g_held_gun_ptr;
    if (g_map.ok && gun >= 0x1000000000ULL && Readable(gun, 0x500)) {
        const u64 mag = *reinterpret_cast<const u64*>(gun + 0x478);
        if (mag >= 0x1000000000ULL && Readable(mag, 0x160)) {
            const u64 root = *reinterpret_cast<const u64*>(mag + 0x158);
            if (root >= 0x1000000000ULL && Readable(root, 0x1b0)) {
                // Its middle, 8 cm down it from where it sits in the gun (17 Dec: a hand on the
                // rifle's magazine read 17-22 cm from its top, and the front grip, nearer,
                // took the hand instead).
                const WorldPlace m = ReadWorld(root);
                const Core::Vr::Vec3 down = Core::Vr::Rotate(m.rot, {0.0f, 0.0f, -8.0f});
                const auto at =
                    FromGunHand({m.pos.x + down.x, m.pos.y + down.y, m.pos.z + down.z});
                if (at && at->x * at->x + at->y * at->y + at->z * at->z <= 0.45f * 0.45f) {
                    spot = at;
                }
            }
        }
    }
    std::lock_guard lock{g_rack_spot_mutex};
    g_mag_spot = spot;
}

static void PlaceChestMags(u64 body) {
    using GetWorldFn = u64(PS4_SYSV_ABI*)(u64);
    using SpawnFn = u64(PS4_SYSV_ABI*)(u64, u64, const float*, void*);
    using ParamsCtor = void(PS4_SYSV_ABI*)(void*);
    using AttachFn = u8(PS4_SYSV_ABI*)(u64, u64, u64, u64);
    using SetXfFn = u8(PS4_SYSV_ABI*)(u64, const float*, u32, u64, u32);
    using SetBoolFn = void(PS4_SYSV_ABI*)(u64, u32);
    using CallInt = s32(PS4_SYSV_ABI*)(u64);
    using SocketFn = void(PS4_SYSV_ABI*)(float*, u64, u64, u32);

    const u64 gun = g_held_gun_ptr;
    if (!g_map.ok || gun < 0x1000000000ULL || !Readable(gun, 0x800) ||
        !InTitleData(*reinterpret_cast<const u64*>(gun)) || body < 0x1000000000ULL) {
        return;
    }
    const u64 vt = *reinterpret_cast<const u64*>(gun);
    const u64 world_fn = *reinterpret_cast<const u64*>(vt + 0x140);
    if (!InTitleCode(world_fn)) {
        return;
    }
    const u64 world = reinterpret_cast<GetWorldFn>(world_fn)(gun);
    if (world == 0) {
        return;
    }
    if (world != g_chest_world) {
        // A new map: the old copies went with the old one (never touched again).
        g_chest_world = world;
        g_chest_mags = {};
    }
    // The gun's magazine class (as the game picks it: +0x470, else +0x438).
    u64 cls = *reinterpret_cast<const u64*>(gun + 0x470);
    if (cls == 0) {
        cls = *reinterpret_cast<const u64*>(gun + 0x438);
    }
    if (cls < 0x1000000000ULL || !Readable(cls, 0x40)) {
        return;
    }

    // Spares: the gun's ammo pool over a magazine's size, up to 3.
    const u64 in_gun = *reinterpret_cast<const u64*>(gun + 0x478);
    if (in_gun >= 0x1000000000ULL && Readable(in_gun, 0x10)) {
        const u64 cap_fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(in_gun) + 0x620);
        if (InTitleCode(cap_fn)) {
            const s32 cap = reinterpret_cast<CallInt>(cap_fn)(in_gun);
            if (cap > 0 && cap < 1000) {
                g_mag_capacity = cap;
            }
        }
    }
    s32 spares = 0;
    const u64 pool_fn = *reinterpret_cast<const u64*>(vt + 0xa78);
    if (InTitleCode(pool_fn)) {
        const s32 pool = reinterpret_cast<CallInt>(pool_fn)(gun);
        spares = std::clamp((pool + g_mag_capacity - 1) / g_mag_capacity, 0, 3);
    }
    if (g_tube_gun.load()) {
        spares = 0; // its magazines have no model: shells stand for them (ShellInHand)
    }

    ChestMags* set = nullptr;
    for (auto& c : g_chest_mags) {
        if (c.cls == cls) {
            set = &c;
        }
    }
    if (set == nullptr) {
        for (auto& c : g_chest_mags) {
            if (c.cls == 0) {
                c.cls = cls;
                set = &c;
                break;
            }
        }
    }

    // At the free hand's hip (full VR mode, phase 2: the slung rifle is across the chest now), on
    // the body as the mode's places are (Core::Vr::FullVr::BodyPlaces), along the belt front to
    // back.
    using Places = Core::Vr::FullVr::BodyPlaces;
    const Core::Vr::FullVr::Body place_body = Places::From(
        g_map.head, g_map.head_rot,
        Core::Vr::FullVr::HeadYaw(g_map.head_rot) + g_body_turn.load(), g_gun_right.load());

    // Upright as in the gun: the magazine socket's turn (the gun's magazine place).
    Core::Vr::Quat rot = g_map.body.rot;
    const u64 mesh = *reinterpret_cast<const u64*>(gun + 0x3c8);
    if (mesh >= 0x1000000000ULL && Readable(mesh, 0x690) &&
        *reinterpret_cast<const u64*>(mesh + 0x688) != 0) {
        const u64 sock_fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(mesh) + 0x3f8);
        if (InTitleCode(sock_fn)) {
            // The magazine's turn within the gun, then the gun stood level facing the player's
            // way (17 Dec: turned with the gun itself, "the magazines are moving in the
            // direction that the gun is turning"). The gun's forward from its muzzle bone.
            using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
            static u64 muzzle = 0;
            if (muzzle == 0) {
                reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&muzzle, u"c_muzzleFlash_ue", 1);
            }
            alignas(16) float xf[12]{};
            reinterpret_cast<SocketFn>(sock_fn)(xf, mesh,
                                                *reinterpret_cast<const u64*>(gun + 0x4a0), 0);
            alignas(16) float mz[12]{};
            reinterpret_cast<SocketFn>(sock_fn)(mz, mesh, muzzle, 0);
            const WorldPlace m = ReadWorld(mesh);
            const Core::Vr::Quat inv = Core::Vr::Conjugate(m.rot);
            const Core::Vr::Quat in_gun = Core::Vr::Multiply(inv, {xf[0], xf[1], xf[2], xf[3]});
            const Core::Vr::Vec3 f_local =
                Core::Vr::Rotate(inv, {mz[4] - m.pos.x, mz[5] - m.pos.y, mz[6] - m.pos.z});
            // The body's forward, in the game.
            const auto w0 = ToWorld(g_map.head);
            const auto w1 = ToWorld(Core::Vr::FullVr::Plus(g_map.head, place_body.forward));
            if (w0 && w1 && (f_local.x * f_local.x + f_local.y * f_local.y) > 1.0f) {
                const float yaw = std::atan2(w1->y - w0->y, w1->x - w0->x) -
                                  std::atan2(f_local.y, f_local.x);
                const Core::Vr::Quat level{0.0f, 0.0f, std::sin(yaw * 0.5f),
                                           std::cos(yaw * 0.5f)};
                rot = Core::Vr::Normalize(Core::Vr::Multiply(level, in_gun));
            }
        }
    }

    static u32 logged = 0;
    const bool log_now = (logged++ % 300) == 0;
    for (auto& c : g_chest_mags) {
        for (size_t i = 0; i < c.mags.size(); ++i) {
            u64& mag = c.mags[i];
            const bool show = &c == set && static_cast<s32>(i) < spares;
            if (mag == 0 && show) {
                alignas(16) u8 params[0x40]{};
                reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
                params[0x28] = 1; // always spawn, whatever is in the way
                alignas(16) float xf[12]{g_map.body.rot.x, g_map.body.rot.y, g_map.body.rot.z,
                                         g_map.body.rot.w, g_map.body.pos.x, g_map.body.pos.y,
                                         g_map.body.pos.z, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f};
                mag = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, xf, params);
                LOG_INFO(Lib_Move, "Free arm: spare magazine {} made: {:#x}", i, mag);
                if (mag == 0) {
                    continue;
                }
                reinterpret_cast<AttachFn>(0x801a105c0ULL)(mag, body, 0x8058974c8ULL, 0);
                const u64 coll_fn =
                    *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(mag) + 0x2c0);
                if (InTitleCode(coll_fn)) {
                    reinterpret_cast<SetBoolFn>(coll_fn)(mag, 0);
                }
            }
            if (mag == 0 || !Readable(mag, 0x200) ||
                !InTitleData(*reinterpret_cast<const u64*>(mag))) {
                mag = 0;
                continue;
            }
            const float along = (1.0f - static_cast<float>(i)) * 0.07f;
            const Core::Vr::Vec3 t = place_body.At(
                {Places::Magazines.x, Places::Magazines.y, Places::Magazines.z + along});
            const auto w = ToWorld(t);
            if (!w) {
                continue;
            }
            const float k = show ? 1.0f : 0.001f;
            alignas(16) float xf[12]{rot.x, rot.y, rot.z, rot.w, w->x, w->y, w->z, 0.0f,
                                     k,     k,     k,     0.0f};
            reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(mag, xf, 0, 0, 0);
            if (log_now && show && i == 0) {
                LOG_INFO(Lib_Move,
                         "Free arm: {} spare magazine(s) shown at the hip (pool spares), first at "
                         "({:.0f} {:.0f} {:.0f}) in the game",
                         spares, w->x, w->y, w->z);
            }
        }
    }
}

// Dust in the air round the player (18 Dec, G): the game's own ambient P_DustMotes_01
// (Main/Art/Effects/Ambient/DustMotes), found among the loaded objects by name with
// StaticFindObjectFast (0x7e89e0: class, outer, FName, exact class, any package, flags, internal
// flags) and attached to the pawn's root with UGameplayStatics::SpawnEmitterAttached (0x1e8c320:
// template, component, socket FName, location, rotation, scale in xmm0-5, location type, auto
// destroy). Once per map, with SHADPS4_VR_DUST=1.
static void TendDust(u64 pawn) {
    if (!DustWanted() || pawn < 0x1000000000ULL || !Readable(pawn, 0x160) ||
        !InTitleData(*reinterpret_cast<const u64*>(pawn))) {
        return;
    }
    using GetWorldFn = u64(PS4_SYSV_ABI*)(u64);
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, s32);
    using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
    struct V3 {
        float x, y, z;
    };
    using SpawnAttached = u64(PS4_SYSV_ABI*)(u64, u64, u64, V3, V3, V3, u8, bool);
    static u64 done_world = 0;
    static u64 done_pawn = 0;
    static u32 done_gen = 0;
    static u32 tries = 0;
    const u64 vt = *reinterpret_cast<const u64*>(pawn);
    const u64 world_fn = *reinterpret_cast<const u64*>(vt + 0x140);
    if (!InTitleCode(world_fn)) {
        return;
    }
    const u64 world = reinterpret_cast<GetWorldFn>(world_fn)(pawn);
    if (world == 0 || (world == done_world && pawn == done_pawn && done_gen == g_world_gen)) {
        return;
    }
    if (world != done_world || done_gen != g_world_gen) {
        tries = 0;
    }
    if (++tries % 300 != 1) { // a look every 5 s until found
        return;
    }
    u64 name = 0;
    reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, u"P_DustMotes_01", 1);
    u64 dust = reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, name, false, true, 0, 0);
    if (dust < 0x1000000000ULL && tries == 1) {
        // Not in this map: loaded from the game's files with StaticLoadObject (0x7ef0a0: class,
        // outer, name, file name, load flags, sandbox, allow reconciliation; the one that says
        // "Failed to find object" when it cannot).
        using LoadFn = u64(PS4_SYSV_ABI*)(u64, u64, const char16_t*, const char16_t*, u32, u64,
                                          bool);
        dust = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(
            0, 0,
            u"/Game/Main/Art/Effects/Ambient/DustMotes/Particles/P_DustMotes_01.P_DustMotes_01",
            nullptr, 0, 0, true);
        LOG_INFO(Lib_Move, "Dust: loaded P_DustMotes_01 from the game's files: {:#x}", dust);
    }
    const u64 root = *reinterpret_cast<const u64*>(pawn + 0x158);
    if (dust < 0x1000000000ULL || root < 0x1000000000ULL) {
        if (tries == 1) {
            LOG_INFO(Lib_Move, "Dust: P_DustMotes_01 not loaded in this map ({:#x})", dust);
        }
        return;
    }
    // How thick (18 Dec, G: "turn up the dust a little bit more"): that many copies of it, from
    // dust.txt in the tuning folder (1 to 6, read at each map), else 2.
    s32 copies = 2;
    if (FILE* f = OpenTuningFile("dust.txt")) {
        if (std::fscanf(f, "%d", &copies) != 1) {
            copies = 2;
        }
        std::fclose(f);
    }
    copies = std::clamp(copies, 0, 6);
    u64 comp = 0;
    for (s32 i = 0; i < copies; ++i) {
        comp = reinterpret_cast<SpawnAttached>(0x801e8c320ULL)(
            dust, root, 0, V3{0.0f, 0.0f, 0.0f}, V3{0.0f, 0.0f, 0.0f}, V3{1.0f, 1.0f, 1.0f}, 0,
            false);
    }
    done_world = world;
    done_pawn = pawn;
    done_gen = g_world_gen;
    LOG_INFO(Lib_Move, "Dust: P_DustMotes_01 {:#x} round the player, {} times (last {:#x})",
             dust, copies, comp);
}

// The game's object table (GUObjectArray), to tell whether a kept pointer is still the same live
// object (see StillThere). It is found once from a known object (its InternalIndex at +0xc) by
// looking through the title's data for the table that holds it (chunked: a table of chunk
// pointers, 65536 items of 0x18 bytes each; or one flat table).
struct ObjTable {
    u64 chunks = 0; // FUObjectItem** (chunked), 0x18 bytes each
    u64 flat = 0;   // FUObjectItem* (flat)
    s32 count = 0;
};
static ObjTable g_objs{};
// A slot is read only when its memory is there (18 Dec: a wrong table ran past its end and
// crashed the game). The last readable region is remembered.
static bool SlotReadable(u64 address) {
    static thread_local u64 lo = 0, hi = 0;
    if (address >= lo && address + 8 <= hi) {
        return true;
    }
    MEMORY_BASIC_INFORMATION info{};
    if (address < 0x10000 || address > 0x7fffffffffffULL ||
        VirtualQuery(reinterpret_cast<void*>(address), &info, sizeof(info)) == 0 ||
        info.State != MEM_COMMIT || (info.Protect & (PAGE_READWRITE | PAGE_READONLY)) == 0) {
        return false;
    }
    lo = reinterpret_cast<u64>(info.BaseAddress);
    hi = lo + info.RegionSize;
    return address + 8 <= hi;
}
// `serial` is the known object's serial number, from a weak pointer to it: a table is only taken
// when its entry for the object carries that number at +0x10 (20 Dec: a run took a wrong table of
// 0x10-byte entries that merely held the object's address).
static bool FindObjTable(u64 known, u32 serial) {
    if (g_objs.count > 0) {
        return true;
    }
    if (known < 0x1000000000ULL || !Readable(known, 0x20) || serial == 0) {
        return false;
    }
    const s32 idx = *reinterpret_cast<const s32*>(known + 0xc);
    if (idx <= 0 || idx > 4000000) {
        return false;
    }
    // Readable, with the last few regions remembered (the look runs over millions of words).
    std::array<std::pair<u64, u64>, 8> seen{};
    size_t seen_next = 0;
    const auto Readable = [&](u64 address, u64 length) {
        for (const auto& [lo, hi] : seen) {
            if (address >= lo && address + length <= hi) {
                return true;
            }
        }
        if (address < 0x10000 || address > 0x7fffffffffffULL) {
            return false;
        }
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(reinterpret_cast<void*>(address), &info, sizeof(info)) == 0 ||
            info.State != MEM_COMMIT ||
            (info.Protect & (PAGE_READWRITE | PAGE_READONLY)) == 0 ||
            (info.Protect & PAGE_GUARD) != 0) {
            return false;
        }
        const u64 lo = reinterpret_cast<u64>(info.BaseAddress);
        const u64 hi = lo + info.RegionSize;
        seen[seen_next++ % seen.size()] = {lo, hi};
        return address + length <= hi;
    };
    for (u64 a = 0x804b7c000ULL; a < 0x806000000ULL; a += 0x1000) {
        if (!Readable(a, 0x1000)) {
            continue;
        }
        for (u64 p = a; p < a + 0x1000; p += 8) {
            const u64 q = *reinterpret_cast<const u64*>(p);
            if (q < 0x1000000000ULL || q > 0x7fffffffffffULL || (q & 7) != 0) {
                continue;
            }
            const auto is_entry = [&](u64 item) {
                return Readable(item, 0x18) && *reinterpret_cast<const u64*>(item) == known &&
                       *reinterpret_cast<const u32*>(item + 0x10) == serial;
            };
            // Chunked: q is the chunk table.
            const u64 chunk_slot = q + static_cast<u64>(idx / 65536) * 8;
            if (Readable(chunk_slot, 8)) {
                const u64 chunk = *reinterpret_cast<const u64*>(chunk_slot);
                const u64 item = chunk + static_cast<u64>(idx % 65536) * 0x18;
                if (chunk >= 0x1000000000ULL && is_entry(item)) {
                    // MaxElements, NumElements follow the two pointers.
                    const s32 num = *reinterpret_cast<const s32*>(p + 0x14);
                    g_objs.chunks = q;
                    g_objs.count = (num > idx && num < 8000000) ? num : idx + 1;
                    LOG_INFO(Lib_Move,
                             "Kept objects: object table (chunked) at {:#x} -> {:#x}, {} objects",
                             p, q, g_objs.count);
                    return true;
                }
            }
            if (is_entry(q + static_cast<u64>(idx) * 0x18)) {
                const s32 num = *reinterpret_cast<const s32*>(p + 0xc);
                g_objs.flat = q;
                g_objs.count = (num > idx && num < 8000000) ? num : idx + 1;
                LOG_INFO(Lib_Move, "Kept objects: object table (flat) at {:#x} -> {:#x}, {} objects",
                         p, q, g_objs.count);
                return true;
            }
        }
    }
    LOG_INFO(Lib_Move, "Kept objects: no object table found (object {:#x}, index {})", known,
             idx);
    g_objs.count = -1;
    return false;
}
// The object table's entry for an object (FUObjectItem: the object, its internal flags +0x8,
// cluster +0xc, serial number +0x10), or 0 when the object is not the one registered at its own
// index (freed, or not an object at all).
static u64 ItemOf(u64 object) {
    if (g_objs.count <= 0 || object < 0x1000000000ULL || !Readable(object, 0x18)) {
        return 0;
    }
    const s32 i = *reinterpret_cast<const s32*>(object + 0xc);
    if (i < 0 || i > 8000000) {
        return 0;
    }
    u64 item = 0;
    if (g_objs.chunks != 0) {
        const u64 slot = g_objs.chunks + static_cast<u64>(i / 65536) * 8;
        if (!SlotReadable(slot)) {
            return 0;
        }
        const u64 chunk = *reinterpret_cast<const u64*>(slot);
        if (chunk < 0x1000000000ULL) {
            return 0;
        }
        item = chunk + static_cast<u64>(i % 65536) * 0x18;
    } else if (g_objs.flat != 0) {
        item = g_objs.flat + static_cast<u64>(i) * 0x18;
    }
    if (item == 0 || !SlotReadable(item) || !SlotReadable(item + 0x10) ||
        *reinterpret_cast<const u64*>(item) != object) {
        return 0;
    }
    return item;
}
// Unreachable (1 << 28) and PendingKill (1 << 29) in the item's internal flags: on its way out.
static constexpr u32 DyingFlags = (1u << 28) | (1u << 29);
static Kept Keep(u64 object) {
    if (object < 0x1000000000ULL || !Readable(object, 0x18)) {
        return {};
    }
    const u64 item = ItemOf(object);
    return {object, *reinterpret_cast<const u64*>(object + 0x10),
            item != 0 ? *reinterpret_cast<const u32*>(item + 0x10) : 0u};
}
// Still the same live object: registered in the object table at its own index, not on its way
// out, of the same class and (when it had one) with the same serial number, so an address the
// game has since given to a new object does not count. Without the object table only the class
// is compared (the arm hook then drops everything on a world or player change, see
// CheckKeptWorld).
static bool StillThere(const Kept& kept) {
    if (kept.at < 0x1000000000ULL || !Readable(kept.at, 0x18) ||
        *reinterpret_cast<const u64*>(kept.at + 0x10) != kept.cls) {
        return false;
    }
    if (g_objs.count <= 0) {
        return InTitleData(*reinterpret_cast<const u64*>(kept.at));
    }
    const u64 item = ItemOf(kept.at);
    if (item == 0 || (*reinterpret_cast<const u32*>(item + 0x8) & DyingFlags) != 0) {
        return false;
    }
    return kept.serial == 0 || *reinterpret_cast<const u32*>(item + 0x10) == kept.serial;
}
// What the held gun needs before it fires, shown on the gun itself (full VR mode): a small white
// block under the magazine well while it has no magazine or an empty one, on the charging handle
// or slide while a rack is wanted, nothing once it is ready. The blocks are this player's own: a
// StaticMeshActor made at run time does not replicate (only the movement switch of one placed in a
// map would turn that on), so no other player sees them, and nothing of the gun is changed. One
// pair per gun, made the first time it is needed and fixed on the gun's model (on the moving
// part's bone and on the magazine's socket), so it moves with the gun; after that only shown or
// hidden. (This replaces 19 Dec's white piece on the moving part, which only white_parts.txt
// switched on, and the glow and the round counter over the left hand.)
enum class GunNeeds : int { Nothing = 0, Magazine = 1, Rack = 2 };

struct GunMarks {
    u64 gun{};
    Kept gun_kept{};
    // The gun's model with its moving part (none found: no mark on the handle).
    Kept model{};
    RackPart part{};
    bool model_looked{};
    // Where its magazine sits: the model and socket it is fixed on, its place and turn there.
    Kept well_parent{};
    u64 well_socket{};
    Core::Vr::Vec3 well_local{};
    Core::Vr::Quat well_rot{0.0f, 0.0f, 0.0f, 1.0f};
    bool well_known{};
    Kept handle_mark{};
    Kept well_mark{};
    bool handle_failed{};
    bool well_failed{};
    bool handle_shown{};
    bool well_shown{};
    u32 next_try{};
};

static void WeaponMarkers(u64 world) {
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
    using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
    using SpawnFn = u64(PS4_SYSV_ABI*)(u64, u64, const float*, void*);
    using ParamsCtor = void(PS4_SYSV_ABI*)(void*);
    using SetXfFn = u8(PS4_SYSV_ABI*)(u64, const float*, u32, u64, u32);
    using LoadFn = u64(PS4_SYSV_ABI*)(u64, u64, const char16_t*, const char16_t*, u32, u64, bool);
    using SetMeshFn = bool(PS4_SYSV_ABI*)(u64, u64);
    using SetMatFn = void(PS4_SYSV_ABI*)(u64, s32, u64);
    using AttachFn = u8(PS4_SYSV_ABI*)(u64, u64, u64, u64);
    using SetBoolFn = void(PS4_SYSV_ABI*)(u64, u8);
    // A block of the given size (cm: along the gun, across, up) at a place in the world.
    struct Size {
        float len, wide, tall;
    };
    static constexpr Size HandleSize{3.0f, 3.5f, 1.5f};
    static constexpr Size WellSize{3.0f, 3.0f, 1.2f};
    // How far down from the magazine's socket the well's block hangs (a rifle's well opens just
    // under the receiver; a pistol's at the bottom of its grip).
    static constexpr float WellDrop = 3.0f;
    static constexpr float PistolWellDrop = 4.0f;
    static u64 done_world = 0;
    static u32 done_gen = 0;
    static std::vector<GunMarks> guns;
    static u64 cls = 0, cube = 0, mat = 0;
    static u32 frame = 0;
    ++frame;
    if (world == 0) {
        return;
    }
    if (world != done_world || done_gen != g_world_gen) {
        done_world = world;
        done_gen = g_world_gen;
        guns.clear(); // the old map's blocks went with it, never touched again
        // ... and the cube and its material may have gone with it too: loaded again. (Live, 21
        // Dec: three crashes at the first mark of a second round, in the freed material.)
        cls = cube = mat = 0;
    }
    const auto show = [](const Kept& mark, bool visible) {
        if (!StillThere(mark)) {
            return;
        }
        const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(mark.at) + 0x2c0);
        if (InTitleCode(fn)) {
            reinterpret_cast<SetBoolFn>(fn)(mark.at, visible ? 0 : 1);
        }
    };

    u64 gun = g_held_gun_ptr;
    GunNeeds needs = GunNeeds::Nothing;
    if (gun >= 0x1000000000ULL && Readable(gun, 0x500) &&
        InTitleData(*reinterpret_cast<const u64*>(gun))) {
        if (g_unracked_mag != 0 && gun == g_unracked_gun) {
            needs = GunNeeds::Rack;
        } else {
            const u64 mag = *reinterpret_cast<const u64*>(gun + 0x478);
            if (mag == 0 || MagRounds(mag) == 0) {
                needs = GunNeeds::Magazine;
            }
        }
    } else {
        gun = 0;
    }
    // (The gun hangs and its arm is free: the gun is hidden, its marks too.)
    if (g_arm_free.load() > 0.0f) {
        needs = GunNeeds::Nothing;
    }
    static GunNeeds was = GunNeeds::Nothing;
    if (std::exchange(was, needs) != needs) {
        static constexpr std::array<const char*, 3> Needs{"nothing", "a magazine", "a rack"};
        LOG_INFO(Lib_Move, "Gun marks: gun {:#x} needs {}", gun, Needs[static_cast<int>(needs)]);
    }

    GunMarks* marks = nullptr;
    if (gun != 0) {
        for (GunMarks& g : guns) {
            if (g.gun == gun) {
                marks = &g;
            }
        }
        if (marks != nullptr && !StillThere(marks->gun_kept)) {
            *marks = GunMarks{.gun = gun, .gun_kept = Keep(gun)};
        } else if (marks == nullptr) {
            guns.push_back({.gun = gun, .gun_kept = Keep(gun)});
            marks = &guns.back();
        }
    }
    for (GunMarks& g : guns) {
        const bool handle = &g == marks && needs == GunNeeds::Rack;
        const bool well = &g == marks && needs == GunNeeds::Magazine;
        if (g.handle_shown != handle && g.handle_mark.at != 0) {
            show(g.handle_mark, handle);
            g.handle_shown = handle;
        }
        if (g.well_shown != well && g.well_mark.at != 0) {
            show(g.well_mark, well);
            g.well_shown = well;
        }
    }
    if (marks == nullptr) {
        return;
    }

    // Where its magazine sits, from the one in it (not one in the hand).
    if (!marks->well_known) {
        const u64 mag = *reinterpret_cast<const u64*>(gun + 0x478);
        const u64 root = mag >= 0x1000000000ULL && mag != g_hand_mag && Readable(mag, 0x160)
                             ? *reinterpret_cast<const u64*>(mag + 0x158)
                             : 0;
        const u64 parent = root >= 0x1000000000ULL && Readable(root, 0x1b0)
                               ? *reinterpret_cast<const u64*>(root + 0x100)
                               : 0;
        if (parent >= 0x1000000000ULL && Readable(parent, 0x1b0) &&
            InTitleData(*reinterpret_cast<const u64*>(parent))) {
            const WorldPlace p = ReadWorld(parent);
            const WorldPlace m = ReadWorld(root);
            const Core::Vr::Quat back = Core::Vr::Conjugate(p.rot);
            const auto safe = [](float s) { return std::abs(s) > 1e-3f ? s : 1.0f; };
            const Core::Vr::Vec3 r =
                Core::Vr::Rotate(back, {m.pos.x - p.pos.x, m.pos.y - p.pos.y, m.pos.z - p.pos.z});
            marks->well_local = {r.x / safe(p.size.x), r.y / safe(p.size.y), r.z / safe(p.size.z)};
            marks->well_rot = Core::Vr::Normalize(Core::Vr::Multiply(back, m.rot));
            marks->well_parent = Keep(parent);
            marks->well_socket = *reinterpret_cast<const u64*>(root + 0x108);
            marks->well_known = true;
            LOG_INFO(Lib_Move,
                     "Gun marks: gun {:#x} holds its magazine on {:#x} (socket name {:#x}) at "
                     "({:.1f} {:.1f} {:.1f})",
                     gun, parent, marks->well_socket, marks->well_local.x, marks->well_local.y,
                     marks->well_local.z);
        }
    }

    const bool want_handle = needs == GunNeeds::Rack && marks->handle_mark.at == 0 &&
                             !marks->handle_failed;
    const bool want_well = needs == GunNeeds::Magazine && marks->well_mark.at == 0 &&
                           !marks->well_failed && marks->well_known;
    if ((!want_handle && !want_well) || frame < marks->next_try) {
        return;
    }
    marks->next_try = frame + 120; // looked for again in 2 s at most

    // The gun's model with its moving part: the one at the gun controller (a gun has more than
    // one model; 19 Dec: the first one found was 1.5 m in front of the player).
    if (!marks->model_looked || !StillThere(marks->model)) {
        const auto at_hand = [](u64 c) {
            if (!Readable(c, 0x1b0)) {
                return 99.0f;
            }
            const auto t = ToTracker(ReadWorld(c).pos);
            if (!t) {
                return 99.0f;
            }
            const float dx = t->x - g_map.gun.x, dy = t->y - g_map.gun.y, dz = t->z - g_map.gun.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        };
        u64 found = 0;
        const RackPart* part = nullptr;
        for (u64 off = 0x158; off < 0x800 && found == 0; off += 8) {
            if (!Readable(gun + off, 8)) {
                break;
            }
            const u64 c = *reinterpret_cast<const u64*>(gun + off);
            if (c < 0x1000000000ULL || (c & 7) != 0 || c == gun || !Readable(c, 0xa00) ||
                !InTitleData(*reinterpret_cast<const u64*>(c))) {
                continue;
            }
            const RackPart* p = FindRackPart(c);
            if (p != nullptr && p->found && p->bone != 0 && at_hand(c) <= 0.35f) {
                found = c;
                part = p;
            }
        }
        if (found != 0) {
            marks->model = Keep(found);
            marks->part = *part;
            marks->model_looked = true;
            LOG_INFO(Lib_Move, "Gun marks: gun {:#x} has its moving part (kind {}) on model {:#x}",
                     gun, part->kind, found);
        } else {
            static u32 misses = 0;
            if ((misses++ % 20) == 0) {
                LOG_INFO(Lib_Move, "Gun marks: gun {:#x}: no model with a moving part at the hand",
                         gun);
            }
        }
    }

    if (cls == 0) {
        u64 name = 0;
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, u"StaticMeshActor", 1);
        cls = reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, name, false, true, 0, 0);
        cube = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(0, 0, u"/Engine/BasicShapes/Cube.Cube",
                                                        nullptr, 0, 0, true);
        mat = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(
            0, 0,
            u"/Game/Main/Art/Environment/Arch/FakeNews/Stage_Walls/Materials/"
            u"MI_WhiteLight_01.MI_WhiteLight_01",
            nullptr, 0, 0, true);
        LOG_INFO(Lib_Move, "Gun marks: block class {:#x}, cube {:#x}, white light {:#x}", cls,
                 cube, mat);
    }
    if (cls < 0x1000000000ULL || cube < 0x1000000000ULL) {
        marks->handle_failed = marks->well_failed = true;
        return;
    }
    // A block at a place in the world, then fixed on `parent` at `socket`, keeping that place.
    const auto make = [&](const Core::Vr::Quat& rot, const Core::Vr::Vec3& at, const Size& size,
                          const Core::Vr::Vec3& scale, u64 parent, u64 socket) -> Kept {
        alignas(16) u8 params[0x40]{};
        reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
        params[0x28] = 1;
        alignas(16) float hidden[12]{0, 0, 0, 1, 0, 0, -100000.0f, 0, 0.01f, 0.01f, 0.01f, 0};
        const u64 actor = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, hidden, params);
        const u64 comp = actor >= 0x1000000000ULL && Readable(actor, 0x160)
                             ? *reinterpret_cast<const u64*>(actor + 0x158)
                             : 0;
        if (comp < 0x1000000000ULL || !Readable(comp, 0x6a0)) {
            LOG_INFO(Lib_Move, "Gun marks: block not made ({:#x})", actor);
            return {};
        }
        *reinterpret_cast<u8*>(comp + 0x1be) = 2; // movable
        reinterpret_cast<SetBoolFn>(0x801a0e0f0ULL)(actor, 0); // no collision
        const u64 cvt = *reinterpret_cast<const u64*>(comp);
        const u64 mesh_fn = *reinterpret_cast<const u64*>(cvt + 0x868);
        const bool meshed = InTitleCode(mesh_fn) && reinterpret_cast<SetMeshFn>(mesh_fn)(comp, cube);
        const u64 mat_fn = *reinterpret_cast<const u64*>(cvt + 0x518);
        if (mat >= 0x1000000000ULL && InTitleCode(mat_fn)) {
            reinterpret_cast<SetMatFn>(mat_fn)(comp, 0, mat);
        }
        alignas(16) float xf[12]{rot.x,
                                 rot.y,
                                 rot.z,
                                 rot.w,
                                 at.x,
                                 at.y,
                                 at.z,
                                 0.0f,
                                 size.len / 100.0f * scale.x,
                                 size.wide / 100.0f * scale.y,
                                 size.tall / 100.0f * scale.z,
                                 0.0f};
        reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(actor, xf, 0, 0, 0);
        const bool fixed =
            reinterpret_cast<AttachFn>(0x801a105c0ULL)(actor, parent, 0x8058974c8ULL, socket) != 0;
        reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(actor, xf, 0, 0, 0);
        LOG_INFO(Lib_Move,
                 "Gun marks: block {:#x} made at ({:.0f} {:.0f} {:.0f}), {}, fixed on {:#x}: {}",
                 actor, at.x, at.y, at.z, meshed ? "cube set" : "cube refused", parent,
                 fixed ? "yes" : "no");
        return Keep(actor);
    };

    if (want_handle) {
        if (!marks->model_looked || !StillThere(marks->model)) {
            return; // tried again later
        }
        const RackPart& part = marks->part;
        const WorldPlace w = ReadWorld(marks->model.at);
        const Core::Vr::Vec3 a = part.axis;
        Core::Vr::Quat along{0.0f, -a.z, a.y, 1.0f + a.x}; // turns the block's X onto the barrel
        if (along.w < 1e-4f) {
            along = {0.0f, 0.0f, 1.0f, 0.0f};
        }
        along = Core::Vr::Normalize(along);
        const Core::Vr::Vec3 r = Core::Vr::Rotate(
            w.rot, {part.local.x * w.size.x, part.local.y * w.size.y, part.local.z * w.size.z});
        marks->handle_mark =
            make(Core::Vr::Multiply(w.rot, along), {w.pos.x + r.x, w.pos.y + r.y, w.pos.z + r.z},
                 HandleSize, w.size, marks->model.at, part.bone);
        marks->handle_failed = marks->handle_mark.at == 0;
        marks->handle_shown = false;
    }
    if (want_well) {
        if (!StillThere(marks->well_parent)) {
            marks->well_known = false; // learnt again from the next magazine in it
            return;
        }
        const WorldPlace p = ReadWorld(marks->well_parent.at);
        const Core::Vr::Quat rot = Core::Vr::Normalize(Core::Vr::Multiply(p.rot, marks->well_rot));
        const float drop = marks->model_looked && marks->part.kind == 3 ? PistolWellDrop : WellDrop;
        const Core::Vr::Vec3 home = Core::Vr::Rotate(
            p.rot, {marks->well_local.x * p.size.x, marks->well_local.y * p.size.y,
                    marks->well_local.z * p.size.z});
        const Core::Vr::Vec3 down = Core::Vr::Rotate(rot, {0.0f, 0.0f, -drop * p.size.z});
        marks->well_mark = make(rot,
                                {p.pos.x + home.x + down.x, p.pos.y + home.y + down.y,
                                 p.pos.z + home.z + down.z},
                                WellSize, p.size, marks->well_parent.at, marks->well_socket);
        marks->well_failed = marks->well_mark.at == 0;
        marks->well_shown = false;
    }
    // Shown at once if still wanted (the loop above shows and hides from the next frame on).
    if (marks->handle_mark.at != 0 && !marks->handle_shown && needs == GunNeeds::Rack) {
        show(marks->handle_mark, true);
        marks->handle_shown = true;
    }
    if (marks->well_mark.at != 0 && !marks->well_shown && needs == GunNeeds::Magazine) {
        show(marks->well_mark, true);
        marks->well_shown = true;
    }
}
// The full VR mode's game state comes from the player's own character (as the arm hook finds it)
// and its controller, both kept as objects and checked before every read (see TendModeState).
static std::mutex g_mode_mutex;
static Kept g_mode_pawn{}, g_mode_controller{}, g_mode_weapon{};
// 20 Dec (crash 12:14:56 at 0x8010162de): a grenade thrown as the round ended, 0.3 s after the
// arm hook last ran, left the hidden gun to be shown again at the next arm update, 78 s later in
// another map, through pointers into the destroyed one. What is kept from one frame to the next
// belongs to one world and one player character: when either changes, it is all dropped without
// being touched.
static Kept g_kept_world{};
static u64 g_kept_pawn_ref = 0; // the anim's weak pointer to its pawn: index, serial number
static std::atomic<s64> g_arm_tick_ms{0};
static void ForgetKeptObjects(const char* why) {
    LOG_INFO(Lib_Move,
             "Kept objects: {}: dropped without touching them (magazine in hand {:#x}, unracked "
             "magazine {:#x}, held gun {:#x})",
             why, g_hand_mag, g_unracked_mag, g_held_gun_ptr);
    {
        std::lock_guard lock{g_mode_mutex};
        g_mode_pawn = {};
        g_mode_controller = {};
        g_mode_weapon = {};
    }
    g_hand_mag = 0;
    g_parked_gun = 0;
    g_unracked_mag = 0;
    g_unracked_gun = 0;
    g_mag_home_parent = 0;
    g_mag_home_socket = 0;
    g_home_known = false;
    g_fresh_in_hand.store(false);
    g_chambered = true;
    g_needs_rack.store(false);
    g_mag_to_well_cm.store(-1.0f);
    g_held_gun_ptr = 0;
    g_grenade_pawn.store(0);
    g_rack_parts = {};
    g_chest_mags = {};
    g_chest_world = 0;
    {
        std::lock_guard lock{g_rack_spot_mutex};
        g_rack_spot.reset();
        g_mag_spot.reset();
    }
    ++g_world_gen;
    Core::Vr::Night::g_goggles.store(false); // up again on every new map and in every new life
}
// Each arm update, before anything kept is used: the world and the player character it is for.
static void CheckKeptWorld(u64 anim, u64 pawn, u64 world) {
    if (world < 0x1000000000ULL || pawn < 0x1000000000ULL) {
        return;
    }
    const u64 pawn_ref = *reinterpret_cast<const u64*>(anim + 0x4d0);
    if (g_objs.count == 0 &&
        static_cast<s32>(pawn_ref) == *reinterpret_cast<const s32*>(pawn + 0xc)) {
        FindObjTable(pawn, static_cast<u32>(pawn_ref >> 32));
    }
    const bool new_world =
        g_kept_world.at != 0 && (world != g_kept_world.at || !StillThere(g_kept_world));
    const bool new_pawn = g_kept_pawn_ref != 0 && pawn_ref != g_kept_pawn_ref;
    if (new_world || new_pawn) {
        ForgetKeptObjects(new_world ? "another world" : "another player character");
    }
    if (g_kept_world.at == 0 || new_world || new_pawn) {
        g_kept_world = Keep(world);
        g_kept_pawn_ref = pawn_ref;
        const u64 item = ItemOf(pawn);
        LOG_INFO(Lib_Move,
                 "Kept objects: world {:#x} (serial {}), pawn {:#x}: weak pointer index {} serial "
                 "{}, object table index {} serial {} flags {:#x}",
                 world, g_kept_world.serial, pawn, static_cast<u32>(pawn_ref),
                 static_cast<u32>(pawn_ref >> 32), *reinterpret_cast<const s32*>(pawn + 0xc),
                 item != 0 ? *reinterpret_cast<const u32*>(item + 0x10) : 0u,
                 item != 0 ? *reinterpret_cast<const u32*>(item + 0x8) : 0u);
    }
    g_arm_tick_ms.store(RackNowMs());
}
// Every frame on the game's thread, also where the arm hook does not run (end of a round, the
// lobby, menus): everything kept is dropped once its world is gone.
static void TendLeftovers() {
    const s64 last = g_arm_tick_ms.load();
    if (last == 0 || RackNowMs() - last < 250 || g_kept_world.at == 0 || g_objs.count <= 0) {
        return;
    }
    if (!StillThere(g_kept_world)) {
        ForgetKeptObjects("its world is gone");
        g_kept_world = {};
        g_kept_pawn_ref = 0;
        Core::Vr::Night::g_map_points.store(0.0f);
        Core::Vr::Night::g_map_light.store(0.0f);
    }
}
// The d-pad direction that toggles the gun's attachment. CycleWeaponMod (pawn 0x381c400) calls the
// gun's vt+0xb78 (0x3973b10) with the direction (0 up, 1 down, 2 left, 3 right), which looks
// through the gun's mods (+0x440, 0x40 each: the slot's FName at +0x00, the mod at +0x38) for the
// one in the slot that direction names (+0x7b8, +0x7c0, +0x7c8, +0x7d0: filled by the game for the
// hand that holds the gun) and toggles it when it is an FWWeaponMod (its class at 0x5910a80) whose
// vt+0x2d0 says it can be. The same look, without the toggle; up when none is found.
static Core::Vr::FullVr::Dir UtilityDir(u64 weapon) {
    using Dir = Core::Vr::FullVr::Dir;
    using CallBool = u8(PS4_SYSV_ABI*)(u64);
    static constexpr Dir Order[4]{Dir::Up, Dir::Down, Dir::Left, Dir::Right};
    const u64 vt = *reinterpret_cast<const u64*>(weapon);
    const u64 mod_class = *reinterpret_cast<const u64*>(0x805910a80ULL);
    if (!Readable(vt + 0xb78, 8) || *reinterpret_cast<const u64*>(vt + 0xb78) != 0x803973b10ULL ||
        !Readable(weapon, 0x7d8) || mod_class < 0x1000000000ULL || !Readable(mod_class, 0x98)) {
        return Dir::Up;
    }
    const u64 data = *reinterpret_cast<const u64*>(weapon + 0x440);
    const s32 count = *reinterpret_cast<const s32*>(weapon + 0x448);
    if (data < 0x1000000000ULL || count <= 0 || count > 64 ||
        !Readable(data, static_cast<u64>(count) * 0x40)) {
        return Dir::Up;
    }
    const s32 depth = *reinterpret_cast<const s32*>(mod_class + 0x90);
    u32 found = 0;
    for (u32 d = 0; d < 4; ++d) {
        const u64 name = *reinterpret_cast<const u64*>(weapon + 0x7b8 + 8 * d);
        for (s32 i = 0; i < count && name != 0; ++i) {
            const u64 entry = data + static_cast<u64>(i) * 0x40;
            const u64 mod = *reinterpret_cast<const u64*>(entry + 0x38);
            if (*reinterpret_cast<const u64*>(entry) != name || mod < 0x1000000000ULL ||
                !Readable(mod, 0x18) || !InTitleData(*reinterpret_cast<const u64*>(mod))) {
                continue;
            }
            const u64 cls = *reinterpret_cast<const u64*>(mod + 0x10);
            if (cls < 0x1000000000ULL || !Readable(cls, 0x98) ||
                depth > *reinterpret_cast<const s32*>(cls + 0x90)) {
                continue;
            }
            const u64 chain = *reinterpret_cast<const u64*>(cls + 0x88);
            if (chain < 0x1000000000ULL || !Readable(chain + 8 * static_cast<u64>(depth), 8) ||
                *reinterpret_cast<const u64*>(chain + 8 * static_cast<u64>(depth)) !=
                    mod_class + 0x88) {
                continue;
            }
            const u64 can = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(mod) + 0x2d0);
            if (InTitleCode(can) && reinterpret_cast<CallBool>(can)(mod) != 0) {
                found |= 1u << d;
            }
        }
    }
    Dir dir = Dir::Up;
    for (u32 d = 0; d < 4; ++d) {
        if ((found & (1u << d)) != 0) {
            dir = Order[d];
            break;
        }
    }
    LOG_INFO(Lib_Move, "VR mode: gun {:#x} toggles an attachment with d-pad{}{}{}{}{}", weapon,
             (found & 1) != 0 ? " up" : "", (found & 2) != 0 ? " down" : "",
             (found & 4) != 0 ? " left" : "", (found & 8) != 0 ? " right" : "",
             found == 0 ? ": none found, up is sent" : "");
    return dir;
}

static std::mutex g_mode_game_mutex;
static Core::Vr::FullVr::Game g_mode_game{};
static s64 g_mode_game_ms = 0;
static std::atomic<u32> g_mode_life{0};

// Which of the character's weapons is the pistol. The loadout's secondary weapon is the second
// entry of Weapons (pawn +0x1928); the guns' own models confirm it where they can: a pistol's
// moving part is its slide (FindRackPart's name 3), a rifle's a charging handle or bolt. When
// exactly one gun has a slide, that one is the pistol. Looked at again when the list changes.
static s32 PistolIndex(const u64* weapons, s32 count) {
    static std::array<u64, 16> seen{};
    static s32 seen_count = -1;
    static s32 pistol = -1;
    if (count == seen_count && std::equal(weapons, weapons + count, seen.begin())) {
        return pistol;
    }
    seen_count = count;
    std::copy(weapons, weapons + count, seen.begin());
    pistol = count >= 2 ? 1 : -1;
    s32 slides = 0, slide = -1;
    std::string kinds;
    for (s32 k = 0; k < count; ++k) {
        const u64 w = weapons[k];
        s32 kind = -1;
        if (w >= 0x1000000000ULL && Readable(w + 0x3c8, 8) &&
            InTitleData(*reinterpret_cast<const u64*>(w))) {
            const u64 mesh = *reinterpret_cast<const u64*>(w + 0x3c8);
            if (mesh >= 0x1000000000ULL) {
                if (const RackPart* part = FindRackPart(mesh); part != nullptr && part->found) {
                    kind = part->kind;
                }
            }
        }
        if (kind == 3) {
            ++slides;
            slide = k;
        }
        kinds += fmt::format(" {}:{}", k, kind == 3 ? "slide" : kind >= 0 ? "handle" : "?");
    }
    if (slides == 1) {
        pistol = slide;
    }
    LOG_INFO(Lib_Move, "VR mode: {} weapons, moving parts{}; the pistol is weapon {}", count,
             kinds, pistol);
    return pistol;
}

// The game's own left-handed play follows the gun hand. The character's DominantHand (+0xbfa,
// EControllerHand: 0 left, 1 right; replicated) is what the game's option and its SwitchDominantHand
// action set, through SetDominantHand (pawn vt+0xc90, 0x3813bd0): it stores the hand (and asks the
// server, ServerSetDominantHand, on a guest), gives every gun the hand (gun vt+0xa48: the gun's
// left-handed model, its anims and its attachment slots) and the anim instance follows (bRightHanded,
// +0x4d9): the gun on the left hand's grab socket, the support hand on the gun's
// SupportHandRightSocket. Called again only after a second if the game puts it back.
static void KeepDominantHand(u64 pawn, bool setter_known) {
    using SetHand = void(PS4_SYSV_ABI*)(u64, u8);
    static u64 told_pawn = 0;
    static s64 tried_ms = 0;
    const u8 want = GunHandRight() ? 1 : 0;
    const u8 now = *reinterpret_cast<const u8*>(pawn + 0xbfa);
    if (now == want) {
        return;
    }
    const s64 ms = RackNowMs();
    if (pawn == told_pawn && ms - tried_ms < 1000) {
        return;
    }
    if (!setter_known) {
        if (told_pawn != pawn) {
            told_pawn = pawn;
            LOG_WARNING(Lib_Move, "VR mode: the character's dominant hand cannot be set (its setter "
                                  "is not where it was): the game draws it {}-handed",
                        now == 0 ? "left" : "right");
        }
        return;
    }
    LOG_INFO(Lib_Move, "VR mode: the character's dominant hand was {}: set to the gun hand, {}",
             now == 0 ? "left" : now == 1 ? "right" : "other", want == 0 ? "left" : "right");
    told_pawn = pawn;
    tried_ms = ms;
    reinterpret_cast<SetHand>(0x803813bd0ULL)(pawn, want);
}

// Every frame on the game's thread: what the full VR mode needs from the game. Only through the
// player's own controller and character as kept (see TendWeapon), each checked to be the same live
// object first: the controller with no character is the death cam; the character it has must be
// the kept one, or nothing is read from it.
namespace GunSounds {
static std::string ObjectName(u64 object);
}
static bool PauseMenuOpen(u64 controller);
static void LogWalking(u64 pawn);
static void ShellInHand(u64 world, u64 pawn, u64 body);

static void TendModeState() {
    using WeakGet = u64(PS4_SYSV_ABI*)(u64);
    using CallBool = u8(PS4_SYSV_ABI*)(u64);
    using CallBoolInt = u8(PS4_SYSV_ABI*)(u64, s32);
    Core::Vr::FullVr::Game game;
    game.life = g_mode_life.load();
    Kept pawn_k, controller_k;
    {
        std::lock_guard lock{g_mode_mutex};
        pawn_k = g_mode_pawn;
        controller_k = g_mode_controller;
    }
    const bool world = g_kept_world.at != 0 && g_objs.count > 0 && StillThere(g_kept_world);
    if (world && controller_k.at != 0 && StillThere(controller_k) &&
        Readable(controller_k.at + 0x348, 8)) {
        const u64 pawn = *reinterpret_cast<const u64*>(controller_k.at + 0x348);
        if (pawn == 0) {
            game.death_cam = true;
        } else if (pawn == pawn_k.at && StillThere(pawn_k) && Readable(pawn, 0x1ea0)) {
            const u8* p = reinterpret_cast<const u8*>(pawn);
            const u64 vt = *reinterpret_cast<const u64*>(pawn);
            const auto slot = [vt](u64 at, u64 want) {
                return Readable(vt + at, 8) && *reinterpret_cast<const u64*>(vt + at) == want;
            };
            const bool knocked = p[0x1a79] != 0;
            game.menu_open = PauseMenuOpen(controller_k.at);
            LogWalking(pawn);
            KeepDominantHand(pawn, slot(0xc90, 0x803813bd0ULL));
            game.in_match = true;
            game.eagle_eye = *reinterpret_cast<const u64*>(pawn + 0x1e00) != 0 && !knocked;
            if (slot(0x16d8, 0x80381ebb0ULL)) {
                game.previewing =
                    reinterpret_cast<CallBool>(0x80381ebb0ULL)(pawn) != 0; // IsPreviewing
            }
            if (slot(0x1728, 0x80381fb60ULL)) {
                for (s32 s = 0; s < 2 && game.detonator_slot < 0; ++s) {
                    // HasActiveDeployable: only a placed C4 is kept there.
                    if (reinterpret_cast<CallBoolInt>(0x80381fb60ULL)(pawn, s) != 0) {
                        game.detonator_slot = s;
                    }
                }
            }
            const u64 list = *reinterpret_cast<const u64*>(pawn + 0x1928);
            const s32 count = *reinterpret_cast<const s32*>(pawn + 0x1930);
            const s32 index = *reinterpret_cast<const s32*>(pawn + 0x1938);
            u64 weapon = 0;
            if (list >= 0x1000000000ULL && count > 0 && count < 16 &&
                Readable(list, static_cast<u64>(count) * 8)) {
                game.weapons = count;
                game.pistol = PistolIndex(reinterpret_cast<const u64*>(list), count);
                if (index >= 0 && index < count) {
                    game.weapon = index;
                    weapon = reinterpret_cast<const u64*>(list)[index];
                }
            }
            if (weapon >= 0x1000000000ULL && Readable(weapon, 0x700) &&
                InTitleData(*reinterpret_cast<const u64*>(weapon))) {
                const u64 wvt = *reinterpret_cast<const u64*>(weapon);
                // UnderbarrelWeapon (+0x6f4), as the gun's own vt+0xb90 (0x3974010) gets it.
                if (Readable(wvt + 0xb90, 8) &&
                    *reinterpret_cast<const u64*>(wvt + 0xb90) == 0x803974010ULL) {
                    game.underbarrel = reinterpret_cast<WeakGet>(0x800803df0ULL)(weapon + 0x6f4) != 0;
                }
                static Core::Vr::FullVr::Dir utility = Core::Vr::FullVr::Dir::Up;
                if (g_mode_weapon.at != weapon || !StillThere(g_mode_weapon)) {
                    g_mode_weapon = Keep(weapon);
                    utility = UtilityDir(weapon);
                }
                game.utility = utility;
            }
            // Left, right and default interact components: the focused interactable (+0xae8).
            // Not our own things: the right one has the gun in the hand in focus nearly all the
            // time (its grips are interactables; bench and the owner's log, 21 Dec: "something to
            // interact with" stayed true for whole matches and took 73 squeezes as Cross).
            const auto ours = [&](u64 interactable) {
                u64 actor = Readable(interactable, 0x28)
                                ? *reinterpret_cast<const u64*>(interactable + 0x20)
                                : 0;
                for (int depth = 0; depth < 4 && actor >= 0x1000000000ULL; ++depth) {
                    if (actor == pawn) {
                        return true;
                    }
                    for (s32 k = 0; k < game.weapons; ++k) {
                        if (reinterpret_cast<const u64*>(list)[k] == actor) {
                            return true;
                        }
                    }
                    // What it hangs from (a magazine on a gun, a gun on the character).
                    if (!Readable(actor, 0x160)) {
                        break;
                    }
                    const u64 root = *reinterpret_cast<const u64*>(actor + 0x158);
                    if (root < 0x1000000000ULL || !Readable(root, 0x110)) {
                        break;
                    }
                    const u64 parent = *reinterpret_cast<const u64*>(root + 0x100);
                    if (parent < 0x1000000000ULL || !Readable(parent, 0x28)) {
                        break;
                    }
                    actor = *reinterpret_cast<const u64*>(parent + 0x20);
                }
                return false;
            };
            u32 ignored = 0;
            for (u32 i = 0; i < 3; ++i) {
                const u64 c = *reinterpret_cast<const u64*>(pawn + 0xae0 + i * 8);
                if (c < 0x1000000000ULL || !Readable(c, 0xaf0) ||
                    !InTitleData(*reinterpret_cast<const u64*>(c))) {
                    continue;
                }
                const u64 focus = reinterpret_cast<WeakGet>(0x800803df0ULL)(c + 0xae8);
                if (focus == 0) {
                    continue;
                }
                if (ours(focus)) {
                    ignored |= 1u << i;
                } else {
                    game.interact_focus = true;
                }
            }
            static u32 ignored_was = 0;
            if (ignored != ignored_was) {
                ignored_was = ignored;
                LOG_INFO(Lib_Move,
                         "VR mode: interact components in focus on our own character or its gear "
                         "(not counted): left {}, right {}, default {}",
                         (ignored & 1) != 0, (ignored & 2) != 0, (ignored & 4) != 0);
            }
            static bool was_knocked = false;
            if (knocked != was_knocked) {
                was_knocked = knocked;
                LOG_INFO(Lib_Move, "VR mode: {}", knocked ? "knocked down" : "up again");
            }
        }
    }
    std::lock_guard lock{g_mode_game_mutex};
    const auto& was = g_mode_game;
    if (game.in_match != was.in_match || game.death_cam != was.death_cam ||
        game.eagle_eye != was.eagle_eye || game.detonator_slot != was.detonator_slot ||
        game.underbarrel != was.underbarrel || game.interact_focus != was.interact_focus ||
        game.previewing != was.previewing || game.weapon != was.weapon ||
        game.pistol != was.pistol || game.life != was.life || game.menu_open != was.menu_open) {
        LOG_INFO(Lib_Move,
                 "VR mode: in match {}, death cam {}, Eagle Eye {}, previewing {}, detonator slot "
                 "{}, underbarrel {}, something to interact with {}, weapon {} of {} (pistol {}), "
                 "character {}, pause menu {}",
                 game.in_match, game.death_cam, game.eagle_eye, game.previewing,
                 game.detonator_slot, game.underbarrel, game.interact_focus, game.weapon,
                 game.weapons, game.pistol, game.life, game.menu_open);
    }
    g_mode_game = game;
    g_mode_game_ms = RackNowMs();
}

Core::Vr::FullVr::Game ModeGame() {
    std::lock_guard lock{g_mode_game_mutex};
    // Not read lately (the game is loading, or the mode is off): nothing is known.
    if (g_mode_game_ms == 0 || RackNowMs() - g_mode_game_ms > 500) {
        return {};
    }
    return g_mode_game;
}
// Where the gun in the hand has the support hand, in the struct's space (as the free arm places
// the free hand), place and turn: the gun model's own SupportHandLeftSocket, on its support-hand
// bone (l_supportHand_ue), or for a left gun hand SupportHandRightSocket on r_supportHand_ue (every
// gun model has both, its left-handed model too, e.g. SKEL_AssaultRifle_M15_L_01_01; bench 21 Dec:
// the game's own left-handed hold puts the right hand there). The gun's own animation puts that
// bone where the support hand goes for what is fitted under it: ANM_M_178cm_support_hand_pos (the
// handguard), vertical_grip_hand_pos, angled_grip_hand_pos, underbarrel_hand_pos (the gun's
// GripAnimData, keyed by the mod's class), and the game's own hold puts the hand there with this
// turn (bench 21 Dec: the game's target and the socket were the same place).
static bool SupportHandSpot(Core::Vr::Vec3& at, Core::Vr::Quat& rot) {
    using SocketFn = void(PS4_SYSV_ABI*)(float*, u64, u64, u32);
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
    static const char16_t* const socket_name =
        GunHandRight() ? u"SupportHandLeftSocket" : u"SupportHandRightSocket";
    static const char16_t* const bone_name =
        GunHandRight() ? u"l_supportHand_ue" : u"r_supportHand_ue";
    static u64 support = 0, rail = 0, static_mesh = 0;
    if (support == 0) {
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&support, socket_name, 1);
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&rail, u"BottomRailSocket", 1);
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&static_mesh, u"StaticMesh", 1);
    }
    const char* const socket_text =
        GunHandRight() ? "SupportHandLeftSocket" : "SupportHandRightSocket";
    const char* const bone_text = GunHandRight() ? "l_supportHand_ue" : "r_supportHand_ue";
    const u64 gun = g_held_gun_ptr;
    if (!g_map.ok || gun < 0x1000000000ULL || !Readable(gun, 0x3d0)) {
        return false;
    }
    const u64 mesh = *reinterpret_cast<const u64*>(gun + 0x3c8);
    if (mesh < 0x1000000000ULL || !Readable(mesh, 0x6a0)) {
        return false;
    }
    const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(mesh) + 0x3f8);
    if (!InTitleCode(fn)) {
        return false;
    }
    alignas(16) float s[12]{};
    reinterpret_cast<SocketFn>(fn)(s, mesh, support, 0);
    Core::Vr::Vec3 world{s[4], s[5], s[6]};
    const Core::Vr::Quat turn{s[0], s[1], s[2], s[3]};
    if (!std::isfinite(world.x) || (s[0] == 0.0f && s[1] == 0.0f && s[2] == 0.0f && s[3] == 0.0f)) {
        return false;
    }
    // A foregrip: a static mesh fixed on the model at its bottom rail (the gun's own components
    // hang from its model; looked at once per gun).
    static u64 looked_for = 0;
    static Kept foregrip{};
    if (looked_for != gun) {
        looked_for = gun;
        foregrip = {};
        for (u64 off = 0x158; off < 0x800 && Readable(gun + off, 8); off += 8) {
            const u64 c = *reinterpret_cast<const u64*>(gun + off);
            if (c < 0x1000000000ULL || (c & 7) != 0 || c == mesh || !Readable(c, 0x6a0) ||
                *reinterpret_cast<const u64*>(c + 0x100) != mesh ||
                *reinterpret_cast<const u64*>(c + 0x108) != rail) {
                continue;
            }
            const u64 sm = *reinterpret_cast<const u64*>(c + 0x698);
            const u64 sm_cls = sm >= 0x1000000000ULL && Readable(sm, 0x18)
                                   ? *reinterpret_cast<const u64*>(sm + 0x10)
                                   : 0;
            if (sm_cls >= 0x1000000000ULL && Readable(sm_cls, 0x20) &&
                *reinterpret_cast<const u64*>(sm_cls + 0x18) == static_mesh) {
                foregrip = Keep(c);
            }
        }
        // The gun's mods are not all among its fields: also every object hanging from its model.
        for (s32 i = 0; i < g_objs.count && g_objs.flat != 0 && foregrip.at == 0; ++i) {
            const u64 item = g_objs.flat + static_cast<u64>(i) * 0x18;
            if (!SlotReadable(item)) {
                break;
            }
            const u64 c = *reinterpret_cast<const u64*>(item);
            if (c < 0x1000000000ULL || !Readable(c, 0x6a0) ||
                *reinterpret_cast<const u64*>(c + 0x20) != gun ||
                *reinterpret_cast<const u64*>(c + 0x100) != mesh ||
                *reinterpret_cast<const u64*>(c + 0x108) != rail) {
                continue;
            }
            const u64 sm = *reinterpret_cast<const u64*>(c + 0x698);
            const u64 sm_cls = sm >= 0x1000000000ULL && Readable(sm, 0x18)
                                   ? *reinterpret_cast<const u64*>(sm + 0x10)
                                   : 0;
            if (sm_cls >= 0x1000000000ULL && Readable(sm_cls, 0x20) &&
                *reinterpret_cast<const u64*>(sm_cls + 0x18) == static_mesh) {
                foregrip = Keep(c);
            }
        }
        LOG_INFO(Lib_Move, "Free arm: gun {:#x}: the support hand goes {}", gun,
                 foregrip.at != 0 ? std::string{"on its foregrip"}
                                  : fmt::format("on its handguard ({})", socket_text));
        // From the game's gun hand, in its axes, as the learnt grip is given.
        static u64 bone = 0;
        if (bone == 0) {
            reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&bone, bone_name, 1);
        }
        alignas(16) float b[12]{};
        reinterpret_cast<SocketFn>(fn)(b, mesh, bone, 0);
        const auto local = [](const Core::Vr::Vec3& w) {
            const Core::Vr::Vec3 l = BodyLocal(w);
            return Core::Vr::Rotate(Core::Vr::Conjugate(g_gun_rot),
                                    {l.x - g_gun[0], l.y - g_gun[1], l.z - g_gun[2]});
        };
        const Core::Vr::Vec3 a = local(world), c = local({b[4], b[5], b[6]});
        LOG_INFO(Lib_Move,
                 "Free arm: from the {} hand: {} ({:.0f} {:.0f} {:.0f}), {} ({:.0f} {:.0f} {:.0f}), "
                 "the grip learnt from the game ({:.0f} {:.0f} {:.0f})",
                 GunArm().name, socket_text, a.x, a.y, a.z, bone_text, c.x, c.y, c.z,
                 g_grip_local.x, g_grip_local.y, g_grip_local.z);
    }
    static u64 told_for = 0;
    if (foregrip.at != 0 && told_for != gun && StillThere(foregrip)) {
        told_for = gun;
        // Along the foregrip, from where it is fixed: how far down it and off it the socket is.
        const WorldPlace g = ReadWorld(foregrip.at);
        const Core::Vr::Vec3 d{world.x - g.pos.x, world.y - g.pos.y, world.z - g.pos.z};
        const Core::Vr::Vec3 l = Core::Vr::Rotate(Core::Vr::Conjugate(g.rot), d);
        LOG_INFO(Lib_Move,
                 "Free arm: the support-hand socket is ({:.1f} {:.1f} {:.1f}) cm from where the "
                 "foregrip is fixed, in the foregrip's axes",
                 l.x, l.y, l.z);
    }
    at = BodyLocal(world);
    rot = Core::Vr::Normalize(Core::Vr::Multiply(Core::Vr::Conjugate(g_map.body.rot), turn));
    return true;
}

// ---- Look-only pieces of the full VR mode: the slung gun and the equipment on the body ----
// Our own StaticMeshActors and SkeletalMeshActors, made at run time and fixed on the character's
// body mesh. Each is checked not to replicate when made (Actor.bReplicates, found by name in the
// game's reflection data; bench 21 Dec: +0x82 bit 0x20, set on the character, the gun and PR 36's
// spare magazines, clear on ours). Only they are shown or hidden; the game's own gun is hidden by
// its components' visibility, which these components do not replicate (ActorComponent.bReplicates
// clear on every one of them, checked before each is touched).
namespace Pieces {

using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
using SpawnFn = u64(PS4_SYSV_ABI*)(u64, u64, const float*, void*);
using ParamsCtor = void(PS4_SYSV_ABI*)(void*);
using SetXfFn = u8(PS4_SYSV_ABI*)(u64, const float*, u32, u64, u32);
using LoadFn = u64(PS4_SYSV_ABI*)(u64, u64, const char16_t*, const char16_t*, u32, u64, bool);
using SetStaticFn = bool(PS4_SYSV_ABI*)(u64, u64);
using SetSkeletalFn = void(PS4_SYSV_ABI*)(u64, u64, u8);
using SetMatFn = void(PS4_SYSV_ABI*)(u64, s32, u64);
using AttachFn = u8(PS4_SYSV_ABI*)(u64, u64, u64, u64);
using SetBoolFn = void(PS4_SYSV_ABI*)(u64, u8);
using VisibilityFn = void(PS4_SYSV_ABI*)(u64, u8, u32);
using CountFn = s32(PS4_SYSV_ABI*)(u64, s32);

static u64 Name(const char16_t* text) {
    u64 v = 0;
    reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&v, text, 1);
    return v;
}
static u64 FindClass(const char16_t* name) {
    return reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, Name(name), false, true, 0, 0);
}
static u64 ClassName(u64 object) {
    if (object < 0x1000000000ULL || !Readable(object, 0x18)) {
        return 0;
    }
    const u64 cls = *reinterpret_cast<const u64*>(object + 0x10);
    return cls >= 0x1000000000ULL && Readable(cls, 0x20) ? *reinterpret_cast<const u64*>(cls + 0x18)
                                                          : 0;
}

// A one-bit UPROPERTY of a class, by name: the byte it is in and its bit (a UBoolProperty: size
// +0x34, offset +0x44, byte offset +0x71, mask +0x72).
struct Bit {
    u32 offset{};
    u8 mask{};
    bool known{};
    bool In(u64 object) const {
        return known && Readable(object + offset, 1) &&
               (*reinterpret_cast<const u8*>(object + offset) & mask) != 0;
    }
};
static Bit FindBit(const char16_t* cls_name, const char16_t* name) {
    Bit bit;
    const u64 cls = FindClass(cls_name);
    const u64 prop =
        cls >= 0x1000000000ULL
            ? reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, cls, Name(name), false, false, 0, 0)
            : 0;
    if (prop < 0x1000000000ULL || !Readable(prop, 0x78) ||
        *reinterpret_cast<const u64*>(prop + 0x20) != cls ||
        *reinterpret_cast<const u32*>(prop + 0x34) != 1) {
        return bit;
    }
    const u8 mask = *reinterpret_cast<const u8*>(prop + 0x72);
    const u32 offset = *reinterpret_cast<const u32*>(prop + 0x44) +
                       *reinterpret_cast<const u8*>(prop + 0x71);
    if (offset < 0x400 && mask != 0 && (mask & (mask - 1)) == 0) {
        bit = {offset, mask, true};
    }
    return bit;
}
static const Bit& ActorReplicates() {
    static const Bit bit = FindBit(u"Actor", u"bReplicates");
    return bit;
}
static const Bit& ComponentReplicates() {
    static const Bit bit = FindBit(u"ActorComponent", u"bReplicates");
    return bit;
}
static const Bit& Hidden() {
    static const Bit bit = FindBit(u"Actor", u"bHidden");
    return bit;
}
static const Bit& ComponentVisible() {
    static const Bit bit = FindBit(u"SceneComponent", u"bVisible");
    return bit;
}

// Once: what the replicate flags say about the character (it must replicate, or the flag is not
// read right) and about the first piece made.
static bool CheckedReplication(u64 pawn, u64 piece, const char* what) {
    const Bit& bit = ActorReplicates();
    static bool logged = false;
    const bool ok = bit.known && bit.In(pawn) && !bit.In(piece);
    if (!logged) {
        logged = true;
        LOG_INFO(Lib_Move,
                 "Pieces: replicate flag {} (+{:#x} bit {:#x}): our character {}, our {} {}{}",
                 bit.known ? "found" : "not found", bit.offset, bit.mask,
                 bit.In(pawn) ? "replicates" : "does not", what,
                 bit.In(piece) ? "replicates" : "does not",
                 ok ? "" : ": pieces are not used");
    }
    return ok;
}

// A piece: a StaticMeshActor with `mesh` (a cube if none), or a SkeletalMeshActor with a skeletal
// mesh, far away and hidden, without collision. Made only if it does not replicate.
static Kept Make(u64 world, u64 pawn, bool skeletal, u64 mesh, const char* what) {
    static u64 static_cls = 0, skeletal_cls = 0;
    if (static_cls == 0) {
        static_cls = FindClass(u"StaticMeshActor");
        skeletal_cls = FindClass(u"SkeletalMeshActor");
    }
    const u64 cls = skeletal ? skeletal_cls : static_cls;
    if (cls < 0x1000000000ULL) {
        return {};
    }
    alignas(16) u8 params[0x40]{};
    reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
    params[0x28] = 1;
    alignas(16) float away[12]{0, 0, 0, 1, 0, 0, -100000.0f, 0, 0.01f, 0.01f, 0.01f, 0};
    const u64 actor = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, away, params);
    const u64 comp = actor >= 0x1000000000ULL && Readable(actor, 0x160)
                         ? *reinterpret_cast<const u64*>(actor + 0x158)
                         : 0;
    if (comp < 0x1000000000ULL || !Readable(comp, 0x6a0)) {
        return {};
    }
    if (!CheckedReplication(pawn, actor, what)) {
        const u64 destroy = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(actor) + 0x2c8);
        if (InTitleCode(destroy)) {
            reinterpret_cast<SetBoolFn>(destroy)(actor, 0);
        }
        return {};
    }
    *reinterpret_cast<u8*>(comp + 0x1be) = 2; // movable
    reinterpret_cast<SetBoolFn>(0x801a0e0f0ULL)(actor, 0); // no collision
    const u64 cvt = *reinterpret_cast<const u64*>(comp);
    bool meshed = false;
    if (skeletal) {
        const u64 fn = *reinterpret_cast<const u64*>(cvt + 0x870); // SetSkeletalMesh
        if (mesh >= 0x1000000000ULL && InTitleCode(fn)) {
            reinterpret_cast<SetSkeletalFn>(fn)(comp, mesh, 1);
            meshed = *reinterpret_cast<const u64*>(comp + 0x688) == mesh;
        }
    } else {
        static u64 cube = 0, white = 0;
        static u32 loaded_gen = 0;
        if (cube == 0 || loaded_gen != g_world_gen) {
            loaded_gen = g_world_gen; // a new map may have freed them
            cube = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(0, 0, u"/Engine/BasicShapes/Cube.Cube",
                                                            nullptr, 0, 0, true);
            white = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(
                0, 0,
                u"/Game/Main/Art/Environment/Arch/FakeNews/Stage_Walls/Materials/"
                u"MI_WhiteLight_01.MI_WhiteLight_01",
                nullptr, 0, 0, true);
        }
        const u64 fn = *reinterpret_cast<const u64*>(cvt + 0x868); // SetStaticMesh
        if (InTitleCode(fn)) {
            reinterpret_cast<SetStaticFn>(fn)(comp, mesh >= 0x1000000000ULL ? mesh : cube);
            meshed = *reinterpret_cast<const u64*>(comp + 0x698) ==
                     (mesh >= 0x1000000000ULL ? mesh : cube);
        }
        const u64 mat_fn = *reinterpret_cast<const u64*>(cvt + 0x518);
        if (mesh < 0x1000000000ULL && white >= 0x1000000000ULL && InTitleCode(mat_fn)) {
            reinterpret_cast<SetMatFn>(mat_fn)(comp, 0, white);
        }
    }
    static u32 told = 0;
    if (told++ < 12) {
        LOG_INFO(Lib_Move, "Pieces: {} {:#x} made ({}, mesh {:#x} {})", what, actor,
                 skeletal ? "skeletal" : "static", mesh, meshed ? "set" : "not set");
    }
    return Keep(actor);
}

static void Show(const Kept& piece, bool visible) {
    if (!StillThere(piece)) {
        return;
    }
    const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(piece.at) + 0x2c0);
    if (InTitleCode(fn)) {
        reinterpret_cast<SetBoolFn>(fn)(piece.at, visible ? 0 : 1); // SetActorHiddenInGame
    }
}

static void Place(const Kept& piece, const Core::Vr::Quat& rot, const Core::Vr::Vec3& at,
                  const Core::Vr::Vec3& size) {
    if (!StillThere(piece)) {
        return;
    }
    alignas(16) float xf[12]{rot.x, rot.y, rot.z, rot.w, at.x, at.y, at.z, 0.0f,
                             size.x, size.y, size.z, 0.0f};
    reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(piece.at, xf, 0, 0, 0);
}

// Fixed on the body mesh where it is now (it then moves with the character).
static void Fix(const Kept& piece, u64 body) {
    if (StillThere(piece) && body >= 0x1000000000ULL) {
        reinterpret_cast<AttachFn>(0x801a105c0ULL)(piece.at, body, 0x8058974c8ULL, 0);
    }
}

static void Destroy(const Kept& piece) {
    if (!StillThere(piece)) {
        return;
    }
    const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(piece.at) + 0x2c8);
    if (InTitleCode(fn)) {
        reinterpret_cast<SetBoolFn>(fn)(piece.at, 0); // K2_DestroyActor
    }
}

// The materials a mesh component draws with in place of its mesh's own (MeshComponent.
// OverrideMaterials, a TArray found by name): the gun's parts are drawn only with the ones the game
// gave them (bench 21 Dec: copies with the meshes' own materials were not drawn at all).
static int CopyMaterials(u64 from, u64 to_actor) {
    static const u32 offset = [] {
        const u64 cls = FindClass(u"MeshComponent");
        const u64 prop = cls >= 0x1000000000ULL
                             ? reinterpret_cast<FindFast>(0x8007e89e0ULL)(
                                   0, cls, Name(u"OverrideMaterials"), false, false, 0, 0)
                             : 0;
        return prop >= 0x1000000000ULL && Readable(prop, 0x48) &&
                       *reinterpret_cast<const u64*>(prop + 0x20) == cls
                   ? *reinterpret_cast<const u32*>(prop + 0x44)
                   : 0u;
    }();
    const u64 to = Readable(to_actor, 0x160) ? *reinterpret_cast<const u64*>(to_actor + 0x158) : 0;
    if (offset == 0 || offset > 0x1000 || !Readable(from + offset, 0x10) || to < 0x1000000000ULL) {
        return -1;
    }
    const u64 list = *reinterpret_cast<const u64*>(from + offset);
    const s32 count = *reinterpret_cast<const s32*>(from + offset + 8);
    if (list < 0x1000000000ULL || count <= 0 || count > 32 ||
        !Readable(list, static_cast<u64>(count) * 8)) {
        return 0;
    }
    const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(to) + 0x518);
    int copied = 0;
    for (s32 i = 0; i < count && InTitleCode(fn); ++i) {
        const u64 material = reinterpret_cast<const u64*>(list)[i];
        if (material >= 0x1000000000ULL) {
            reinterpret_cast<SetMatFn>(fn)(to, i, material);
            ++copied;
        }
    }
    return copied;
}

// The mesh a component draws: a static mesh (+0x698) or a skeletal one (+0x688), told apart by
// the class of the asset.
struct Drawn {
    u64 mesh{};
    bool skeletal{};
};
static std::optional<Drawn> DrawnBy(u64 comp) {
    static const u64 static_mesh = Name(u"StaticMesh");
    static const u64 skeletal_mesh = Name(u"SkeletalMesh");
    if (!Readable(comp, 0x6a0)) {
        return std::nullopt;
    }
    const u64 sm = *reinterpret_cast<const u64*>(comp + 0x698);
    if (sm >= 0x1000000000ULL && (sm & 7) == 0 && ClassName(sm) == static_mesh) {
        return Drawn{sm, false};
    }
    const u64 sk = *reinterpret_cast<const u64*>(comp + 0x688);
    if (sk >= 0x1000000000ULL && (sk & 7) == 0 && ClassName(sk) == skeletal_mesh) {
        return Drawn{sk, true};
    }
    return std::nullopt;
}

} // namespace Pieces

// The gun hanging while the right arm is free (see FreeRightArm): the game's gun goes with that
// hand, so for this player its drawn parts are hidden and copies of them are shown where it hung,
// fixed on the body. A copy is made of each part that draws a mesh (the gun's model, its sights and
// other mods, the magazine in it), once per gun and magazine; shown, the copies take the parts'
// places of that moment (the gun still where it hangs), and the parts come back when the arm goes
// back on the gun.
// The chest's frame in the game's world, as the places hang from it (BodyPlaces from the head and
// the chest's heading the input thread set): the base of the neck, and the turn about the
// vertical that faces the chest's way.
struct BodyFrame {
    Core::Vr::FullVr::Body body;
    Core::Vr::Vec3 neck;
    Core::Vr::Quat level;
};
static std::optional<BodyFrame> BodyInTheWorld() {
    if (!g_map.ok) {
        return std::nullopt;
    }
    const Core::Vr::FullVr::Body body = Core::Vr::FullVr::BodyPlaces::From(
        g_map.head, g_map.head_rot,
        Core::Vr::FullVr::HeadYaw(g_map.head_rot) + g_body_turn.load(), g_gun_right.load());
    const auto neck = ToWorld(body.neck);
    const auto ahead = ToWorld(Core::Vr::FullVr::Plus(body.neck, body.forward));
    if (!neck || !ahead) {
        return std::nullopt;
    }
    const float yaw = std::atan2(ahead->y - neck->y, ahead->x - neck->x);
    return BodyFrame{body, *neck, {0.0f, 0.0f, std::sin(yaw * 0.5f), std::cos(yaw * 0.5f)}};
}

struct SlungPart {
    Kept real{};
    Kept copy{};
    bool was_visible{};
    // Where the copy hangs in the chest's frame (game units), and its turn and size.
    Core::Vr::Vec3 at{};
    Core::Vr::Quat rot{0.0f, 0.0f, 0.0f, 1.0f};
    Core::Vr::Vec3 size{1.0f, 1.0f, 1.0f};
};
static void SlungGunCopy(u64 world, u64 pawn, u64 body) {
    static u64 done_world = 0;
    static u32 done_gen = 0;
    static Kept gun_kept{};
    static u64 magazine = 0;
    static std::vector<SlungPart> parts;
    static bool shown = false;
    static bool failed = false;
    if (world != done_world || done_gen != g_world_gen) {
        done_world = world;
        done_gen = g_world_gen;
        parts.clear(); // the old world's, never touched again
        gun_kept = {};
        shown = false;
        failed = false;
    }
    const auto restore = [&] {
        for (SlungPart& p : parts) {
            Pieces::Show(p.copy, false);
            if (StillThere(p.real) && p.was_visible) {
                reinterpret_cast<Pieces::VisibilityFn>(0x801d2b8d0ULL)(p.real.at, 1, 1);
            }
        }
        shown = false;
    };
    // Asked for a moment (the gun has come to hang with the arm still on it), and kept until the
    // arm is all the way back on the gun.
    static s64 wanted_since = -1;
    const bool asked = g_arm_wanted.load();
    if (!asked) {
        wanted_since = -1;
    } else if (wanted_since < 0) {
        wanted_since = RackNowMs();
    }
    const bool want = (asked && RackNowMs() - wanted_since >= 250) ||
                      (shown && g_arm_free.load() > 0.0f);
    // The equipped weapon (pawn +0x1928 Weapons, +0x1938 the equipped one's index).
    u64 gun = 0;
    if (pawn >= 0x1000000000ULL && Readable(pawn, 0x1940)) {
        const u64 list = *reinterpret_cast<const u64*>(pawn + 0x1928);
        const s32 count = *reinterpret_cast<const s32*>(pawn + 0x1930);
        const s32 index = *reinterpret_cast<const s32*>(pawn + 0x1938);
        if (list >= 0x1000000000ULL && index >= 0 && index < count && count < 16 &&
            Readable(list, static_cast<u64>(count) * 8)) {
            gun = reinterpret_cast<const u64*>(list)[index];
        }
    }
    const bool gun_ok = gun >= 0x1000000000ULL && Readable(gun, 0x480) &&
                        InTitleData(*reinterpret_cast<const u64*>(gun));
    if (shown && (!want || !gun_ok || gun != gun_kept.at)) {
        restore();
    }
    g_arm_ready.store(shown);
    if (shown) {
        // Every frame where it hangs on the chest (fixed on the body mesh instead, the copies
        // drifted a metre off within seconds, bench 21 Dec).
        if (const auto frame = BodyInTheWorld()) {
            for (const SlungPart& p : parts) {
                Pieces::Place(p.copy, Core::Vr::Normalize(Core::Vr::Multiply(frame->level, p.rot)),
                              Core::Vr::FullVr::Plus(frame->neck, Core::Vr::Rotate(frame->level, p.at)),
                              p.size);
            }
        }
    }
    if (shown && !parts.empty() && g_map.ok) {
        static u32 tick = 0;
        if ((tick++ % 300) == 150) {
            const u64 copy_root = StillThere(parts.front().copy)
                                      ? *reinterpret_cast<const u64*>(parts.front().copy.at + 0x158)
                                      : 0;
            const auto t = copy_root != 0 ? ToTracker(ReadWorld(copy_root).pos) : std::nullopt;
            const Core::Vr::FullVr::Body b = Core::Vr::FullVr::BodyPlaces::From(
                g_map.head, g_map.head_rot,
                Core::Vr::FullVr::HeadYaw(g_map.head_rot) + g_body_turn.load(), g_gun_right.load());
            if (t) {
                const Core::Vr::Vec3 d = Core::Vr::FullVr::Minus(*t, b.neck);
                const WorldPlace w = ReadWorld(copy_root);
                LOG_INFO(Lib_Move,
                         "Slung gun: the copy of the gun's model at ({:.0f} {:.0f} {:.0f}) cm from "
                         "the neck, size ({:.2f} {:.2f} {:.2f})",
                         Core::Vr::FullVr::Dot(d, b.side) * 100.0f, d.y * 100.0f,
                         Core::Vr::FullVr::Dot(d, b.forward) * 100.0f, w.size.x, w.size.y, w.size.z);
            }
        }
    }
    if (!want || shown || !gun_ok || failed || body < 0x1000000000ULL || !g_map.ok) {
        return;
    }
    {
        // Only once the gun is where it hangs (just after a spawn it is anywhere).
        const Core::Vr::FullVr::Body b = Core::Vr::FullVr::BodyPlaces::From(
            g_map.head, g_map.head_rot,
            Core::Vr::FullVr::HeadYaw(g_map.head_rot) + g_body_turn.load(), g_gun_right.load());
        const u64 root = Readable(gun, 0x160) ? *reinterpret_cast<const u64*>(gun + 0x158) : 0;
        const auto at = root >= 0x1000000000ULL && Readable(root, 0x1b0)
                            ? ToTracker(ReadWorld(root).pos)
                            : std::nullopt;
        const float to_rifle =
            at ? Core::Vr::FullVr::Distance(*at, b.At(Core::Vr::FullVr::BodyPlaces::RifleCentre))
               : 99.0f;
        const float to_holster =
            at ? Core::Vr::FullVr::Distance(*at, b.At(Core::Vr::FullVr::BodyPlaces::Holster))
               : 99.0f;
        // ... and has stopped there: about where it hangs, and still on the body since the last
        // frame. (Live, 21 Dec: the headset's space and the game's were 10 to 17 cm apart, 3 on the
        // bench, so a 15 cm limit was never met and the arm stayed on the gun; and the head is
        // never still, so the gun is watched from the chest, where the miss is the same each frame.)
        static std::optional<Core::Vr::Vec3> last;
        std::optional<Core::Vr::Vec3> on_body;
        if (const auto frame = BodyInTheWorld(); frame && at) {
            on_body = Core::Vr::Rotate(Core::Vr::Conjugate(frame->level),
                                       Core::Vr::FullVr::Minus(ReadWorld(root).pos, frame->neck));
        }
        const bool still =
            on_body && last && Core::Vr::FullVr::Distance(*on_body, *last) < 1.0f; // cm
        last = on_body;
        static u32 waited = 0;
        if (std::min(to_rifle, to_holster) > 0.40f || !still) {
            if ((waited++ % 180) == 90) {
                LOG_INFO(Lib_Move,
                         "Slung gun: waiting for the gun to hang ({:.2f} m from the chest's place, "
                         "{:.2f} m from the holster, {})",
                         to_rifle, to_holster, still ? "still" : "moving");
            }
            return;
        }
        waited = 0;
    }
    const u64 mag_now = *reinterpret_cast<const u64*>(gun + 0x478);
    bool stale = gun != gun_kept.at || !StillThere(gun_kept) || mag_now != magazine;
    for (const SlungPart& p : parts) {
        stale = stale || !StillThere(p.real) || !StillThere(p.copy);
    }
    if (stale) {
        for (const SlungPart& p : parts) {
            Pieces::Destroy(p.copy);
        }
        parts.clear();
        gun_kept = Keep(gun);
        magazine = mag_now;
        const Pieces::Bit& replicates = Pieces::ComponentReplicates();
        const Pieces::Bit& visible = Pieces::ComponentVisible();
        if (!replicates.known || !visible.known || g_objs.flat == 0) {
            failed = true;
            LOG_INFO(Lib_Move, "Slung gun: not shown (component flags known {} {}, object table {})",
                     replicates.known, visible.known, g_objs.flat != 0);
            return;
        }
        int skipped = 0;
        int materials = 0;
        for (s32 i = 0; i < g_objs.count; ++i) {
            const u64 item = g_objs.flat + static_cast<u64>(i) * 0x18;
            if (!SlotReadable(item)) {
                break;
            }
            const u64 o = *reinterpret_cast<const u64*>(item);
            if (o < 0x1000000000ULL || !Readable(o, 0x28)) {
                continue;
            }
            const u64 outer = *reinterpret_cast<const u64*>(o + 0x20);
            if (outer != gun && (magazine == 0 || outer != magazine)) {
                continue;
            }
            const auto drawn = Pieces::DrawnBy(o);
            if (!drawn || !visible.In(o)) {
                continue;
            }
            if (replicates.In(o)) {
                ++skipped;
                continue;
            }
            const Kept copy =
                Pieces::Make(world, pawn, drawn->skeletal, drawn->mesh, "slung gun piece");
            if (copy.at == 0) {
                ++skipped;
                continue;
            }
            materials += std::max(0, Pieces::CopyMaterials(o, copy.at));
            parts.push_back({Keep(o), copy, true});
        }
        LOG_INFO(Lib_Move,
                 "Slung gun: gun {:#x} (magazine {:#x}): {} parts copied with {} of their materials, "
                 "{} left as they are",
                 gun, magazine, parts.size(), materials, skipped);
        if (parts.empty()) {
            failed = true;
            LOG_INFO(Lib_Move, "Slung gun: nothing to copy: the {} arm stays on the gun",
                     GunArm().name);
            return;
        }
    }
    const auto frame = BodyInTheWorld();
    if (!frame) {
        return;
    }
    const Core::Vr::Quat back = Core::Vr::Conjugate(frame->level);
    for (SlungPart& p : parts) {
        const WorldPlace w = ReadWorld(p.real.at);
        p.at = Core::Vr::Rotate(back, Core::Vr::FullVr::Minus(w.pos, frame->neck));
        p.rot = Core::Vr::Normalize(Core::Vr::Multiply(back, w.rot));
        p.size = w.size;
        Pieces::Place(p.copy, w.rot, w.pos, w.size);
        Pieces::Show(p.copy, true);
        p.was_visible = Pieces::ComponentVisible().In(p.real.at);
        if (p.was_visible) {
            reinterpret_cast<Pieces::VisibilityFn>(0x801d2b8d0ULL)(p.real.at, 0, 1);
        }
    }
    shown = true;
    g_arm_ready.store(true);
    static u32 told = 0;
    if ((told++ % 10) == 0 && g_map.ok && !parts.empty()) {
        // Where the copy hangs, in the chest's way from the base of the neck (as BodyPlaces gives
        // the places: the rifle's grip at (11 -35 18) cm).
        const Core::Vr::FullVr::Body b = Core::Vr::FullVr::BodyPlaces::From(
            g_map.head, g_map.head_rot,
            Core::Vr::FullVr::HeadYaw(g_map.head_rot) + g_body_turn.load(), g_gun_right.load());
        const auto from_neck = [&](u64 component) {
            const auto t = Readable(component, 0x1b0) ? ToTracker(ReadWorld(component).pos)
                                                      : std::nullopt;
            if (!t) {
                return std::string{"-"};
            }
            const Core::Vr::Vec3 d = Core::Vr::FullVr::Minus(*t, b.neck);
            return fmt::format("({:.0f} {:.0f} {:.0f})", Core::Vr::FullVr::Dot(d, b.side) * 100.0f,
                               d.y * 100.0f, Core::Vr::FullVr::Dot(d, b.forward) * 100.0f);
        };
        for (size_t i = 0; i < parts.size() && i < 3; ++i) {
            const u64 copy_root = StillThere(parts[i].copy)
                                      ? *reinterpret_cast<const u64*>(parts[i].copy.at + 0x158)
                                      : 0;
            LOG_INFO(Lib_Move,
                     "Slung gun: part {} at {} cm from the neck (side, up, forward), its copy at {}, "
                     "the copy {}",
                     i, from_neck(parts[i].real.at), from_neck(copy_root),
                     Pieces::Hidden().In(parts[i].copy.at) ? "hidden" : "shown");
        }
    }
}

// The weapon not in use, shown where it is taken from (BodyPlaces): the pistol in its holster at the
// gun hand's hip while the rifle is in use, the rifle slung on the chest while the pistol is. The
// game shows no such weapon on the body, so copies of its drawn parts (its model, mods and
// magazine; never one whose component replicates, nor one hidden in game) are made as for the
// slung gun, kept in their places
// on the gun's model, and the model is put every frame so that its own grip (PrimaryGripComponent)
// is at the place and its barrel (grip to MuzzleSocket) and top lie as BodyPlaces::Slung says, in the
// chest's frame (not the head's pitch). Hidden while that weapon is the one in use.
struct OtherPart {
    Kept real{};
    Kept copy{};
    Core::Vr::Vec3 at{}; // from the model, in its turn (game units)
    Core::Vr::Quat rot{0.0f, 0.0f, 0.0f, 1.0f};
    Core::Vr::Vec3 size{1.0f, 1.0f, 1.0f};
};
static void OtherWeaponOnBody(u64 world, u64 pawn) {
    using SocketFn = void(PS4_SYSV_ABI*)(float*, u64, u64, u32);
    static u64 done_world = 0;
    static u32 done_gen = 0;
    static Kept gun_kept{};
    static u64 magazine = 0;
    static std::vector<OtherPart> parts;
    static bool shown = false;
    static bool pistol = false;
    static Core::Vr::Vec3 grip_at{}, barrel{};
    static u64 failed_for = 0;
    if (world != done_world || done_gen != g_world_gen) {
        done_world = world;
        done_gen = g_world_gen;
        parts.clear();
        gun_kept = {};
        shown = false;
        failed_for = 0;
    }
    const auto show = [&](bool on) {
        for (const OtherPart& p : parts) {
            Pieces::Show(p.copy, on);
        }
        if (on != shown) {
            shown = on;
            LOG_INFO(Lib_Move, "Weapon on the body: the {} {}", pistol ? "pistol" : "rifle",
                     on ? "is shown where it is taken from" : "is hidden (in use, or out of a match)");
        }
    };
    Core::Vr::FullVr::Game game;
    {
        std::lock_guard lock{g_mode_game_mutex};
        game = g_mode_game;
    }
    u64 gun = 0;
    if (pawn >= 0x1000000000ULL && Readable(pawn, 0x1940)) {
        const u64 list = *reinterpret_cast<const u64*>(pawn + 0x1928);
        const s32 count = *reinterpret_cast<const s32*>(pawn + 0x1930);
        const s32 index = *reinterpret_cast<const s32*>(pawn + 0x1938);
        if (list >= 0x1000000000ULL && index >= 0 && index < count && count == 2 &&
            Readable(list, 16)) {
            gun = reinterpret_cast<const u64*>(list)[1 - index];
        }
    }
    const bool gun_ok = gun >= 0x1000000000ULL && Readable(gun, 0x900) &&
                        InTitleData(*reinterpret_cast<const u64*>(gun));
    if (shown && (!gun_ok || gun != gun_kept.at || !game.in_match)) {
        show(false);
    }
    if (!gun_ok || !game.in_match || !g_map.ok || failed_for == gun) {
        return;
    }
    const u64 mesh = *reinterpret_cast<const u64*>(gun + 0x3c8);
    if (mesh < 0x1000000000ULL || !Readable(mesh, 0x6a0)) {
        return;
    }
    const u64 mag_now = *reinterpret_cast<const u64*>(gun + 0x478);
    bool stale = gun != gun_kept.at || !StillThere(gun_kept) || mag_now != magazine;
    for (const OtherPart& p : parts) {
        stale = stale || !StillThere(p.real) || !StillThere(p.copy);
    }
    if (stale) {
        for (const OtherPart& p : parts) {
            Pieces::Destroy(p.copy);
        }
        parts.clear();
        shown = false;
        gun_kept = Keep(gun);
        magazine = mag_now;
        pistol = *reinterpret_cast<const u8*>(gun + 0x7a5) != 0; // bIsPistol
        const Pieces::Bit& replicates = Pieces::ComponentReplicates();
        static const Pieces::Bit hidden = Pieces::FindBit(u"SceneComponent", u"bHiddenInGame");
        // The model's own grip and barrel, in its axes.
        const WorldPlace m = ReadWorld(mesh);
        const Core::Vr::Quat back = Core::Vr::Conjugate(m.rot);
        const auto local = [&](const Core::Vr::Vec3& w) {
            return Core::Vr::Rotate(back, Core::Vr::FullVr::Minus(w, m.pos));
        };
        const u64 grip = *reinterpret_cast<const u64*>(gun + 0x3e8);
        const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(mesh) + 0x3f8);
        alignas(16) float s[12]{};
        if (InTitleCode(fn)) {
            reinterpret_cast<SocketFn>(fn)(s, mesh, *reinterpret_cast<const u64*>(gun + 0x490), 0);
        }
        bool ok = replicates.known && hidden.known && g_objs.flat != 0 && grip >= 0x1000000000ULL &&
                  Readable(grip, 0x1b0) && InTitleCode(fn);
        if (ok) {
            grip_at = local(ReadWorld(grip).pos);
            barrel = Core::Vr::FullVr::Minus(local({s[4], s[5], s[6]}), grip_at);
            ok = Core::Vr::FullVr::Dot(barrel, barrel) > 4.0f;
        }
        int skipped = 0, materials = 0;
        for (s32 i = 0; ok && i < g_objs.count; ++i) {
            const u64 item = g_objs.flat + static_cast<u64>(i) * 0x18;
            if (!SlotReadable(item)) {
                break;
            }
            const u64 o = *reinterpret_cast<const u64*>(item);
            if (o < 0x1000000000ULL || !Readable(o, 0x28)) {
                continue;
            }
            const u64 outer = *reinterpret_cast<const u64*>(o + 0x20);
            if (outer != gun && (magazine == 0 || outer != magazine)) {
                continue;
            }
            const auto drawn = Pieces::DrawnBy(o);
            if (!drawn || hidden.In(o)) {
                continue;
            }
            if (replicates.In(o)) {
                ++skipped;
                continue;
            }
            const Kept copy = Pieces::Make(world, pawn, drawn->skeletal, drawn->mesh,
                                           "weapon-on-the-body piece");
            if (copy.at == 0) {
                ++skipped;
                continue;
            }
            materials += std::max(0, Pieces::CopyMaterials(o, copy.at));
            const WorldPlace w = ReadWorld(o);
            parts.push_back({Keep(o), copy, local(w.pos),
                             Core::Vr::Normalize(Core::Vr::Multiply(back, w.rot)), w.size});
        }
        LOG_INFO(Lib_Move,
                 "Weapon on the body: the {} {:#x} (magazine {:#x}): {} parts copied with {} of their "
                 "materials, {} left out; its grip ({:.1f} {:.1f} {:.1f}) and barrel ({:.1f} {:.1f} "
                 "{:.1f}) on its model; the game's own is {} and its model {}",
                 pistol ? "pistol" : "rifle", gun, magazine, parts.size(), materials, skipped,
                 grip_at.x, grip_at.y, grip_at.z, barrel.x, barrel.y, barrel.z,
                 Pieces::Hidden().In(gun) ? "hidden" : "not hidden",
                 Pieces::ComponentVisible().In(mesh) ? "visible" : "invisible");
        if (!ok || parts.empty()) {
            failed_for = gun;
            LOG_INFO(Lib_Move, "Weapon on the body: not shown (flags known {} {}, object table {}, "
                               "grip and barrel known {})",
                     replicates.known, hidden.known, g_objs.flat != 0, ok);
            return;
        }
    }
    // Where it hangs, as the gun hand would hold it there (the chest's frame, BodyPlaces::Slung).
    using Places = Core::Vr::FullVr::BodyPlaces;
    const Core::Vr::FullVr::Body b =
        Places::From(g_map.head, g_map.head_rot,
                     Core::Vr::FullVr::HeadYaw(g_map.head_rot) + g_body_turn.load(), g_gun_right.load());
    const Core::Vr::Pose hang =
        Places::Slung(pistol ? Places::Weapon::Pistol : Places::Weapon::Rifle, b);
    const auto at = ToWorld(hang.position);
    const auto ahead = ToWorld(Core::Vr::FullVr::Plus(
        hang.position, Core::Vr::Rotate(hang.orientation, {0.0f, 0.0f, -0.1f})));
    const auto above = ToWorld(Core::Vr::FullVr::Plus(
        hang.position, Core::Vr::Rotate(hang.orientation, {0.0f, 0.1f, 0.0f})));
    if (!at || !ahead || !above) {
        return;
    }
    const Core::Vr::Quat turn = Core::Vr::FullVr::AlignTurn(
        barrel, {0.0f, 0.0f, 1.0f}, Core::Vr::FullVr::Minus(*ahead, *at),
        Core::Vr::FullVr::Minus(*above, *at));
    const Core::Vr::Vec3 model = Core::Vr::FullVr::Minus(*at, Core::Vr::Rotate(turn, grip_at));
    for (const OtherPart& p : parts) {
        Pieces::Place(p.copy, Core::Vr::Normalize(Core::Vr::Multiply(turn, p.rot)),
                      Core::Vr::FullVr::Plus(model, Core::Vr::Rotate(turn, p.at)), p.size);
    }
    if (!shown) {
        show(true);
    }
    static u32 tick = 0;
    const auto model_part = std::find_if(parts.begin(), parts.end(),
                                         [&](const OtherPart& p) { return p.real.at == mesh; });
    if ((tick++ % 600) == 300 && model_part != parts.end() && StillThere(model_part->copy)) {
        // Where the copy of the model is, read back, against the place (cm from the base of the
        // neck: to the gun hand's side, up, forward).
        const u64 root = *reinterpret_cast<const u64*>(model_part->copy.at + 0x158);
        const auto seen = Readable(root, 0x1b0) ? ToTracker(ReadWorld(root).pos) : std::nullopt;
        const auto grip_seen = seen ? ToTracker(Core::Vr::FullVr::Plus(
                                          ReadWorld(root).pos,
                                          Core::Vr::Rotate(ReadWorld(root).rot, grip_at)))
                                    : std::nullopt;
        if (grip_seen) {
            const Core::Vr::Vec3 d = Core::Vr::FullVr::Minus(*grip_seen, b.neck);
            const Core::Vr::Vec3 want = Core::Vr::FullVr::Minus(hang.position, b.neck);
            LOG_INFO(Lib_Move,
                     "Weapon on the body: the {}'s grip at ({:.0f} {:.0f} {:.0f}) cm from the neck, "
                     "its place ({:.0f} {:.0f} {:.0f})",
                     pistol ? "pistol" : "rifle", Core::Vr::FullVr::Dot(d, b.side) * 100.0f,
                     d.y * 100.0f, Core::Vr::FullVr::Dot(d, b.forward) * 100.0f,
                     Core::Vr::FullVr::Dot(want, b.side) * 100.0f, want.y * 100.0f,
                     Core::Vr::FullVr::Dot(want, b.forward) * 100.0f);
        }
    }
}

// The equipment in each slot, shown at its place on the chest (BodyPlaces::Slots, from the
// head and the chest's heading as the input thread set them) while the slot still has uses left
// and the item is not in a hand: the item's own model, read from the game's files (the grenade or
// device class in the slot, pawn +0x1940; its uses from GetEquipmentCount, 0x381d210), shrunk to
// fit the place; a white block where the model is not known.
struct EquipmentModel {
    const char16_t* item;
    const char16_t* mesh;
    float radius;
};
static constexpr EquipmentModel EquipmentModels[]{
    {u"BP_AmmoBag_C", u"/Game/Main/Art/Environment/Props/Global/AmmoBag/Meshes/Ammobag_AmmoBag_02.Ammobag_AmmoBag_02", 15.0f},
    {u"BP_C4SatchelCharge_C", u"/Game/Main/Art/Equipment/C4Satchel_01_01/Meshes/SM_C4Satchel_01_01.SM_C4Satchel_01_01", 19.1f},
    {u"BP_C4SatchelCharge_Blue_C", u"/Game/Main/Art/Equipment/C4Satchel_01_01/Meshes/SM_C4Satchel_01_01_Blue.SM_C4Satchel_01_01_Blue", 19.1f},
    {u"BP_DoorBlocker_C", u"/Game/Main/Art/Equipment/Piranha_01_01/Meshes/SM_Piranha_01_01.SM_Piranha_01_01", 59.5f},
    {u"BP_DoorBlocker_Blue_C", u"/Game/Main/Art/Equipment/Piranha_01_01/Meshes/SM_Piranha_01_02.SM_Piranha_01_02", 59.5f},
    {u"BP_Grenade_Flashbang_C", u"/Game/Main/Art/Equipment/GrenadeCanister_01_01/Meshes/SM_GrenadeCanister_01_01.SM_GrenadeCanister_01_01", 8.7f},
    {u"BP_Grenade_Frag_C", u"/Game/Main/Art/Equipment/GrenadeFrag_01_01/Meshes/SM_GrenadeFrag_01_01.SM_GrenadeFrag_01_01", 6.0f},
    {u"BP_Grenade_Impact_C", u"/Game/Main/Art/Equipment/GrenadeFrag_01_01/Meshes/SM_GrenadeFrag_01_01.SM_GrenadeFrag_01_01", 6.0f},
    {u"BP_Grenade_InstaSmoke_C", u"/Game/Main/Art/Equipment/GrenadeQuickSmoke_01_01/Meshes/SM_GrenadeQuickSmoke_01_01.SM_GrenadeQuickSmoke_01_01", 7.9f},
    {u"BP_Grenade_InstaSmoke_Blue_C", u"/Game/Main/Art/Equipment/GrenadeQuickSmoke_01_01/Meshes/SM_GrenadeQuickSmoke_01_03.SM_GrenadeQuickSmoke_01_03", 7.9f},
    {u"BP_Grenade_InstaSmoke_Red_C", u"/Game/Main/Art/Equipment/GrenadeQuickSmoke_01_01/Meshes/SM_GrenadeQuickSmoke_01_01.SM_GrenadeQuickSmoke_01_01", 7.9f},
    {u"BP_Grenade_InstaSmoke_Yellow_C", u"/Game/Main/Art/Equipment/GrenadeQuickSmoke_01_01/Meshes/SM_GrenadeQuickSmoke_01_04.SM_GrenadeQuickSmoke_01_04", 7.9f},
    {u"BP_Grenade_NerveGas_C", u"/Game/Main/Art/Equipment/GrenadeQuickSmoke_01_01/Meshes/SM_GrenadeQuickSmoke_01_01.SM_GrenadeQuickSmoke_01_01", 7.9f},
    {u"BP_Grenade_Smoke_C", u"/Game/Main/Art/Equipment/GrenadeCanister_01_01/Meshes/SM_GrenadeCanister_01_01.SM_GrenadeCanister_01_01", 8.7f},
    {u"BP_Grenade_Smoke_Blue_C", u"/Game/Main/Art/Equipment/GrenadeCanister_01_01/Meshes/SM_GrenadeCanister_01_01_Blue.SM_GrenadeCanister_01_01_Blue", 8.7f},
    {u"BP_Grenade_Smoke_Green_C", u"/Game/Main/Art/Equipment/GrenadeCanister_01_01/Meshes/SM_GrenadeCanister_01_01_Green.SM_GrenadeCanister_01_01_Green", 8.7f},
    {u"BP_Grenade_Smoke_Orange_C", u"/Game/Main/Art/Equipment/GrenadeCanister_01_01/Meshes/SM_GrenadeCanister_01_01_Orange.SM_GrenadeCanister_01_01_Orange", 8.7f},
    {u"BP_Grenade_Smoke_Pink_C", u"/Game/Main/Art/Equipment/GrenadeCanister_01_01/Meshes/SM_GrenadeCanister_01_01.SM_GrenadeCanister_01_01", 8.7f},
    {u"BP_Grenade_Smoke_Purple_C", u"/Game/Main/Art/Equipment/GrenadeCanister_01_01/Meshes/SM_GrenadeCanister_01_01.SM_GrenadeCanister_01_01", 8.7f},
    {u"BP_Grenade_Smoke_Red_C", u"/Game/Main/Art/Equipment/GrenadeCanister_01_01/Meshes/SM_GrenadeCanister_01_01_Red.SM_GrenadeCanister_01_01_Red", 8.7f},
    {u"BP_Grenade_Sticky_C", u"/Game/Main/Art/Equipment/StickyGrenade_01/Meshes/StickyGrenade_01.StickyGrenade_01", 4.4f},
    {u"BP_MineConcussion_C", u"/Game/Main/Art/Equipment/GrenadeConcussionMine_01_01/Meshes/SM_GrenadeConcussionMineDeployIdle_01_01.SM_GrenadeConcussionMineDeployIdle_01_01", 9.8f},
    {u"BP_MineNerveGas_C", u"/Game/Main/Art/Equipment/NerveGasTrap_01/Meshes/SM_NerveGasTrap_01.SM_NerveGasTrap_01", 14.1f},
    {u"BP_MineProximity_C", u"/Game/Main/Art/Equipment/MineTripExplosion_01_01/Meshes/SM_MineTripExplosion_01_01.SM_MineTripExplosion_01_01", 8.0f},
    {u"BP_MotionSensor_C", u"/Game/Main/Art/Equipment/MotionSensor_01/Meshes/MotionSensor_01.MotionSensor_01", 14.3f},
    {u"BP_MotionSensor_Blue_C", u"/Game/Main/Art/Equipment/MotionSensor_01/Meshes/MotionSensor_02.MotionSensor_02", 14.3f},
    {u"BP_Noisemaker_C", u"/Game/Main/Art/Equipment/Noisemaker_01/Meshes/Noisemaker_01.Noisemaker_01", 7.7f},
    {u"BP_SignalBooster_C", u"/Game/Main/Art/Equipment/SignalBooster_01_01/Meshes/SM_SignalBooster_01_01.SM_SignalBooster_01_01", 16.1f},
    {u"BP_SignalJammer_C", u"/Game/Main/Art/Equipment/Jammer_01_01/Meshes/SM_Jammer_01_01.SM_Jammer_01_01", 21.6f},
};
// Models are shrunk to fit a ball of this radius, cm.
static constexpr float EquipmentFit = 4.5f;

// A bone of the body's mesh in the world (its place and turn), if it can be read.
static std::optional<WorldPlace> BoneInTheWorld(u64 body, const char16_t* bone) {
    using SocketFn = void(PS4_SYSV_ABI*)(float*, u64, u64, u32);
    if (body < 0x1000000000ULL || !Readable(body, 8)) {
        return std::nullopt;
    }
    const u64 vt = *reinterpret_cast<const u64*>(body);
    const u64 fn = Readable(vt + 0x3f8, 8) ? *reinterpret_cast<const u64*>(vt + 0x3f8) : 0;
    if (!InTitleCode(fn)) {
        return std::nullopt;
    }
    alignas(16) float xf[12]{0.0f, 0.0f, 0.0f, 1.0f};
    reinterpret_cast<SocketFn>(fn)(xf, body, Pieces::Name(bone), 0);
    const Core::Vr::Quat rot = Core::Vr::Normalize({xf[0], xf[1], xf[2], xf[3]});
    if (!std::isfinite(xf[4]) || !std::isfinite(rot.w)) {
        return std::nullopt;
    }
    return WorldPlace{rot, {xf[4], xf[5], xf[6]}, {1.0f, 1.0f, 1.0f}};
}
// The bone of the free hand or the gun hand (the weapon bones l_ and r_weapon_ue stay where the
// game's animations put them, not with the hand the arm hook moves: bench 22 Dec, l_weapon_ue by the
// head with the hand 30 cm ahead).
static const char16_t* HandBone(bool gun_hand) {
    return GunHandRight() == gun_hand ? u"r_hand_ue" : u"l_hand_ue";
}

// How a small prop is held: turned (pitch, yaw, roll, degrees) and moved (cm) in the left hand's
// bone l_hand_ue (+Z from the wrist to the fingers, -X out of the palm, -Y to the thumb), at a size; the middle of
// its mesh's bounds (cm, its own axes) goes there. In the right hand's r_hand_ue, that bone's mirror
// image with its own X turned round, the turns about Y and Z and the shift along X change sign
// (bench 22 Dec, looking straight at the right palm: the phone's keys face out of it so).
struct PalmHold {
    float pitch, yaw, roll;
    Core::Vr::Vec3 shift;
    float scale;
    Core::Vr::Vec3 middle;
};
static std::optional<WorldPlace> InThePalm(u64 body, bool gun_hand, const PalmHold& hold) {
    const auto bone = BoneInTheWorld(body, HandBone(gun_hand));
    if (!bone) {
        return std::nullopt;
    }
    const bool right = GunHandRight() == gun_hand;
    const Core::Vr::Quat turn = Core::Vr::Normalize(Core::Vr::Multiply(
        bone->rot, right ? FromRotator(-hold.pitch, -hold.yaw, hold.roll)
                         : FromRotator(hold.pitch, hold.yaw, hold.roll)));
    const Core::Vr::Vec3 shift{right ? -hold.shift.x : hold.shift.x, hold.shift.y, hold.shift.z};
    const Core::Vr::Vec3 at = Core::Vr::FullVr::Plus(bone->pos, Core::Vr::Rotate(bone->rot, shift));
    return WorldPlace{turn,
                      Core::Vr::FullVr::Minus(
                          at, Core::Vr::Rotate(turn, Core::Vr::FullVr::Times(hold.middle,
                                                                             hold.scale))),
                      {hold.scale, hold.scale, hold.scale}};
}
// The same on the body: turned from `level` (the chest's heading in the game), moved in its axes
// (forward, to the right, up; cm) from `spot` (tracker space).
static std::optional<WorldPlace> Upright(const Core::Vr::Quat& level, const Core::Vr::Vec3& spot,
                                         const PalmHold& hold) {
    const auto place = ToWorld(spot);
    if (!place) {
        return std::nullopt;
    }
    const Core::Vr::Quat turn = Core::Vr::Normalize(
        Core::Vr::Multiply(level, FromRotator(hold.pitch, hold.yaw, hold.roll)));
    const Core::Vr::Vec3 at = Core::Vr::FullVr::Plus(*place, Core::Vr::Rotate(level, hold.shift));
    return WorldPlace{turn,
                      Core::Vr::FullVr::Minus(
                          at, Core::Vr::Rotate(turn, Core::Vr::FullVr::Times(hold.middle,
                                                                             hold.scale))),
                      {hold.scale, hold.scale, hold.scale}};
}

// The detonator: the game has none, a mobile phone of its props stands for it (CellPhone_01, an
// open flip phone 19.6 cm long, its bounds' middle at (0 -0.3 9.7) cm), shown 14 cm long.
static constexpr const char16_t* DetonatorMesh =
    u"/Game/Main/Art/Environment/Props/Global/CellPhone_01/Meshes/CellPhone_01.CellPhone_01";
static constexpr Core::Vr::Vec3 PhoneMiddle{-0.01f, -0.32f, 9.71f};
// In the hand its keys and screen face out of the palm, the keys at the wrist's end and the
// screen toward the fingers, on which it leans. (As the model comes, its face is toward the thumb:
// a quarter turn about its length puts it out of the palm. Live, 22 Dec: "its screen and keys
// face down"; seen on the bench from straight in front of the palm.)
static constexpr PalmHold DetonatorInHand{22.0f, 90.0f, 0.0f, {-4.5f, 0.5f, 6.5f}, 0.72f,
                                          PhoneMiddle};
static constexpr PalmHold DetonatorOnChest{0.0f, 90.0f, 0.0f, {3.0f, 0.0f, 0.0f}, 0.72f,
                                           PhoneMiddle};
// (A white block where the phone did not load: the engine's 1 m cube, centred.)
static constexpr PalmHold DetonatorBlock{0.0f, 0.0f, 0.0f, {3.0f, 0.0f, 0.0f}, 0.04f, {}};

struct SlotPiece {
    u64 item_class{};
    Kept piece{};
    float scale{1.0f};
    bool fixed{};
    bool shown{};
    bool failed{};
    s64 let_go_at{-100000};
    // The block that stands for the detonator while this slot's C4 waits.
    Kept detonator{};
    bool detonator_shown{};
    bool detonator_failed{};
    bool detonator_model{};
};
static void EquipmentOnBody(u64 world, u64 pawn, u64 body) {
    static u64 done_world = 0;
    static u32 done_gen = 0;
    static std::array<SlotPiece, 2> slots{};
    if (world != done_world || done_gen != g_world_gen) {
        done_world = world;
        done_gen = g_world_gen;
        slots = {}; // the old world's pieces went with it
        LOG_INFO(Lib_Move, "VR mode: the map is {}", GunSounds::ObjectName(world));
    }
    if (pawn < 0x1000000000ULL || !Readable(pawn, 0x1ea0) || body < 0x1000000000ULL ||
        !g_map.ok) {
        return;
    }
    Core::Vr::FullVr::Game game;
    {
        std::lock_guard lock{g_mode_game_mutex};
        game = g_mode_game;
    }
    const u64 items = *reinterpret_cast<const u64*>(pawn + 0x1940);
    const s32 count = *reinterpret_cast<const s32*>(pawn + 0x1948);
    const s32 in_use = *reinterpret_cast<const s32*>(pawn + 0x19a0); // EquippedItemIndex
    // Where the places are now, and the chest's heading in the game.
    using Places = Core::Vr::FullVr::BodyPlaces;
    const Core::Vr::FullVr::Body place_body =
        Places::From(g_map.head, g_map.head_rot,
                     Core::Vr::FullVr::HeadYaw(g_map.head_rot) + g_body_turn.load(),
                     g_gun_right.load());
    const auto w0 = ToWorld(g_map.head);
    const auto w1 = ToWorld(Core::Vr::FullVr::Plus(g_map.head, place_body.forward));
    if (!w0 || !w1) {
        return;
    }
    const float yaw = std::atan2(w1->y - w0->y, w1->x - w0->x);
    const Core::Vr::Quat level{0.0f, 0.0f, std::sin(yaw * 0.5f), std::cos(yaw * 0.5f)};
    static u32 logged = 0;
    const bool log_now = (logged++ % 600) == 0;
    for (s32 slot = 0; slot < 2; ++slot) {
        SlotPiece& s = slots[slot];
        const u64 item = items >= 0x1000000000ULL && slot < count && Readable(items, 0x10)
                             ? reinterpret_cast<const u64*>(items)[slot]
                             : 0;
        const u64 item_class = item >= 0x1000000000ULL && Readable(item, 0x18)
                                   ? *reinterpret_cast<const u64*>(item + 0x10)
                                   : 0;
        if (item_class != s.item_class) {
            if (s.item_class != 0) {
                LOG_INFO(Lib_Move, "Equipment on the body: slot {} {}", slot,
                         item_class == 0 ? "is empty now: its piece is gone" : "holds something else");
            }
            Pieces::Destroy(s.piece);
            Pieces::Destroy(s.detonator);
            s = SlotPiece{.item_class = item_class};
        }
        {
            // The detonator: at the slot's place while its C4 waits, in the hand that took it.
            const bool waits = game.in_match && game.detonator_slot == slot;
            if (waits && s.detonator.at == 0 && !s.detonator_failed) {
                // (The game has no detonator model: a mobile phone of its props stands for it.)
                const u64 phone = reinterpret_cast<Pieces::LoadFn>(0x8007ef0a0ULL)(
                    0, 0, DetonatorMesh, nullptr, 0, 0, true);
                s.detonator_model = phone >= 0x1000000000ULL;
                s.detonator = Pieces::Make(world, pawn, false, phone, "detonator");
                s.detonator_failed = s.detonator.at == 0;
                LOG_INFO(Lib_Move, "Equipment on the body: slot {}'s C4 waits: its detonator {}",
                         slot,
                         s.detonator_failed  ? "could not be shown"
                         : s.detonator_model ? "(a phone) is shown at the place"
                                             : "(a white block: the phone did not load) is shown");
            }
            if (waits && s.detonator.at != 0) {
                // In a hand it lies in the palm and turns with the hand; else it stands against
                // the chest at the slot's place, its keypad outward.
                const bool in_hand = g_detonator_slot.load() == slot;
                const PalmHold hold =
                    s.detonator_model ? (in_hand ? DetonatorInHand : DetonatorOnChest)
                                      : DetonatorBlock;
                std::optional<WorldPlace> w;
                Core::Vr::Vec3 spot = place_body.At(Places::Slots[slot]);
                if (in_hand) {
                    w = InThePalm(body, g_detonator_gun_hand.load(), hold);
                    auto& runtime = Core::Vr::Runtime::Instance();
                    if (const auto gun_hand = runtime.GetFreeGunHand();
                        g_detonator_gun_hand.load() && gun_hand.tracked) {
                        spot = gun_hand.pose.position;
                    } else if (const auto hand = runtime.GetOffHand();
                               !g_detonator_gun_hand.load() && hand.tracked) {
                        spot = hand.pose.position;
                    }
                }
                if (!w) {
                    w = Upright(level, spot, hold);
                }
                if (w) {
                    Pieces::Place(s.detonator, w->rot, w->pos, w->size);
                }
                static bool told_hand = false;
                if (in_hand != told_hand && w) {
                    told_hand = in_hand;
                    LOG_INFO(Lib_Move, "Equipment on the body: the detonator is {} ({:.0f} {:.0f} "
                                       "{:.0f} in the game)",
                             in_hand ? fmt::format("in the {} hand", g_detonator_gun_hand.load()
                                                                         ? "gun"
                                                                         : "free")
                                     : std::string{"on the chest"},
                             w->pos.x, w->pos.y, w->pos.z);
                }
            }
            if (s.detonator.at != 0 && waits != s.detonator_shown) {
                Pieces::Show(s.detonator, waits);
                s.detonator_shown = waits;
            }
        }
        if (item_class == 0) {
            continue;
        }
        const s32 uses = reinterpret_cast<Pieces::CountFn>(0x80381d210ULL)(pawn, slot);
        // Let go, the item is still on its way out of the hand for a moment (the game throws it
        // about half a second later, and only then counts it used).
        const bool held = g_equipment_slot.load() == slot;
        if (held) {
            s.let_go_at = RackNowMs();
        }
        const bool in_hand = held || RackNowMs() - s.let_go_at < 1000 ||
                             (game.previewing && in_use == slot) || game.detonator_slot == slot;
        // Shown only while an empty hand is in its place, where a squeeze takes it: the player sees
        // which item it is, and nothing floats under the chin the rest of the time (live, 23 Dec).
        const auto in_place = [&](const auto& hand, float radius) {
            return hand.tracked && Places::SlotAt(hand.pose.position, place_body,
                                                  s.shown ? slot : -1, radius) == slot;
        };
        auto& hands = Core::Vr::Runtime::Instance();
        const bool reached =
            in_place(hands.GetFreeGunHand(), Places::SlotRadius) ||
            (!FreeHandOnFrontGrip() && in_place(hands.GetOffHand(), Places::FreeHandSlotRadius));
        const bool want = game.in_match && uses > 0 && !(slot == 0 && game.underbarrel) &&
                          !in_hand && reached;
        if (want && s.piece.at == 0 && !s.failed) {
            const u64 name = Pieces::ClassName(item);
            const EquipmentModel* model = nullptr;
            for (const EquipmentModel& m : EquipmentModels) {
                if (Pieces::Name(m.item) == name) {
                    model = &m;
                }
            }
            u64 mesh = 0;
            if (model != nullptr) {
                mesh = reinterpret_cast<Pieces::LoadFn>(0x8007ef0a0ULL)(0, 0, model->mesh, nullptr,
                                                                        0, 0, true);
            }
            s.scale = model != nullptr ? std::min(1.0f, EquipmentFit / model->radius) : 0.06f;
            s.piece = Pieces::Make(world, pawn, false, mesh, "equipment piece");
            s.failed = s.piece.at == 0;
            LOG_INFO(Lib_Move,
                     "Equipment on the body: slot {} holds {:#x} (class name {:#x}), {} uses: {}",
                     slot, item, name, uses,
                     s.failed                    ? "no piece made"
                     : mesh >= 0x1000000000ULL   ? "its model, shown at its place"
                     : model != nullptr          ? "its model did not load: a white block"
                                                 : "no model known: a white block");
        }
        if (s.piece.at == 0) {
            continue;
        }
        // (3 cm out from the place's middle: the game's chest is about 10 cm in front of its
        // spine there, bench 21 Dec.)
        const Core::Vr::Vec3 local{Places::Slots[slot].x, Places::Slots[slot].y,
                                   Places::Slots[slot].z + 0.03f};
        const auto at = ToWorld(place_body.At(local));
        if (!at) {
            continue;
        }
        Pieces::Place(s.piece, level, *at, {s.scale, s.scale, s.scale});
        if (!s.fixed) {
            Pieces::Fix(s.piece, body);
            Pieces::Place(s.piece, level, *at, {s.scale, s.scale, s.scale});
            s.fixed = true;
        }
        if (want != s.shown) {
            Pieces::Show(s.piece, want);
            s.shown = want;
            LOG_INFO(Lib_Move, "Equipment on the body: slot {} {} ({} uses{})", slot,
                     want ? "shown" : "hidden", uses, in_hand ? ", in a hand" : "");
        }
        if (log_now && want) {
            LOG_INFO(Lib_Move, "Equipment on the body: slot {} at ({:.0f} {:.0f} {:.0f}) in the game",
                     slot, at->x, at->y, at->z);
        }
    }
    if (log_now) {
        // Where the game's own chest is against the places (measured on the body's bones, in the
        // chest's way: to the gun hand's side, up, forward, cm from the base of the neck we take).
        using SocketFn = void(PS4_SYSV_ABI*)(float*, u64, u64, u32);
        static const u64 bones[3]{Pieces::Name(u"c_neck_a_ue"), Pieces::Name(u"c_chest_ue"),
                                  Pieces::Name(u"c_torso_c_ue")};
        const u64 fn = Readable(body, 8) ? *reinterpret_cast<const u64*>(
                                               *reinterpret_cast<const u64*>(body) + 0x3f8)
                                         : 0;
        std::string at;
        for (const u64 bone : bones) {
            alignas(16) float xf[12]{};
            if (InTitleCode(fn)) {
                reinterpret_cast<SocketFn>(fn)(xf, body, bone, 0);
            }
            if (const auto t = ToTracker({xf[4], xf[5], xf[6]})) {
                const Core::Vr::Vec3 d = Core::Vr::FullVr::Minus(*t, place_body.neck);
                at += fmt::format(" ({:.0f} {:.0f} {:.0f})",
                                  Core::Vr::FullVr::Dot(d, place_body.side) * 100.0f, d.y * 100.0f,
                                  Core::Vr::FullVr::Dot(d, place_body.forward) * 100.0f);
            }
        }
        LOG_INFO(Lib_Move, "Equipment on the body: the game's neck, chest, upper belly at{}; the "
                           "places at (+-17 -8 16), the models 3 cm further out",
                 at);
    }
}

// ---- The game's own sounds for what the hands do to the gun (21 Dec, G: "use the original
// sounds, they are in the game") ----
// The game posts them from the gun's reload animations (its RightHandWeaponAnimData and
// LeftHandWeaponAnimData: ReloadAnim, ReloadFromEmptyAnim, a shotgun's ReloadLoopAnim and
// ReloadOutroAnim). Each holds the Wwise plugin's AnimNotify_AkEvent notifies, one per action
// (Event, the AkAudioEvent; Attach Name, root_ue). One is played the game's way: its own Notify
// (UAnimNotify::Notify, vt+0x240 = 0x1b5e1c0), which runs the blueprint's Received_Notify:
// GetAkComponent on the gun's mesh, then PostAkEvent. None of these is replicated (the 1.83
// reflection records give PostAkEvent, GetAkComponent and Received_Notify no net flags): only this
// player hears it, as with the game's own reload.
namespace GunSounds {

using Core::Vr::GunSound;

static std::atomic<u32> g_wanted{0};
static std::atomic<s64> g_wanted_ms{0};
static constexpr u64 NotifyFn = 0x801b5e1c0ULL;

// A name's text (FName: index, number) from the game's name table (GNames, the pointer at
// 0x5698040: chunks of 0x4000 entries; an entry's +0 has bit 0 set for wide text, its text at
// +0x10; read as FName::ToString 0x5d92c0 does).
static std::string NameText(u64 name) {
    const s32 index = static_cast<s32>(name & 0xffffffffULL);
    const u32 number = static_cast<u32>(name >> 32);
    if (index < 0 || index >= 0x200000 || !Readable(0x805698040ULL, 8)) {
        return {};
    }
    const u64 table = *reinterpret_cast<const u64*>(0x805698040ULL);
    const u64 chunk_at = table + static_cast<u64>(index >> 14) * 8;
    if (table < 0x10000 || !Readable(chunk_at, 8)) {
        return {};
    }
    const u64 chunk = *reinterpret_cast<const u64*>(chunk_at);
    const u64 entry_at = chunk + static_cast<u64>(index & 0x3fff) * 8;
    if (chunk < 0x10000 || !Readable(entry_at, 8)) {
        return {};
    }
    const u64 entry = *reinterpret_cast<const u64*>(entry_at);
    if (entry < 0x10000 || !Readable(entry, 0x12)) {
        return {};
    }
    const bool wide = (*reinterpret_cast<const u32*>(entry) & 1) != 0;
    const u64 width = wide ? 2 : 1;
    std::string text;
    for (u64 i = 0; i < 128 && Readable(entry + 0x10 + i * width, width); ++i) {
        const u32 c = wide ? *reinterpret_cast<const u16*>(entry + 0x10 + i * 2)
                           : *reinterpret_cast<const u8*>(entry + 0x10 + i);
        if (c == 0) {
            break;
        }
        text += c < 0x80 ? static_cast<char>(c) : '?';
    }
    if (number != 0) {
        text += fmt::format("_{}", number - 1);
    }
    return text;
}

static std::string ObjectName(u64 object) {
    return object >= 0x1000000000ULL && Readable(object, 0x20)
               ? NameText(*reinterpret_cast<const u64*>(object + 0x18))
               : std::string{"?"};
}

// A property of a class or struct, or of one it derives from (SuperStruct +0x30), by name; 0 when
// there is none or it is not of the type named.
static u64 FindProperty(u64 owner, const char16_t* name, u64 type) {
    const u64 wanted = Pieces::Name(name);
    for (u64 s = owner; s >= 0x1000000000ULL && Readable(s, 0x38);
         s = *reinterpret_cast<const u64*>(s + 0x30)) {
        const u64 prop =
            reinterpret_cast<Pieces::FindFast>(0x8007e89e0ULL)(0, s, wanted, false, false, 0, 0);
        if (prop >= 0x1000000000ULL && Readable(prop, 0x78)) {
            return Pieces::ClassName(prop) == type ? prop : 0;
        }
    }
    return 0;
}
static u32 OffsetOf(u64 prop) {
    return prop != 0 ? *reinterpret_cast<const u32*>(prop + 0x44) : 0;
}
// What a struct or array property holds (UStructProperty::Struct, UArrayProperty::Inner: +0x70).
static u64 Held(u64 prop) {
    return prop != 0 ? *reinterpret_cast<const u64*>(prop + 0x70) : 0;
}

struct Types {
    u64 object = Pieces::Name(u"ObjectProperty");
    u64 structure = Pieces::Name(u"StructProperty");
    u64 array = Pieces::Name(u"ArrayProperty");
    u64 number = Pieces::Name(u"FloatProperty");
    u64 script_struct = Pieces::Name(u"ScriptStruct");
    u64 ak_notify = Pieces::Name(u"AnimNotify_AkEvent_C");
    u64 ak_event = Pieces::Name(u"AkAudioEvent");
};
static const Types& Type() {
    static const Types types;
    return types;
}

struct Sound {
    Kept notify{};
    u64 anim{};
    std::string event;
    std::string anim_name;
    float at{};
};
struct GunSet {
    Kept gun{};
    std::string gun_name;
    std::array<std::optional<Sound>, 4> sounds{};
    std::string missing; // why nothing was found, if so
};

// The notifies of an animation (AnimSequenceBase Notifies +0x78, FAnimNotifyEvent 0xa8 bytes:
// Notify +0x48, LinkValue +0x24 in the 1.83 records; looked up by name and checked).
struct Notifies {
    u32 list{};
    u32 size{};
    u32 notify{};
    u32 at{};
    bool known{};
};
static const Notifies& NotifiesLayout(u64 anim) {
    static Notifies layout;
    static bool looked = false;
    if (looked || anim < 0x1000000000ULL || !Readable(anim, 0x20)) {
        return layout;
    }
    looked = true;
    const Types& t = Type();
    const u64 list = FindProperty(*reinterpret_cast<const u64*>(anim + 0x10), u"Notifies", t.array);
    const u64 inner = Held(list);
    const u64 event = inner >= 0x1000000000ULL && Readable(inner, 0x78) &&
                              Pieces::ClassName(inner) == t.structure
                          ? Held(inner)
                          : 0;
    if (event >= 0x1000000000ULL && Pieces::ClassName(event) == t.script_struct) {
        layout.list = OffsetOf(list);
        layout.size = *reinterpret_cast<const u32*>(inner + 0x34);
        layout.notify = OffsetOf(FindProperty(event, u"Notify", t.object));
        layout.at = OffsetOf(FindProperty(event, u"LinkValue", t.number));
        layout.known = layout.list != 0 && layout.size >= 0x50 && layout.size <= 0x200 &&
                       layout.notify != 0 && layout.notify + 8 <= layout.size &&
                       layout.at + 4 <= layout.size;
    }
    LOG_INFO(Lib_Move,
             "Gun sounds: animation notifies {} (list +{:#x}, {:#x} bytes each, notify +{:#x}, "
             "time +{:#x})",
             layout.known ? "found" : "not found", layout.list, layout.size, layout.notify,
             layout.at);
    return layout;
}

struct NotifyAt {
    u64 notify{};
    u64 anim{};
};

// The gun's reload animations, its gun hand's first, each once.
static std::vector<u64> ReloadAnims(u64 gun) {
    const Types& t = Type();
    const u64 cls = *reinterpret_cast<const u64*>(gun + 0x10);
    std::vector<u64> anims;
    const auto add = [&](u64 anim) {
        if (anim >= 0x1000000000ULL && Readable(anim, 0x20) &&
            std::find(anims.begin(), anims.end(), anim) == anims.end()) {
            anims.push_back(anim);
        }
    };
    const std::array<const char16_t*, 2> sides =
        GunHandRight() ? std::array{u"RightHandWeaponAnimData", u"LeftHandWeaponAnimData"}
                       : std::array{u"LeftHandWeaponAnimData", u"RightHandWeaponAnimData"};
    for (const char16_t* side : sides) {
        const u64 prop = FindProperty(cls, side, t.structure);
        const u64 data = Held(prop);
        if (data < 0x1000000000ULL || Pieces::ClassName(data) != t.script_struct) {
            continue;
        }
        const u64 base = gun + OffsetOf(prop);
        const auto object = [&](const char16_t* name) {
            const u64 p = FindProperty(data, name, t.object);
            return p != 0 && Readable(base + OffsetOf(p), 8)
                       ? *reinterpret_cast<const u64*>(base + OffsetOf(p))
                       : 0;
        };
        add(object(u"ReloadAnim"));
        add(object(u"ReloadFromEmptyAnim"));
        if (const u64 loops = FindProperty(data, u"ReloadLoopAnim", t.array);
            loops != 0 && Readable(base + OffsetOf(loops), 0x10)) {
            const u64 list = *reinterpret_cast<const u64*>(base + OffsetOf(loops));
            const s32 count = *reinterpret_cast<const s32*>(base + OffsetOf(loops) + 8);
            for (s32 i = 0; i < count && i < 8 && Readable(list + i * 8, 8); ++i) {
                add(reinterpret_cast<const u64*>(list)[i]);
            }
        }
        add(object(u"ReloadOutroAnim"));
    }
    return anims;
}

static GunSet Resolve(u64 gun) {
    GunSet set;
    set.gun = Keep(gun);
    set.gun_name = ObjectName(*reinterpret_cast<const u64*>(gun + 0x10));
    const Types& t = Type();
    const std::vector<u64> anims = ReloadAnims(gun);
    if (anims.empty()) {
        set.missing = "no reload animation found on the gun";
        return set;
    }
    const Notifies& layout = NotifiesLayout(anims.front());
    if (!layout.known) {
        set.missing = "the animations' notifies were not found";
        return set;
    }
    std::deque<std::string> names; // (a deque: the views into it stay put)
    Core::Vr::GunSoundChoice<NotifyAt> choice;
    u64 event_class = 0;
    u32 event_at = 0;
    int events = 0;
    for (const u64 anim : anims) {
        std::vector<Core::Vr::ReloadEvent<NotifyAt>> found;
        if (!Readable(anim + layout.list, 0x10)) {
            continue;
        }
        const u64 list = *reinterpret_cast<const u64*>(anim + layout.list);
        const s32 count = *reinterpret_cast<const s32*>(anim + layout.list + 8);
        for (s32 i = 0; i < count && i < 64; ++i) {
            const u64 entry = list + static_cast<u64>(i) * layout.size;
            if (!Readable(entry, layout.size)) {
                break;
            }
            const u64 notify = *reinterpret_cast<const u64*>(entry + layout.notify);
            if (notify < 0x1000000000ULL || Pieces::ClassName(notify) != t.ak_notify) {
                continue;
            }
            const u64 cls = *reinterpret_cast<const u64*>(notify + 0x10);
            if (cls != event_class) {
                event_class = cls;
                event_at = OffsetOf(FindProperty(cls, u"Event", t.object));
            }
            const u64 event = event_at != 0 && Readable(notify + event_at, 8)
                                  ? *reinterpret_cast<const u64*>(notify + event_at)
                                  : 0;
            if (event < 0x1000000000ULL || Pieces::ClassName(event) != t.ak_event) {
                continue;
            }
            names.push_back(ObjectName(event));
            found.push_back({*reinterpret_cast<const float*>(entry + layout.at), names.back(),
                             NotifyAt{notify, anim}});
            ++events;
        }
        choice.Offer(std::move(found));
    }
    for (u32 s = 0; s < static_cast<u32>(GunSound::Count); ++s) {
        if (const auto pick = choice.Of(static_cast<GunSound>(s))) {
            set.sounds[s] = Sound{Keep(pick->handle.notify), pick->handle.anim,
                                  std::string{pick->name}, ObjectName(pick->handle.anim),
                                  pick->at};
        }
    }
    if (events == 0) {
        set.missing = fmt::format("no sound events in its {} reload animations", anims.size());
    }
    std::string told;
    for (u32 s = 0; s < static_cast<u32>(GunSound::Count); ++s) {
        const auto& sound = set.sounds[s];
        told += fmt::format("; {}: {}", Core::Vr::GunSoundNames[s],
                            sound ? fmt::format("{} ({} at {:.2f} s)", sound->event,
                                                sound->anim_name, sound->at)
                                  : std::string{"none"});
    }
    LOG_INFO(Lib_Move, "Gun sounds: {} {:#x}, {} reload animations, {} sound events{}",
             set.gun_name, gun, anims.size(), events, told);
    return set;
}

static const GunSet* Of(u64 gun) {
    static std::array<GunSet, 4> sets{};
    static size_t next = 0;
    for (GunSet& set : sets) {
        if (set.gun.at == gun) {
            if (StillThere(set.gun)) {
                return &set;
            }
            set = {};
        }
    }
    GunSet& set = sets[next++ % sets.size()];
    set = Resolve(gun);
    return &set;
}

static void Fallback(GunSound sound, const std::string& gun, std::string_view why) {
    using Core::Vr::Cue;
    static constexpr std::array<Cue, 4> Cues{Cue::Count, Cue::MagazineSeated, Cue::HandleBack,
                                             Cue::HandleForward};
    const Cue cue = Cues[static_cast<u32>(sound)];
    LOG_INFO(Lib_Move, "Gun sounds: {}: {} ({}): {}",
             Core::Vr::GunSoundNames[static_cast<u32>(sound)], why, gun,
             cue != Cue::Count ? "the synthesised click instead" : "no sound");
    if (cue != Cue::Count) {
        Core::Vr::Cues::Play(cue);
    }
}

static void Play(const GunSet& set, u64 gun, GunSound sound) {
    const auto& found = set.sounds[static_cast<u32>(sound)];
    if (!found) {
        Fallback(sound, set.gun_name,
                 set.missing.empty() ? "the gun's reload has no sound for it" : set.missing);
        return;
    }
    const u64 mesh = Readable(gun + 0x3c8, 8) ? *reinterpret_cast<const u64*>(gun + 0x3c8) : 0;
    if (!StillThere(found->notify) || !Readable(found->anim, 0x20)) {
        Fallback(sound, set.gun_name, "its notify is gone");
        return;
    }
    if (mesh < 0x1000000000ULL || !Readable(mesh, 0x20) ||
        !InTitleData(*reinterpret_cast<const u64*>(mesh))) {
        Fallback(sound, set.gun_name, "the gun's mesh was not found");
        return;
    }
    const u64 vt = *reinterpret_cast<const u64*>(found->notify.at);
    const u64 fn = InTitleData(vt) && Readable(vt + 0x240, 8)
                       ? *reinterpret_cast<const u64*>(vt + 0x240)
                       : 0;
    if (fn != NotifyFn) {
        Fallback(sound, set.gun_name,
                 fmt::format("its notify's Notify is {:#x}, not {:#x}", fn, NotifyFn));
        return;
    }
    using Notify = void(PS4_SYSV_ABI*)(u64, u64, u64);
    reinterpret_cast<Notify>(fn)(found->notify.at, mesh, found->anim);
    LOG_INFO(Lib_Move, "Gun sounds: {}: the game's {} posted ({}, from its {} at {:.2f} s, on mesh "
                       "{:#x})",
             Core::Vr::GunSoundNames[static_cast<u32>(sound)], found->event, set.gun_name,
             found->anim_name, found->at, mesh);
}

// On the game's thread, with the gun in the hands (0: none found).
static void Tend(u64 gun) {
    const u32 wanted = g_wanted.exchange(0);
    if (wanted == 0) {
        return;
    }
    const s64 late = RackNowMs() - g_wanted_ms.load();
    for (u32 s = 0; s < static_cast<u32>(GunSound::Count); ++s) {
        if ((wanted & (1u << s)) == 0) {
            continue;
        }
        const auto sound = static_cast<GunSound>(s);
        if (late > 500) {
            LOG_INFO(Lib_Move, "Gun sounds: {}: {} ms late, not played",
                     Core::Vr::GunSoundNames[s], late);
        } else if (gun < 0x1000000000ULL || !Readable(gun, 0x3d0) ||
                   !InTitleData(*reinterpret_cast<const u64*>(gun))) {
            Fallback(sound, "?", "no gun in the hands found");
        } else {
            Play(*Of(gun), gun, sound);
        }
    }
}

} // namespace GunSounds

// The pause menu is open over the match: the player controller's bPaused (AFWPlayerController,
// next to its PauseMenuClass and PauseMenu in the 1.83 records; TogglePauseMenu sets it), found
// by name once per controller class.
static bool PauseMenuOpen(u64 controller) {
    static u64 for_class = 0;
    static u32 at = 0;
    static u8 mask = 0;
    if (controller < 0x1000000000ULL || !Readable(controller, 0x20)) {
        return false;
    }
    const u64 cls = *reinterpret_cast<const u64*>(controller + 0x10);
    if (cls != for_class) {
        for_class = cls;
        const u64 prop = GunSounds::FindProperty(cls, u"bPaused", Pieces::Name(u"BoolProperty"));
        at = prop != 0 ? GunSounds::OffsetOf(prop) + *reinterpret_cast<const u8*>(prop + 0x71) : 0;
        mask = prop != 0 ? *reinterpret_cast<const u8*>(prop + 0x73) : 0;
        LOG_INFO(Lib_Move, "VR mode: the pause menu's switch (bPaused) is {} (+{:#x}, mask {:#x})",
                 mask != 0 ? "found" : "not found: the menu keeps the mode's controls", at, mask);
    }
    return mask != 0 && Readable(controller + at, 1) &&
           (*reinterpret_cast<const u8*>(controller + at) & mask) != 0;
}

// A gun that loads shells (the pump shotguns: its reload's sound is a shell going in) gives the
// hand a "magazine" with no model of its own, and the spare ones at the hip have none either: the
// player saw nothing on the body or in the hand (live, 22 Dec: "I do not see the shells on me and
// cannot take them from anywhere"). Shells are shown instead: the game's own 12 gauge shell (the
// case a KSG12 ejects), a row of them at the free hand's hip while there are spares, one in the free
// hand while it carries one. The game fills the gun from the one shell.
static constexpr const char16_t* ShellMesh =
    u"/Game/Main/Art/Weapons/ShotGun/KSG12_01/Case_01/Meshes/"
    u"SM_ShotGun_KSG12_01_Case_01.SM_ShotGun_KSG12_01_Case_01";
static constexpr Core::Vr::Vec3 ShellMiddle{0.0f, 0.01f, 0.0f};
static constexpr PalmHold ShellInPalm{0.0f, 0.0f, 90.0f, {-3.0f, 0.5f, 6.5f}, 1.4f, ShellMiddle};
// The first shell of the row at the hip, upright; the others follow it toward the back, 2 apart
// per spare magazine the game has (up to 6).
static constexpr PalmHold ShellsAtHip{0.0f, 0.0f, 90.0f, {9.0f, 0.0f, 3.0f}, 2.2f, ShellMiddle};
static constexpr float ShellGap = 5.5f;
static constexpr int HipShells = 6;

static void ShellInHand(u64 world, u64 pawn, u64 body) {
    using CallInt = s32(PS4_SYSV_ABI*)(u64);
    static u64 done_world = 0;
    static u32 done_gen = 0;
    static Kept shell{};
    static std::array<Kept, HipShells> row{};
    static std::array<bool, HipShells> row_shown{};
    static u64 mesh = 0;
    static bool loaded = false, failed = false, shown = false;
    static int told_row = -1;
    if (world != done_world || done_gen != g_world_gen) {
        done_world = world;
        done_gen = g_world_gen;
        shell = {};
        row = {};
        row_shown = {};
        mesh = 0;
        loaded = failed = shown = false;
        told_row = -1;
    }
    g_shell_middle.reset();
    const u64 gun = g_held_gun_ptr;
    bool tube = false;
    s32 rounds = 0, pool = 0;
    if (gun >= 0x1000000000ULL && Readable(gun, 0x500) &&
        InTitleData(*reinterpret_cast<const u64*>(gun))) {
        const auto& in = GunSounds::Of(gun)->sounds[static_cast<u32>(Core::Vr::GunSound::MagazineIn)];
        tube = in && in->event.find("Shell") != std::string::npos;
        const u64 vt = *reinterpret_cast<const u64*>(gun);
        const u64 rounds_fn = *reinterpret_cast<const u64*>(vt + 0xac0);
        const u64 pool_fn = *reinterpret_cast<const u64*>(vt + 0xa78);
        if (tube && InTitleCode(rounds_fn) && InTitleCode(pool_fn)) {
            rounds = reinterpret_cast<CallInt>(rounds_fn)(gun);
            pool = reinterpret_cast<CallInt>(pool_fn)(gun);
        }
    }
    g_tube_gun.store(tube);
    const bool unracked = g_unracked_mag != 0 && gun == g_unracked_gun;
    const bool wanted = tube && !unracked && pool > 0 && rounds < g_mag_capacity;
    if (g_shells_wanted.exchange(wanted) != wanted) {
        LOG_INFO(Lib_Move, "Free arm: the shotgun {} ({} of {} rounds, {} spare)",
                 wanted ? "takes shells from the hip" : "takes no shell now", rounds,
                 g_mag_capacity, pool);
    }
    if (!tube && shell.at == 0 && told_row <= 0) {
        return;
    }
    if (!loaded && tube) {
        loaded = true;
        mesh = reinterpret_cast<Pieces::LoadFn>(0x8007ef0a0ULL)(0, 0, ShellMesh, nullptr, 0, 0,
                                                                true);
        LOG_INFO(Lib_Move, "Free arm: shells for the shotgun: {}",
                 mesh >= 0x1000000000ULL ? "the game's 12 gauge shell"
                                         : "white blocks (the shell did not load)");
    }
    const PalmHold palm = mesh != 0 ? ShellInPalm : DetonatorBlock;

    // In the free hand while it carries one.
    const u64 mag = g_hand_mag;
    const u64 root = tube && mag >= 0x1000000000ULL && Readable(mag, 0x160)
                         ? *reinterpret_cast<const u64*>(mag + 0x158)
                         : 0;
    const bool want = root >= 0x1000000000ULL && Readable(root, 0x1b0);
    if (want && shell.at == 0 && !failed) {
        shell = Pieces::Make(world, pawn, false, mesh, "shell in the hand");
        failed = shell.at == 0;
    }
    if (want && shell.at != 0) {
        if (const auto w = InThePalm(body, false, palm)) {
            Pieces::Place(shell, w->rot, w->pos, w->size);
            g_shell_middle = Core::Vr::FullVr::Plus(
                w->pos, Core::Vr::Rotate(w->rot, Core::Vr::FullVr::Times(palm.middle, palm.scale)));
        }
    }
    if (shell.at != 0 && want != shown) {
        Pieces::Show(shell, want);
        shown = want;
    }

    // At the hip: two for each spare magazine.
    int count = 0;
    if (tube && g_map.ok) {
        count = std::clamp((pool + g_mag_capacity - 1) / g_mag_capacity, 0, 3) * 2;
    }
    using Places = Core::Vr::FullVr::BodyPlaces;
    const Core::Vr::FullVr::Body place_body = Places::From(
        g_map.head, g_map.head_rot, Core::Vr::FullVr::HeadYaw(g_map.head_rot) + g_body_turn.load(),
        g_gun_right.load());
    const auto w0 = ToWorld(g_map.head);
    const auto w1 = ToWorld(Core::Vr::FullVr::Plus(g_map.head, place_body.forward));
    std::optional<Core::Vr::Quat> level;
    if (w0 && w1) {
        const float yaw = std::atan2(w1->y - w0->y, w1->x - w0->x);
        level = Core::Vr::Quat{0.0f, 0.0f, std::sin(yaw * 0.5f), std::cos(yaw * 0.5f)};
    }
    const PalmHold hip = mesh != 0 ? ShellsAtHip : DetonatorBlock;
    for (int i = 0; i < HipShells; ++i) {
        const bool show = i < count && level.has_value();
        if (show && row[i].at == 0 && !failed) {
            row[i] = Pieces::Make(world, pawn, false, mesh, "shell at the hip");
            failed = row[i].at == 0;
        }
        if (row[i].at == 0) {
            continue;
        }
        if (show) {
            PalmHold at = hip;
            at.shift.x -= ShellGap * static_cast<float>(i);
            if (const auto w = Upright(*level, place_body.At(Places::Magazines), at)) {
                Pieces::Place(row[i], w->rot, w->pos, w->size);
            }
        }
        if (row_shown[i] != show) {
            Pieces::Show(row[i], show);
            row_shown[i] = show;
        }
    }
    if (count != told_row) {
        told_row = count;
        LOG_INFO(Lib_Move, "Free arm: {} shell(s) shown at the hip", count);
    }
}

// How fast the character walks and what the game allows it (live, 21 Dec: "I walk very slowly"
// with the stick pushed all the way): told every two seconds while it moves, from the character's
// movement component and the speed rules found by name (0 or -1: not found).
static void LogWalking(u64 pawn) {
    static u64 for_class = 0;
    static u32 comp_at = 0, velocity_at = 0, max_at = 0, crouched_at = 0;
    static u32 pawn_floats[4]{};
    static u32 sprint_at = 0;
    static u8 sprint_mask = 0;
    static constexpr std::array<const char16_t*, 4> Floats{
        u"MoveSpeedMultiplier", u"MovementSpeedMultiplier", u"PawnMaxWalkSpeed",
        u"PawnMaxCrouchWalkSpeed"};
    static s64 told_ms = 0;
    const s64 now = RackNowMs();
    if (now - told_ms < 2000 || pawn < 0x1000000000ULL || !Readable(pawn, 0x20)) {
        return;
    }
    const u64 cls = *reinterpret_cast<const u64*>(pawn + 0x10);
    if (cls != for_class) {
        for_class = cls;
        const u64 number = Pieces::Name(u"FloatProperty");
        comp_at = GunSounds::OffsetOf(
            GunSounds::FindProperty(cls, u"CharacterMovement", Pieces::Name(u"ObjectProperty")));
        velocity_at = max_at = crouched_at = 0;
        const u64 comp = comp_at != 0 ? *reinterpret_cast<const u64*>(pawn + comp_at) : 0;
        if (comp >= 0x1000000000ULL && Readable(comp, 0x20)) {
            const u64 comp_cls = *reinterpret_cast<const u64*>(comp + 0x10);
            velocity_at = GunSounds::OffsetOf(
                GunSounds::FindProperty(comp_cls, u"Velocity", Pieces::Name(u"StructProperty")));
            max_at = GunSounds::OffsetOf(GunSounds::FindProperty(comp_cls, u"MaxWalkSpeed", number));
            crouched_at = GunSounds::OffsetOf(
                GunSounds::FindProperty(comp_cls, u"MaxWalkSpeedCrouched", number));
        }
        for (size_t i = 0; i < Floats.size(); ++i) {
            pawn_floats[i] = GunSounds::OffsetOf(GunSounds::FindProperty(cls, Floats[i], number));
        }
        const u64 sprint = GunSounds::FindProperty(cls, u"bSprinting", Pieces::Name(u"BoolProperty"));
        sprint_at = sprint != 0
                        ? GunSounds::OffsetOf(sprint) + *reinterpret_cast<const u8*>(sprint + 0x71)
                        : 0;
        sprint_mask = sprint != 0 ? *reinterpret_cast<const u8*>(sprint + 0x73) : 0;
    }
    const u64 comp = comp_at != 0 && Readable(pawn + comp_at, 8)
                         ? *reinterpret_cast<const u64*>(pawn + comp_at)
                         : 0;
    if (comp < 0x1000000000ULL || velocity_at == 0 || !Readable(comp + velocity_at, 12)) {
        return;
    }
    const float* v = reinterpret_cast<const float*>(comp + velocity_at);
    const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1]);
    if (!(speed > 10.0f)) {
        return;
    }
    told_ms = now;
    float off = 0.0f;
    if (const u64 root = Readable(pawn, 0x160) ? *reinterpret_cast<const u64*>(pawn + 0x158) : 0;
        root >= 0x1000000000ULL && Readable(root, 0x1b0)) {
        const Core::Vr::Vec3 ahead = Core::Vr::Rotate(ReadWorld(root).rot, {1.0f, 0.0f, 0.0f});
        off = (std::atan2(v[1], v[0]) - std::atan2(ahead.y, ahead.x)) * 57.29578f;
        off -= 360.0f * std::round(off / 360.0f);
    }
    const auto number = [](u64 base, u32 at) {
        return at != 0 && Readable(base + at, 4) ? *reinterpret_cast<const float*>(base + at)
                                                 : -1.0f;
    };
    const int sprinting = sprint_mask != 0 && Readable(pawn + sprint_at, 1)
                              ? (*reinterpret_cast<const u8*>(pawn + sprint_at) & sprint_mask) != 0
                              : -1;
    LOG_INFO(Lib_Move,
             "VR mode: walking at {:.0f} cm/s (max walk {:.0f}, crouched {:.0f}; the character's "
             "multipliers {:.2f} {:.2f}, its max walk {:.0f}, crouch walk {:.0f}; sprinting {}; "
             "head at {:.0f} cm; gun arm free {:.0f}%; moving {:.0f} degrees off the way the "
             "character faces)",
             speed, number(comp, max_at), number(comp, crouched_at), number(pawn, pawn_floats[0]),
             number(pawn, pawn_floats[1]), number(pawn, pawn_floats[2]),
             number(pawn, pawn_floats[3]), sprinting, g_game_head_z.load(),
             g_arm_free.load() * 100.0f, off);
}

void PlayGunSound(Core::Vr::GunSound sound) {
    GunSounds::g_wanted_ms.store(RackNowMs());
    GunSounds::g_wanted.fetch_or(1u << static_cast<u32>(sound));
}

// The free left arm reaches as far on every body: a female body's arms are shorter (the
// character's DefaultMeshArmLength, found by name: 58 on the male body, 56 on the female one), so
// away from the front grip the arm is stretched by FullVr::ArmReach. The property is found once in
// the character's class or the classes it comes from; its value is read every frame.
static void TendArmReach(u64 pawn) {
    static u64 told_for = 0;
    static u32 offset = 0;
    if (pawn < 0x1000000000ULL || !Readable(pawn, 0x20)) {
        return;
    }
    if (offset == 0) {
        const u64 name = Pieces::Name(u"DefaultMeshArmLength");
        u64 prop = 0;
        for (u64 cls = *reinterpret_cast<const u64*>(pawn + 0x10);
             cls >= 0x1000000000ULL && prop == 0 && Readable(cls, 0x40);
             cls = *reinterpret_cast<const u64*>(cls + 0x30)) {
            prop = reinterpret_cast<Pieces::FindFast>(0x8007e89e0ULL)(0, cls, name, false, false, 0, 0);
        }
        offset = prop >= 0x1000000000ULL && Readable(prop, 0x48) &&
                         *reinterpret_cast<const u32*>(prop + 0x34) == 4
                     ? *reinterpret_cast<const u32*>(prop + 0x44)
                     : 0xffffffffu;
    }
    const float length = offset < 0x4000 && Readable(pawn + offset, 4)
                             ? *reinterpret_cast<const float*>(pawn + offset)
                             : 0.0f;
    const float reach = Core::Vr::FullVr::ArmReach(length);
    if (pawn != told_for || reach != g_arm_reach.load()) {
        told_for = pawn;
        g_arm_reach.store(reach);
        LOG_INFO(Lib_Move,
                 "Free arm: this body's arm length is {:.1f}: away from the grip the {} arm is "
                 "stretched {:.3f}x",
                 length, FreeArm().name, reach);
    }
}

// The character's anim graph switches the left hand between open and closed at once (its
// BlendListByBool on bLeftHandHoldingObject has blend times of 0; the right hand's has 0.1 s): it
// is given the right hand's 0.1 s, in this machine's anim instance only. Found by its node's name
// in the anim blueprint's class, once per anim instance.
static void SoftenLeftHandSwitch(u64 anim) {
    static u64 done_for = 0;
    if (anim == done_for || anim < 0x1000000000ULL || !Readable(anim, 0x20)) {
        return;
    }
    done_for = anim;
    static const u64 node_name =
        Pieces::Name(u"AnimGraphNode_BlendListByBool_C2FF0AB04E5D26B0AD66739E7831C279");
    u64 prop = 0;
    for (u64 cls = *reinterpret_cast<const u64*>(anim + 0x10); cls >= 0x1000000000ULL && prop == 0 &&
                                                               Readable(cls, 0x40);
         cls = *reinterpret_cast<const u64*>(cls + 0x30)) {
        prop = reinterpret_cast<Pieces::FindFast>(0x8007e89e0ULL)(0, cls, node_name, false, false, 0, 0);
    }
    const u32 off = prop >= 0x1000000000ULL && Readable(prop, 0x48)
                        ? *reinterpret_cast<const u32*>(prop + 0x44)
                        : 0;
    if (off == 0 || !Readable(anim + off + 0x50, 8)) {
        LOG_INFO(Lib_Move, "Hands: the left hand's open/closed switch was not found: it switches at once");
        return;
    }
    const u64 times = *reinterpret_cast<const u64*>(anim + off + 0x40);
    const s32 count = *reinterpret_cast<const s32*>(anim + off + 0x48);
    if (times < 0x1000000000ULL || count != 2 || !Readable(times, 8)) {
        return;
    }
    float* t = reinterpret_cast<float*>(times);
    if (t[0] < 0.01f && t[1] < 0.01f) {
        t[0] = t[1] = 0.1f;
        LOG_INFO(Lib_Move, "Hands: the left hand opens and closes over 0.1 s (anim +{:#x})", off);
    }
}

// How the map in play is shown (core/vr/night.h), once per map.
static void TendMapLook(u64 world) {
    static u32 done_gen = 0;
    if (!MapLooksWanted() || done_gen == g_world_gen) {
        return;
    }
    done_gen = g_world_gen;
    namespace Night = Core::Vr::Night;
    const std::string map = GunSounds::ObjectName(world);
    const Night::Look look = Night::LookOf(map, NightMaps(), MapBalanceWanted(), GogglesWanted());
    Night::g_map_points.store(look.points);
    Night::g_map_light.store(look.light);
    LOG_INFO(Lib_Move, "Map look: {}: brightness {:+.0f} points, {}", map, look.points,
             look.light <= 0.0f   ? "a day map"
             : look.light >= 1.0f ? "dark as the game has it"
                                  : "played at night");
}

// While the night vision goggles are down, the guards the game plays itself (BP_Guard_C) are
// white, as warm bodies: their materials are replaced on this console only, so walls hide them as
// ever. Other players' characters (BP_PlayerCharacter_*) are left alone. The level's actors are
// looked through once a second, only with the goggles down.
struct WhiteGuard {
    Kept actor{};
    Kept mesh{};
    std::vector<Kept> own; // the body's materials before
    bool white{};
};
static void GuardsInGoggles(u64 pawn, u64 world, u64 our_mesh) {
    static u32 done_gen = 0;
    static u32 looks = 0;
    static s64 last_scan = 0;
    static u64 guard_class = 0, level = 0, actors_at = 0, mesh_at = 0;
    static u64 materials_at = 0; // the same for every map
    static Kept white{};
    static std::vector<WhiteGuard> guards;
    constexpr s32 Slots = 8;
    if (done_gen != g_world_gen) {
        done_gen = g_world_gen;
        looks = 0;
        last_scan = 0;
        guard_class = level = actors_at = mesh_at = 0;
        white = {};
        guards.clear(); // the old map's went with it
    }
    const bool want = Core::Vr::Night::g_goggles.load();
    if (!want && guards.empty()) {
        return;
    }
    const auto set_material = [](u64 mesh, s32 slot, u64 material) {
        const u64 vt = *reinterpret_cast<const u64*>(mesh);
        if (!InTitleData(vt) || !Readable(vt + 0x518, 8)) {
            return;
        }
        const u64 fn = *reinterpret_cast<const u64*>(vt + 0x518);
        if (InTitleCode(fn)) {
            reinterpret_cast<Pieces::SetMatFn>(fn)(mesh, slot, material);
        }
    };
    const auto read_array = [](u64 at, u64& data, s32& count) {
        if (!Readable(at, 0x10)) {
            return false;
        }
        data = *reinterpret_cast<const u64*>(at);
        count = *reinterpret_cast<const s32*>(at + 8);
        const s32 room = *reinterpret_cast<const s32*>(at + 12);
        return count >= 0 && count <= room && room < 200000 &&
               (count == 0 ||
                (data >= 0x1000000000ULL && Readable(data, static_cast<u64>(count) * 8)));
    };
    if (!want) {
        // Goggles up: their own materials back.
        for (const WhiteGuard& g : guards) {
            if (!g.white || !StillThere(g.actor) || !StillThere(g.mesh)) {
                continue;
            }
            for (s32 s = 0; s < Slots; ++s) {
                const bool had = s < static_cast<s32>(g.own.size()) && StillThere(g.own[s]);
                set_material(g.mesh.at, s, had ? g.own[s].at : 0);
            }
        }
        LOG_INFO(Lib_Move, "Goggles: {} guards in their own colours again", guards.size());
        guards.clear();
        last_scan = 0;
        return;
    }
    // Once per map: the level's list of actors is the array that holds the player's character, and
    // a character's body is where ours is.
    if (actors_at == 0) {
        if (looks++ % 300 != 0 || !Readable(world, 0x200) || !Readable(pawn, 0x800)) {
            return;
        }
        for (u64 at = 0x28; at < 0x200 && actors_at == 0; at += 8) {
            const u64 candidate = *reinterpret_cast<const u64*>(world + at);
            if (candidate < 0x1000000000ULL || (candidate & 7) != 0 ||
                !Readable(candidate, 0x200) ||
                !InTitleData(*reinterpret_cast<const u64*>(candidate))) {
                continue;
            }
            for (u64 off = 0x28; off < 0x1f0 && actors_at == 0; off += 8) {
                u64 data = 0;
                s32 count = 0;
                if (!read_array(candidate + off, data, count) || count < 2) {
                    continue;
                }
                const u64* actors = reinterpret_cast<const u64*>(data);
                if (std::find(actors, actors + count, pawn) != actors + count) {
                    level = candidate;
                    actors_at = off;
                }
            }
        }
        for (u64 off = 0x160; off < 0x800 && our_mesh >= 0x1000000000ULL; off += 8) {
            if (*reinterpret_cast<const u64*>(pawn + off) == our_mesh) {
                mesh_at = off;
                break;
            }
        }
        LOG_INFO(Lib_Move, "Goggles: the level's actors at +{:#x}, a character's body at +{:#x}",
                 actors_at, mesh_at);
    }
    if (actors_at == 0 || mesh_at == 0) {
        return;
    }
    const s64 now = RackNowMs();
    if (last_scan != 0 && now - last_scan < 1000) {
        return;
    }
    last_scan = now;
    if (guard_class == 0) {
        guard_class = Pieces::FindClass(u"BP_Guard_C");
    }
    if (!StillThere(white)) {
        white = Keep(reinterpret_cast<Pieces::LoadFn>(0x8007ef0a0ULL)(
            0, 0,
            u"/Game/Main/Art/Environment/Arch/FakeNews/Stage_Walls/Materials/"
            u"MI_WhiteLight_01.MI_WhiteLight_01",
            nullptr, 0, 0, true));
    }
    u64 data = 0;
    s32 count = 0;
    if (guard_class < 0x1000000000ULL || white.at == 0 ||
        !read_array(level + actors_at, data, count)) {
        return;
    }
    std::erase_if(guards, [](const WhiteGuard& g) {
        return !StillThere(g.actor) || !StillThere(g.mesh);
    });
    const u64* actors = reinterpret_cast<const u64*>(data);
    for (s32 i = 0; i < count; ++i) {
        const u64 actor = actors[i];
        if (actor < 0x1000000000ULL || (actor & 7) != 0 || !Readable(actor, 0x800) ||
            *reinterpret_cast<const u64*>(actor + 0x10) != guard_class) {
            continue;
        }
        const u64 mesh = *reinterpret_cast<const u64*>(actor + mesh_at);
        if (mesh < 0x1000000000ULL || !Readable(mesh, 0xa00) ||
            !InTitleData(*reinterpret_cast<const u64*>(mesh)) ||
            std::any_of(guards.begin(), guards.end(),
                        [&](const WhiteGuard& g) { return g.mesh.at == mesh; })) {
            continue;
        }
        guards.push_back({.actor = Keep(actor), .mesh = Keep(mesh)});
    }
    u32 painted = 0;
    for (WhiteGuard& g : guards) {
        const u64 mesh = g.mesh.at;
        u64 own = 0;
        s32 own_count = 0;
        // The game keeps its guards and dresses each again when it sends it back in: a body whose
        // first material is no longer the white one is painted again.
        if (g.white && read_array(mesh + materials_at, own, own_count) && own_count > 0 &&
            *reinterpret_cast<const u64*>(own) == white.at) {
            continue;
        }
        const auto keep_own = [&](const u64* from, s32 n) {
            g.own.clear();
            for (s32 k = 0; k < n; ++k) {
                g.own.push_back(Keep(from[k]));
            }
        };
        if (materials_at == 0) {
            // Learnt on the first guard: the array whose first entry becomes the white material.
            std::vector<std::pair<u64, std::vector<u64>>> before;
            for (u64 off = 0x300; off < 0x9f0; off += 8) {
                if (read_array(mesh + off, own, own_count) && own_count < 64) {
                    const u64* entries = reinterpret_cast<const u64*>(own);
                    before.emplace_back(off, own_count == 0
                                                 ? std::vector<u64>{}
                                                 : std::vector<u64>(entries, entries + own_count));
                }
            }
            set_material(mesh, 0, white.at);
            for (const auto& [off, entries] : before) {
                if (read_array(mesh + off, own, own_count) && own_count > 0 &&
                    *reinterpret_cast<const u64*>(own) == white.at) {
                    materials_at = off;
                    keep_own(entries.data(), static_cast<s32>(entries.size()));
                    break;
                }
            }
            LOG_INFO(Lib_Move, "Goggles: a body's materials at +{:#x}", materials_at);
            if (materials_at == 0) {
                set_material(mesh, 0, 0);
                return;
            }
        } else if (read_array(mesh + materials_at, own, own_count) && own_count < 64) {
            keep_own(reinterpret_cast<const u64*>(own), own_count);
        }
        for (s32 s = 0; s < Slots; ++s) {
            set_material(mesh, s, white.at);
        }
        g.white = true;
        ++painted;
    }
    if (painted != 0) {
        LOG_INFO(Lib_Move, "Goggles: {} of {} guards made white", painted, guards.size());
    }
}

static void TendWeapon(u64 anim) {
    using WeakGet = u64(PS4_SYSV_ABI*)(u64);
    using GetWorldFn = u64(PS4_SYSV_ABI*)(u64);
    using Call = void(PS4_SYSV_ABI*)(u64);
    using CallInt = s32(PS4_SYSV_ABI*)(u64);
    static std::atomic<u32> calls{};
    const u32 n = calls.fetch_add(1);
    // The player character and its world, before anything kept is used.
    const u64 pawn_now = reinterpret_cast<WeakGet>(0x800803df0ULL)(anim + 0x4d0);
    u64 world_now = 0;
    if (pawn_now >= 0x1000000000ULL && Readable(pawn_now, 0x160) &&
        InTitleData(*reinterpret_cast<const u64*>(pawn_now))) {
        const u64 wfn =
            *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(pawn_now) + 0x140);
        if (InTitleCode(wfn)) {
            world_now = reinterpret_cast<GetWorldFn>(wfn)(pawn_now);
        }
    }
    CheckKeptWorld(anim, pawn_now, world_now);
    if (world_now >= 0x1000000000ULL) {
        TendMapLook(world_now);
        if (GogglesWanted() && Readable(anim + 0x20, 8)) {
            GuardsInGoggles(pawn_now, world_now, *reinterpret_cast<const u64*>(anim + 0x20));
        }
        g_grenade_pawn.store(pawn_now);
        if (FullModeWanted() && Readable(pawn_now, 0x358)) {
            const u64 controller = *reinterpret_cast<const u64*>(pawn_now + 0x350);
            std::lock_guard lock{g_mode_mutex};
            if (g_mode_pawn.at != pawn_now) {
                g_mode_pawn = Keep(pawn_now);
                g_mode_life.fetch_add(1);
            }
            if (controller >= 0x1000000000ULL && g_mode_controller.at != controller) {
                g_mode_controller = Keep(controller);
            }
        }
    }
    {
        // The reload's magazines and the gun model they sit on, kept between events: let go of
        // if the game has done away with them meanwhile.
        static Kept hand_mag{}, unracked_mag{}, home_parent{};
        const auto check = [](u64& now, Kept& kept, const char* what) {
            if (now != kept.at) {
                kept = Keep(now);
            } else if (now != 0 && !StillThere(kept)) {
                LOG_INFO(Lib_Move, "Free arm: the {} {:#x} is gone: let go of", what, now);
                now = 0;
                kept = {};
            }
        };
        check(g_hand_mag, hand_mag, "magazine in hand");
        check(g_unracked_mag, unracked_mag, "unracked magazine");
        check(g_mag_home_parent, home_parent, "magazine's gun model");
    }
    {
        // Every frame with a magazine in the hand: how far it is, in the game, from where it
        // goes on the gun (17 Dec: guessing that from the controllers kept missing).
        float to_well = -1.0f;
        if (g_hand_mag != 0 && g_home_known && g_mag_home_parent != 0) {
            const u64 mag_root = *reinterpret_cast<const u64*>(g_hand_mag + 0x158);
            if (mag_root != 0) {
                const WorldPlace gun_w = ReadWorld(g_mag_home_parent);
                const WorldPlace mag_w = ReadWorld(mag_root);
                const Core::Vr::Vec3 s{g_home_local.x * gun_w.size.x,
                                       g_home_local.y * gun_w.size.y,
                                       g_home_local.z * gun_w.size.z};
                const Core::Vr::Vec3 h = Core::Vr::Rotate(gun_w.rot, s);
                const float dx = mag_w.pos.x - (gun_w.pos.x + h.x);
                const float dy = mag_w.pos.y - (gun_w.pos.y + h.y);
                const float dz = mag_w.pos.z - (gun_w.pos.z + h.z);
                to_well = std::sqrt(dx * dx + dy * dy + dz * dz);
                // Nonsense (NaN, gone, or 17 Dec: the gun read at (0 0 -1000), 48 m away, and a
                // last 9-round magazine was dropped as "too far"): not used, the controllers
                // decide instead.
                if (!(to_well < 150.0f)) {
                    to_well = -1.0f;
                }
                static u32 logged = 0;
                if (to_well >= 0.0f && (++logged % 30) == 0) {
                    LOG_INFO(Lib_Move, "Free arm: magazine in hand {:.0f} cm from the gun's well",
                             to_well);
                }
            }
        }
        // A shell (see ShellInHand) goes in where the player sees it, from its middle, at the
        // loading port: under the receiver, as far below the magazine's place as the gun's mark
        // (WeaponMarkers' WellDrop).
        if (to_well >= 0.0f && g_tube_gun.load() && g_shell_middle) {
            const WorldPlace gun_w = ReadWorld(g_mag_home_parent);
            const Core::Vr::Vec3 h = Core::Vr::Rotate(
                gun_w.rot, {g_home_local.x * gun_w.size.x, g_home_local.y * gun_w.size.y,
                            (g_home_local.z - 3.0f) * gun_w.size.z});
            const float d = Core::Vr::FullVr::Distance(
                *g_shell_middle, Core::Vr::FullVr::Plus(gun_w.pos, h));
            to_well = d < 150.0f ? d : -1.0f;
        }
        g_mag_to_well_cm.store(to_well);
        // A rack is wanted while the gun waiting for it is the one in the hands (17 Dec: the
        // rifle's glow followed onto the pistol).
        g_needs_rack.store(g_unracked_mag != 0 && g_held_gun == g_unracked_index);
        g_rack_stamp_ms.store(RackNowMs());
        if (FullModeWanted()) {
            PlaceRackPart();
            TendHandMagazine();
        }
        if (FullModeWanted() && anim >= 0x1000000000ULL && Readable(anim + 0x20, 8)) {
            PlaceChestMags(*reinterpret_cast<const u64*>(anim + 0x20));
        }
    }
    const bool eject = g_eject_wanted.exchange(false);
    const bool events = g_mag_events_waiting.load();
    const bool sounds = GunSounds::g_wanted.load() != 0;
    // Every frame: what the held gun needs, shown on it.
    if (world_now != 0 && FullModeWanted()) {
        WeaponMarkers(world_now);
        const u64 body = anim >= 0x1000000000ULL && Readable(anim + 0x20, 8)
                             ? *reinterpret_cast<const u64*>(anim + 0x20)
                             : 0;
        SlungGunCopy(world_now, pawn_now, body);
        OtherWeaponOnBody(world_now, pawn_now);
        EquipmentOnBody(world_now, pawn_now, body);
        ShellInHand(world_now, pawn_now, body);
        SoftenLeftHandSwitch(anim);
        TendArmReach(pawn_now);
    }
    if (!eject && !events && !sounds && n % 60 != 0) {
        return;
    }
    const u64 pawn = reinterpret_cast<WeakGet>(0x800803df0ULL)(anim + 0x4d0);
    if (pawn >= 0x1000000000ULL) {
        g_grenade_pawn.store(pawn);
        TendDust(pawn);
    }
    // The rest is for the full VR mode: the guns are looked up only for it.
    if (!FullModeWanted()) {
        return;
    }
    if (pawn >= 0x1000000000ULL && Readable(pawn, 0x18e0)) {
        // Grenade step 2 (17 Dec): the throw spot. ThrowEquipmentSpeed +0x1870,
        // ThrowEquipmentRelativeTransform +0x1880 (rotation x y z w, place x y z, scale x y z),
        // and the pawn's ThrowEquipment / ServerThrowEquipment_Implementation (vt+0x1718,
        // vt+0x1240). Logged at the start and whenever the spot changes.
        static std::array<float, 13> last{};
        std::array<float, 13> now{};
        std::memcpy(now.data(), reinterpret_cast<const u8*>(pawn + 0x1870), 4);
        std::memcpy(now.data() + 1, reinterpret_cast<const u8*>(pawn + 0x1880), 48);
        if (now != last) {
            last = now;
            const u64 vt = *reinterpret_cast<const u64*>(pawn);
            const u64 throw_fn =
                Readable(vt + 0x1718, 8) ? *reinterpret_cast<const u64*>(vt + 0x1718) : 0;
            const u64 server_fn =
                Readable(vt + 0x1240, 8) ? *reinterpret_cast<const u64*>(vt + 0x1240) : 0;
            LOG_INFO(Lib_Move,
                     "Grenade: pawn {:#x} vtable {:#x} throw {:#x} server {:#x} speed {:.0f} "
                     "spot rot ({:.2f} {:.2f} {:.2f} {:.2f}) place ({:.1f} {:.1f} {:.1f} {:.1f}) "
                     "scale ({:.2f} {:.2f} {:.2f} {:.2f})",
                     pawn, vt, throw_fn, server_fn, now[0], now[1], now[2], now[3], now[4],
                     now[5], now[6], now[7], now[8], now[9], now[10], now[11], now[12]);
        }
        // The arc (ThrowPreviewBeam, +0x18b0): where it starts, from the head and the gun
        // controller in metres, every 2 s (to see what the throw spot is measured from).
        static u32 beam_tick = 0;
        const u64 beam = *reinterpret_cast<const u64*>(pawn + 0x18b0);
        if ((beam_tick++ % 2) == 0 && beam >= 0x1000000000ULL && Readable(beam, 0x1b0)) {
            const WorldPlace b = ReadWorld(beam);
            if (const auto at = ToTracker(b.pos)) {
                LOG_INFO(Lib_Move,
                         "Grenade: arc starts ({:.2f} {:.2f} {:.2f}) m from the head, ({:.2f} "
                         "{:.2f} {:.2f}) from the gun hand",
                         at->x - g_map.head.x, at->y - g_map.head.y, at->z - g_map.head.z,
                         at->x - g_map.gun.x, at->y - g_map.gun.y, at->z - g_map.gun.z);
            }
        }
    }
    u64 weapon = 0;
    u64 held = 0;
    if (pawn != 0) {
        // The pawn's Weapons array (+0x1928: data, count), seen 17 Dec: two guns of one class.
        // Each gun's bAutoReloadOnFirePressed (+0x7a9) is switched off: reloading is by hand.
        const u64* p = reinterpret_cast<const u64*>(pawn);
        const u64 list = p[0x1928 / 8];
        const u32 count = static_cast<u32>(p[0x1928 / 8 + 1]);
        if (list >= 0x1000000000ULL && count > 0 && count < 16) {
            for (u32 k = 0; k < count; ++k) {
                const u64 w = reinterpret_cast<const u64*>(list)[k];
                if (w < 0x1000000000ULL || !InTitleData(*reinterpret_cast<const u64*>(w))) {
                    continue;
                }
                u8* o = reinterpret_cast<u8*>(w);
                {
                    // The gun in the hands is the one whose rounds last changed (the pawn
                    // keeps no plain pointer to it); gun 0 until one has.
                    static s32 last_rounds[16]{};
                    const u64 vt = *reinterpret_cast<const u64*>(w);
                    const u64 ammo_fn = *reinterpret_cast<const u64*>(vt + 0xac0);
                    if (InTitleCode(ammo_fn)) {
                        const s32 rounds = reinterpret_cast<CallInt>(ammo_fn)(w);
                        if (rounds != last_rounds[k]) {
                            last_rounds[k] = rounds;
                            g_held_gun = k;
                        }
                        if (k == g_held_gun) {
                            g_held_gun_ptr = w;
                        }
                        if (eject) {
                            LOG_INFO(Lib_Move, "Free arm: gun {} has {} rounds in its magazine",
                                     k, rounds);
                        }
                    }
                }
                // Reloading is by hand in the full VR mode (the only one this part runs for).
                if (o[0x7a9] == 1) {
                    o[0x7a9] = 0;
                    LOG_INFO(Lib_Move, "Free arm: switched off the auto reload of gun {} ({:#x})",
                             k, w);
                }
            }
            // Better: the gun whose model is at the gun controller (17 Dec: after switching to
            // the pistol, unfired, the chest still showed the rifle's magazines).
            {
                s32 best = -1;
                float best_d = 0.30f;
                float dists[16]{};
                for (u32 k = 0; k < count; ++k) {
                    dists[k] = -1.0f;
                    const u64 w = reinterpret_cast<const u64*>(list)[k];
                    if (w < 0x1000000000ULL || !Readable(w + 0x3c8, 8)) {
                        continue;
                    }
                    const u64 mesh = *reinterpret_cast<const u64*>(w + 0x3c8);
                    if (mesh < 0x1000000000ULL || !Readable(mesh, 0x1b0)) {
                        continue;
                    }
                    const auto at = ToTracker(ReadWorld(mesh).pos);
                    if (!at) {
                        continue;
                    }
                    const float dx = at->x - g_map.gun.x, dy = at->y - g_map.gun.y,
                                dz = at->z - g_map.gun.z;
                    dists[k] = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (dists[k] < best_d) {
                        best_d = dists[k];
                        best = static_cast<s32>(k);
                    }
                }
                if (best >= 0 && static_cast<u32>(best) != g_held_gun) {
                    LOG_INFO(Lib_Move,
                             "Free arm: gun {} is in the hand ({:.2f} m from the controller; "
                             "gun 0 at {:.2f}, gun 1 at {:.2f})",
                             best, best_d, dists[0], count > 1 ? dists[1] : -1.0f);
                    g_held_gun = static_cast<u32>(best);
                }
                // Best of all, the game's own: the equipped weapon's index (pawn +0x1938). (21 Dec:
                // with the right arm free from the start the slung rifle was never at the gun
                // controller, and the pistol was taken for the gun in the hands.)
                const s32 equipped = *reinterpret_cast<const s32*>(pawn + 0x1938);
                if (equipped >= 0 && static_cast<u32>(equipped) < count &&
                    static_cast<u32>(equipped) != g_held_gun) {
                    LOG_INFO(Lib_Move, "Free arm: gun {} is the equipped one", equipped);
                    g_held_gun = static_cast<u32>(equipped);
                }
                if (g_held_gun < count) {
                    g_held_gun_ptr = reinterpret_cast<const u64*>(list)[g_held_gun];
                }
            }
            if (g_held_gun < count) {
                weapon = reinterpret_cast<const u64*>(list)[g_held_gun];
                held = weapon;
                if (events) {
                    HandleMagazineEvents(anim, weapon);
                }
                if (eject && weapon == g_unracked_gun && g_unracked_mag != 0 &&
                    *reinterpret_cast<const u64*>(weapon + 0x478) == 0) {
                    // Not racked yet: its magazine is on it all the same, and drops.
                    *reinterpret_cast<u64*>(weapon + 0x478) = g_unracked_mag;
                    g_unracked_mag = 0;
                    g_unracked_gun = 0;
                    g_chambered = false; // never racked: still nothing in the chamber
                } else if (eject && weapon >= 0x1000000000ULL &&
                    *reinterpret_cast<const u64*>(weapon + 0x478) != 0) {
                    g_chambered = MagRounds(*reinterpret_cast<const u64*>(weapon + 0x478)) > 0; // a round stays in the chamber
                }
                // Only a gun that has a magazine in it (+0x478 Magazine) can drop one.
                if (eject && (weapon < 0x1000000000ULL ||
                              *reinterpret_cast<const u64*>(weapon + 0x478) == 0)) {
                    LOG_INFO(Lib_Move, "Free arm: gun {} has no magazine to drop", g_held_gun);
                    weapon = 0;
                } else if (eject) {
                    LOG_INFO(Lib_Move, "Free arm: dropping the magazine of gun {}", g_held_gun);
                }
            }
        }
    }
    if (eject && n == 0) {
        // Build 24 never got this far in the headset: say what was found.
        LOG_INFO(Lib_Move, "Free arm: weapon lookup, pawn {:#x} weapon {:#x}{}", pawn, weapon,
                 eject ? " (to drop the magazine)" : "");
        if (pawn != 0) {
            // Look through the pawn for objects with a big enough table of virtuals to have
            // EjectMagazine (+0xb50): the weapon is one of them.
            const u64* p = reinterpret_cast<const u64*>(pawn);
            const u64 own_vtable = p[0];
            int found = 0;
            // The pawn's Weapons array (+0x1928: data, count) and PrimaryWeapon (+0xd10).
            const u64 list = p[0x1928 / 8];
            const u32 count = static_cast<u32>(p[0x1928 / 8 + 1]);
            LOG_INFO(Lib_Move, "Free arm: pawn Weapons {:#x} x{}, PrimaryWeapon {:#x}", list,
                     count, p[0xd10 / 8]);
            if (list >= 0x1000000000ULL && count > 0 && count < 16) {
                for (u32 k = 0; k < count; ++k) {
                    const u64 w = reinterpret_cast<const u64*>(list)[k];
                    if (w >= 0x1000000000ULL) {
                        const u8* o = reinterpret_cast<const u8*>(w);
                        LOG_INFO(Lib_Move,
                                 "Free arm: Weapons[{}] {:#x} vtable {:#x} ejectWhenEmpty {} "
                                 "autoReloadOnFire {}",
                                 k, w, *reinterpret_cast<const u64*>(w), o[0x7a4], o[0x7a9]);
                    }
                }
            }
            for (u32 i = 1; i < 0x3000 / 8 && found < 40; ++i) {
                const u64 obj = p[i];
                if (obj < 0x1000000000ULL || obj > 0x7fffffffffffULL || (obj & 7) != 0) {
                    continue;
                }
                MEMORY_BASIC_INFORMATION info{};
                if (VirtualQuery(reinterpret_cast<void*>(obj), &info, sizeof(info)) == 0 ||
                    info.State != MEM_COMMIT || (info.Protect & (PAGE_READWRITE |
                                                                 PAGE_READONLY)) == 0) {
                    continue;
                }
                const u64 vt = *reinterpret_cast<const u64*>(obj);
                if (vt == own_vtable || !InTitleData(vt)) {
                    continue;
                }
                const u64 a = *reinterpret_cast<const u64*>(vt + 0xac0);
                const u64 b = *reinterpret_cast<const u64*>(vt + 0xb50);
                const u8* flags = reinterpret_cast<const u8*>(obj);
                if (InTitleCode(a) && InTitleCode(b) && flags[0x7a4] <= 1 && flags[0x7a9] <= 1) {
                    ++found;
                    const u8* o = reinterpret_cast<const u8*>(obj);
                    LOG_INFO(Lib_Move,
                             "Free arm: pawn +{:#x} -> {:#x} vtable {:#x} (+0xac0 {:#x}, +0xb50 "
                             "{:#x}) ejectWhenEmpty {} autoReloadOnFire {}",
                             i * 8, obj, vt, a, b, o[0x7a4], o[0x7a9]);
                }
            }
        }
    }
    if (sounds) {
        GunSounds::Tend(held);
    }
    if (pawn == 0 || weapon == 0) {
        return;
    }
    const u64 vtable = *reinterpret_cast<const u64*>(weapon);
    if (!InTitleData(vtable)) {
        LOG_INFO(Lib_Move, "Free arm: the pawn's weapon looks wrong (vtable {:#x})", vtable);
        return;
    }
    const u64 eject_fn = *reinterpret_cast<const u64*>(vtable + 0xb50);
    const u64 ammo_fn = *reinterpret_cast<const u64*>(vtable + 0xac0);
    if (!InTitleCode(eject_fn) || !InTitleCode(ammo_fn)) {
        LOG_INFO(Lib_Move, "Free arm: the weapon's functions look wrong ({:#x} {:#x})", eject_fn,
                 ammo_fn);
        return;
    }
    const s32 ammo = reinterpret_cast<CallInt>(ammo_fn)(weapon);
    if (eject) {
        reinterpret_cast<Call>(eject_fn)(weapon);
        LOG_INFO(Lib_Move, "Free arm: dropped the magazine ({} rounds were in it)", ammo);
    } else if (n % 1800 == 0) {
        LOG_INFO(Lib_Move, "Free arm: weapon {:#x}, {} rounds in the magazine", weapon, ammo);
    }
}

static float YawDegrees(const Core::Vr::Vec3& ue_forward) {
    return std::atan2(ue_forward.y, ue_forward.x) * 57.2957795f;
}

// Tracker space (metres, +X right, +Y up, +Z towards the player) to Unreal axes.
static Core::Vr::Vec3 ToUnreal(const Core::Vr::Vec3& t) {
    return {-t.z * 100.0f, t.x * 100.0f, t.y * 100.0f};
}

// Unreal's FQuat to its FRotator (pitch, yaw, roll in degrees), as FQuat::Rotator does it.
static void ToRotator(const Core::Vr::Quat& q, float out[3]) {
    constexpr float Deg = 57.2957795f;
    const float test = q.z * q.x - q.w * q.y;
    const float yaw_y = 2.0f * (q.w * q.z + q.x * q.y);
    const float yaw_x = 1.0f - 2.0f * (q.y * q.y + q.z * q.z);
    const float yaw = std::atan2(yaw_y, yaw_x) * Deg;
    const auto axis = [](float a) {
        a = std::fmod(a + 180.0f, 360.0f);
        return (a < 0.0f ? a + 360.0f : a) - 180.0f;
    };
    if (test < -0.4999995f) {
        out[0] = -90.0f;
        out[1] = yaw;
        out[2] = axis(-yaw - 2.0f * std::atan2(q.x, q.w) * Deg);
    } else if (test > 0.4999995f) {
        out[0] = 90.0f;
        out[1] = yaw;
        out[2] = axis(yaw - 2.0f * std::atan2(q.x, q.w) * Deg);
    } else {
        out[0] = std::asin(2.0f * test) * Deg;
        out[1] = yaw;
        out[2] = std::atan2(-2.0f * (q.w * q.x + q.y * q.z), 1.0f - 2.0f * (q.x * q.x + q.y * q.y)) *
                 Deg;
    }
}

// The full VR mode, the gun hanging: the game's gun arm follows the gun hand itself, so the
// player sees that hand move and use it. The game places the arm from the tracked data's gun hand
// (the right hand, +0x68 place, +0x74 turn; the left one, +0x18 and +0x24, for a left gun hand),
// which is set here to the gun hand's controller, eased in and out over a moment so the arm never
// jumps. The game's gun hangs from that hand's grab socket (RightGrabSocket on r_weapon_ue, or
// LeftGrabSocket; bench 21 Dec) and goes with it: SlungGunCopy hides it, for this player only, and
// shows a copy where it hangs. `gun` is what the arm hook was told the gun hand is (where its grip
// is on the hanging gun), `place` maps the headset's space to the struct's.
static std::array<std::atomic<float>, 3> g_seen_shift{};
static std::atomic<s64> g_seen_shift_ms{-10'000};
bool SeenFreeHandShift(float out[3]) {
    if (RackNowMs() - g_seen_shift_ms.load() > 500) {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        out[i] = g_seen_shift[i].load();
    }
    const float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    return std::isfinite(length) && length < 0.35f;
}

template <typename Place>
static void FreeGunArm(float* f, const Core::Vr::DeviceState& real,
                       const Core::Vr::DeviceState& gun, const Place& place, float turn) {
    const Arm& arm = GunArm();
    const u32 at = arm.data_place / 4;
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last = Clock::now();
    static Core::Vr::Pose hand{};
    const Clock::time_point now = Clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(now - last).count(), 0.0f, 0.1f);
    last = now;
    g_arm_wanted.store(real.tracked);
    const bool free = real.tracked && g_arm_ready.load();
    float weight = g_arm_free.load();
    weight = std::clamp(weight + (free ? dt / 0.15f : -dt / 0.10f), 0.0f, 1.0f);
    g_arm_free.store(weight);
    if (real.tracked) {
        hand = real.pose;
    }
    static bool was_free = false;
    if ((weight > 0.0f) != was_free) {
        was_free = weight > 0.0f;
        LOG_INFO(Lib_Move, "Free arm: the {} arm {}", arm.name,
                 was_free ? "follows the gun hand (the gun hangs)" : "is back on the gun");
    }
    if (weight <= 0.0f) {
        return;
    }
    const Core::Vr::Vec3 on_gun{f[at], f[at + 1], f[at + 2]};
    const Core::Vr::Vec3 to = place(hand.position);
    // The hand's own turn keeps the offset the game has between the gun controller and its hand.
    float* rr = f + arm.data_turn / 4;
    const Core::Vr::Quat game_right = FromRotator(rr[0], rr[1], rr[2]);
    const Core::Vr::Quat yaw{0.0f, 0.0f, std::sin(turn / 2), std::cos(turn / 2)};
    const Core::Vr::Quat ours_gun = Core::Vr::Multiply(yaw, ToUnrealTurn(gun.pose.orientation));
    const Core::Vr::Quat offset =
        Core::Vr::Normalize(Core::Vr::Multiply(Core::Vr::Conjugate(ours_gun), game_right));
    const Core::Vr::Quat ours_hand = Core::Vr::Normalize(
        Core::Vr::Multiply(Core::Vr::Multiply(yaw, ToUnrealTurn(hand.orientation)), offset));
    Core::Vr::Quat want = ours_hand;
    if (game_right.x * want.x + game_right.y * want.y + game_right.z * want.z +
            game_right.w * want.w <
        0.0f) {
        want = {-want.x, -want.y, -want.z, -want.w};
    }
    const float k = weight * weight * (3.0f - 2.0f * weight);
    const Core::Vr::Quat mixed = Core::Vr::Normalize(
        {game_right.x + (want.x - game_right.x) * k, game_right.y + (want.y - game_right.y) * k,
         game_right.z + (want.z - game_right.z) * k, game_right.w + (want.w - game_right.w) * k});
    f[at] = on_gun.x + (to.x - on_gun.x) * k;
    f[at + 1] = on_gun.y + (to.y - on_gun.y) * k;
    f[at + 2] = on_gun.z + (to.z - on_gun.z) * k;
    ToRotator(mixed, rr);
    static u32 n = 0;
    if ((n++ % 600) == 0) {
        LOG_INFO(Lib_Move,
                 "Free arm: the {} hand at ({:.0f} {:.0f} {:.0f}), on the gun it would be at "
                 "({:.0f} {:.0f} {:.0f}) ({:.0f}% free)",
                 arm.name, f[at], f[at + 1], f[at + 2], on_gun.x, on_gun.y, on_gun.z, k * 100.0f);
    }
}

static void PlaceFreeArm(u8* data, u64 anim) {
    auto& runtime = Core::Vr::Runtime::Instance();
    const Core::Vr::DeviceState head = runtime.GetHead();
    const Core::Vr::DeviceState gun = runtime.GetMainHand(); // the gun hand's controller itself
    const Core::Vr::DeviceState hand = runtime.GetOffHand();
    if (head.sequence == 0 || !gun.tracked || !hand.tracked) {
        return;
    }
    float* f = reinterpret_cast<float*>(data);
    const Core::Vr::Vec3 head_ue{f[0], f[1], f[2]};
    const float head_yaw = f[4]; // HeadRotation.Yaw
    const u32 gun_at = GunArm().data_place / 4;
    const Core::Vr::Vec3 gun_ue{f[gun_at], f[gun_at + 1], f[gun_at + 2]};
    g_game_head_z.store(head_ue.z);

    // How far the struct's space is turned from ours, by the heading of the head.
    const Core::Vr::Vec3 look = ToUnreal(Core::Vr::Rotate(head.pose.orientation, {0, 0, -1}));
    const float turn = (head_yaw - YawDegrees(look)) / 57.2957795f;
    const float c = std::cos(turn), s = std::sin(turn);
    const auto place = [&](const Core::Vr::Vec3& tracked) {
        const Core::Vr::Vec3 d = ToUnreal({tracked.x - head.pose.position.x,
                                           tracked.y - head.pose.position.y,
                                           tracked.z - head.pose.position.z});
        return Core::Vr::Vec3{head_ue.x + c * d.x - s * d.y, head_ue.y + s * d.x + c * d.y,
                              head_ue.z + d.z};
    };

    // Only the player's own character: its gun hand is about as far from its head as the
    // gun controller is from the headset. (The game's gun hand sits a little off the
    // controller, so this is loose.)
    const Core::Vr::Vec3 right_guess = place(gun.pose.position);
    const auto length = [](float x, float y, float z) { return std::sqrt(x * x + y * y + z * z); };
    const float ours = length(right_guess.x - head_ue.x, right_guess.y - head_ue.y,
                              right_guess.z - head_ue.z);
    const float theirs =
        length(gun_ue.x - head_ue.x, gun_ue.y - head_ue.y, gun_ue.z - head_ue.z);
    const float miss = std::abs(ours - theirs);
    static std::atomic<u32> calls{};
    const u32 n = calls.fetch_add(1);
    // The free hand: where the game has the gun hand, plus how far the free controller is from
    // the gun one.
    const Core::Vr::Vec3 from_right = place(hand.pose.position);
    const Core::Vr::Vec3 left{gun_ue.x + from_right.x - right_guess.x,
                              gun_ue.y + from_right.y - right_guess.y,
                              gun_ue.z + from_right.z - right_guess.z};
    if (n < 6 || n % 900 == 0) {
        const u32 was = FreeArm().data_place / 4;
        LOG_INFO(Lib_Move,
                 "Free arm: head ({:.0f} {:.0f} {:.0f}) yaw {:.0f}, {} hand ({:.0f} {:.0f} "
                 "{:.0f}) from head ours ({:.0f} {:.0f} {:.0f}) length off {:.0f} cm, {} was "
                 "({:.0f} "
                 "{:.0f} {:.0f}) now ({:.0f} {:.0f} {:.0f})",
                 head_ue.x, head_ue.y, head_ue.z, head_yaw, GunArm().name, gun_ue.x, gun_ue.y,
                 gun_ue.z, right_guess.x, right_guess.y, right_guess.z, miss, FreeArm().name,
                 f[was], f[was + 1], f[was + 2], left.x, left.y, left.z);
    }
    if (miss > 30.0f || theirs < 1.0f) {
        return; // someone else, or our idea of the space is wrong
    }
    g_our_anim.store(anim);
    {
        const u64 body = anim != 0 ? *reinterpret_cast<const u64*>(anim + 0x20) : 0;
        g_map.ok = body >= 0x1000000000ULL && Readable(body, 0x1b0);
        if (g_map.ok) {
            g_map.body = ReadWorld(body);
            g_map.head_ue = head_ue;
            g_map.c = c;
            g_map.s = s;
            g_map.head = {head.pose.position.x, head.pose.position.y, head.pose.position.z};
            g_map.head_rot = head.pose.orientation;
            g_map.gun = {gun.pose.position.x, gun.pose.position.y, gun.pose.position.z};
            g_map.gun_rot = gun.pose.orientation;
            g_map.gun_ue = gun_ue;
            // The game draws the free hand from its own gun hand, which is not where the gun
            // controller is (live, 21 Dec: 10 to 17 cm above it), so the hand the player sees is
            // that far from the free controller.
            const Core::Vr::Vec3 seen = StructToTracker({gun_ue.x - right_guess.x,
                                                         gun_ue.y - right_guess.y,
                                                         gun_ue.z - right_guess.z});
            g_seen_shift[0].store(seen.x);
            g_seen_shift[1].store(seen.y);
            g_seen_shift[2].store(seen.z);
            g_seen_shift_ms.store(RackNowMs());
        }
    }
    // The hand that throws: the free one, or the gun hand when it holds the equipment (the gun
    // hanging).
    const Core::Vr::DeviceState free_gun = runtime.GetFreeGunHand();
    const Core::Vr::DeviceState& thrower =
        GunHandThrows() && free_gun.tracked ? free_gun : hand;
    if (anim != 0) {
        TendWeapon(anim);
        g_last_left_hand = {thrower.pose.position.x, thrower.pose.position.y,
                            thrower.pose.position.z};
        g_have_left_hand = true;
        if (FullModeWanted()) {
            PlaceGrenadeSpot(g_last_left_hand);
        }
        // The gun hand's forearm twist (17 Dec, G: twisting the gun hand, the gun goes through
        // the forearm). The game has RightHandTwist (input +0x80; the left one's +0x30, after its
        // turn), RightHandTwistTarget (anim +0x494; the left one's +0x444, after its IK switch),
        // MaxHandTwist (+0xd84) and ArmTwistScale (+0xda4). Logged every 2 s, and arm_twist.txt
        // "max scale" (0 = leave the game's) sets the last two, live.
        static u32 twist_tick = 0;
        static float want_max = 0.0f, want_scale = 0.0f;
        if ((twist_tick % 180) == 0) {
            float a = 0.0f, b = 0.0f;
            if (FILE* file = OpenTuningFile("arm_twist.txt")) {
                if (std::fscanf(file, "%f %f", &a, &b) != 2) {
                    a = b = 0.0f;
                }
                std::fclose(file);
            }
            want_max = a;
            want_scale = b;
        }
        if (Readable(anim, 0xdb0)) {
            float* max_twist = reinterpret_cast<float*>(anim + 0xd84);
            float* twist_scale = reinterpret_cast<float*>(anim + 0xda4);
            if ((twist_tick % 120) == 0) {
                LOG_INFO(Lib_Move,
                         "Arm twist: input {:.1f}, target {:.1f}, max {:.1f}, scale {:.2f}",
                         f[GunArm().data_turn / 4 + 3],
                         *reinterpret_cast<const float*>(anim + GunArm().ik + 4), *max_twist,
                         *twist_scale);
            }
            if (want_max > 0.0f && std::isfinite(want_max)) {
                *max_twist = want_max;
            }
            if (want_scale > 0.0f && std::isfinite(want_scale)) {
                *twist_scale = want_scale;
            }
        }
        ++twist_tick;
    }
    if (anim != 0 && (n < 6 || n % 300 == 0)) {
        // What the free arm actually aimed at last frame (its hand's transform target's location,
        // after the blueprint ran) against what the native update put there (+0x600, the left
        // arm's).
        const Arm& arm = FreeArm();
        const u8* a = reinterpret_cast<const u8*>(anim);
        const float* target = reinterpret_cast<const float*>(a + arm.target_place);
        const float* native = reinterpret_cast<const float*>(a + 0x600);
        LOG_INFO(Lib_Move,
                 "Free arm: last target ({:.0f} {:.0f} {:.0f}) native ({:.0f} {:.0f} {:.0f}) "
                 "armIK {} handPose {} holding {} scales {:.2f} {:.2f}",
                 target[0], target[1], target[2], native[0], native[1], native[2], a[arm.ik],
                 a[arm.holding - 1], a[arm.holding],
                 *reinterpret_cast<const float*>(a + arm.upper_scale),
                 *reinterpret_cast<const float*>(a + arm.lower_scale));
    }
    {
        // Turns: the game's gun hand, and the free one worked out from it. The hand's own axes
        // sit off the controller's; take that offset from the gun hand (style 1) or its mirror
        // image (style 2).
        const float* rr = f + GunArm().data_turn / 4; // its rotation (pitch, yaw, roll)
        const Core::Vr::Quat game_right = FromRotator(rr[0], rr[1], rr[2]);
        const Core::Vr::Quat yaw{0.0f, 0.0f, std::sin(turn / 2), std::cos(turn / 2)};
        const Core::Vr::Quat ours_right =
            Core::Vr::Multiply(yaw, ToUnrealTurn(gun.pose.orientation));
        const Core::Vr::Quat ours_left =
            Core::Vr::Multiply(yaw, ToUnrealTurn(hand.pose.orientation));
        Core::Vr::Quat offset =
            Core::Vr::Normalize(Core::Vr::Multiply(Core::Vr::Conjugate(ours_right), game_right));
        if (ArmTurnStyle() == 2) {
            offset = {-offset.x, offset.y, -offset.z, offset.w}; // mirrored across the hand
        }
        std::lock_guard lock{g_free_mutex};
        g_free[0] = left.x;
        g_free[1] = left.y;
        g_free[2] = left.z;
        g_free_rot = Core::Vr::Normalize(Core::Vr::Multiply(ours_left, offset));
        g_raw_free = thrower.pose.orientation;
        g_raw_gun = gun.pose.orientation;
        g_raw_ok = true;
        g_gun[0] = gun_ue.x;
        g_gun[1] = gun_ue.y;
        g_gun[2] = gun_ue.z;
        g_gun_rot = game_right;
        g_free_valid = true;
    }
    // (The struct is left alone now, so the anim's own target stays the game's choice -- the
    // gun's grip when it reaches for it -- until HoldFreeArm reads it and puts ours in.)
    if (FullModeWanted()) {
        FreeGunArm(f, free_gun, gun, place, turn);
    }
}

s32 PS4_SYSV_ABI sceMoveGetDeviceInfo(s32 handle, OrbisMoveDeviceInfo* info, u64 extra) {
    LOG_TRACE(Lib_Move, "called");
    if (handle == ArmMagic && info != nullptr) {
        PlaceFreeArm(reinterpret_cast<u8*>(info), extra);
        return ORBIS_OK;
    }
    if (handle == BlendMagic) {
        if (GunHandRight()) {
            HoldFreeArm(reinterpret_cast<u8*>(info));
        }
        return ORBIS_OK;
    }
    if (handle == EndMagic) {
        EndOfUpdate(reinterpret_cast<u8*>(info));
        return ORBIS_OK;
    }
    if (handle == ArcMagic) {
        // The arc's start: the left hand, for our own pawn, when the hand is known.
        const u64 pawn = reinterpret_cast<u64>(info);
        float* r = reinterpret_cast<float*>(extra);
        static u32 n = 0;
        const bool log = (n++ % 120) == 0;
        if (pawn == g_grenade_pawn.load() && g_have_left_hand) {
            if (const auto w = ToWorld(g_last_left_hand)) {
                if (std::isfinite(w->x) && std::isfinite(w->y) && std::isfinite(w->z)) {
                    if (log) {
                        LOG_INFO(Lib_Move,
                                 "Grenade arc: start moved from ({:.1f} {:.1f} {:.1f}) to the left "
                                 "hand ({:.1f} {:.1f} {:.1f})",
                                 r[0], r[1], r[2], w->x, w->y, w->z);
                    }
                    r[0] = w->x;
                    r[1] = w->y;
                    r[2] = w->z;
                }
            }
        } else if (log) {
            LOG_INFO(Lib_Move, "Grenade arc: left as the game's ({:.1f} {:.1f} {:.1f})", r[0],
                     r[1], r[2]);
        }
        return ORBIS_OK;
    }
    if (handle == ArcDirMagic) {
        // The arc's direction (pitch yaw roll, degrees): the game's aim, turned by the turn that
        // takes the gun controller to the left controller, worked in the headset's own space.
        const u64 pawn = reinterpret_cast<u64>(info);
        float* r = reinterpret_cast<float*>(extra);
        static u32 n = 0;
        const bool log = (n++ % 120) == 0;
        if (pawn != g_grenade_pawn.load() || !g_have_left_hand) {
            g_arc_dir_ok = false;
            return ORBIS_OK;
        }
        Core::Vr::Quat ql, qg;
        {
            std::lock_guard lock{g_free_mutex};
            if (!g_raw_ok) {
                return ORBIS_OK;
            }
            ql = g_raw_free;
            qg = g_raw_gun;
        }
        const Core::Vr::Vec3 aim =
            Core::Vr::Rotate(FromRotator(r[0], r[1], r[2]), {1.0f, 0.0f, 0.0f});
        const auto p = ToWorld(g_last_left_hand);
        if (!p) {
            return ORBIS_OK;
        }
        const auto t0 = ToTracker(*p);
        const auto t1 = ToTracker({p->x + aim.x * 30.0f, p->y + aim.y * 30.0f, p->z + aim.z * 30.0f});
        if (!t0 || !t1) {
            return ORBIS_OK;
        }
        // 18 Dec (G: the right hand still moved the arc, with the gun hidden): the gun's aim, as
        // the controller holds it, is taken once when the grenade is grabbed; from then on only
        // the left controller turns it.
        static bool have_local = false;
        static Core::Vr::Vec3 local{1.0f, 0.0f, 0.0f};
        if (!g_equipment_held.load()) {
            have_local = false;
        }
        if (!have_local) {
            local = Core::Vr::Rotate(Core::Vr::Conjugate(qg),
                                     {t1->x - t0->x, t1->y - t0->y, t1->z - t0->z});
            have_local = true;
        }
        const Core::Vr::Vec3 t = Core::Vr::Rotate(ql, local);
        const auto w = ToWorld({g_last_left_hand.x + t.x, g_last_left_hand.y + t.y,
                                g_last_left_hand.z + t.z});
        if (!w) {
            return ORBIS_OK;
        }
        const float dx = w->x - p->x, dy = w->y - p->y, dz = w->z - p->z;
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!std::isfinite(len) || len < 1.0f) {
            return ORBIS_OK;
        }
        const float ux = dx / len, uy = dy / len, uz = dz / len;
        const float deg = 180.0f / 3.14159265f;
        const float pitch = std::asin(std::clamp(uz, -1.0f, 1.0f)) * deg;
        const float yaw = std::atan2(uy, ux) * deg;
        if (log) {
            LOG_INFO(Lib_Move,
                     "Grenade arc: aim (pitch {:.0f} yaw {:.0f}) from the gun, (pitch {:.0f} yaw "
                     "{:.0f}) from the left hand",
                     r[0], r[1], pitch, yaw);
        }
        r[0] = pitch;
        r[1] = yaw;
        g_arc_dir[0] = ux;
        g_arc_dir[1] = uy;
        g_arc_dir[2] = uz;
        g_arc_dir_ok = true;
        return ORBIS_OK;
    }
    if (handle == ThrowMagic) {
        const u64 pawn = reinterpret_cast<u64>(info);
        float* r = reinterpret_cast<float*>(extra);
        const bool ours = pawn == g_grenade_pawn.load();
        // Three FVectors, each as (x y) in one register and z low in the next: start = xmm0/1,
        // then xmm2/3 and xmm4/5 (18 Dec: start was exactly the left hand).
        LOG_INFO(Lib_Move,
                 "Grenade THROW ({}): start ({:.1f} {:.1f} {:.1f}) b ({:.1f} {:.1f} {:.1f}) c "
                 "({:.1f} {:.1f} {:.1f})",
                 ours ? "ours" : "other", r[0], r[1], r[4], r[8], r[9], r[12], r[16], r[17], r[20]);
        if (ours && g_arc_dir_ok) {
            // The throw goes the way the arc shows: the left hand's direction, kept at the
            // game's own length.
            const float len = std::sqrt(r[16] * r[16] + r[17] * r[17] + r[20] * r[20]);
            if (std::isfinite(len) && len > 0.01f) {
                r[16] = g_arc_dir[0] * len;
                r[17] = g_arc_dir[1] * len;
                r[20] = g_arc_dir[2] * len;
                LOG_INFO(Lib_Move, "Grenade THROW: direction set to the left hand ({:.2f} {:.2f} "
                                   "{:.2f})",
                         r[16], r[17], r[20]);
            }
        }
        if (ours && g_have_left_hand) {
            // 18 Dec: from the hand it hit our own body and fell at the feet (an impact grenade
            // went off there), so start 30 cm further out along the way the game throws it.
            const float dx = r[16], dy = r[17], dz = r[20];
            const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (std::isfinite(len) && len > 1.0f) {
                const float k = 30.0f / len;
                r[0] += dx * k;
                r[1] += dy * k;
                r[4] += dz * k;
                r[6] = r[0]; // xmm1 also carries x y in its top half (the game's own copy)
                r[7] = r[1];
                LOG_INFO(Lib_Move, "Grenade THROW: start moved 30 cm out to ({:.1f} {:.1f} {:.1f})",
                         r[0], r[1], r[4]);
            }
        }
        if (ours) {
            if (Readable(pawn + 0x1880, 0x30)) {
                const float* s = reinterpret_cast<const float*>(pawn + 0x1880);
                LOG_INFO(Lib_Move, "Grenade THROW: spot rot ({:.2f} {:.2f} {:.2f} {:.2f}) place "
                                   "({:.1f} {:.1f} {:.1f})",
                         s[0], s[1], s[2], s[3], s[4], s[5], s[6]);
            }
            LOG_INFO(Lib_Move, "Grenade THROW: game right hand ({:.1f} {:.1f} {:.1f})", g_gun[0],
                     g_gun[1], g_gun[2]);
            if (g_have_left_hand) {
                if (const auto w = ToWorld(g_last_left_hand)) {
                    LOG_INFO(Lib_Move, "Grenade THROW: left hand in the world ({:.1f} {:.1f} {:.1f})",
                             w->x, w->y, w->z);
                }
            }
        }
        return ORBIS_OK;
    }
    if (handle == GrenadeMagic) {
        // Only our own character (bots run the same code), and only once the hand is known.
        const u64 pawn = reinterpret_cast<u64>(info);
        static u32 seen = 0;
        static bool throw_log_tried = false;
        if (pawn == g_grenade_pawn.load() && !throw_log_tried) {
            throw_log_tried = true;
            InstallThrowLog(pawn);
            InstallArcStart();
        }
        if (pawn == g_grenade_pawn.load() && g_have_left_hand) {
            PlaceGrenadeSpot(g_last_left_hand);
            if ((seen++ % 120) == 0) {
                LOG_INFO(Lib_Move, "Grenade: the game reset the throw spot; moved it to the left hand");
            }
        }
        return ORBIS_OK;
    }
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    if (info == nullptr) {
        return ORBIS_MOVE_ERROR_INVALID_ARG;
    }
    Probe("device info", handle);
    if (FullModeWanted()) {
        *info = {};
        info->sphere_radius = 0.0225f;
        return ORBIS_OK;
    }
    return ORBIS_MOVE_ERROR_NO_CONTROLLER_CONNECTED;
}

s32 PS4_SYSV_ABI sceMoveReadStateLatest(s32 handle, OrbisMoveData* data) {
    LOG_TRACE(Lib_Move, "(called");
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    if (data == nullptr) {
        return ORBIS_MOVE_ERROR_INVALID_ARG;
    }
    Probe("read latest", handle);
    {
        static std::atomic<u32> callers{};
        if (callers.fetch_add(1) < 4) {
            LOG_INFO(Lib_Move, "Move probe: read latest (handle {}) called from {}", handle,
                     __builtin_return_address(0));
        }
    }
    if (FullModeWanted() && __builtin_return_address(0) == reinterpret_cast<void*>(0x8001ab090ULL)) {
        // Firewall's Move input device: its update loop keeps `this` at rbp-0xb8, and its
        // frame is rbp-0xe0, so `this` sits 0x30 above our return address slot.
        static std::atomic<u32> dumps{};
        const u32 n = dumps.fetch_add(1);
        const auto ret = reinterpret_cast<const u8*>(_AddressOfReturnAddress());
        const u64 self = *reinterpret_cast<const u64*>(ret + 0x30);
        const bool sane = self > 0x100000000ULL && self < 0x7FFFFFFFFFFFULL &&
                          *reinterpret_cast<const u64*>(self) == 0x804b9c608ULL;
        if (sane) {
            // Its Tick only offers a connected Move to the tracker for users whose byte at
            // +0x4e0 is clear, and the title sets all four. Clear them, so the left hand
            // gets tracked.
            u8* skip = reinterpret_cast<u8*>(self) + 0x4e0;
            if (skip[0] | skip[1] | skip[2] | skip[3]) {
                skip[0] = skip[1] = skip[2] = skip[3] = 0;
                static std::atomic<u32> cleared{};
                if (cleared.fetch_add(1) < 5) {
                    LOG_INFO(Lib_Move, "Move probe: cleared the title's skip of its Move "
                                       "controllers");
                }
            }
        }
        if (n == 0 || n == 2000 || n == 20000) {
            if (sane) {
                const u8* p = reinterpret_cast<const u8*>(self);
                LOG_INFO(Lib_Move,
                         "Move probe: device {:#x} vtable {:#x} skip {} {} {} {} | slot0 on {} "
                         "move0 conn {} reg {} handle {} | move1 conn {} reg {} handle {}",
                         self, *reinterpret_cast<const u64*>(p), p[0x4e0], p[0x4e1], p[0x4e2],
                         p[0x4e3], p[0x20], p[0x30], *reinterpret_cast<const s32*>(p + 0x34),
                         *reinterpret_cast<const s32*>(p + 0x44), p[0xc0],
                         *reinterpret_cast<const s32*>(p + 0xc4),
                         *reinterpret_cast<const s32*>(p + 0xd4));
            }
        }
    }
    TendLeftovers();
    if (FullModeWanted()) {
        TendModeState();
        HostState(data);
        return ORBIS_OK;
    }
    return ORBIS_MOVE_ERROR_NO_CONTROLLER_CONNECTED;
}

s32 PS4_SYSV_ABI sceMoveReadStateRecent(s32 handle, s64 timestamp, OrbisMoveData* data,
                                        s32* out_count) {
    LOG_TRACE(Lib_Move, "called");
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    if (timestamp < 0 || data == nullptr || out_count == nullptr) {
        return ORBIS_MOVE_ERROR_INVALID_ARG;
    }
    Probe("read recent", handle);
    if (FullModeWanted()) {
        HostState(data);
        *out_count = 1;
        return ORBIS_OK;
    }
    return ORBIS_MOVE_ERROR_NO_CONTROLLER_CONNECTED;
}

s32 PS4_SYSV_ABI sceMoveGetExtensionPortInfo(s32 handle, void* data) {
    LOG_TRACE(Lib_Move, "called");
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    if (data == nullptr) {
        return ORBIS_MOVE_ERROR_INVALID_ARG;
    }
    return ORBIS_MOVE_ERROR_NO_CONTROLLER_CONNECTED;
}

s32 PS4_SYSV_ABI sceMoveSetVibration(s32 handle, u8 intensity) {
    LOG_TRACE(Lib_Move, "called");
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    return ORBIS_MOVE_ERROR_NO_CONTROLLER_CONNECTED;
}

s32 PS4_SYSV_ABI sceMoveSetLightSphere(s32 handle, u8 red, u8 green, u8 blue) {
    LOG_TRACE(Lib_Move, "called");
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    return ORBIS_MOVE_ERROR_NO_CONTROLLER_CONNECTED;
}

s32 PS4_SYSV_ABI sceMoveResetLightSphere(s32 handle) {
    LOG_TRACE(Lib_Move, "called");
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    // Returns success, even if no controllers are connected.
    return ORBIS_OK;
}

s32 PS4_SYSV_ABI sceMoveClose(s32 handle) {
    LOG_DEBUG(Lib_Move, "called");
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    return ORBIS_OK;
}

s32 PS4_SYSV_ABI sceMoveTerm() {
    LOG_DEBUG(Lib_Move, "called");
    if (!g_library_initialized) {
        return ORBIS_MOVE_ERROR_NOT_INIT;
    }
    g_library_initialized = false;
    return ORBIS_OK;
}

void RegisterLib(Core::Loader::SymbolsResolver* sym) {
    LIB_FUNCTION("j1ITE-EoJmE", "libSceMove", 1, "libSceMove", sceMoveInit);
    LIB_FUNCTION("HzC60MfjJxU", "libSceMove", 1, "libSceMove", sceMoveOpen);
    LIB_FUNCTION("GWXTyxs4QbE", "libSceMove", 1, "libSceMove", sceMoveGetDeviceInfo);
    LIB_FUNCTION("ttU+JOhShl4", "libSceMove", 1, "libSceMove", sceMoveReadStateLatest);
    LIB_FUNCTION("f2bcpK6kJfg", "libSceMove", 1, "libSceMove", sceMoveReadStateRecent);
    LIB_FUNCTION("y5h7f8H1Jnk", "libSceMove", 1, "libSceMove", sceMoveGetExtensionPortInfo);
    LIB_FUNCTION("IFQwtT2CeY0", "libSceMove", 1, "libSceMove", sceMoveSetVibration);
    LIB_FUNCTION("T8KYHPs1JE8", "libSceMove", 1, "libSceMove", sceMoveSetLightSphere);
    LIB_FUNCTION("zuxWAg3HAac", "libSceMove", 1, "libSceMove", sceMoveResetLightSphere);
    LIB_FUNCTION("XX6wlxpHyeo", "libSceMove", 1, "libSceMove", sceMoveClose);
    LIB_FUNCTION("tsZi60H4ypY", "libSceMove", 1, "libSceMove", sceMoveTerm);
};

} // namespace Libraries::Move
