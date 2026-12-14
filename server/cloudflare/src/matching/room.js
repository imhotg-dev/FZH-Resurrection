// shadNet's Room and RoomMember (matching_types.h) and the slot arithmetic of cmd_matching.cpp.
// Fields shadNet stores but never reads back (password, signaling settings, owner succession,
// fixed-label flag, avatar) are left out.

export const Attr = Object.freeze({
    SearchInt1: 0x4c,
    SearchInt8: 0x53,
    SearchBin1: 0x54,
    ExtBin1: 0x55,
    ExtBin2: 0x56,
    IntBin1: 0x57,
    IntBin2: 0x58,
    MemberBin1: 0x59,
});

export const RoomFlag = Object.freeze({
    OwnerAutoGrant: 0x80000000,
    Full: 0x20000000,
    Hidden: 0x10000000,
    NatTypeRestriction: 0x04000000,
});
export const MEMBER_FLAG_OWNER = 0x80000000;
export const PLATFORM = 3;

export const RoomEvent = Object.freeze({
    MemberJoined: 0x1101,
    MemberLeft: 0x1102,
    KickedOut: 0x1103,
    RoomDestroyed: 0x1104,
    RoomOwnerChanged: 0x1105,
    UpdatedRoomDataInternal: 0x1106,
    UpdatedRoomMemberDataInternal: 0x1107,
});

export const EventCause = Object.freeze({ Leave: 1, Kickout: 2, ServerOperation: 4, MemberDisappeared: 5 });

export function newRoom({ keyId, serverId, worldId, lobbyId, maxSlot, flagAttr }) {
    return {
        roomId: 0,
        keyId,
        serverId,
        worldId,
        lobbyId,
        maxSlot,
        flagAttr,
        passwdSlotMask: 0n,
        allowedUsers: [],
        blockedUsers: [],
        allowedAccountIds: [],
        blockedAccountIds: [],
        ownerMemberId: 0,
        groups: [],
        searchInt: new Array(8).fill(null),
        searchBin: null,
        externalBin: [null, null],
        internalBin: [null, null],
        members: new Map(),
        memberIdCounter: 0,
        // For the match log only: none of these reach clients.
        created: null,
        createdFlags: flagAttr,
        joinedUsers: new Set(),
        peak: 0,
    };
}

export function newMember({ userId, npid, addr, port, joinDate, teamId }) {
    return {
        memberId: 0,
        userId,
        npid,
        addr,
        port,
        blockedUsers: [],
        blockedAccountIds: [],
        joinDate,
        flagAttr: 0,
        teamId,
        groupId: 0,
        binAttr: null,
    };
}

// Room::allocMemberId: the lowest free slot (1..64) in the high bits, a 4-bit counter below.
export function addMember(room, member) {
    const taken = new Set([...room.members.keys()].map((id) => id >> 4));
    let slot = 1;
    while (slot <= 64 && taken.has(slot)) slot++;
    room.memberIdCounter = (room.memberIdCounter + 1) & 0xf;
    member.memberId = ((slot << 4) | room.memberIdCounter) & 0xffff;
    room.members.set(member.memberId, member);
    room.joinedUsers.add(member.userId);
    room.peak = Math.max(room.peak, room.members.size);
    return member;
}

export function findByNpid(room, npid) {
    for (const m of room.members.values()) {
        if (m.npid === npid) return m;
    }
    return null;
}

export function sortedMembers(room) {
    return [...room.members.values()].sort((a, b) => a.memberId - b.memberId);
}

// LeaveRoom / DoLeaveRoom. The room ends when it is left empty and, with `ownerLeaveEnds`, when its
// owner leaves it without OWNER_AUTO_GRANT set, as on PSN. Otherwise a leaving owner hands it to
// the longest-present member (shadNet promotes the first member of a QHash, whose order is
// unspecified; RPCN a random one). `newOwner` is that member's id, or 0 when the owner stayed.
export function removeLeaver(room, memberId, ownerLeaveEnds = false) {
    const wasOwner = memberId === room.ownerMemberId;
    room.members.delete(memberId);
    if (room.members.size === 0 || (wasOwner && ownerLeaveEnds && !(room.flagAttr & RoomFlag.OwnerAutoGrant))) {
        return { ended: true, newOwner: 0 };
    }
    room.flagAttr = (room.flagAttr & ~RoomFlag.Full) >>> 0;
    if (!wasOwner) return { ended: false, newOwner: 0 };
    const next = room.members.values().next().value;
    room.ownerMemberId = next.memberId;
    next.flagAttr = (next.flagAttr | MEMBER_FLAG_OWNER) >>> 0;
    return { ended: false, newOwner: next.memberId };
}

const ALL_SLOTS = (1n << 64n) - 1n;

function slotMaskForMaxSlot(maxSlot) {
    if (maxSlot >= 64) return ALL_SLOTS;
    return (1n << BigInt(maxSlot)) - 1n;
}

function countSlots(mask) {
    let n = 0;
    for (let m = mask; m !== 0n; m &= m - 1n) n++;
    return n;
}

