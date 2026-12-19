// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <map>
#include <mutex>
#include <vector>

#include "common/types.h"
#include "core/libraries/np/np_matching2/np_matching2.h"
#include "core/libraries/np/np_types.h"

namespace Libraries::Np::NpMatching2 {

struct PeerInfo {
    u32 addr = 0;
    u16 port = 0;
    OrbisNpMatching2RoomMemberId member_id = 0;
    s32 conn_id = 0;
    s32 status = 0;
    Libraries::Np::OrbisNpOnlineId online_id{};
    bool sent_established = false;
    bool sent_dead = false; // one DEAD event per connection, whichever path notices first
    s64 active_since_us = 0;
    u32 ping_us = 0;
};

struct MemberBinCache {
    OrbisNpMatching2AttributeId id = 0;
    u64 update_date = 0;
    std::vector<u8> data;
};

struct MemberCache {
    Libraries::Np::OrbisNpId np_id{};
    Libraries::Np::OrbisNpAccountId account_id = 0;
    Libraries::Np::OrbisNpPlatformType platform = Libraries::Np::OrbisNpPlatformType::None;
    u64 join_date = 0;
    OrbisNpMatching2RoomMemberId member_id = 0;
    OrbisNpMatching2TeamId team_id = 0;
    OrbisNpMatching2RoomGroupId group_id = 0;
    OrbisNpMatching2NatType nat_type = 0;
    OrbisNpMatching2Flags flag_attr = 0;
    u32 addr = 0;
    u16 port = 0;
    std::map<OrbisNpMatching2AttributeId, MemberBinCache> bins;
};

struct RoomCache {
    u32 num_slots = 0;
    u64 mask_password = 0;
    OrbisNpMatching2SignalingType signaling_type = ORBIS_NP_MATCHING2_SIGNALING_TYPE_MESH;
    OrbisNpMatching2RoomMemberId signaling_main_member = 0;
    OrbisNpMatching2ServerId server_id = 0;
    OrbisNpMatching2WorldId world_id = 0;
    OrbisNpMatching2LobbyId lobby_id = 0;
    OrbisNpMatching2RoomId room_id = 0;
    u16 max_slot = 0;
    u16 public_slots = 0;
    u16 private_slots = 0;
    u16 open_public_slots = 0;
    u16 open_private_slots = 0;
    u64 passwd_slot_mask = 0;
    u64 joined_slot_mask = 0;
    OrbisNpMatching2Flags flags = 0;
    std::vector<OrbisNpMatching2RoomBinAttrInternal> bin_attrs_internal;
    std::vector<std::vector<u8>> bin_buffers;
    std::map<OrbisNpMatching2RoomGroupId, OrbisNpMatching2RoomGroup> groups;
    std::map<OrbisNpMatching2RoomMemberId, MemberCache> members;
    OrbisNpMatching2RoomMemberId my_member_id = 0;
    OrbisNpMatching2RoomMemberId owner_member_id = 0;
    bool owner = false;
    // Signaling with the other members, room by room: a context in its squad and a lobby at once
    // is connected to the members of both, and member ids repeat across rooms.
    std::map<OrbisNpMatching2RoomMemberId, PeerInfo> peers;
};

struct Matching2ContextCache {
    mutable std::recursive_mutex mutex;
    std::map<OrbisNpMatching2RoomId, RoomCache> rooms;
    // Rooms the context is still in after entering another one (a squad while in a lobby). The
    // context's room id names the one entered last; events and signaling go on in all of them.
    std::map<OrbisNpMatching2RoomId, RoomCache> other_rooms;

    RoomCache* FindRoom(OrbisNpMatching2RoomId room_id) {
        if (const auto it = rooms.find(room_id); it != rooms.end()) {
            return &it->second;
        }
        if (const auto it = other_rooms.find(room_id); it != other_rooms.end()) {
            return &it->second;
        }
        return nullptr;
    }

    template <typename F>
    void ForEachRoom(F&& f) {
        for (auto& [room_id, room] : rooms) {
            f(room_id, room);
        }
        for (auto& [room_id, room] : other_rooms) {
            f(room_id, room);
        }
    }

    PeerInfo* FindPeer(OrbisNpMatching2RoomId room_id, OrbisNpMatching2RoomMemberId member_id) {
        RoomCache* room = FindRoom(room_id);
        if (!room) {
            return nullptr;
        }
        const auto it = room->peers.find(member_id);
        return it != room->peers.end() ? &it->second : nullptr;
    }

    void Reset() {
        rooms.clear();
        other_rooms.clear();
    }
};

} // namespace Libraries::Np::NpMatching2
