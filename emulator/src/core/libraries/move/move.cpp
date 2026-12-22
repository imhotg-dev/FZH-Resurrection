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
#include <mutex>
#include <vector>
#ifdef _MSC_VER
#include <intrin.h>
#include <windows.h>
#endif
#include "core/vr/vr_runtime.h"
#include <string_view>

namespace Libraries::Move {

static bool g_library_initialized = false;

// SHADPS4_VR_FAKE_MOVE=1 (probe): a Move controller is said to be connected, standing still, so
// that the log shows whether the title asks for one at all. Each call is logged the first few
// times it is made.
static bool FakeMove() {
    static const bool on = [] {
        const char* value = std::getenv("SHADPS4_VR_FAKE_MOVE");
        return value != nullptr && value[0] == '1';
    }();
    return on;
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

static bool ArmPatchWanted();
static void InstallArmPatch();

s32 PS4_SYSV_ABI sceMoveInit() {
    if (g_library_initialized) {
        return ORBIS_MOVE_ERROR_ALREADY_INIT;
    }
    LOG_WARNING(Lib_Move, "Move controllers are not supported yet");
    g_library_initialized = true;
    if (ArmPatchWanted()) {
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

// ---- Firewall Zero Hour: the left arm follows the left controller ------------------------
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

static bool ArmPatchWanted() {
    static const bool on = [] {
        const char* value = std::getenv("SHADPS4_VR_FREE_ARM");
        return FakeMove() && (value == nullptr || value[0] != '0');
    }();
    return on;
}

// Second hook, later in the same update: where the left hand's blend is stored (+0x440 a
// switch, +0x44c and +0x450 two amounts, from the pawn's virtuals at +0xcd0 and +0xce0). The
// store of +0x44c at 0x38548f3 calls a few bytes that make it and then let us hold the blend.
static constexpr s32 BlendMagic = 0x7FC0DE02;
static constexpr u64 BlendSite = 0x8038548f3ULL;
static constexpr u64 BlendCave = 0x804b7c040ULL;
static std::atomic<u64> g_our_anim{};
// Our left hand, worked out at the start of the update, put straight into the anim's own
// target later (test 19: writing it into the tracked-data struct never reached the target).
static std::mutex g_left_mutex;
static float g_left[3]{};
static Core::Vr::Quat g_left_rot{};      // our left hand's turn, in the anim's axes
// The two controllers' own turns, as the headset gives them (18 Dec: the arc's direction is the
// gun's aim turned by the turn from the gun controller to the left one).
static Core::Vr::Quat g_raw_left{0.0f, 0.0f, 0.0f, 1.0f};
static Core::Vr::Quat g_raw_gun{0.0f, 0.0f, 0.0f, 1.0f};
static bool g_raw_ok = false;
static bool g_arc_dir_ok = false;
static float g_arc_dir[3]{1.0f, 0.0f, 0.0f}; // the arc's direction, in the world
static float g_right[3]{};               // the game's right hand this frame
static Core::Vr::Quat g_right_rot{};     // and its turn
static bool g_left_valid = false;
static bool g_grip_known = false;        // the gun's front grip, learnt from the game
static Core::Vr::Vec3 g_grip_local{};    // in the right hand's own axes
static Core::Vr::Quat g_grip_rot_local{};
static bool g_snapped = false;
static u64 g_hand_mag = 0; // the magazine in the left hand (see HandleMagazineEvents)
static std::atomic<float> g_hand_to_mag_m{-1.0f}; // the left hand to the gun's magazine
static std::atomic<bool> g_grip_locked{false};    // the front grip locked on with a squeeze
static std::atomic<bool> g_for_mag{false};        // the left hand is nearer the magazine

bool HandNearerMagazine() {
    return g_for_mag.load();
}
static std::atomic<float> g_game_head_z{0.0f};    // the game's head height (crouch shows here)

bool FrontGripLocked() {
    return g_grip_locked.load();
}

void SetHandToMagazine(float metres) {
    g_hand_to_mag_m.store(metres);
}
// The bottom of the magazine: learnt where the player's hand is when a reload starts (the game
// does not say where its magazine is), in the right hand's axes like the grip.
static std::atomic<bool> g_learn_magazine{false};
static std::atomic<bool> g_left_grip_held{false};
static std::atomic<int> g_grip_buzz{0}; // 1 locked on the front grip, 2 let go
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

// Grenade hooks (17 Dec night): the game recomputes the throw spot (pawn +0x1880) from the
// held gun's socket in two functions (0x381fc80 when the grenade comes out, 0x382ee20 each
// frame while it is held) and stores it right before the arc and the throw read it, so a spot
// set anywhere else is overwritten: that is why builds 73-77 still threw from the gun. Each of
// the two last stores (+0x18a0) is moved into a cave that then calls us with the pawn, and we
// put the left hand's spot in straight after the game's.
static constexpr s32 GrenadeMagic = 0x7FC0DE04;
static constexpr u64 GrenadeSiteA = 0x80382050bULL;
static constexpr u64 GrenadeSiteB = 0x80382f6f2ULL;
static constexpr u64 GrenadeCaveA = 0x804b7c0c0ULL;
static constexpr u64 GrenadeCaveB = 0x804b7c100ULL;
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

    if (!WriteCode(ArmCave, code.data(), code.size()) ||
        !WriteCode(BlendCave, blend.data(), blend.size()) ||
        !WriteCode(EndCave, end.data(), end.size()) ||
        !WriteCode(ArmCallSite, jump, sizeof(jump)) ||
        !WriteCode(BlendSite, blend_jump, sizeof(blend_jump)) ||
        !WriteCode(EndSite, end_jump, sizeof(end_jump))) {
        LOG_WARNING(Lib_Move, "Free arm: could not write the title's code");
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    LOG_INFO(Lib_Move, "Free arm: hooked the character's arm placement and blend");

    // The grenade throw spot hooks (see GrenadeMagic).
    static constexpr u8 SpotStore[8]{0xC5, 0xF8, 0x11, 0x83, 0xA0, 0x18, 0x00, 0x00};
    bool spare = true;
    for (u64 a = GrenadeCaveA; a < GrenadeCaveB + 0x40; ++a) {
        spare = spare && *reinterpret_cast<const u8*>(a) == 0;
    }
    if (std::memcmp(reinterpret_cast<const u8*>(GrenadeSiteA), SpotStore, 8) != 0 ||
        std::memcmp(reinterpret_cast<const u8*>(GrenadeSiteB), SpotStore, 8) != 0 || !spare) {
        LOG_WARNING(Lib_Move, "Grenade: the title's throw code is not as expected, not hooked");
        return;
    }
    for (const auto& [site, cave] : {std::pair{GrenadeSiteA, GrenadeCaveA},
                                     std::pair{GrenadeSiteB, GrenadeCaveB}}) {
        std::vector<u8> spot{
            0xC5, 0xF8, 0x11, 0x83, 0xA0, 0x18, 0x00, 0x00, // vmovups [rbx+0x18a0], xmm0 (original)
            0x48, 0x83, 0xEC, 0x08,                         // sub rsp, 8
            0x48, 0x89, 0xDE,                               // mov rsi, rbx (the pawn)
            0xBF, 0, 0, 0, 0,                               // mov edi, GrenadeMagic
            0xE8, 0, 0, 0, 0,                               // call sceMoveGetDeviceInfo
            0x48, 0x83, 0xC4, 0x08,                         // add rsp, 8
            0xC3};                                          // ret
        std::memcpy(&spot[16], &GrenadeMagic, 4);
        const s32 spot_to_stub = rel(cave + 25, DeviceInfoStub);
        std::memcpy(&spot[21], &spot_to_stub, 4);
        u8 spot_jump[8]{0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90};
        const s32 to_spot = rel(site + 5, cave);
        std::memcpy(&spot_jump[1], &to_spot, 4);
        if (!WriteCode(cave, spot.data(), spot.size()) ||
            !WriteCode(site, spot_jump, sizeof(spot_jump))) {
            LOG_WARNING(Lib_Move, "Grenade: could not write the throw spot hook");
            return;
        }
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    LOG_INFO(Lib_Move, "Grenade: hooked the game's two throw spot stores");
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

static void HoldLeftBlend(u8* anim) {
    if (anim == nullptr || reinterpret_cast<u64>(anim) != g_our_anim.load()) {
        return;
    }
    static std::atomic<u32> calls{};
    const u32 n = calls.fetch_add(1);
    float* amount_a = reinterpret_cast<float*>(anim + 0x44c);
    float* amount_b = reinterpret_cast<float*>(anim + 0x450);
    if (n < 4 || n % 300 == 0) {
        LOG_INFO(Lib_Move, "Free arm: left blend was switch {} amounts {:.2f} {:.2f}", anim[0x440],
                 *amount_a, *amount_b);
    }
    if (HoldBlend()) {
        // The log showed the switch at 1 (with both amounts 1.0) only while the hand was on the
        // gun, and that is when the hand followed the controller: hold it there.
        anim[0x440] = 1; // bDoLeftArmIK: aim the arm at LeftHandTransformTarget
        std::lock_guard lock{g_left_mutex};
        if (g_left_valid) {
            float* target = reinterpret_cast<float*>(anim + 0x420); // its location
            float* native = reinterpret_cast<float*>(anim + 0x600); // smoothed copy
            float* target_rot = reinterpret_cast<float*>(anim + 0x410); // its turn (x y z w)
            const Core::Vr::Quat right_back = Core::Vr::Conjugate(g_right_rot);

            // Learn where the game puts the left hand on the gun: while the game itself has
            // the arm at full reach (both arm scales 1), its target is the front grip.
            // Learnt once per gun, then kept (17 Dec: crouched, the game's own arm pose moves
            // its target, so the grip spot moved and the hand kept slipping off it).
            // (17 Dec evening, G: the grip "has gone wrong": back to learning it all the time,
            // as in build 61 when it worked; the once-per-gun learning of build 64 is undone.)
            if (*amount_a < 1.02f && *amount_b < 1.02f) {
                const Core::Vr::Vec3 from_right{target[0] - g_right[0], target[1] - g_right[1],
                                                target[2] - g_right[2]};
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
                        right_back, {target[0] - g_right[0], target[1] - g_right[1],
                                     target[2] - g_right[2]});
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
                // grip_shift.txt in the launcher's folder (read every 2 s, so it can be tuned in
                // play). 17 Dec: on the rifle the hand sat to the left of the vertical grip.
                static Core::Vr::Vec3 shift{};
                static u32 shift_read = 0;
                if ((shift_read++ % 180) == 0) {
                    Core::Vr::Vec3 s{};
                    if (const char* base = std::getenv("LOCALAPPDATA")) {
                        const std::string path =
                            std::string{base} + "\\com.fzh-resurrection.launcher\\grip_shift.txt";
                        if (FILE* f = std::fopen(path.c_str(), "r")) {
                            if (std::fscanf(f, "%f %f %f", &s.x, &s.y, &s.z) != 3) {
                                s = {};
                            }
                            std::fclose(f);
                        }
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
                    if (const char* base = std::getenv("LOCALAPPDATA")) {
                        const std::string path = std::string{base} +
                                                 "\\com.fzh-resurrection.launcher\\grip_crouch.txt";
                        if (FILE* f = std::fopen(path.c_str(), "r")) {
                            Core::Vr::Vec3 c{};
                            if (std::fscanf(f, "%f %f %f", &c.x, &c.y, &c.z) == 3) {
                                crouch_shift = c;
                            }
                            std::fclose(f);
                        }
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
                    g_right_rot, {g_grip_local.x + shift.x + c.x, g_grip_local.y + shift.y + c.y,
                                  g_grip_local.z + shift.z + c.z});
                grip = {g_right[0] + off.x, g_right[1] + off.y, g_right[2] + off.z};
                grip_rot = Core::Vr::Normalize(Core::Vr::Multiply(g_right_rot, g_grip_rot_local));
                const float dx = g_left[0] - grip.x, dy = g_left[1] - grip.y,
                            dz = g_left[2] - grip.z;
                const float away = std::sqrt(dx * dx + dy * dy + dz * dz);
                // Let go a little further out; held firmly (grip button) it stays on the grip
                // unless the hand is pulled well away.
                // Letting go of the button lets go of the gun (to reload), until the hand has
                // been away from the grip.
                // One press of the grip button on the front grip locks the hand there; another
                // press lets go (to reload), until the hand has been away from the grip.
                static bool was_held = false;
                static bool locked = false;
                static bool released = false;
                const bool held = g_left_grip_held.load();
                const bool pressed = held && !was_held;
                was_held = held;
                // 18 Dec, G: an option (launcher Mods "Grip lock: double-press",
                // SHADPS4_VR_GRIP_DOUBLE_LOCK=1): a double-press of the grip button at the front
                // grip locks the hand on without holding the button; one press lets go.
                static const bool double_lock = [] {
                    const char* v = std::getenv("SHADPS4_VR_GRIP_DOUBLE_LOCK");
                    return v != nullptr && v[0] == '1';
                }();
                static bool dbl_locked = false;
                static bool swallow = false; // the press that let go: no hold until released
                static std::chrono::steady_clock::time_point last_press{};
                if (double_lock) {
                    const auto now = std::chrono::steady_clock::now();
                    if (!held) {
                        swallow = false;
                    }
                    if (pressed) {
                        if (dbl_locked) {
                            dbl_locked = false;
                            swallow = true;
                            g_grip_buzz.store(2);
                            LOG_INFO(Lib_Move, "Free arm: grip lock off (one press)");
                        } else if (now - last_press < std::chrono::milliseconds(400) &&
                                   g_hand_mag == 0 && away < (g_snapped ? 45.0f : 14.0f)) {
                            dbl_locked = true;
                            g_grip_buzz.store(1);
                            LOG_INFO(Lib_Move, "Free arm: grip locked on (double-press)");
                        }
                        last_press = now;
                    }
                    if (dbl_locked && (away > 45.0f || g_hand_mag != 0)) {
                        dbl_locked = false; // the hand is clearly somewhere else
                        LOG_INFO(Lib_Move, "Free arm: grip lock off (hand away)");
                    }
                }
                if (away > 14.0f && !locked) {
                    released = false;
                }
                if (away > 45.0f) {
                    locked = false; // the hand is clearly somewhere else
                }
                // A hand holding a magazine never takes the grip (17 Dec: bringing the pistol's
                // magazine back up, the hand went into the two-handed hold).
                if (g_hand_mag != 0) {
                    locked = false;
                    released = false;
                }
                // Nearer the magazine than the grip (and not locked on): the hand is for the
                // magazine, not the grip (17 Dec: reaching for the rifle's magazine, the front
                // grip took the hand, so it could not be pulled).
                const float to_mag_cm = g_hand_to_mag_m.load() * 100.0f;
                const bool for_mag = to_mag_cm >= 0.0f && to_mag_cm < away;
                g_for_mag.store(for_mag);
                // 17 Dec, G: "fix this grabbing the gun all the time": the hand only takes the
                // front grip while the grip button is held (taken within 14 cm, kept to 45 cm so
                // twisting the gun hand does not lose it), and lets go when it is let go. No
                // more taking it just by being near, and no more lock toggle.
                locked = false;
                (void)released;
                snap = g_hand_mag == 0 && ((held && !swallow) || dbl_locked) &&
                       !(for_mag && !g_snapped) && away < (g_snapped ? 45.0f : 14.0f);
                g_grip_locked.store(dbl_locked);
                // (17 Dec, G: crouched "it takes a while to grab" and "it's soft": taken at 14
                // cm, was 10; kept to 20 cm, was 14.)
            }
            if (snap != g_snapped) {
                LOG_INFO(Lib_Move, "Free arm: {} the gun's grip", snap ? "took" : "let go of");
            }
            g_snapped = snap;

            // The magazine's bottom: learn it when a reload starts, then snap to it too.
            if (g_learn_magazine.exchange(false)) {
                const Core::Vr::Vec3 from_right{g_left[0] - g_right[0], g_left[1] - g_right[1],
                                                g_left[2] - g_right[2]};
                g_mag_local = Core::Vr::Rotate(right_back, from_right);
                g_mag_rot_local = Core::Vr::Normalize(Core::Vr::Multiply(right_back, g_left_rot));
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
                const Core::Vr::Vec3 off = Core::Vr::Rotate(g_right_rot, g_mag_local);
                mag = {g_right[0] + off.x, g_right[1] + off.y, g_right[2] + off.z};
                mag_rot = Core::Vr::Normalize(Core::Vr::Multiply(g_right_rot, g_mag_rot_local));
                const float dx = g_left[0] - mag.x, dy = g_left[1] - mag.y,
                            dz = g_left[2] - mag.z;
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
            float where[3]{snap ? grip.x : g_left[0], snap ? grip.y : g_left[1],
                           snap ? grip.z : g_left[2]};
            if (!snap && g_grip_known) {
                // The gun as a solid rod from the gun hand to the front grip: a free hand is
                // kept on its surface instead of passing through it.
                constexpr float Radius = 7.0f;
                const Core::Vr::Vec3 off = Core::Vr::Rotate(g_right_rot, g_grip_local);
                const float ax = off.x, ay = off.y, az = off.z;
                const float px = where[0] - g_right[0], py = where[1] - g_right[1],
                            pz = where[2] - g_right[2];
                const float len2 = ax * ax + ay * ay + az * az;
                const float t = len2 > 1.0f
                                    ? std::clamp((px * ax + py * ay + pz * az) / len2, 0.0f, 1.0f)
                                    : 0.0f;
                const float dx = px - t * ax, dy = py - t * ay, dz = pz - t * az;
                const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (t > 0.05f && d < Radius && d > 0.01f) {
                    const float push = Radius / d;
                    where[0] = g_right[0] + t * ax + dx * push;
                    where[1] = g_right[1] + t * ay + dy * push;
                    where[2] = g_right[2] + t * az + dz * push;
                }
            }
            (void)native; // +0x600 keeps the game's own (smoothed) choice, to learn from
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
                want_rot = g_left_rot;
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
            // Full reach: no stretching of our own arm.
            *amount_a = 1.0f;
            *amount_b = 1.0f;
        }
    }
}

// End of the update: off the gun, the hand is not holding anything (an open hand).
static void EndLeftArm(u8* anim) {
    if (anim == nullptr || reinterpret_cast<u64>(anim) != g_our_anim.load() || !HoldBlend()) {
        return;
    }
    std::lock_guard lock{g_left_mutex};
    if (g_left_valid && !g_snapped && !g_on_mag) {
        // bLeftHandHoldingObject: a magazine taken in the hand closes it round it (18 Dec, G:
        // "the hand closing round it"), else open.
        anim[0x5a5] = g_hand_mag != 0 ? 1 : 0;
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

int TakeGripBuzz() {
    return g_grip_buzz.exchange(0);
}

bool LeftHandOnFrontGrip() {
    std::lock_guard lock{g_left_mutex};
    return g_snapped;
}

// 18 Dec (G, version B): while a grenade is held the gun and its magazine are hidden, with the
// game's own AActor::SetActorHiddenInGame (vtable +0x2c0, found from its native thunk 0x25dbee0).
static bool InTitleCode(u64 address);
static bool InTitleData(u64 address);
static std::atomic<bool> g_grenade_held{false};
static u64 g_nade_actor = 0; // the grenade's own model (see ShowNadeActor)
static std::atomic<bool> g_tactical{false};
void SetGrenadeTactical(bool tactical) {
    g_tactical.store(tactical);
}
void SetGrenadeHeld(bool held) {
    g_grenade_held.store(held);
}
// 18 Dec (G: switching weapons with a grenade taken left it stuck "in play in the hand"): a
// change of the gun in the hand while one is taken calls it off.
static std::atomic<bool> g_grenade_cancel{false};
bool TakeGrenadeCancel() {
    return g_grenade_cancel.exchange(false);
}
// The gun's parts the grenade hid (shown again on letting go), and the one of them that wears the
// grenade's mesh meanwhile (left showing).
static std::vector<u64> g_gun_shown;
static u64 g_nade_part = 0;
static void HideGunForGrenade(u64 gun) {
    using SetHidden = void(PS4_SYSV_ABI*)(u64, bool);
    static u64 hidden_gun = 0, hidden_mag = 0;
    const auto set = [](u64 actor, bool hide) {
        if (actor < 0x1000000000ULL || !Readable(actor, 8)) {
            return;
        }
        const u64 vt = *reinterpret_cast<const u64*>(actor);
        if (!InTitleData(vt) || !Readable(vt + 0x2c0, 8)) {
            return;
        }
        const u64 fn = *reinterpret_cast<const u64*>(vt + 0x2c0);
        if (InTitleCode(fn)) {
            reinterpret_cast<SetHidden>(fn)(actor, hide);
        }
    };
    // 18 Dec, build 2: hiding the actor only flashed it (the game shows it again at once), so
    // its root component is hidden too, with USceneComponent::SetVisibility (0x1d2b8d0, from its
    // native thunk 0x28052e0: this, visible, to the children too), every frame while held.
    using SetVisible = void(PS4_SYSV_ABI*)(u64, bool, bool);
    // Build 3 (18 Dec: the root alone left the rifle in view): also the gun's own mesh (+0x3c8,
    // the one found at the gun controller), each with SetVisibility and with
    // USceneComponent::SetHiddenInGame (0x1d2ba80, from its thunk 0x2805150: this, hidden,
    // to the children too).
    // Build 4 (18 Dec: the body went but the sights, magazine and muzzle stayed, and a box showed
    // after the throw): SetVisibility only passes to the children when the component itself
    // changes, so the game's re-showing of the attachments was never undone. Now every component
    // under the gun's root and mesh is walked here (AttachChildren +0x110, count +0x118; bVisible
    // is bit 4 of +0x1bc), each one that shows is hidden on its own (no passing on) and kept in a
    // list, and only those are shown again. Nothing that was hidden before (the box) is touched.
    const auto is_comp = [](u64 c) {
        return c >= 0x1000000000ULL && Readable(c, 0x1c0) &&
               InTitleData(*reinterpret_cast<const u64*>(c));
    };
    const auto walk = [&](u64 actor, auto&& each) {
        std::vector<u64> todo;
        for (const u64 at : {u64{0x158}, u64{0x3c8}}) {
            if (actor >= 0x1000000000ULL && Readable(actor + at, 8)) {
                todo.push_back(*reinterpret_cast<const u64*>(actor + at));
            }
        }
        std::vector<u64> seen;
        while (!todo.empty() && seen.size() < 128) {
            const u64 c = todo.back();
            todo.pop_back();
            if (!is_comp(c) || std::find(seen.begin(), seen.end(), c) != seen.end()) {
                continue;
            }
            seen.push_back(c);
            each(c);
            const u64 list = *reinterpret_cast<const u64*>(c + 0x110);
            const s32 count = *reinterpret_cast<const s32*>(c + 0x118);
            if (list >= 0x1000000000ULL && count > 0 && count < 64 &&
                Readable(list, static_cast<u64>(count) * 8)) {
                for (s32 i = 0; i < count; ++i) {
                    todo.push_back(reinterpret_cast<const u64*>(list)[i]);
                }
            }
        }
        return seen.size();
    };
    const auto shows = [](u64 c) { return (*reinterpret_cast<const u8*>(c + 0x1bc) & 0x10) != 0; };
    const auto hide_tree = [&](u64 actor) {
        return walk(actor, [&](u64 c) {
            // 19 Dec (G: "no grenade in the right hand", log: the grenade's own model fixed on
            // the gun with its visible flag 0): the model is attached to the gun's root, so this
            // walk hid it along with the gun. Its component is left alone.
            const u64 nade_root = g_nade_actor >= 0x1000000000ULL &&
                                          Readable(g_nade_actor + 0x158, 8)
                                      ? *reinterpret_cast<const u64*>(g_nade_actor + 0x158)
                                      : 0;
            if (c != g_nade_part && c != nade_root && shows(c)) {
                if (std::find(g_gun_shown.begin(), g_gun_shown.end(), c) == g_gun_shown.end()) {
                    g_gun_shown.push_back(c);
                }
                reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(c, false, false);
            }
        });
    };
    const bool want = g_grenade_held.load();
    if (want && hidden_gun != 0 && gun != hidden_gun) {
        g_grenade_cancel.store(true);
        LOG_INFO(Lib_Move, "Grenade: the gun changed ({:#x} to {:#x}): grenade called off",
                 hidden_gun, gun);
    }
    if (want && hidden_gun == 0 && gun >= 0x1000000000ULL) {
        hidden_gun = gun;
        hidden_mag = Readable(gun + 0x478, 8) ? *reinterpret_cast<const u64*>(gun + 0x478) : 0;
        g_gun_shown.clear();
        set(hidden_gun, true);
        set(hidden_mag, true);
        const size_t n_gun = hide_tree(hidden_gun);
        const size_t n_mag = hide_tree(hidden_mag);
        LOG_INFO(Lib_Move,
                 "Grenade: gun {:#x} and magazine {:#x} hidden ({} and {} parts, {} were showing)",
                 hidden_gun, hidden_mag, n_gun, n_mag, g_gun_shown.size());
    }
    if (want && hidden_gun != 0) {
        hide_tree(hidden_gun);
        hide_tree(hidden_mag);
    } else if (!want && hidden_gun != 0) {
        for (const u64 c : g_gun_shown) {
            if (is_comp(c)) {
                reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(c, true, false);
            }
        }
        LOG_INFO(Lib_Move, "Grenade: {} parts shown again", g_gun_shown.size());
        g_gun_shown.clear();
        set(hidden_gun, false);
        set(hidden_mag, false);
        LOG_INFO(Lib_Move, "Grenade: gun {:#x} shown again", hidden_gun);
        hidden_gun = 0;
        hidden_mag = 0;
    }
}

// The grenade in the right hand (18 Dec, G: "a grenade to appear in your right hand"). Copies of
// the game's grenade (moved, spawned, even spawned deferred) all stopped its own throw, so nothing
// of the grenade's is touched but its mesh, read: the pawn's Equipment actor (TArray +0x1940; slot
// from grenade_slot.txt in the launcher's folder, default 0) has a UStaticMeshComponent (vtable
// +0x868 is SetStaticMesh 0x1d6e100, its StaticMesh at +0x698). One of the hidden gun's own static
// mesh parts, the one nearest the hand, wears that mesh while the grenade is held (kept showing by
// HideGunForGrenade, g_nade_part) and gets its own back on letting go.
static std::atomic<u32> g_spot_resets{0};
static Core::Vr::Vec3 g_nade_shift{0.0f, 0.0f, 0.0f};
static void AddRelative(u64 component, float x, float y, float z) {
    struct V3 {
        float x, y, z;
    };
    using AddRel = void(PS4_SYSV_ABI*)(u64, V3, bool, void*, bool);
    alignas(16) static u8 hit[0x200];
    std::memset(hit, 0, sizeof(hit));
    reinterpret_cast<AddRel>(0x801d2ed20ULL)(component, V3{x, y, z}, false, hit, true);
}
// USceneComponent::K2_AddLocalRotation (0x1d2f040: this, FRotator pitch yaw roll in xmm0/xmm1,
// sweep, hit result, teleport): one axis at a time, so it can be undone exactly in reverse.
static void AddLocalTurn(u64 component, float pitch, float yaw, float roll) {
    struct R3 {
        float pitch, yaw, roll;
    };
    using AddRot = void(PS4_SYSV_ABI*)(u64, R3, bool, void*, bool);
    alignas(16) static u8 hit[0x200];
    std::memset(hit, 0, sizeof(hit));
    reinterpret_cast<AddRot>(0x801d2f040ULL)(component, R3{pitch, yaw, roll}, false, hit, true);
}
// How the grenade is turned in the hand (18 Dec, G: "upside down"): pitch yaw roll in degrees from
// nade_rot.txt in the launcher's folder (read at each grab, so it can be tuned), else roll 180.
static float g_nade_turn[3]{0.0f, 0.0f, 0.0f};
// The borrowed part was hidden before (a gun with no showing static mesh part).
static bool g_nade_part_hidden = false;
// The borrowed part is another gun's, held at the hand each frame (g_nade_home: where it was).
static bool g_nade_follow = false;
static Core::Vr::Vec3 g_nade_home{};
static void SetWorld(u64 component, float x, float y, float z) {
    struct V3 {
        float x, y, z;
    };
    using SetLoc = void(PS4_SYSV_ABI*)(u64, V3, bool, void*, bool);
    alignas(16) static u8 hit[0x200];
    std::memset(hit, 0, sizeof(hit));
    reinterpret_cast<SetLoc>(0x801d2f080ULL)(component, V3{x, y, z}, false, hit, true);
}
// 18 Dec (G: no grenade shows with the pistol, whose parts are all skeletal): the grenade's own
// model on an actor of its own (a StaticMeshActor made with SpawnActor, as the Christmas corner),
// kept on the gun's root (the hand) each frame while held, and sent far away and shrunk after.
static u64 g_nade_actor_world = 0;
static bool g_nade_actor_shown = false;
static bool g_nade_attached = false;
static void PlaceNadeActor(const float* xf) {
    using SetXfFn = u8(PS4_SYSV_ABI*)(u64, const float*, u32, u64, u32);
    if (g_nade_actor >= 0x1000000000ULL && Readable(g_nade_actor, 0x160)) {
        reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(g_nade_actor, xf, 0, 0, 0);
    }
}
static void HideNadeActor() {
    if (!g_nade_actor_shown) {
        return;
    }
    alignas(16) float xf[12]{0, 0, 0, 1, 0, 0, -100000.0f, 0, 0.001f, 0.001f, 0.001f, 0};
    PlaceNadeActor(xf);
    g_nade_actor_shown = false;
    LOG_INFO(Lib_Move, "Grenade in hand: own grenade model put away");
}
static void FollowNadeActor(u64 gun) {
    if (!g_nade_actor_shown || gun < 0x1000000000ULL || !Readable(gun + 0x158, 8)) {
        return;
    }
    const u64 root = *reinterpret_cast<const u64*>(gun + 0x158);
    if (root < 0x1000000000ULL || !Readable(root, 0x1c0)) {
        return;
    }
    const WorldPlace h = ReadWorld(root);
    alignas(16) float xf[12]{h.rot.x, h.rot.y, h.rot.z, h.rot.w, h.pos.x, h.pos.y, h.pos.z, 0,
                             1, 1, 1, 0};
    PlaceNadeActor(xf);
}
static bool ShowNadeActor(u64 gun, u64 nade_mesh) {
    using GetWorldFn = u64(PS4_SYSV_ABI*)(u64);
    using SpawnFn = u64(PS4_SYSV_ABI*)(u64, u64, const float*, void*);
    using ParamsCtor = void(PS4_SYSV_ABI*)(void*);
    using SetMeshFn = bool(PS4_SYSV_ABI*)(u64, u64);
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, s32);
    using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
    const u64 vt = *reinterpret_cast<const u64*>(gun);
    if (!InTitleData(vt) || !Readable(vt + 0x140, 8)) {
        return false;
    }
    const u64 world_fn = *reinterpret_cast<const u64*>(vt + 0x140);
    if (!InTitleCode(world_fn)) {
        return false;
    }
    const u64 world = reinterpret_cast<GetWorldFn>(world_fn)(gun);
    if (world < 0x1000000000ULL) {
        return false;
    }
    if (world != g_nade_actor_world || g_nade_actor < 0x1000000000ULL ||
        !Readable(g_nade_actor, 0x160)) {
        u64 name = 0;
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, u"StaticMeshActor", 1);
        const u64 cls = reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, name, false, true, 0, 0);
        if (cls < 0x1000000000ULL) {
            return false;
        }
        alignas(16) u8 params[0x40]{};
        reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
        params[0x28] = 1;
        alignas(16) float xf[12]{0, 0, 0, 1, 0, 0, -100000.0f, 0, 0.001f, 0.001f, 0.001f, 0};
        g_nade_actor = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, xf, params);
        g_nade_actor_world = world;
        LOG_INFO(Lib_Move, "Grenade in hand: made an actor of its own {:#x}", g_nade_actor);
        // Collision off (AActor::SetActorEnableCollision, vtable +0x2c0, as the chest
        // magazines): 18 Dec, G: "both my hands are juttering" - the hands and the throw arc
        // kept hitting it, and the arc's start came out as nan.
        // 19 Dec: vtable +0x2c0 is SetActorHiddenInGame, not collision, so the model still
        // blocked (hands kept shaking). The real AActor::SetActorEnableCollision is 0x1a0e0f0,
        // called by its native thunk 0x25dbe40.
        if (g_nade_actor >= 0x1000000000ULL && Readable(g_nade_actor, 0x160)) {
            using SetBoolFn = void(PS4_SYSV_ABI*)(u64, u8);
            reinterpret_cast<SetBoolFn>(0x801a0e0f0ULL)(g_nade_actor, 0);
            LOG_INFO(Lib_Move, "Grenade in hand: own model's collision switched off");
            // 19 Dec (G: no grenade seen once the +0x2c0 call went): that call is
            // SetActorHiddenInGame, and with false it is what made the model show on 18 Dec.
            const u64 hide_fn = *reinterpret_cast<const u64*>(
                *reinterpret_cast<const u64*>(g_nade_actor) + 0x2c0);
            if (InTitleCode(hide_fn)) {
                reinterpret_cast<SetBoolFn>(hide_fn)(g_nade_actor, 0);
            }
        }
    }
    const u64 comp = g_nade_actor >= 0x1000000000ULL && Readable(g_nade_actor, 0x160)
                         ? *reinterpret_cast<const u64*>(g_nade_actor + 0x158)
                         : 0;
    if (comp < 0x1000000000ULL || !Readable(comp, 0x6a0)) {
        g_nade_actor = 0;
        return false;
    }
    *reinterpret_cast<u8*>(comp + 0x1be) = 2; // movable
    const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(comp) + 0x868);
    if (!InTitleCode(fn) || !reinterpret_cast<SetMeshFn>(fn)(comp, nade_mesh)) {
        LOG_INFO(Lib_Move, "Grenade in hand: the grenade model was refused");
    }
    g_nade_actor_shown = true;
    FollowNadeActor(gun);
    // 19 Dec (G: hands shake while the pistol holds the grenade; steady with the model off):
    // the model is fixed on the gun's root once (AttachToComponent, as the chest magazines)
    // instead of being moved to the hand every frame.
    g_nade_attached = false;
    if (Readable(gun + 0x158, 8)) {
        const u64 root = *reinterpret_cast<const u64*>(gun + 0x158);
        if (root >= 0x1000000000ULL && Readable(root, 0x1c0)) {
            using AttachFn = u8(PS4_SYSV_ABI*)(u64, u64, u64, u64);
            const u8 ok = reinterpret_cast<AttachFn>(0x801a105c0ULL)(g_nade_actor, root,
                                                                     0x8058974c8ULL, 0);
            g_nade_attached = ok != 0;
            // 19 Dec (G: no grenade in the hand once fixed on): the attach kept the old place as
            // an offset from the gun, so the place in the hand is set again after it.
            FollowNadeActor(gun);
            LOG_INFO(Lib_Move, "Grenade in hand: own model fixed on the gun {:#x}: {}", root,
                     g_nade_attached ? "ok" : "refused (follows each frame)");
            const u64 own_root = Readable(g_nade_actor + 0x158, 8)
                                     ? *reinterpret_cast<const u64*>(g_nade_actor + 0x158)
                                     : 0;
            if (own_root >= 0x1000000000ULL && Readable(own_root, 0x1c0)) {
                const WorldPlace a = ReadWorld(own_root), h = ReadWorld(root);
                LOG_INFO(Lib_Move,
                         "Grenade in hand: model at ({:.0f} {:.0f} {:.0f}) size {:.3f}, hand at "
                         "({:.0f} {:.0f} {:.0f}), visible flag {:#x}",
                         a.pos.x, a.pos.y, a.pos.z, a.size.x, h.pos.x, h.pos.y, h.pos.z,
                         *reinterpret_cast<const u8*>(g_nade_actor + 0x58));
            }
        }
    }
    return true;
}
static void GrenadeInHand(u64 gun, u64 pawn) {
    using SetMeshFn = bool(PS4_SYSV_ABI*)(u64, u64);
    using SetVisible = void(PS4_SYSV_ABI*)(u64, bool, bool);
    static u64 own_mesh = 0;
    static bool tried = false;
    static bool waiting = false;
    static u32 resets_at_grab = 0;
    const auto ok_obj = [](u64 p, u64 size) {
        return p >= 0x1000000000ULL && Readable(p, size) &&
               InTitleData(*reinterpret_cast<const u64*>(p));
    };
    const auto is_static_mesh = [&](u64 c) {
        if (!ok_obj(c, 0x6a0)) {
            return false;
        }
        const u64 vt = *reinterpret_cast<const u64*>(c);
        return Readable(vt + 0x868, 8) &&
               *reinterpret_cast<const u64*>(vt + 0x868) == 0x801d6e100ULL;
    };
    const auto tree = [&](u64 a) {
        std::vector<u64> out;
        if (!ok_obj(a, 0x160)) {
            return out;
        }
        std::vector<u64> todo{*reinterpret_cast<const u64*>(a + 0x158)};
        if (Readable(a + 0x3c8, 8)) {
            todo.push_back(*reinterpret_cast<const u64*>(a + 0x3c8));
        }
        while (!todo.empty() && out.size() < 128) {
            const u64 c = todo.back();
            todo.pop_back();
            if (!ok_obj(c, 0x1c0) || std::find(out.begin(), out.end(), c) != out.end()) {
                continue;
            }
            out.push_back(c);
            const u64 list = *reinterpret_cast<const u64*>(c + 0x110);
            const s32 count = *reinterpret_cast<const s32*>(c + 0x118);
            if (list >= 0x1000000000ULL && count > 0 && count < 64 &&
                Readable(list, static_cast<u64>(count) * 8)) {
                for (s32 i = 0; i < count; ++i) {
                    todo.push_back(reinterpret_cast<const u64*>(list)[i]);
                }
            }
        }
        return out;
    };
    const auto set_mesh = [](u64 c, u64 mesh) {
        const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(c) + 0x868);
        reinterpret_cast<SetMeshFn>(fn)(c, mesh);
    };
    const bool want = g_grenade_held.load();
    if (!want) {
        HideNadeActor();
    } else if (g_nade_actor_shown) {
        if (!g_nade_attached) {
            FollowNadeActor(gun);
        }
        return;
    }
    if (!want) {
        waiting = false;
        tried = false;
        if (g_nade_part != 0 && g_nade_follow) {
            if (ok_obj(g_nade_part, 0x6a0)) {
                set_mesh(g_nade_part, own_mesh);
                SetWorld(g_nade_part, g_nade_home.x, g_nade_home.y, g_nade_home.z);
                // Hidden again only if it was hidden before (18 Dec: the rifle's grenade part was
                // left hidden, so the rifle's grenades went too).
                reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(g_nade_part, !g_nade_part_hidden, false);
            }
            LOG_INFO(Lib_Move, "Grenade in hand: borrowed part {:#x} put back", g_nade_part);
            g_nade_follow = false;
            g_nade_part_hidden = false;
            g_nade_part = 0;
        }
        if (g_nade_part != 0) {
            if (ok_obj(g_nade_part, 0x6a0)) {
                set_mesh(g_nade_part, own_mesh);
                if (g_nade_turn[2] != 0.0f) {
                    AddLocalTurn(g_nade_part, 0.0f, 0.0f, -g_nade_turn[2]);
                }
                if (g_nade_turn[1] != 0.0f) {
                    AddLocalTurn(g_nade_part, 0.0f, -g_nade_turn[1], 0.0f);
                }
                if (g_nade_turn[0] != 0.0f) {
                    AddLocalTurn(g_nade_part, -g_nade_turn[0], 0.0f, 0.0f);
                }
                g_nade_turn[0] = g_nade_turn[1] = g_nade_turn[2] = 0.0f;
                AddRelative(g_nade_part, -g_nade_shift.x, -g_nade_shift.y, -g_nade_shift.z);
            }
            g_nade_shift = {0.0f, 0.0f, 0.0f};
            if (g_nade_part_hidden && ok_obj(g_nade_part, 0x1c0)) {
                reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(g_nade_part, false, false);
            }
            g_nade_part_hidden = false;
            LOG_INFO(Lib_Move, "Grenade in hand: gun part {:#x} has its own mesh back",
                     g_nade_part);
            g_nade_part = 0;
        }
        return;
    }
    if (g_nade_part != 0) {
        if (ok_obj(g_nade_part, 0x1c0)) {
            reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(g_nade_part, true, false);
            if (g_nade_follow) {
                const u64 root = *reinterpret_cast<const u64*>(gun + 0x158);
                if (ok_obj(root, 0x1b0)) {
                    const WorldPlace h = ReadWorld(root);
                    SetWorld(g_nade_part, h.pos.x, h.pos.y, h.pos.z);
                }
            }
        }
        return;
    }
    if (tried) {
        return;
    }
    // Only once the game has itself begun the throw (it sets the throw spot).
    if (!waiting) {
        waiting = true;
        resets_at_grab = g_spot_resets.load();
        return;
    }
    if (g_spot_resets.load() == resets_at_grab) {
        return;
    }
    tried = true;
    if (!ok_obj(pawn, 0x1950) || !ok_obj(gun, 0x500)) {
        return;
    }
    // 18 Dec: the second slot (flash, smoke) when it was picked (D-pad right), else the first.
    s32 slot = g_tactical.load() ? 1 : 0;
    if (const char* base = std::getenv("LOCALAPPDATA")) {
        const std::string path =
            std::string{base} + "\\com.fzh-resurrection.launcher\\grenade_slot.txt";
        if (FILE* f = std::fopen(path.c_str(), "r")) {
            if (std::fscanf(f, "%d", &slot) != 1) {
                slot = 0;
            }
            std::fclose(f);
        }
    }
    const u64 data = *reinterpret_cast<const u64*>(pawn + 0x1940);
    const s32 count = *reinterpret_cast<const s32*>(pawn + 0x1948);
    if (data < 0x1000000000ULL || slot < 0 || slot >= count || count > 16 ||
        !Readable(data, static_cast<u64>(count) * 8)) {
        LOG_INFO(Lib_Move, "Grenade in hand: no equipment slot {} (of {})", slot, count);
        return;
    }
    const u64 nade = reinterpret_cast<const u64*>(data)[slot];
    u64 nade_mesh = 0;
    for (const u64 c : tree(nade)) {
        if (is_static_mesh(c)) {
            nade_mesh = *reinterpret_cast<const u64*>(c + 0x698);
            if (nade_mesh != 0) {
                break;
            }
        }
    }
    const u64 gun_root = *reinterpret_cast<const u64*>(gun + 0x158);
    if (nade_mesh < 0x1000000000ULL || !ok_obj(gun_root, 0x1b0)) {
        LOG_INFO(Lib_Move, "Grenade in hand: no grenade mesh in slot {} ({:#x})", slot, nade_mesh);
        return;
    }
    const WorldPlace hand = ReadWorld(gun_root);
    u64 best = 0;
    float best_d = 1e30f;
    s32 n_mesh = 0;
    // A part that was showing first (18 Dec: on the pistol the nearest was the hidden glowing
    // rack ball, left lit after the throw); if the gun has none (18 Dec: a plain gun from a
    // custom loadout), any static mesh part, hidden again on letting go.
    // The gun's magazine too (18 Dec: a plain pistol's only solid parts are in its magazine).
    std::vector<u64> parts;
    for (const u64 c : tree(gun)) {
        parts.push_back(c);
    }
    if (const u64 gun_mag = Readable(gun + 0x478, 8) ? *reinterpret_cast<const u64*>(gun + 0x478) : 0;
        ok_obj(gun_mag, 0x200)) {
        for (const u64 c : tree(gun_mag)) {
            parts.push_back(c);
        }
    }
    for (const bool shown_only : {true, false}) {
        for (const u64 c : parts) {
            const bool shown =
                std::find(g_gun_shown.begin(), g_gun_shown.end(), c) != g_gun_shown.end();
            if (!is_static_mesh(c) || *reinterpret_cast<const u64*>(c + 0x698) == 0 ||
                (shown_only && !shown)) {
                continue;
            }
            ++n_mesh;
            const WorldPlace p = ReadWorld(c);
            const float dx = p.pos.x - hand.pos.x, dy = p.pos.y - hand.pos.y,
                        dz = p.pos.z - hand.pos.z;
            const float d = dx * dx + dy * dy + dz * dz;
            // Not one parked far away (18 Dec: a part 10^15 cm off was moved there and lost).
            if (d < best_d && d < 150.0f * 150.0f) {
                best_d = d;
                best = c;
                g_nade_part_hidden = !shown;
            }
        }
        if (best != 0) {
            break;
        }
    }
    if (best == 0) {
        // nade_model.txt "0" in the launcher's folder: no model of its own (18 Dec test: G's
        // arms shake with the pistol's grenade; is it this model?).
        bool model_on = true;
        if (const char* base = std::getenv("LOCALAPPDATA")) {
            const std::string p = std::string{base} + "\\com.fzh-resurrection.launcher\\nade_model.txt";
            if (FILE* f = std::fopen(p.c_str(), "r")) {
                model_on = std::fgetc(f) != '0';
                std::fclose(f);
            }
        }
        if (!model_on) {
            LOG_INFO(Lib_Move, "Grenade in hand: own model switched off (nade_model.txt)");
            return;
        }
        // 19 Dec (G: "use the magazine as the grenade"; the StaticMeshActor never showed with the
        // pistol): a copy of the gun's own magazine, made the way the chest magazines are (they
        // show), its parts given the grenade's model.
        {
            using GetWorldFn = u64(PS4_SYSV_ABI*)(u64);
            using SpawnFn = u64(PS4_SYSV_ABI*)(u64, u64, const float*, void*);
            using ParamsCtor = void(PS4_SYSV_ABI*)(void*);
            using AttachFn = u8(PS4_SYSV_ABI*)(u64, u64, u64, u64);
            using SetBoolFn = void(PS4_SYSV_ABI*)(u64, u8);
            static u64 mag_world = 0;
            const u64 vt = *reinterpret_cast<const u64*>(gun);
            const u64 world_fn = *reinterpret_cast<const u64*>(vt + 0x140);
            const u64 world = InTitleCode(world_fn) ? reinterpret_cast<GetWorldFn>(world_fn)(gun) : 0;
            u64 cls = *reinterpret_cast<const u64*>(gun + 0x470);
            if (cls == 0) {
                cls = *reinterpret_cast<const u64*>(gun + 0x438);
            }
            if (world >= 0x1000000000ULL && cls >= 0x1000000000ULL && Readable(cls, 0x40)) {
                if (world != mag_world || !ok_obj(g_nade_actor, 0x200)) {
                    alignas(16) u8 params[0x40]{};
                    reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
                    params[0x28] = 1;
                    alignas(16) float xf[12]{hand.rot.x, hand.rot.y, hand.rot.z, hand.rot.w,
                                             hand.pos.x, hand.pos.y, hand.pos.z, 0.0f,
                                             1.0f, 1.0f, 1.0f, 0.0f};
                    g_nade_actor = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, xf, params);
                    mag_world = world;
                    g_nade_actor_world = world;
                    LOG_INFO(Lib_Move, "Grenade in hand: a magazine made to carry the grenade: {:#x}",
                             g_nade_actor);
                    if (ok_obj(g_nade_actor, 0x200)) {
                        reinterpret_cast<SetBoolFn>(0x801a0e0f0ULL)(g_nade_actor, 0); // no collision
                        const u64 hide_fn = *reinterpret_cast<const u64*>(
                            *reinterpret_cast<const u64*>(g_nade_actor) + 0x2c0);
                        if (InTitleCode(hide_fn)) {
                            reinterpret_cast<SetBoolFn>(hide_fn)(g_nade_actor, 0); // not hidden
                        }
                    }
                }
                if (ok_obj(g_nade_actor, 0x200)) {
                    s32 swapped = 0;
                    for (const u64 c : tree(g_nade_actor)) {
                        if (!is_static_mesh(c)) {
                            continue;
                        }
                        if (swapped == 0) {
                            *reinterpret_cast<u8*>(c + 0x1be) = 2; // movable
                            set_mesh(c, nade_mesh);
                            reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(c, true, false);
                        } else {
                            reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(c, false, false);
                        }
                        ++swapped;
                    }
                    reinterpret_cast<AttachFn>(0x801a105c0ULL)(g_nade_actor, gun_root,
                                                               0x8058974c8ULL, 0);
                    // Placed on the hand every frame as well (as the chest magazines are).
                    g_nade_attached = false;
                    g_nade_actor_shown = true;
                    FollowNadeActor(gun);
                    LOG_INFO(Lib_Move,
                             "Grenade in hand: magazine {:#x} carries the grenade ({} static mesh "
                             "part(s), first given the grenade's model)",
                             g_nade_actor, swapped);
                    if (swapped > 0) {
                        return;
                    }
                    HideNadeActor();
                    g_nade_actor = 0;
                }
            }
        }
        const bool made = ShowNadeActor(gun, nade_mesh);
        LOG_INFO(Lib_Move, "Grenade in hand: the gun has no static mesh part to borrow; {}",
                 made ? "the grenade's own model is shown instead" : "no model could be made");
        return;
    }
    own_mesh = *reinterpret_cast<const u64*>(best + 0x698);
    g_nade_part = best;
    set_mesh(best, nade_mesh);
    if (g_nade_part_hidden) {
        reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(best, true, false);
    }
    // Into the palm (18 Dec, G: "floating about 3 inches above the hand"): moved by the hand's
    // offset from it, in its parent's axes, with USceneComponent::K2_AddRelativeLocation
    // (0x1d2ed20: this, delta in xmm0/xmm1, sweep, hit result, teleport); taken back on letting go.
    // nade_rot.txt in the launcher's folder (read at each grab, so it is tuned while playing): a
    // line per gun in the hand (the first for gun 0, the rifle; the second for gun 1, the pistol),
    // each pitch yaw roll in degrees then optionally x y z in centimetres along the hand's axes.
    // 18 Dec: from the rifle it sits the right way up, from the pistol upside down (its part
    // faces the other way), so the pistol's default is a half turn.
    {
        float t[3]{0.0f, 0.0f, g_held_gun == 1 ? 180.0f : 0.0f};
        float extra[3]{0.0f, 0.0f, 0.0f};
        if (const char* base = std::getenv("LOCALAPPDATA")) {
            const std::string path =
                std::string{base} + "\\com.fzh-resurrection.launcher\\nade_rot.txt";
            if (FILE* f = std::fopen(path.c_str(), "r")) {
                char line[256];
                for (u32 n = 0; std::fgets(line, sizeof(line), f) != nullptr; ++n) {
                    if (n != g_held_gun) {
                        continue;
                    }
                    float v[6]{};
                    const int got = std::sscanf(line, "%f %f %f %f %f %f", &v[0], &v[1], &v[2],
                                                &v[3], &v[4], &v[5]);
                    if (got >= 3) {
                        t[0] = v[0];
                        t[1] = v[1];
                        t[2] = v[2];
                    }
                    if (got == 6) {
                        extra[0] = v[3];
                        extra[1] = v[4];
                        extra[2] = v[5];
                    }
                    break;
                }
                std::fclose(f);
            }
        }
        const u64 parent = *reinterpret_cast<const u64*>(best + 0x100);
        if (ok_obj(parent, 0x1b0)) {
            const WorldPlace pp = ReadWorld(parent);
            const WorldPlace bp = ReadWorld(best);
            const Core::Vr::Vec3 e = Core::Vr::Rotate(hand.rot, {extra[0], extra[1], extra[2]});
            const Core::Vr::Vec3 d = Core::Vr::Rotate(
                Core::Vr::Conjugate(pp.rot), {hand.pos.x + e.x - bp.pos.x,
                                              hand.pos.y + e.y - bp.pos.y,
                                              hand.pos.z + e.z - bp.pos.z});
            const auto safe = [](float s) { return std::abs(s) > 1e-3f ? s : 1.0f; };
            g_nade_shift = {d.x / safe(pp.size.x), d.y / safe(pp.size.y), d.z / safe(pp.size.z)};
            AddRelative(best, g_nade_shift.x, g_nade_shift.y, g_nade_shift.z);
        }
        // Its up (local z) in the hand's axes, before and after the turn, to see it took.
        const auto up_in_hand = [&] {
            return Core::Vr::Rotate(Core::Vr::Conjugate(hand.rot),
                                    Core::Vr::Rotate(ReadWorld(best).rot, {0.0f, 0.0f, 1.0f}));
        };
        const Core::Vr::Vec3 up0 = up_in_hand();
        if (t[0] != 0.0f) {
            AddLocalTurn(best, t[0], 0.0f, 0.0f);
        }
        if (t[1] != 0.0f) {
            AddLocalTurn(best, 0.0f, t[1], 0.0f);
        }
        if (t[2] != 0.0f) {
            AddLocalTurn(best, 0.0f, 0.0f, t[2]);
        }
        g_nade_turn[0] = t[0];
        g_nade_turn[1] = t[1];
        g_nade_turn[2] = t[2];
        const Core::Vr::Vec3 up1 = up_in_hand();
        LOG_INFO(Lib_Move,
                 "Grenade in hand: gun {} turned ({} {} {}), moved ({} {} {}) cm; its up in the "
                 "hand's axes ({:.2f} {:.2f} {:.2f}) then ({:.2f} {:.2f} {:.2f})",
                 g_held_gun, t[0], t[1], t[2], extra[0], extra[1], extra[2], up0.x, up0.y, up0.z,
                 up1.x, up1.y, up1.z);
    }
    reinterpret_cast<SetVisible>(0x801d2b8d0ULL)(best, true, false);
    LOG_INFO(Lib_Move,
             "Grenade in hand: gun part {:#x} ({:.0f} cm from the hand, of {} mesh parts) wears "
             "the grenade mesh {:#x} from slot {} (its own {:#x})",
             best, std::sqrt(best_d), n_mesh, nade_mesh, slot, own_mesh);
}

// What the pawn keeps for its equipment (looking for a grenade model to hold, 18 Dec): the eight
// pointers after the Weapons array, and what each one is.
static void LogEquipment(u64 pawn) {
    if (pawn < 0x1000000000ULL || !Readable(pawn + 0x1938, 0x60)) {
        return;
    }
    const u64* p = reinterpret_cast<const u64*>(pawn + 0x1938);
    for (int k = 0; k < 12; ++k) {
        const u64 v = p[k];
        std::string what = "-";
        if (v >= 0x1000000000ULL && Readable(v, 8)) {
            const u64 vt = *reinterpret_cast<const u64*>(v);
            what = fmt::format("vtable {:#x}{}", vt, InTitleData(vt) ? " (object)" : "");
            if (!InTitleData(vt) && Readable(v, 0x10)) {
                // An array's data: its first two entries.
                const u64* a = reinterpret_cast<const u64*>(v);
                for (int i = 0; i < 2; ++i) {
                    if (a[i] >= 0x1000000000ULL && Readable(a[i], 0x400)) {
                        const u64 avt = *reinterpret_cast<const u64*>(a[i]);
                        const u64 root = *reinterpret_cast<const u64*>(a[i] + 0x158);
                        what += fmt::format(" [{}]: {:#x} vtable {:#x} root {:#x}", i, a[i], avt,
                                            root);
                    }
                }
            }
        }
        LOG_INFO(Lib_Move, "Grenade: pawn +{:#x} = {:#x} {}", 0x1938 + k * 8, v, what);
    }
}

bool FreeArmActive() {
    std::lock_guard lock{g_left_mutex};
    return g_left_valid && g_grip_known;
}

bool LeftHandNearGun() {
    // Within 15 cm of the gun, taken as a rod from the gun hand to a little past the front
    // grip: a squeeze there is on the gun, never a grenade (anywhere else throws as before).
    std::lock_guard lock{g_left_mutex};
    if (!g_left_valid || !g_grip_known) {
        return false;
    }
    const Core::Vr::Vec3 off = Core::Vr::Rotate(g_right_rot, g_grip_local);
    const float ax = off.x * 1.3f, ay = off.y * 1.3f, az = off.z * 1.3f;
    const float px = g_left[0] - g_right[0], py = g_left[1] - g_right[1],
                pz = g_left[2] - g_right[2];
    const float len2 = ax * ax + ay * ay + az * az;
    const float t =
        len2 > 1.0f ? std::clamp((px * ax + py * ay + pz * az) / len2, 0.0f, 1.0f) : 0.0f;
    const float dx = px - t * ax, dy = py - t * ay, dz = pz - t * az;
    return dx * dx + dy * dy + dz * dz < 15.0f * 15.0f;
}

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
    static u64 bone = 0;
    if (bone == 0) {
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&bone, u"l_weapon_ue", 1);
        LOG_INFO(Lib_Move, "Free arm: the left hand's prop bone is name {:#x}", bone);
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
        LOG_INFO(Lib_Move, "Free arm: magazine {:#x} into the left hand ({})", mag,
                 ok ? "attached" : "not attached");
        if (ok) {
            g_hand_mag = mag;
            // How it sits in the hand (17 Dec: at an angle as attached): pitch yaw roll in
            // degrees from mag_rot.txt in the launcher's folder, read each time so it can be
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
            if (const char* base = std::getenv("LOCALAPPDATA")) {
                const std::string path =
                    std::string{base} + "\\com.fzh-resurrection.launcher\\mag_rot.txt";
                if (FILE* f = std::fopen(path.c_str(), "r")) {
                    if (std::fscanf(f, "%f %f %f", &turn.pitch, &turn.yaw, &turn.roll) != 3) {
                        turn = {};
                    } else if (std::fscanf(f, "%f %f %f", &shift[0], &shift[1], &shift[2]) !=
                               3) {
                        shift[0] = shift[1] = shift[2] = 0.0f;
                    }
                    std::fclose(f);
                }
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
                LOG_INFO(Lib_Move, "Free arm: the left hand dropped the magazine{}",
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
    u64 bone{};             // the moving part's bone name (FName), for the white piece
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
};
static SpaceMap g_map{};
static std::mutex g_rack_spot_mutex;
static std::optional<Core::Vr::Vec3> g_rack_spot;

bool RackPartSpot(float out[3]) {
    std::lock_guard lock{g_rack_spot_mutex};
    if (!g_rack_spot) {
        return false;
    }
    out[0] = g_rack_spot->x;
    out[1] = g_rack_spot->y;
    out[2] = g_rack_spot->z;
    return true;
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

// Each frame while a rack is wanted: where the moving part is, in the tracker's space.
static void PlaceRackPart() {
    std::optional<Core::Vr::Vec3> spot;
    if (g_unracked_mag != 0 && g_unracked_gun != 0) {
        const u64 gun_mesh = g_mag_home_parent != 0
                                 ? g_mag_home_parent
                                 : *reinterpret_cast<const u64*>(g_unracked_gun + 0x158);
        static u64 last_mesh = 0;
        static const RackPart* part = nullptr;
        if (gun_mesh != last_mesh) {
            last_mesh = gun_mesh;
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
            const auto at = ToTracker({w.pos.x + r.x, w.pos.y + r.y, w.pos.z + r.z});
            const auto gun_at = ToTracker(w.pos);
            if (at && gun_at) {
                // The gun as we map it should be by the gun controller; if not, the map is
                // wrong, and the old guess stands.
                const float dx = gun_at->x - g_map.gun.x, dy = gun_at->y - g_map.gun.y,
                            dz = gun_at->z - g_map.gun.z;
                const float off = std::sqrt(dx * dx + dy * dy + dz * dz);
                static u32 logged = 0;
                if ((logged++ % 90) == 0) {
                    LOG_INFO(Lib_Move,
                             "Free arm: moving part mapped to ({:.2f} {:.2f} {:.2f}); the gun "
                             "maps {:.2f} m from the gun controller{}",
                             at->x, at->y, at->z, off, off > 0.35f ? ": not used" : "");
                }
                if (off <= 0.35f) {
                    // From the head, in the head's own axes (17 Dec: this tracker space is not
                    // the headset layer's: the glow landed 1.2 m behind the player).
                    spot = Core::Vr::Rotate(Core::Vr::Conjugate(g_map.head_rot),
                                            {at->x - g_map.head.x, at->y - g_map.head.y,
                                             at->z - g_map.head.z});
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
// collision off), one per spare up to 3, at the chest where the pouch reach takes one.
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
        if (const char* base = std::getenv("LOCALAPPDATA")) {
            const std::string path =
                std::string{base} + "\\com.fzh-resurrection.launcher\\grenade_hand.txt";
            if (FILE* f = std::fopen(path.c_str(), "r")) {
                int v = 1;
                if (std::fscanf(f, "%d", &v) == 1) {
                    on = v != 0;
                }
                std::fclose(f);
            }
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

static std::atomic<s32> g_hand_rounds{-1};
static std::optional<Core::Vr::Vec3> g_mag_spot; // under g_rack_spot_mutex

s32 HandMagazineRounds() {
    return g_hand_rounds.load();
}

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

// Each frame: the rounds in the magazine in the hand, and where the held gun's magazine is
// (from the head, in the head's axes, as the rack spot), so B can drop it into a hand there.
static void TendHandMagazine() {
    g_hand_rounds.store(g_hand_mag != 0 ? MagRounds(g_hand_mag) : -1);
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
                const auto at = ToTracker({m.pos.x + down.x, m.pos.y + down.y, m.pos.z + down.z});
                if (at) {
                    const float dx = at->x - g_map.gun.x, dy = at->y - g_map.gun.y,
                                dz = at->z - g_map.gun.z;
                    if (dx * dx + dy * dy + dz * dz <= 0.45f * 0.45f) {
                        spot = Core::Vr::Rotate(Core::Vr::Conjugate(g_map.head_rot),
                                                {at->x - g_map.head.x, at->y - g_map.head.y,
                                                 at->z - g_map.head.z});
                    }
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
            // The player's forward, in the game.
            // (The room's forward, as for where they sit below.)
            const auto w0 = ToWorld(g_map.head);
            const auto w1 = ToWorld({g_map.head.x, g_map.head.y, g_map.head.z - 1.0f});
            if (w0 && w1 && (f_local.x * f_local.x + f_local.y * f_local.y) > 1.0f) {
                const float yaw = std::atan2(w1->y - w0->y, w1->x - w0->x) -
                                  std::atan2(f_local.y, f_local.x);
                const Core::Vr::Quat level{0.0f, 0.0f, std::sin(yaw * 0.5f),
                                           std::cos(yaw * 0.5f)};
                rot = Core::Vr::Normalize(Core::Vr::Multiply(level, in_gun));
            }
        }
    }

    // Where: on the chest, 36 cm below the eyes, 7 cm in front (17 Dec: 15 cm floated 6 inches out; 2 cm was in the body and low), 8 cm apart.
    // The chest faces the room's forward (G plays seated), not the head's way (17 Dec: turning
    // the head swung them round in a circle).
    const Core::Vr::Vec3 fwd{0.0f, 0.0f, -1.0f};
    const Core::Vr::Vec3 side{-fwd.z, 0.0f, fwd.x};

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
                LOG_INFO(Lib_Move, "Free arm: chest magazine {} made: {:#x}", i, mag);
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
            const float across = (static_cast<float>(i) - 1.0f) * 0.08f;
            const Core::Vr::Vec3 t{g_map.head.x + fwd.x * 0.07f + side.x * across,
                                   g_map.head.y - 0.36f,
                                   g_map.head.z + fwd.z * 0.07f + side.z * across};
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
                         "Free arm: {} chest magazine(s) shown (pool spares), first at "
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
// destroy). Once per map; off with SHADPS4_VR_DUST=0. Only maps that load the effect have it.
static void TendDust(u64 pawn) {
    static const bool on = [] {
        const char* value = std::getenv("SHADPS4_VR_DUST");
        return value == nullptr || value[0] != '0';
    }();
    if (!on || pawn < 0x1000000000ULL || !Readable(pawn, 0x160) ||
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
    static u32 tries = 0;
    const u64 vt = *reinterpret_cast<const u64*>(pawn);
    const u64 world_fn = *reinterpret_cast<const u64*>(vt + 0x140);
    if (!InTitleCode(world_fn)) {
        return;
    }
    const u64 world = reinterpret_cast<GetWorldFn>(world_fn)(pawn);
    if (world == 0 || (world == done_world && pawn == done_pawn)) {
        return;
    }
    if (world != done_world) {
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
    // dust.txt in the launcher's folder (1 to 6, read at each map), else 2.
    s32 copies = 2;
    if (const char* base = std::getenv("LOCALAPPDATA")) {
        const std::string path = std::string{base} + "\\com.fzh-resurrection.launcher\\dust.txt";
        if (FILE* f = std::fopen(path.c_str(), "r")) {
            if (std::fscanf(f, "%d", &copies) != 1) {
                copies = 2;
            }
            std::fclose(f);
        }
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
    LOG_INFO(Lib_Move, "Dust: P_DustMotes_01 {:#x} round the player, {} times (last {:#x})",
             dust, copies, comp);
}

// Flickering lights (18 Dec, G: "a few flickering lights here and there, in the darker areas").
// Every object of the game is in GUObjectArray; it is found once from a known object (its
// InternalIndex at +0xc) by looking through the title's data for the table that holds it
// (chunked: a table of chunk pointers, 65536 items of 0x18 bytes each; or one flat table).
// Lights are the objects whose class is PointLightComponent or SpotLightComponent. Their
// brightness is +0x2a4 and their mobility +0x1be (0 static: ULightComponent::SetIntensity,
// 0x1ccc3e0, refuses those, so only the others are used). Up to 6 of the dimmest are picked
// per map; each is steady most of the time, then dips and flicks for a moment now and then.
// Off with SHADPS4_VR_FLICKER=0. Count from flicker.txt in the launcher's folder (0 to 12).
struct ObjTable {
    u64 chunks = 0; // FUObjectItem** (chunked)
    u64 flat = 0;   // FUObjectItem* (flat)
    u32 stride = 0x18;
    s32 count = 0;
};
static ObjTable g_objs{};
// A slot is read only when its memory is there (18 Dec: a wrong table, picked while the menu
// loaded, ran past its end and crashed the game). The last readable region is remembered.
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
static u64 ObjectAt(s32 i) {
    if (g_objs.chunks != 0) {
        const u64 slot = g_objs.chunks + static_cast<u64>(i / 65536) * 8;
        if (!SlotReadable(slot)) {
            return 0;
        }
        const u64 chunk = *reinterpret_cast<const u64*>(slot);
        if (chunk < 0x1000000000ULL) {
            return 0;
        }
        const u64 item = chunk + static_cast<u64>(i % 65536) * g_objs.stride;
        return SlotReadable(item) ? *reinterpret_cast<const u64*>(item) : 0;
    }
    if (g_objs.flat != 0) {
        const u64 item = g_objs.flat + static_cast<u64>(i) * g_objs.stride;
        return SlotReadable(item) ? *reinterpret_cast<const u64*>(item) : 0;
    }
    return 0;
}
static bool FindObjTable(u64 known) {
    if (g_objs.count > 0) {
        return true;
    }
    if (known < 0x1000000000ULL || !Readable(known, 0x20)) {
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
            // Chunked: q is the chunk table.
            const u64 chunk_slot = q + static_cast<u64>(idx / 65536) * 8;
            if (Readable(chunk_slot, 8)) {
                const u64 chunk = *reinterpret_cast<const u64*>(chunk_slot);
                const u64 item = chunk + static_cast<u64>(idx % 65536) * 0x18;
                if (chunk >= 0x1000000000ULL && Readable(item, 8) &&
                    *reinterpret_cast<const u64*>(item) == known) {
                    // MaxElements, NumElements follow the two pointers.
                    const s32 num = *reinterpret_cast<const s32*>(p + 0x14);
                    g_objs.chunks = q;
                    g_objs.count = (num > idx && num < 8000000) ? num : idx + 1;
                    LOG_INFO(Lib_Move,
                             "Lights: object table (chunked) at {:#x} -> {:#x}, {} objects", p, q,
                             g_objs.count);
                    return true;
                }
            }
            for (const u32 stride : {0x18u, 0x10u}) {
                const u64 item = q + static_cast<u64>(idx) * stride;
                if (Readable(item, 8) && *reinterpret_cast<const u64*>(item) == known) {
                    const s32 num = *reinterpret_cast<const s32*>(p + 0xc);
                    g_objs.flat = q;
                    g_objs.stride = stride;
                    g_objs.count = (num > idx && num < 8000000) ? num : idx + 1;
                    LOG_INFO(Lib_Move,
                             "Lights: object table (flat, {:#x} each) at {:#x} -> {:#x}, {} objects",
                             stride, p, q, g_objs.count);
                    return true;
                }
            }
        }
    }
    LOG_INFO(Lib_Move, "Lights: no object table found (object {:#x}, index {})", known, idx);
    g_objs.count = -1;
    return false;
}
// Brighter dark maps (18 Dec, G: "is there any way to automatically add to a map that's dark
// instant brightness"). Each new map is named (its World object is called after it) and logged;
// map_brightness.txt in the launcher's folder lists "L_Name points", brightness points added on
// that map (the launcher's Brightness, 50 to 120). The picture output adds it to the player's.
} // namespace Libraries::Move
namespace Core::Vr {
std::atomic<float> g_map_brightness_points{0.0f};
}
namespace Libraries::Move {
static std::string g_map_name; // the map in play, named by MapBrightness
static void MapBrightness(u64 world) {
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
    using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
    static u64 done_world = 0;
    if (world == done_world) {
        return;
    }
    done_world = world;
    static const char16_t* const names[] = {
        u"L_Apartments", u"L_Blacksite", u"L_Bunker", u"L_Cargo", u"L_Compound",
        u"L_Containment", u"L_Data", u"L_Docks", u"L_Embassy", u"L_FakeNews", u"L_Fob",
        u"L_Gauntlet", u"L_Hangar", u"L_Hotel", u"L_Lobby", u"L_OilRig", u"L_Prepper",
        u"L_Social", u"L_Tutorial", u"L_UCT", u"L_Warehouse", u"L_Limbo", u"L_MainMenu"};
    std::string& map = g_map_name;
    map = "unknown";
    for (const char16_t* n : names) {
        u64 name = 0;
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, n, 1);
        if (Readable(world + 0x18, 8) && *reinterpret_cast<const u64*>(world + 0x18) == name) {
            map.clear();
            for (const char16_t* c = n; *c != 0; ++c) {
                map.push_back(static_cast<char>(*c));
            }
            break;
        }
    }
    float points = 0.0f;
    if (const char* base = std::getenv("LOCALAPPDATA")) {
        const std::string path =
            std::string{base} + "\\com.fzh-resurrection.launcher\\map_brightness.txt";
        if (FILE* f = std::fopen(path.c_str(), "r")) {
            char line[128];
            while (std::fgets(line, sizeof(line), f) != nullptr) {
                char name[64]{};
                float v = 0.0f;
                if (std::sscanf(line, "%63s %f", name, &v) == 2 && map == name) {
                    points = std::clamp(v, -50.0f, 70.0f);
                }
            }
            std::fclose(f);
        }
    }
    Core::Vr::g_map_brightness_points.store(points);
    LOG_INFO(Lib_Move, "Map: {} (world {:#x}), brightness {:+.0f} points from map_brightness.txt",
             map, world, points);
}
// Flashing warning lights at spots on a map (19 Dec, G: Oil Rig, the Gigantics sign and the drill
// point). map_lights.txt in the launcher's folder, read again every 3 s (so spots are added while
// playing): "L_Map x y z red green blue brightness" per light, in game centimetres; each flashes
// on and off, every other one out of step.
static u32 g_flash_frames = 60; // frames on, then as many off (19 Dec: 30 was too quick for G)
static void MapLights(u64 world) {
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
    using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
    using SpawnFn = u64(PS4_SYSV_ABI*)(u64, u64, const float*, void*);
    using ParamsCtor = void(PS4_SYSV_ABI*)(void*);
    using SetXfFn = u8(PS4_SYSV_ABI*)(u64, const float*, u32, u64, u32);
    using SetIntensity = void(PS4_SYSV_ABI*)(u64, float);
    struct Light {
        float x, y, z, power;
        u8 r, g, b;
        u64 actor;
    };
    static u64 done_world = 0;
    static std::vector<Light> lights;
    static u32 frame = 0;
    static auto last_read = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    if (world == 0) {
        return;
    }
    if (world != done_world) {
        done_world = world;
        lights.clear(); // the old map's actors went with it
        last_read = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - last_read > std::chrono::seconds(3)) {
        last_read = now;
        std::vector<Light> wanted;
        if (const char* base = std::getenv("LOCALAPPDATA")) {
            const std::string path =
                std::string{base} + "\\com.fzh-resurrection.launcher\\map_lights.txt";
            if (FILE* f = std::fopen(path.c_str(), "r")) {
                char line[256];
                while (std::fgets(line, sizeof(line), f) != nullptr) {
                    char name[64]{};
                    Light l{};
                    int r = 0, g = 0, b = 0;
                    // "flash <seconds>": how long each light stays on, then off (19 Dec, G:
                    // "can the flash be slowed down").
                    float secs = 0.0f;
                    if (std::sscanf(line, "flash %f", &secs) == 1 && secs > 0.05f && secs < 10.0f) {
                        g_flash_frames = static_cast<u32>(secs * 60.0f);
                        continue;
                    }
                    if (std::sscanf(line, "%63s %f %f %f %d %d %d %f", name, &l.x, &l.y, &l.z, &r,
                                    &g, &b, &l.power) == 8 &&
                        g_map_name == name) {
                        l.r = static_cast<u8>(std::clamp(r, 0, 255));
                        l.g = static_cast<u8>(std::clamp(g, 0, 255));
                        l.b = static_cast<u8>(std::clamp(b, 0, 255));
                        wanted.push_back(l);
                    }
                }
                std::fclose(f);
            }
        }
        // Kept where the same spot is still listed; others sent away.
        for (auto& w : wanted) {
            for (auto& l : lights) {
                if (l.actor != 0 && l.x == w.x && l.y == w.y && l.z == w.z) {
                    w.actor = l.actor;
                    l.actor = 0;
                }
            }
        }
        for (auto& l : lights) {
            if (l.actor >= 0x1000000000ULL && Readable(l.actor, 0x160)) {
                alignas(16) float xf[12]{0, 0, 0, 1, 0, 0, -100000.0f, 0, 1, 1, 1, 0};
                reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(l.actor, xf, 0, 0, 0);
            }
        }
        lights = std::move(wanted);
        u64 cls = 0;
        for (auto& l : lights) {
            if (l.actor != 0) {
                continue;
            }
            if (cls == 0) {
                u64 name = 0;
                reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, u"PointLight", 1);
                cls = reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, name, false, true, 0, 0);
                if (cls < 0x1000000000ULL) {
                    LOG_INFO(Lib_Move, "Map lights: no PointLight class");
                    return;
                }
            }
            alignas(16) u8 params[0x40]{};
            reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
            params[0x28] = 1;
            alignas(16) float xf[12]{0, 0, 0, 1, l.x, l.y, l.z, 0, 1, 1, 1, 0};
            const u64 actor = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, xf, params);
            const u64 comp = actor >= 0x1000000000ULL && Readable(actor, 0x160)
                                 ? *reinterpret_cast<const u64*>(actor + 0x158)
                                 : 0;
            if (comp < 0x1000000000ULL || !Readable(comp, 0x2b0)) {
                LOG_INFO(Lib_Move, "Map lights: light not made at ({:.0f} {:.0f} {:.0f})", l.x,
                         l.y, l.z);
                l.actor = 1;
                continue;
            }
            *reinterpret_cast<u8*>(comp + 0x1be) = 2; // movable
            u8* c = reinterpret_cast<u8*>(comp + 0x2a8);
            c[0] = l.b;
            c[1] = l.g;
            c[2] = l.r;
            l.actor = actor;
            LOG_INFO(Lib_Move, "Map lights: {} light at ({:.0f} {:.0f} {:.0f}), colour {} {} {}",
                     g_map_name, l.x, l.y, l.z, l.r, l.g, l.b);
        }
    }
    // Flashing: about once a second, on for half of it; every other light out of step.
    ++frame;
    for (size_t i = 0; i < lights.size(); ++i) {
        const u64 a = lights[i].actor;
        if (a < 0x1000000000ULL || !Readable(a, 0x160)) {
            continue;
        }
        const u64 comp = *reinterpret_cast<const u64*>(a + 0x158);
        if (comp < 0x1000000000ULL || !Readable(comp, 0x2b0)) {
            continue;
        }
        const bool on = ((frame / std::max<u32>(g_flash_frames, 1)) + i) % 2 == 0;
        reinterpret_cast<SetIntensity>(0x801ccc3e0ULL)(comp, on ? lights[i].power : 0.0f);
    }
}
// The gun's moving reload part shown white (19 Dec, G: "the moving parts that are part of the
// firing sequence coloured white, like we've got on our game"). The guns are one model with one
// skin, so a white box is fixed over the charging handle (or a pistol's slide) on its own bone,
// and moves with it. white_parts.txt in the launcher's folder, read every 3 s while playing:
//   material <path>                         the box's look (default a white light material)
//   handle <long> <wide> <tall> <fwd> <up>  cm, for charging handles, cocking levers, bolts
//   slide  <long> <wide> <tall> <fwd> <up>  cm, for a pistol's slide
//   off                                     no white pieces
struct WhitePiece {
    u64 gun{};
    u64 mesh{};
    u64 actor{};
    bool attached{};
    u32 version{}; // the white_parts.txt read it was last placed with
};
static void WhiteParts(u64 world) {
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
    struct Size {
        float len, wide, tall, fwd, up;
    };
    // Off unless white_parts.txt asks for it (19 Dec: not yet reliable; the orb is the cue).
    static bool enabled = false;
    static std::string material =
        "/Game/Main/Art/Environment/Arch/FakeNews/Stage_Walls/Materials/"
        "MI_WhiteLight_01.MI_WhiteLight_01";
    static Size handle{2.5f, 4.0f, 1.5f, 0.0f, 0.0f};
    static Size slide{5.0f, 2.8f, 2.8f, 0.0f, 0.0f};
    static u64 done_world = 0;
    static std::vector<WhitePiece> pieces;
    static u64 cube = 0, mat = 0, cls = 0;
    static std::string loaded_material;
    static auto last_read = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    static u64 last_shown = 0;
    static u32 version = 1;
    if (world == 0) {
        return;
    }
    if (world != done_world) {
        done_world = world;
        pieces.clear(); // the old map's actors went with it
        last_shown = 0;
    }
    bool replace = false;
    const auto now = std::chrono::steady_clock::now();
    if (now - last_read > std::chrono::seconds(3)) {
        last_read = now;
        if (const char* base = std::getenv("LOCALAPPDATA")) {
            const std::string path =
                std::string{base} + "\\com.fzh-resurrection.launcher\\white_parts.txt";
            if (FILE* f = std::fopen(path.c_str(), "r")) {
                bool on = true;
                Size h = handle, s = slide;
                std::string m = material;
                char line[512];
                while (std::fgets(line, sizeof(line), f) != nullptr) {
                    char word[400]{};
                    Size z{};
                    if (std::sscanf(line, "handle %f %f %f %f %f", &z.len, &z.wide, &z.tall,
                                    &z.fwd, &z.up) == 5) {
                        h = z;
                    } else if (std::sscanf(line, "slide %f %f %f %f %f", &z.len, &z.wide,
                                           &z.tall, &z.fwd, &z.up) == 5) {
                        s = z;
                    } else if (std::sscanf(line, "material %399s", word) == 1) {
                        m = word;
                    } else if (std::strncmp(line, "off", 3) == 0) {
                        on = false;
                    }
                }
                std::fclose(f);
                replace = on != enabled || m != material ||
                          std::memcmp(&h, &handle, sizeof(Size)) != 0 ||
                          std::memcmp(&s, &slide, sizeof(Size)) != 0;
                if (replace) {
                    ++version; // every gun's piece is placed again when next shown
                }
                enabled = on;
                handle = h;
                slide = s;
                material = m;
            }
        }
    }
    const auto show = [](u64 actor, bool visible) {
        if (actor < 0x1000000000ULL || !Readable(actor, 0x160)) {
            return;
        }
        const u64 fn =
            *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(actor) + 0x2c0);
        if (InTitleCode(fn)) {
            reinterpret_cast<SetBoolFn>(fn)(actor, visible ? 0 : 1);
        }
    };
    const u64 gun = g_held_gun_ptr;
    // Only while reloading (19 Dec, G: "I thought it appears when you're reloading. It's there
    // all the time now"): from a magazine on its way to the gun until the handle is pulled.
    const bool reloading = g_needs_rack.load() || g_mag_to_well_cm.load() >= 0.0f;
    const bool want = enabled && reloading && gun >= 0x1000000000ULL && !g_grenade_held.load() &&
                      Readable(gun, 0x160);
    // Only the held gun's piece shows.
    const u64 shown = want ? gun : 0;
    if (shown != last_shown || replace) {
        for (const WhitePiece& p : pieces) {
            show(p.actor, p.gun == shown);
        }
        last_shown = shown;
    }
    if (!want) {
        return;
    }
    WhitePiece* piece = nullptr;
    for (WhitePiece& p : pieces) {
        if (p.gun == gun) {
            piece = &p;
        }
    }
    if (piece != nullptr && piece->actor >= 0x1000000000ULL && piece->version != version) {
        replace = true; // sizes changed since this gun's piece was placed
    }
    if (piece != nullptr && piece->actor != 0 && !replace) {
        return; // made and fixed on: it moves with the gun by itself
    }
    if (!replace) {
        static u32 tick = 0; // a look for the model every 2 s at most
        if ((tick++ % 120) != 0) {
            return;
        }
    }
    // The gun's model and its moving part.
    u64 mesh = *reinterpret_cast<const u64*>(gun + 0x158);
    const RackPart* part = mesh >= 0x1000000000ULL ? FindRackPart(mesh) : nullptr;
    if ((part == nullptr || !part->found) && g_mag_home_parent >= 0x1000000000ULL &&
        g_unracked_gun == gun && Readable(g_mag_home_parent, 0xa00)) {
        mesh = g_mag_home_parent;
        part = FindRackPart(mesh);
    }
    // 19 Dec test: the gun's root is not its model ("no moving part found" on every gun), so the
    // gun's own fields are looked through for the component that carries the gun's skeleton.
    // 19 Dec test 2: the model first found (+0x3c8) put the piece 1.5 m in front of the player:
    // the gun has more than one model. The one used is the one at the gun controller (as
    // PlaceRackPart checks), else none.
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
    if (part != nullptr && part->found && at_hand(mesh) > 0.35f) {
        part = nullptr;
    }
    if (part == nullptr || !part->found) {
        part = nullptr;
        for (u64 off = 0x160; off < 0x800; off += 8) {
            if (!Readable(gun + off, 8)) {
                break;
            }
            const u64 c = *reinterpret_cast<const u64*>(gun + off);
            if (c < 0x1000000000ULL || (c & 7) != 0 || c == gun || !Readable(c, 0xa00) ||
                !InTitleData(*reinterpret_cast<const u64*>(c))) {
                continue;
            }
            const RackPart* p = FindRackPart(c);
            if (p != nullptr && p->found) {
                const float d = at_hand(c);
                LOG_INFO(Lib_Move,
                         "White parts: gun {:#x} has a model at +{:#x} ({:#x}), {:.2f} m from the "
                         "gun controller",
                         gun, off, c, d);
                if (d <= 0.35f) {
                    mesh = c;
                    part = p;
                    break;
                }
            }
        }
    }
    if (piece == nullptr) {
        pieces.push_back({.gun = gun});
        piece = &pieces.back();
    }
    if (part == nullptr || !part->found || part->bone == 0 || !Readable(mesh, 0x1b0)) {
        // Looked for again in 2 s (the gun may not be at the hand yet).
        static u32 misses = 0;
        if ((misses++ % 20) == 0) {
            LOG_INFO(Lib_Move, "White parts: gun {:#x}: no model with a moving part at the hand",
                     gun);
        }
        return;
    }
    // Made once per gun.
    if (piece->actor < 0x1000000000ULL) {
        if (cls == 0) {
            u64 name = 0;
            reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, u"StaticMeshActor", 1);
            cls = reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, name, false, true, 0, 0);
            cube = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(0, 0, u"/Engine/BasicShapes/Cube.Cube",
                                                            nullptr, 0, 0, true);
        }
        if (loaded_material != material) {
            loaded_material = material;
            std::u16string wm(material.begin(), material.end());
            mat = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(0, 0, wm.c_str(), nullptr, 0, 0, true);
            LOG_INFO(Lib_Move, "White parts: material {} ({:#x})", material, mat);
        }
        if (cls < 0x1000000000ULL || cube < 0x1000000000ULL) {
            piece->actor = 1;
            LOG_INFO(Lib_Move, "White parts: cannot make one (class {:#x}, cube {:#x})", cls,
                     cube);
            return;
        }
        alignas(16) u8 params[0x40]{};
        reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
        params[0x28] = 1;
        alignas(16) float xf[12]{0, 0, 0, 1, 0, 0, -100000.0f, 0, 0.01f, 0.01f, 0.01f, 0};
        const u64 actor = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, xf, params);
        const u64 comp = actor >= 0x1000000000ULL && Readable(actor, 0x160)
                             ? *reinterpret_cast<const u64*>(actor + 0x158)
                             : 0;
        if (comp < 0x1000000000ULL || !Readable(comp, 0x6a0)) {
            piece->actor = 1;
            LOG_INFO(Lib_Move, "White parts: piece not made ({:#x})", actor);
            return;
        }
        *reinterpret_cast<u8*>(comp + 0x1be) = 2; // movable
        reinterpret_cast<SetBoolFn>(0x801a0e0f0ULL)(actor, 0); // no collision
        const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(comp) + 0x868);
        const bool ok = InTitleCode(fn) && reinterpret_cast<SetMeshFn>(fn)(comp, cube);
        piece->actor = actor;
        piece->attached = false;
        LOG_INFO(Lib_Move, "White parts: piece {:#x} made for gun {:#x} ({})", actor, gun,
                 ok ? "cube set" : "cube refused");
    } else if (loaded_material != material) {
        loaded_material = material;
        std::u16string wm(material.begin(), material.end());
        mat = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(0, 0, wm.c_str(), nullptr, 0, 0, true);
        LOG_INFO(Lib_Move, "White parts: material {} ({:#x})", material, mat);
    }
    const u64 comp = *reinterpret_cast<const u64*>(piece->actor + 0x158);
    if (mat >= 0x1000000000ULL && comp >= 0x1000000000ULL && Readable(comp, 0x6a0)) {
        const u64 mfn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(comp) + 0x518);
        if (InTitleCode(mfn)) {
            reinterpret_cast<SetMatFn>(mfn)(comp, 0, mat);
        }
    }
    // Where the part is now: the bone's place on the model, turned to lie along the barrel.
    const Size& z = part->kind == 3 ? slide : handle;
    const Core::Vr::Vec3 a = part->axis;
    Core::Vr::Quat along{0.0f, -a.z, a.y, 1.0f + a.x}; // turns the box's X onto the barrel
    if (along.w < 1e-4f) {
        along = {0.0f, 0.0f, 1.0f, 0.0f};
    }
    along = Core::Vr::Normalize(along);
    const Core::Vr::Vec3 local{part->local.x + a.x * z.fwd, part->local.y + a.y * z.fwd,
                               part->local.z + a.z * z.fwd + z.up};
    const WorldPlace w = ReadWorld(mesh);
    const Core::Vr::Vec3 r =
        Core::Vr::Rotate(w.rot, {local.x * w.size.x, local.y * w.size.y, local.z * w.size.z});
    const Core::Vr::Quat q = Core::Vr::Multiply(w.rot, along);
    alignas(16) float xf[12]{q.x,
                             q.y,
                             q.z,
                             q.w,
                             w.pos.x + r.x,
                             w.pos.y + r.y,
                             w.pos.z + r.z,
                             0.0f,
                             z.len / 100.0f * w.size.x,
                             z.wide / 100.0f * w.size.y,
                             z.tall / 100.0f * w.size.z,
                             0.0f};
    reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(piece->actor, xf, 0, 0, 0);
    if (piece->mesh != mesh) {
        piece->attached = false; // on another of the gun's models before
    }
    if (!piece->attached) {
        // Fixed on the moving part's bone, keeping the place just set (as the grenade).
        piece->attached =
            reinterpret_cast<AttachFn>(0x801a105c0ULL)(piece->actor, mesh, 0x8058974c8ULL,
                                                       part->bone) != 0;
        reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(piece->actor, xf, 0, 0, 0);
    }
    piece->mesh = mesh;
    piece->version = version;
    show(piece->actor, true);
    LOG_INFO(Lib_Move,
             "White parts: on gun {:#x}, part {} ({:.1f} x {:.1f} x {:.1f} cm) at ({:.0f} {:.0f} "
             "{:.0f}), fixed on its bone: {}",
             gun, part->kind, z.len, z.wide, z.tall, xf[4], xf[5], xf[6],
             piece->attached ? "yes" : "no");
}
static void TendLights(u64 pawn, u64 world) {
    static const bool on = [] {
        const char* value = std::getenv("SHADPS4_VR_FLICKER");
        return value == nullptr || value[0] != '0';
    }();
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
    using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
    using SetIntensity = void(PS4_SYSV_ABI*)(u64, float);
    struct Flicker {
        u64 light;
        float base;
        u32 next;  // frame of the next flicker
        u32 until; // flickering until this frame
    };
    static u64 done_world = 0;
    static std::vector<Flicker> lights;
    static u32 frame = 0;
    static u32 rng = 0x12345u;
    const auto rand = [] {
        rng = rng * 1664525u + 1013904223u;
        return rng >> 8;
    };
    ++frame;
    if (!on || g_objs.count < 0 || world == 0) {
        return;
    }
    if (world != done_world) {
        lights.clear();
        if (frame % 120 != 0) { // a look once the map has settled
            return;
        }
        done_world = world;
        if (!FindObjTable(pawn)) {
            return;
        }
        u64 classes[2]{};
        const char16_t* names[2]{u"PointLightComponent", u"SpotLightComponent"};
        for (int i = 0; i < 2; ++i) {
            u64 name = 0;
            reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, names[i], 1);
            classes[i] = reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, name, false, true, 0, 0);
        }
        s32 wanted = 6;
        if (const char* base = std::getenv("LOCALAPPDATA")) {
            const std::string path =
                std::string{base} + "\\com.fzh-resurrection.launcher\\flicker.txt";
            if (FILE* f = std::fopen(path.c_str(), "r")) {
                if (std::fscanf(f, "%d", &wanted) != 1) {
                    wanted = 6;
                }
                std::fclose(f);
            }
        }
        wanted = std::clamp(wanted, 0, 12);
        std::vector<Flicker> found;
        s32 n_lights = 0, n_static = 0;
        const s32 count = g_objs.count;
        for (s32 i = 0; i < count; ++i) {
            const u64 o = ObjectAt(i);
            if (o < 0x1000000000ULL || !Readable(o, 0x2b0)) {
                continue;
            }
            const u64 cls = *reinterpret_cast<const u64*>(o + 0x10);
            if (cls == 0 || (cls != classes[0] && cls != classes[1])) {
                continue;
            }
            // Not a class default or archetype (flags +0x8: 0x10, 0x20).
            if ((*reinterpret_cast<const u32*>(o + 0x8) & 0x30) != 0) {
                continue;
            }
            ++n_lights;
            const u8 mobility = *reinterpret_cast<const u8*>(o + 0x1be);
            const float brightness = *reinterpret_cast<const float*>(o + 0x2a4);
            if (mobility == 0) {
                ++n_static;
                continue;
            }
            if (!(brightness > 0.0f) || brightness > 1.0e6f) {
                continue;
            }
            found.push_back({o, brightness, 0, 0});
        }
        // The dimmest ones (the darker areas).
        std::sort(found.begin(), found.end(),
                  [](const Flicker& a, const Flicker& b) { return a.base < b.base; });
        if (static_cast<s32>(found.size()) > wanted) {
            found.resize(static_cast<size_t>(wanted));
        }
        for (auto& l : found) {
            l.next = frame + 60 + rand() % 600;
        }
        lights = std::move(found);
        LOG_INFO(Lib_Move,
                 "Lights: {} lights in the objects ({} fixed, cannot change); flickering {} "
                 "(classes {:#x} {:#x})",
                 n_lights, n_static, lights.size(), classes[0], classes[1]);
        for (const auto& l : lights) {
            LOG_INFO(Lib_Move, "Lights: flickers {:#x}, brightness {:.1f}", l.light, l.base);
        }
        return;
    }
    for (auto& l : lights) {
        if (!Readable(l.light, 0x2b0) || *reinterpret_cast<const u64*>(l.light + 0x10) == 0) {
            l.light = 0;
            continue;
        }
        float k = 1.0f;
        if (frame >= l.next && l.until == 0) {
            l.until = frame + 10 + rand() % 50; // a moment: 0.1 to 0.6 s
        }
        if (l.until != 0) {
            if (frame >= l.until) {
                l.until = 0;
                l.next = frame + 180 + rand() % 900; // again in 2 to 12 s
            } else {
                const u32 r = rand() % 100;
                k = r < 45 ? 0.05f : (r < 70 ? 0.4f : 1.0f);
            }
        }
        const float want = l.base * k;
        if (*reinterpret_cast<const float*>(l.light + 0x2a4) != want) {
            reinterpret_cast<SetIntensity>(0x801ccc3e0ULL)(l.light, want);
        }
    }
    std::erase_if(lights, [](const Flicker& l) { return l.light == 0; });
}

// Christmas corner in the main menu (18 Dec, G: "a Christmas tree with presents and some tinsel
// and lighting"). The game has no tree, so: a potted plant, the hotel's string lights, cardboard
// boxes as presents. Only in the main menu (its cable mesh SM_MainMenuWires_01 is loaded there).
// Each is a StaticMeshActor made with SpawnActor (0x1facf90), its mesh component set movable
// (mobility +0x1be = 2, else a placed mesh will not take a new model), given the model loaded with
// StaticLoadObject, and placed with SetActorTransform (0x1a1ec30) from where the player first
// stood, facing their way. xmas.txt in the launcher's folder (read every 2 s, so it is placed
// live): one line per thing: model path, forward right up in cm, turn in degrees, size.
// 18 Dec (G: the corner was there at first, but not back in the menu after a match): the new
// menu world can sit at the old one's address, so leaving the menu says to start afresh.
static bool g_xmas_left = false;
static void TendXmas(u64 world, const WorldPlace& start) {
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
    using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
    using LoadFn = u64(PS4_SYSV_ABI*)(u64, u64, const char16_t*, const char16_t*, u32, u64, bool);
    using SpawnFn = u64(PS4_SYSV_ABI*)(u64, u64, const float*, void*);
    using ParamsCtor = void(PS4_SYSV_ABI*)(void*);
    using SetXfFn = u8(PS4_SYSV_ABI*)(u64, const float*, u32, u64, u32);
    using SetMeshFn = bool(PS4_SYSV_ABI*)(u64, u64);
    struct Thing {
        std::string path;
        float fwd, right, up, turn, size;
        u64 actor;
        std::string material; // optional: a material path after the size (a coloured glow)
        // Where the model's middle sits from its pivot, at size 1 (18 Dec: the hotel's string
        // lights are modelled where they hang in the hotel, far from their pivot, so they never
        // showed); taken off so the middle lands on the spot asked for.
        Core::Vr::Vec3 centre;
        bool measured;
        // A coloured light (line "light fwd right up red green blue brightness"): twinkles.
        bool light;
        u8 r, g, b;
        float power;
        u32 phase;
    };
    using SetIntensity = void(PS4_SYSV_ABI*)(u64, float);
    static const bool on = [] {
        const char* value = std::getenv("SHADPS4_VR_XMAS");
        return value != nullptr && value[0] == '1'; // off unless asked for (19 Dec: menu crashes)
    }();
    static u64 done_world = 0;
    static bool in_menu = false;
    static WorldPlace origin{};
    static std::vector<Thing> things;
    static u32 frame = 0;
    if (!on || world == 0) {
        return;
    }
    // Twinkling: each light fades between dim and bright on its own beat.
    ++frame;
    for (auto& t : things) {
        if (!t.light || t.actor < 0x1000000000ULL || !Readable(t.actor, 0x160)) {
            continue;
        }
        const u64 comp = *reinterpret_cast<const u64*>(t.actor + 0x158);
        if (comp < 0x1000000000ULL || !Readable(comp, 0x2b0)) {
            continue;
        }
        const float s = 0.5f + 0.5f * std::sin((frame + t.phase) * 0.12f);
        reinterpret_cast<SetIntensity>(0x801ccc3e0ULL)(comp, t.power * (0.15f + 0.85f * s * s));
    }
    if (frame % 60 != 0) {
        return;
    }
    const auto find = [](const char16_t* text) {
        u64 name = 0;
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, text, 1);
        return reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, name, false, true, 0, 0);
    };
    if (g_xmas_left) {
        g_xmas_left = false;
        done_world = 0;
    }
    if (world != done_world) {
        done_world = world;
        things.clear();
        in_menu = true;
        origin = start;
        LOG_INFO(Lib_Move, "Christmas: main menu world {:#x}, placed from ({:.0f} {:.0f} {:.0f})",
                 world, origin.pos.x, origin.pos.y, origin.pos.z);
    }
    if (!in_menu) {
        return;
    }
    // The list, from xmas.txt (written with the defaults the first time).
    std::string path;
    if (const char* base = std::getenv("LOCALAPPDATA")) {
        path = std::string{base} + "\\com.fzh-resurrection.launcher\\xmas.txt";
    }
    if (path.empty()) {
        return;
    }
    if (FILE* f = std::fopen(path.c_str(), "r"); f == nullptr) {
        if (FILE* w = std::fopen(path.c_str(), "w")) {
            std::fputs(
                "# Christmas corner: model, forward right up (cm), turn, size. light forward right up red green blue brightness\n"
                "/Game/Main/Art/Environment/Props/Global/PlantPotted_01/Meshes/Kit/SM_PlantPotted_01_01.SM_PlantPotted_01_01 80 160 0 0 1.6\n"
                "light 80 130 120 255 20 20 3000\n"
                "light 110 165 170 20 255 40 3000\n"
                "light 50 175 200 40 80 255 3000\n"
                "light 80 190 90 255 180 20 3000\n"
                "light 80 90 260 255 20 20 6000\n"
                "light 80 40 260 20 255 40 6000\n"
                "light 80 -10 260 40 80 255 6000\n"
                "light 80 -60 260 255 180 20 6000\n"
                "light 80 -110 260 255 20 20 6000\n"
                "light 80 -160 260 20 255 40 6000\n"
                "light 80 -210 260 40 80 255 6000\n"
                "/Game/Main/Art/Environment/Arch/Hotel/HotelAtrium_01/Meshes/Parts/SM_HotelAtrium_01_StringLight_01.SM_HotelAtrium_01_StringLight_01 80 40 290 12 1.5 /Game/Main/Art/Weapons/Global/Attach/Trinket/GlowStick_01/Materials/MI_Global_Attach_Trinket_GlowStick_01.MI_Global_Attach_Trinket_GlowStick_01\n"
                "/Game/Main/Art/Environment/Arch/Hotel/HotelAtrium_01/Meshes/Parts/SM_HotelAtrium_01_StringLight_01.SM_HotelAtrium_01_StringLight_01 80 40 280 -12 1.5 /Game/Main/Art/Weapons/Global/Attach/Trinket/GlowStick_01/Materials/MI_Global_Attach_Trinket_GlowStick_02.MI_Global_Attach_Trinket_GlowStick_02\n",
                w);
            std::fclose(w);
        }
    } else {
        std::fclose(f);
    }
    std::vector<Thing> wanted;
    if (FILE* f = std::fopen(path.c_str(), "r")) {
        char line[512];
        while (std::fgets(line, sizeof(line), f)) {
            char model[400]{};
            Thing t{};
            t.size = 1.0f;
            if (line[0] == '#') {
                continue;
            }
            if (std::strncmp(line, "light ", 6) == 0) {
                int r = 255, g = 255, b = 255;
                t.power = 300.0f;
                if (std::sscanf(line + 6, "%f %f %f %d %d %d %f", &t.fwd, &t.right, &t.up, &r, &g,
                                &b, &t.power) < 3) {
                    continue;
                }
                t.light = true;
                t.r = static_cast<u8>(std::clamp(r, 0, 255));
                t.g = static_cast<u8>(std::clamp(g, 0, 255));
                t.b = static_cast<u8>(std::clamp(b, 0, 255));
                t.phase = static_cast<u32>(wanted.size()) * 37u;
                t.path = "light";
                wanted.push_back(t);
                continue;
            }
            // Only a full model path (18 Dec: a bare word crashed StaticLoadObject).
            char material[400]{};
            if (std::sscanf(line, "%399s %f %f %f %f %f %399s", model, &t.fwd, &t.right, &t.up,
                            &t.turn, &t.size, material) < 4 ||
                model[0] != '/' || std::strchr(model, '.') == nullptr) {
                continue;
            }
            t.path = model;
            if (material[0] == '/' && std::strchr(material, '.') != nullptr) {
                t.material = material;
                t.path += std::string{" "} + material; // a new material makes it anew
            }
            wanted.push_back(t);
        }
        std::fclose(f);
    }
    // Keep the ones already made (same model, same place in the list).
    for (size_t i = 0; i < wanted.size(); ++i) {
        if (i < things.size() && things[i].path == wanted[i].path) {
            wanted[i].actor = things[i].actor;
            wanted[i].centre = things[i].centre;
            wanted[i].measured = things[i].measured;
            if (wanted[i].light && wanted[i].actor >= 0x1000000000ULL &&
                Readable(wanted[i].actor, 0x160)) {
                const u64 comp = *reinterpret_cast<const u64*>(wanted[i].actor + 0x158);
                if (comp >= 0x1000000000ULL && Readable(comp, 0x2b0)) {
                    u8* c = reinterpret_cast<u8*>(comp + 0x2a8); // LightColor, B G R A
                    c[0] = wanted[i].b;
                    c[1] = wanted[i].g;
                    c[2] = wanted[i].r;
                }
            }
        }
    }
    for (size_t i = 0; i < things.size(); ++i) {
        const bool kept = i < wanted.size() && wanted[i].actor == things[i].actor;
        if (!kept && things[i].actor >= 0x1000000000ULL && Readable(things[i].actor, 0x160)) {
            // Not wanted any more: shrunk away.
            alignas(16) float xf[12]{0, 0, 0, 1, 0, 0, -100000.0f, 0, 0.001f, 0.001f, 0.001f, 0};
            reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(things[i].actor, xf, 0, 0, 0);
        }
    }
    const Core::Vr::Vec3 f3 = Core::Vr::Rotate(origin.rot, {1.0f, 0.0f, 0.0f});
    const float yaw0 = std::atan2(f3.y, f3.x);
    const Core::Vr::Vec3 fwd{std::cos(yaw0), std::sin(yaw0), 0.0f};
    const Core::Vr::Vec3 right{-std::sin(yaw0), std::cos(yaw0), 0.0f};
    for (auto& t : wanted) {
        if (t.actor != 0 && !Readable(t.actor, 0x160)) {
            t.actor = 0;
        }
        if (t.actor == 0 && t.light) {
            const u64 cls = find(u"PointLight");
            if (cls < 0x1000000000ULL) {
                LOG_INFO(Lib_Move, "Christmas: no PointLight class");
                t.actor = 1;
                continue;
            }
            alignas(16) u8 params[0x40]{};
            reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
            params[0x28] = 1;
            alignas(16) float xf[12]{0, 0, 0, 1, origin.pos.x, origin.pos.y, origin.pos.z, 0,
                                     1, 1, 1, 0};
            const u64 actor = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, xf, params);
            const u64 comp = actor >= 0x1000000000ULL
                                 ? *reinterpret_cast<const u64*>(actor + 0x158)
                                 : 0;
            if (comp < 0x1000000000ULL || !Readable(comp, 0x2b0)) {
                LOG_INFO(Lib_Move, "Christmas: light not made ({:#x})", actor);
                t.actor = 1;
                continue;
            }
            u8* c = reinterpret_cast<u8*>(comp + 0x2a8);
            LOG_INFO(Lib_Move,
                     "Christmas: light {:#x}: mobility {}, brightness {:.0f}, colour {} {} {} {}",
                     actor, *reinterpret_cast<const u8*>(comp + 0x1be),
                     *reinterpret_cast<const float*>(comp + 0x2a4), c[0], c[1], c[2], c[3]);
            *reinterpret_cast<u8*>(comp + 0x1be) = 2; // movable
            c[0] = t.b;
            c[1] = t.g;
            c[2] = t.r;
            reinterpret_cast<SetIntensity>(0x801ccc3e0ULL)(comp, t.power);
            t.actor = actor;
        }
        if (t.actor == 0) {
            const u64 cls = find(u"StaticMeshActor");
            const std::string model_path = t.path.substr(0, t.path.find(' '));
            std::u16string wide(model_path.begin(), model_path.end());
            const u64 mesh = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(0, 0, wide.c_str(), nullptr,
                                                                      0, 0, true);
            if (cls < 0x1000000000ULL || mesh < 0x1000000000ULL) {
                LOG_INFO(Lib_Move, "Christmas: cannot make {} (class {:#x}, model {:#x})", t.path,
                         cls, mesh);
                t.actor = 1; // not tried again on this map
                continue;
            }
            alignas(16) u8 params[0x40]{};
            reinterpret_cast<ParamsCtor>(0x8025aef90ULL)(params);
            params[0x28] = 1;
            alignas(16) float xf[12]{0, 0, 0, 1, origin.pos.x, origin.pos.y, origin.pos.z, 0,
                                     1, 1, 1, 0};
            const u64 actor = reinterpret_cast<SpawnFn>(0x801facf90ULL)(world, cls, xf, params);
            const u64 comp = actor >= 0x1000000000ULL
                                 ? *reinterpret_cast<const u64*>(actor + 0x158)
                                 : 0;
            if (comp < 0x1000000000ULL || !Readable(comp, 0x6a0)) {
                LOG_INFO(Lib_Move, "Christmas: {} not made ({:#x})", t.path, actor);
                t.actor = 1;
                continue;
            }
            *reinterpret_cast<u8*>(comp + 0x1be) = 2; // movable
            const u64 fn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(comp) + 0x868);
            const bool ok = InTitleCode(fn) && reinterpret_cast<SetMeshFn>(fn)(comp, mesh);
            if (ok && !t.material.empty()) {
                // UPrimitiveComponent::SetMaterial (vtable +0x518: this, element index, material).
                using SetMatFn = void(PS4_SYSV_ABI*)(u64, s32, u64);
                std::u16string wm(t.material.begin(), t.material.end());
                const u64 mat = reinterpret_cast<LoadFn>(0x8007ef0a0ULL)(0, 0, wm.c_str(), nullptr,
                                                                         0, 0, true);
                const u64 mfn =
                    *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(comp) + 0x518);
                if (mat >= 0x1000000000ULL && InTitleCode(mfn)) {
                    reinterpret_cast<SetMatFn>(mfn)(comp, 0, mat);
                }
                LOG_INFO(Lib_Move, "Christmas: material {} ({:#x})", t.material, mat);
            }
            LOG_INFO(Lib_Move, "Christmas: made {:#x} with {} ({})", actor, t.path,
                     ok ? "model set" : "model refused");
            t.actor = actor;
        }
        if (t.actor < 0x1000000000ULL) {
            continue;
        }
        const float yaw = yaw0 + t.turn * 3.14159265f / 180.0f;
        alignas(16) float xf[12]{0.0f,
                                 0.0f,
                                 std::sin(yaw * 0.5f),
                                 std::cos(yaw * 0.5f),
                                 origin.pos.x + fwd.x * t.fwd + right.x * t.right,
                                 origin.pos.y + fwd.y * t.fwd + right.y * t.right,
                                 origin.pos.z + t.up,
                                 0.0f,
                                 t.size,
                                 t.size,
                                 t.size,
                                 0.0f};
        // The middle's offset turns and grows with the model (kept at size 1, unturned).
        const auto offset = [&] {
            const float c = std::cos(yaw), s = std::sin(yaw);
            return Core::Vr::Vec3{(t.centre.x * c - t.centre.y * s) * t.size,
                                  (t.centre.x * s + t.centre.y * c) * t.size, t.centre.z * t.size};
        };
        if (!t.light) {
            const Core::Vr::Vec3 o = offset();
            xf[4] -= o.x;
            xf[5] -= o.y;
            xf[6] -= o.z;
        }
        reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(t.actor, xf, 0, 0, 0);
        if (!t.light && !t.measured) {
            // AActor::GetActorBounds (0x1a1f880: this, only colliding, origin out, extent out).
            using BoundsFn = void(PS4_SYSV_ABI*)(u64, bool, float*, float*);
            alignas(16) float o[4]{}, e[4]{};
            reinterpret_cast<BoundsFn>(0x801a1f880ULL)(t.actor, false, o, e);
            {
                // Back to size 1, unturned.
                const float dx = (o[0] - xf[4]) / t.size, dy = (o[1] - xf[5]) / t.size;
                const float c = std::cos(-yaw), s = std::sin(-yaw);
                t.centre = {dx * c - dy * s, dx * s + dy * c, (o[2] - xf[6]) / t.size};
            }
            t.measured = true;
            const float off_pivot = std::sqrt(t.centre.x * t.centre.x + t.centre.y * t.centre.y +
                                        t.centre.z * t.centre.z);
            if (off_pivot < 200.0f) {
                t.centre = {0.0f, 0.0f, 0.0f}; // an ordinary model: its pivot is fine
            }
            LOG_INFO(Lib_Move,
                     "Christmas: {} is {:.0f} x {:.0f} x {:.0f} cm, its middle ({:.0f} {:.0f} "
                     "{:.0f}) from its pivot",
                     t.path.substr(t.path.rfind('/') + 1), e[0] * 2, e[1] * 2, e[2] * 2,
                     t.centre.x, t.centre.y, t.centre.z);
            const Core::Vr::Vec3 off = offset();
            xf[4] -= off.x;
            xf[5] -= off.y;
            xf[6] -= off.z;
            reinterpret_cast<SetXfFn>(0x801a1ec30ULL)(t.actor, xf, 0, 0, 0);
        }
    }
    things = std::move(wanted);
}
// The main menu has no player (TendWeapon never runs there), so this runs from the game's own
// thread in sceMoveReadStateLatest. In the menu (its cable mesh SM_MainMenuWires_01 is loaded):
// the World object and the cable mesh's component are found among all objects; the corner is
// placed from that component.
static void MenuTick() {
    using MakeName = void(PS4_SYSV_ABI*)(u64*, const char16_t*, u32);
    using FindFast = u64(PS4_SYSV_ABI*)(u64, u64, u64, bool, bool, u32, u32);
    static u32 calls = 0;
    static u64 world = 0;
    static WorldPlace start{};
    static u32 misses = 0;
    // SHADPS4_VR_XMAS=0: no Christmas corner, and no looking for the menu either (19 Dec: a
    // crash at 0x801d2775e twice in the main menu while it looked).
    static const bool xmas_on = [] {
        const char* value = std::getenv("SHADPS4_VR_XMAS");
        return value != nullptr && value[0] == '1'; // off unless asked for (19 Dec: menu crashes)
    }();
    if (!xmas_on) {
        return;
    }
    if (++calls % 30 != 0) {
        if (world != 0) {
            TendXmas(world, start);
        }
        return;
    }
    const auto find = [](const char16_t* text) {
        u64 name = 0;
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&name, text, 1);
        return reinterpret_cast<FindFast>(0x8007e89e0ULL)(0, 0, name, false, true, 0, 0);
    };
    // In the menu: its World object is named after the map (L_MainMenu).
    const u64 world_cls = find(u"World");
    u64 menu = find(u"L_MainMenu");
    const u64 wires = find(u"SM_MainMenuWires_01");
    bool is_world = menu >= 0x1000000000ULL && Readable(menu, 0x20) &&
                    *reinterpret_cast<const u64*>(menu + 0x10) == world_cls;
    // 19 Dec (log): before and after a match the game is in L_Lobby, not L_MainMenu. The
    // corner goes up there too.
    // 19 Dec: two crashes (0x801c77fbe) right after the corner went up in the lobby while it was
    // loading, so this is off until it can wait for the lobby to finish loading.
    if (false && !is_world) {
        const u64 lobby = find(u"L_Lobby");
        if (lobby >= 0x1000000000ULL && Readable(lobby, 0x20) &&
            *reinterpret_cast<const u64*>(lobby + 0x10) == world_cls) {
            menu = lobby;
            is_world = true;
        }
    }
    // 18 Dec (G: back in the menu after a match, no corner): the name lookup can give an old,
    // dying object of that name first. With the menu's cables loaded, every object is looked
    // through for a World named L_MainMenu.
    if (!is_world && wires >= 0x1000000000ULL && world_cls >= 0x1000000000ULL &&
        (g_objs.count > 0 || FindObjTable(wires))) {
        u64 want = 0;
        reinterpret_cast<MakeName>(0x8005d7ea0ULL)(&want, u"L_MainMenu", 1);
        for (s32 i = 0; i < g_objs.count; ++i) {
            const u64 o = ObjectAt(i);
            if (o < 0x1000000000ULL || !Readable(o, 0x28)) {
                continue;
            }
            if (*reinterpret_cast<const u64*>(o + 0x10) == world_cls &&
                *reinterpret_cast<const u64*>(o + 0x18) == want) {
                menu = o;
                is_world = true;
                break;
            }
        }
    }
    {
        static u64 last_menu = 1, last_wires = 1;
        static bool last_world = false;
        if (menu != last_menu || wires != last_wires || is_world != last_world) {
            last_menu = menu;
            last_wires = wires;
            last_world = is_world;
            LOG_INFO(Lib_Move, "Christmas: menu now: L_MainMenu {:#x} (a world: {}, class {:#x}), "
                     "cables {:#x}", menu, is_world,
                     menu >= 0x1000000000ULL && Readable(menu, 0x20)
                         ? *reinterpret_cast<const u64*>(menu + 0x10) : 0, wires);
        }
    }
    static u32 logged = 0;
    if ((logged++ % 20) == 0 && logged < 400) {
        LOG_INFO(Lib_Move, "Christmas: menu check: L_MainMenu {:#x} (a world: {}), cables {:#x}",
                 menu, is_world, wires);
    }
    if (!is_world) {
        if (world != 0) {
            LOG_INFO(Lib_Move, "Christmas: left the main menu");
            g_xmas_left = true;
        }
        world = 0;
        // 19 Dec: after a match the game shows a lobby that is not L_MainMenu. Which maps have
        // a live World now is written down (on change), so the lobby can be named.
        static u32 scans = 0;
        if (world_cls >= 0x1000000000ULL && (scans++ % 10) == 0) {
            static const char16_t* const maps[] = {
                u"L_Apartments", u"L_Blacksite", u"L_Bunker", u"L_Cargo", u"L_Compound",
                u"L_Containment", u"L_Data", u"L_Docks", u"L_Embassy", u"L_FakeNews", u"L_Fob",
                u"L_Gauntlet", u"L_Hangar", u"L_Hotel", u"L_Lobby", u"L_OilRig", u"L_Prepper",
                u"L_Social", u"L_Tutorial", u"L_UCT", u"L_Warehouse", u"L_Limbo",
                u"L_MainMenu", u"L_MainMenuLoader", u"L_Entry", u"L_Frontend", u"L_Startup"};
            std::string live;
            for (const char16_t* m : maps) {
                const u64 o = find(m);
                if (o >= 0x1000000000ULL && Readable(o, 0x20) &&
                    *reinterpret_cast<const u64*>(o + 0x10) == world_cls) {
                    if (!live.empty()) {
                        live += ", ";
                    }
                    for (const char16_t* c = m; *c != 0; ++c) {
                        live.push_back(static_cast<char>(*c));
                    }
                    char at[24];
                    std::snprintf(at, sizeof(at), " %#llx", static_cast<unsigned long long>(o));
                    live += at;
                }
            }
            static std::string last_live = "-";
            if (live != last_live) {
                last_live = live;
                LOG_INFO(Lib_Move, "Worlds now: {}", live.empty() ? "none of the known maps" : live);
            }
        }
        return;
    }
    if (world != 0) {
        if (world == menu) {
            TendXmas(world, start);
            return;
        }
        world = 0;
    }
    if (misses < 3 && !FindObjTable(menu)) {
        ++misses;
        return;
    }
    // Where to put it from: the menu's camera (CameraActor or CineCameraActor), else the cables.
    const u64 cam_cls[2]{find(u"CameraActor"), find(u"CineCameraActor")};
    const u64 smc_cls = find(u"StaticMeshComponent");
    u64 cam = 0, comp = 0;
    for (s32 i = 0; i < g_objs.count; ++i) {
        const u64 o = ObjectAt(i);
        if (o < 0x1000000000ULL || !Readable(o, 0x20)) {
            continue;
        }
        if ((*reinterpret_cast<const u32*>(o + 0x8) & 0x30) != 0) {
            continue;
        }
        const u64 cls = *reinterpret_cast<const u64*>(o + 0x10);
        if (cls == 0) {
            continue;
        }
        if (cam == 0 && (cls == cam_cls[0] || cls == cam_cls[1]) && Readable(o, 0x160)) {
            const u64 root = *reinterpret_cast<const u64*>(o + 0x158);
            if (root >= 0x1000000000ULL && Readable(root, 0x1c0)) {
                cam = root;
            }
        } else if (comp == 0 && cls == smc_cls && wires >= 0x1000000000ULL &&
                   Readable(o, 0x6a0) && *reinterpret_cast<const u64*>(o + 0x698) == wires) {
            comp = o;
        }
    }
    const u64 from = cam != 0 ? cam : comp;
    u64 found_world = menu;
    LOG_INFO(Lib_Move, "Christmas: in the main menu {:#x}: camera {:#x}, cable component {:#x}",
             menu, cam, comp);
    if (from == 0 && misses < 3) {
        ++misses;
        g_objs = {}; // maybe the wrong table: look again next time
        return;
    }
    world = found_world;
    // The menu camera stands at the world's middle, unturned (seen 18 Dec); without it the
    // corner is placed from there.
    start = from != 0 ? ReadWorld(from) : WorldPlace{{0.0f, 0.0f, 0.0f, 1.0f}, {}, {1.0f, 1.0f, 1.0f}};
    LOG_INFO(Lib_Move, "Christmas: placed from {} turn {:.2f} {:.2f} {:.2f} {:.2f}", from != 0 ? "the camera" : "the middle", start.rot.x, start.rot.y, start.rot.z, start.rot.w);
    TendXmas(world, start);
}
static void TendWeapon(u64 anim) {
    using WeakGet = u64(PS4_SYSV_ABI*)(u64);
    using Call = void(PS4_SYSV_ABI*)(u64);
    using CallInt = s32(PS4_SYSV_ABI*)(u64);
    static std::atomic<u32> calls{};
    const u32 n = calls.fetch_add(1);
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
        g_mag_to_well_cm.store(to_well);
        // A rack is wanted while the gun waiting for it is the one in the hands (17 Dec: the
        // rifle's glow followed onto the pistol).
        g_needs_rack.store(g_unracked_mag != 0 && g_held_gun == g_unracked_index);
        g_rack_stamp_ms.store(RackNowMs());
        PlaceRackPart();
        TendHandMagazine();
        // The borrowed part gets its own mesh back before the gun's parts are shown again (18 Dec:
        // two crashes came right after "parts shown again", before the part was given back).
        GrenadeInHand(g_held_gun_ptr, g_grenade_pawn.load());
        HideGunForGrenade(g_held_gun_ptr);
        {
            static bool logged_equipment = false;
            if (g_grenade_held.load() && !logged_equipment) {
                logged_equipment = true;
                LogEquipment(g_grenade_pawn.load());
            }
        }
        if (anim >= 0x1000000000ULL && Readable(anim + 0x20, 8)) {
            PlaceChestMags(*reinterpret_cast<const u64*>(anim + 0x20));
        }
    }
    const bool eject = g_eject_wanted.exchange(false);
    const bool events = g_mag_events_waiting.load();
    // Every frame: the flickering lights.
    {
        const u64 p = reinterpret_cast<WeakGet>(0x800803df0ULL)(anim + 0x4d0);
        if (p >= 0x1000000000ULL && Readable(p, 0x160) && InTitleData(*reinterpret_cast<const u64*>(p))) {
            using GetWorldFn = u64(PS4_SYSV_ABI*)(u64);
            const u64 wfn = *reinterpret_cast<const u64*>(*reinterpret_cast<const u64*>(p) + 0x140);
            if (InTitleCode(wfn)) {
                const u64 w = reinterpret_cast<GetWorldFn>(wfn)(p);
                MapBrightness(w);
                MapLights(w);
                WhiteParts(w);
                TendLights(p, w);
                // 19 Dec (G wants lights placed at spots on Oil Rig): where the player's head is
                // in the game, every 2 s, so a spot is taken from the log when they say "here".
                {
                    static auto last = std::chrono::steady_clock::now();
                    const auto now = std::chrono::steady_clock::now();
                    if (now - last > std::chrono::seconds(2)) {
                        last = now;
                        if (const auto h = ToWorld(g_map.head)) {
                            const auto f = ToWorld({g_map.head.x, g_map.head.y,
                                                    g_map.head.z - 1.0f});
                            LOG_INFO(Lib_Move, "Spot: head at ({:.0f} {:.0f} {:.0f}), facing "
                                     "({:.2f} {:.2f})", h->x, h->y, h->z,
                                     f ? (f->x - h->x) / 100.0f : 0.0f,
                                     f ? (f->y - h->y) / 100.0f : 0.0f);
                        }
                    }
                }
            }
        }
    }
    if (!eject && !events && n % 60 != 0) {
        return;
    }
    const u64 pawn = reinterpret_cast<WeakGet>(0x800803df0ULL)(anim + 0x4d0);
    if (pawn >= 0x1000000000ULL) {
        g_grenade_pawn.store(pawn);
        TendDust(pawn);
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
                // Only with manual reload on (SHADPS4_VR_MANUAL_RELOAD=1, the launcher's
                // "Reload" setting); with auto reload the game's own empty-trigger reload stays.
                static const bool manual_reload = [] {
                    const char* v = std::getenv("SHADPS4_VR_MANUAL_RELOAD");
                    return v != nullptr && v[0] != '\0' && v[0] != '0';
                }();
                if (manual_reload && o[0x7a9] == 1) {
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
                // Not while a grenade is out (18 Dec: the gun is hidden then and the rifle part
                // held at the hand made it look like the rifle, calling the pistol's grenade off).
                if (best >= 0 && static_cast<u32>(best) != g_held_gun && !g_grenade_held.load()) {
                    LOG_INFO(Lib_Move,
                             "Free arm: gun {} is in the hand ({:.2f} m from the controller; "
                             "gun 0 at {:.2f}, gun 1 at {:.2f})",
                             best, best_d, dists[0], count > 1 ? dists[1] : -1.0f);
                    g_held_gun = static_cast<u32>(best);
                }
                if (g_held_gun < count) {
                    g_held_gun_ptr = reinterpret_cast<const u64*>(list)[g_held_gun];
                }
            }
            if (g_held_gun < count) {
                weapon = reinterpret_cast<const u64*>(list)[g_held_gun];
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

static void PlaceLeftArm(u8* data, u64 anim) {
    auto& runtime = Core::Vr::Runtime::Instance();
    const Core::Vr::DeviceState head = runtime.GetHead();
    const Core::Vr::DeviceState gun = runtime.GetMainHand(); // the right controller itself
    const Core::Vr::DeviceState hand = runtime.GetOffHand();
    if (head.sequence == 0 || !gun.tracked || !hand.tracked) {
        return;
    }
    float* f = reinterpret_cast<float*>(data);
    const Core::Vr::Vec3 head_ue{f[0], f[1], f[2]};
    const float head_yaw = f[4]; // HeadRotation.Yaw
    const Core::Vr::Vec3 right_ue{f[0x68 / 4], f[0x68 / 4 + 1], f[0x68 / 4 + 2]};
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

    // Only the player's own character: its right hand is about as far from its head as the
    // right controller is from the headset. (The game's gun hand sits a little off the
    // controller, so this is loose.)
    const Core::Vr::Vec3 right_guess = place(gun.pose.position);
    const auto length = [](float x, float y, float z) { return std::sqrt(x * x + y * y + z * z); };
    const float ours = length(right_guess.x - head_ue.x, right_guess.y - head_ue.y,
                              right_guess.z - head_ue.z);
    const float theirs =
        length(right_ue.x - head_ue.x, right_ue.y - head_ue.y, right_ue.z - head_ue.z);
    const float miss = std::abs(ours - theirs);
    static std::atomic<u32> calls{};
    const u32 n = calls.fetch_add(1);
    // The left hand: where the game has the right one, plus how far the left controller is
    // from the right one.
    const Core::Vr::Vec3 from_right = place(hand.pose.position);
    const Core::Vr::Vec3 left{right_ue.x + from_right.x - right_guess.x,
                              right_ue.y + from_right.y - right_guess.y,
                              right_ue.z + from_right.z - right_guess.z};
    if (n < 6 || n % 900 == 0) {
        LOG_INFO(Lib_Move,
                 "Free arm: head ({:.0f} {:.0f} {:.0f}) yaw {:.0f}, right hand ({:.0f} {:.0f} "
                 "{:.0f}) from head ours ({:.0f} {:.0f} {:.0f}) length off {:.0f} cm, left was "
                 "({:.0f} "
                 "{:.0f} {:.0f}) now ({:.0f} {:.0f} {:.0f})",
                 head_ue.x, head_ue.y, head_ue.z, head_yaw, right_ue.x, right_ue.y, right_ue.z,
                 right_guess.x, right_guess.y, right_guess.z, miss, f[6], f[7], f[8], left.x,
                 left.y, left.z);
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
        }
    }
    if (anim != 0) {
        TendWeapon(anim);
        g_last_left_hand = {hand.pose.position.x, hand.pose.position.y, hand.pose.position.z};
        g_have_left_hand = true;
        PlaceGrenadeSpot(g_last_left_hand);
        // The gun hand's forearm twist (17 Dec, G: twisting the gun hand, the gun goes through
        // the forearm). The game has RightHandTwist (input +0x80), RightHandTwistTarget (anim
        // +0x494), MaxHandTwist (+0xd84) and ArmTwistScale (+0xda4). Logged every 2 s, and
        // arm_twist.txt "max scale" (0 = leave the game's) sets the last two, live.
        static u32 twist_tick = 0;
        static float want_max = 0.0f, want_scale = 0.0f;
        if ((twist_tick % 180) == 0) {
            if (const char* base = std::getenv("LOCALAPPDATA")) {
                const std::string path =
                    std::string{base} + "\\com.fzh-resurrection.launcher\\arm_twist.txt";
                float a = 0.0f, b = 0.0f;
                if (FILE* file = std::fopen(path.c_str(), "r")) {
                    if (std::fscanf(file, "%f %f", &a, &b) != 2) {
                        a = b = 0.0f;
                    }
                    std::fclose(file);
                }
                want_max = a;
                want_scale = b;
            }
        }
        if (Readable(anim, 0xdb0)) {
            float* max_twist = reinterpret_cast<float*>(anim + 0xd84);
            float* twist_scale = reinterpret_cast<float*>(anim + 0xda4);
            if ((twist_tick % 120) == 0) {
                LOG_INFO(Lib_Move,
                         "Arm twist: input {:.1f}, target {:.1f}, max {:.1f}, scale {:.2f}",
                         f[0x80 / 4], *reinterpret_cast<const float*>(anim + 0x494), *max_twist,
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
        // What the arm actually aimed at last frame (LeftHandTransformTarget's location, after
        // the blueprint ran) against what the native update put there (+0x600).
        const u8* a = reinterpret_cast<const u8*>(anim);
        const float* target = reinterpret_cast<const float*>(a + 0x420);
        const float* native = reinterpret_cast<const float*>(a + 0x600);
        LOG_INFO(Lib_Move,
                 "Free arm: last target ({:.0f} {:.0f} {:.0f}) native ({:.0f} {:.0f} {:.0f}) "
                 "armIK {} handPose {} holding {} scales {:.2f} {:.2f}",
                 target[0], target[1], target[2], native[0], native[1], native[2], a[0x440],
                 a[0x5a4], a[0x5a5], *reinterpret_cast<const float*>(a + 0x44c),
                 *reinterpret_cast<const float*>(a + 0x450));
    }
    {
        // Turns: the game's right hand, and ours worked out from it. The hand's own axes sit
        // off the controller's; take that offset from the right hand (style 1) or its mirror
        // image (style 2).
        const float* rr = f + 0x74 / 4; // RightHandRotation (pitch, yaw, roll)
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
        std::lock_guard lock{g_left_mutex};
        g_left[0] = left.x;
        g_left[1] = left.y;
        g_left[2] = left.z;
        g_left_rot = Core::Vr::Normalize(Core::Vr::Multiply(ours_left, offset));
        g_raw_left = hand.pose.orientation;
        g_raw_gun = gun.pose.orientation;
        g_raw_ok = true;
        g_right[0] = right_ue.x;
        g_right[1] = right_ue.y;
        g_right[2] = right_ue.z;
        g_right_rot = game_right;
        g_left_valid = true;
    }
    // (The struct is left alone now, so the anim's own target stays the game's choice -- the
    // gun's grip when it reaches for it -- until HoldLeftBlend reads it and puts ours in.)
}

s32 PS4_SYSV_ABI sceMoveGetDeviceInfo(s32 handle, OrbisMoveDeviceInfo* info, u64 extra) {
    LOG_TRACE(Lib_Move, "called");
    if (handle == ArmMagic && info != nullptr) {
        PlaceLeftArm(reinterpret_cast<u8*>(info), extra);
        return ORBIS_OK;
    }
    if (handle == BlendMagic) {
        HoldLeftBlend(reinterpret_cast<u8*>(info));
        return ORBIS_OK;
    }
    if (handle == EndMagic) {
        EndLeftArm(reinterpret_cast<u8*>(info));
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
            std::lock_guard lock{g_left_mutex};
            if (!g_raw_ok) {
                return ORBIS_OK;
            }
            ql = g_raw_left;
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
        if (!g_grenade_held.load()) {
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
            LOG_INFO(Lib_Move, "Grenade THROW: game right hand ({:.1f} {:.1f} {:.1f})", g_right[0],
                     g_right[1], g_right[2]);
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
        if (pawn == g_grenade_pawn.load()) {
            g_spot_resets.fetch_add(1);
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
    if (FakeMove()) {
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
    if (FakeMove() && __builtin_return_address(0) == reinterpret_cast<void*>(0x8001ab090ULL)) {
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
    MenuTick();
    if (FakeMove()) {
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
    if (FakeMove()) {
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