export function joinedSlotMask(room) {
    let mask = 0n;
    for (const id of room.members.keys()) {
        const slot = id >> 4;
        if (slot > 0 && slot <= 64) mask |= 1n << BigInt(slot - 1);
    }
    return mask;
}

function groupPasswordSlotMask(room, validSlots) {
    let mask = 0n;
    let slotBase = 0;
    for (const group of room.groups) {
        const slotCount = group.slotNum === 0 ? room.maxSlot : group.slotNum;
        for (let i = 0; i < slotCount && slotBase < room.maxSlot; i++, slotBase++) {
            if (group.withPassword) mask |= 1n << BigInt(slotBase);
        }
        if (slotBase >= room.maxSlot) break;
    }
    return mask & validSlots;
}

// RecomputeRoomSlotCounts. shadNet caches the result, but recomputes it on every change of its
// inputs (members, password mask), so deriving it on demand gives the same values.
export function slotCounts(room) {
    const validSlots = slotMaskForMaxSlot(room.maxSlot);
    let privateSlots = room.passwdSlotMask & validSlots;
    if (privateSlots === 0n) privateSlots = groupPasswordSlotMask(room, validSlots);
    const publicSlots = validSlots & ~privateSlots;
    const joined = joinedSlotMask(room) & validSlots;
    return {
        publicSlots: countSlots(publicSlots),
        privateSlots: countSlots(privateSlots),
        openPublicSlots: countSlots(publicSlots & ~joined),
        openPrivateSlots: countSlots(privateSlots & ~joined),
    };
}

export const b64 = (bytes) => {
    let s = "";
    for (const b of bytes) s += String.fromCharCode(b);
    return btoa(s);
};

export const unb64 = (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0));

const maybe = (v, fn) => (v === null ? null : fn(v));

export function serializeRoom(room) {
    return JSON.stringify({
        serverId: room.serverId,
        maxSlot: room.maxSlot,
        flagAttr: room.flagAttr,
        passwdSlotMask: room.passwdSlotMask.toString(),
        allowedUsers: room.allowedUsers,
        blockedUsers: room.blockedUsers,
        allowedAccountIds: room.allowedAccountIds.map(String),
        blockedAccountIds: room.blockedAccountIds.map(String),
        ownerMemberId: room.ownerMemberId,
        groups: room.groups.map((g) => ({ ...g, label: maybe(g.label, b64) })),
        searchInt: room.searchInt,
        searchBin: maybe(room.searchBin, b64),
        externalBin: room.externalBin.map((d) => maybe(d, b64)),
        internalBin: room.internalBin.map((s) => maybe(s, (v) => ({ ...v, data: b64(v.data) }))),
        memberIdCounter: room.memberIdCounter,
        members: [...room.members.values()].map((m) => ({
            ...m,
            blockedAccountIds: m.blockedAccountIds.map(String),
            binAttr: maybe(m.binAttr, (a) => ({ ...a, data: b64(a.data) })),
        })),
        created: room.created,
        createdFlags: room.createdFlags,
        joinedUsers: [...room.joinedUsers],
        peak: room.peak,
    });
}

export function deserializeRoom({ roomId, keyId, worldId, lobbyId }, json) {
    const d = JSON.parse(json);
    const room = newRoom({ keyId, serverId: d.serverId, worldId, lobbyId, maxSlot: d.maxSlot, flagAttr: d.flagAttr });
    room.roomId = roomId;
    room.passwdSlotMask = BigInt(d.passwdSlotMask);
    room.allowedUsers = d.allowedUsers;
    room.blockedUsers = d.blockedUsers;
    room.allowedAccountIds = d.allowedAccountIds.map(BigInt);
    room.blockedAccountIds = d.blockedAccountIds.map(BigInt);
    room.ownerMemberId = d.ownerMemberId;
    room.groups = d.groups.map((g) => ({ ...g, label: maybe(g.label, unb64) }));
    room.searchInt = d.searchInt;
    room.searchBin = maybe(d.searchBin, unb64);
    room.externalBin = d.externalBin.map((v) => maybe(v, unb64));
    room.internalBin = d.internalBin.map((s) => maybe(s, (v) => ({ ...v, data: unb64(v.data) })));
    room.memberIdCounter = d.memberIdCounter;
    for (const m of d.members) {
        room.members.set(m.memberId, {
            ...m,
            blockedAccountIds: m.blockedAccountIds.map(BigInt),
            binAttr: maybe(m.binAttr, (a) => ({ ...a, data: unb64(a.data) })),
        });
    }
    // A room stored before these fields existed: its creation time is unknown, and only its
    // current members are known to have joined.
    room.created = typeof d.created === "number" ? d.created : null;
    room.createdFlags = d.createdFlags ?? (d.flagAttr & ~RoomFlag.Full) >>> 0;
    room.joinedUsers = new Set(d.joinedUsers ?? d.members.map((m) => m.userId));
    room.peak = d.peak ?? d.members.length;
    return room;
}
