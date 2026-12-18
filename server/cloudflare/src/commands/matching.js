import { reply } from "../dispatcher.js";
import { createJoinResponse } from "../matching/build.js";
import {
    allHandleLifecycle,
    sendRoomDestroyed,
    sendRoomEventToTarget,
    sendRoomMemberEvent,
    sendRoomOwnerChanged,
} from "../matching/events.js";
import {
    Attr,
    EventCause,
    MEMBER_FLAG_OWNER,
    RoomEvent,
    RoomFlag,
    addMember,
    findByNpid,
    newMember,
    newRoom,
    removeLeaver,
} from "../matching/room.js";
import { big, decodeProto, encodeProto, shadnet, u64 } from "../proto.js";
import { ErrorType } from "../protocol.js";
import { getSession, onlineSockets, setSession } from "../session.js";

// Room lifecycle commands of cmd_matching.cpp: context, create, join, leave, kick, and the
// disconnect cleanup.

const KICKEDOUT_STATUS_CODE = 0xff000019 | 0;
// group_config_count is a client-supplied uint32 that shadNet loops over unchecked.
const MAX_GROUPS = 256;

export const timestampUsec = () => Date.now() * 1000;

// GetSelfSignalingAddr: the reported address, else the connecting IP with port 0.
export function selfSignalingAddr(session) {
    if (session.sigAddr) return { addr: session.sigAddr, port: session.sigPort };
    return { addr: session.peerAddr ?? "", port: 0 };
}

const sameBytes = (a, b) => a.length === b.length && a.every((v, i) => v === b[i]);

export function contextStart({ ws, session, reader }) {
    const req = decodeProto(shadnet.ContextStartRequest, reader);
    if (!req) return reply(ErrorType.Malformed);
    session.matching.ctxId = req.ctxId;
    session.matching.initialized = true;
    setSession(ws, session);
    return reply(ErrorType.NoError);
}

// Does not leave the room, and turns off the disconnect cleanup, as in shadNet.
export function contextStop({ ws, session, reader }) {
    const req = decodeProto(shadnet.ContextStopRequest, reader);
    if (!req) return reply(ErrorType.Malformed);
    session.matching.ctxId = 0;
    session.matching.initialized = false;
    setSession(ws, session);
    return reply(ErrorType.NoError);
}

function enterRoom(ws, session, room) {
    const m = session.matching;
    m.roomId = room.roomId;
    m.serverId = room.serverId;
    m.worldId = room.worldId & 0xffff;
    m.lobbyId = room.lobbyId & 0xffff;
    setSession(ws, session);
}

function copyBytes(bytes) {
    return new Uint8Array(bytes);
}

export function createRoom({ hub, ws, session, reader }) {
    const req = decodeProto(shadnet.CreateRoomRequest, reader);
    if (!req) return reply(ErrorType.Malformed);
    const m = session.matching;

    let maxSlot = req.maxSlots & 0xffff;
    if (maxSlot < 1) maxSlot = 1;
    const room = newRoom({
        keyId: m.keyId,
        serverId: m.serverId,
        worldId: req.worldId || m.worldId,
        lobbyId: req.lobbyId || m.lobbyId,
        maxSlot,
        flagAttr: (req.flags & ~RoomFlag.Full) >>> 0,
    });
    room.allowedUsers = [...req.allowedOnlineIds];
    room.blockedUsers = [...req.blockedOnlineIds];
    room.allowedAccountIds = req.allowedAccountIds.map(big);
    room.blockedAccountIds = req.blockedAccountIds.map(big);
    if (req.hasPasswdSlotMask) room.passwdSlotMask = big(req.passwdSlotMask);

    const groupCount = Math.min(req.groupConfigs.length > 0 ? req.groupConfigs.length : req.groupConfigCount, MAX_GROUPS);
    const joinGroupLabel = copyBytes(req.joinGroupLabel);
    for (let g = 0; g < groupCount; g++) {
        const group = { groupId: (g + 1) & 0xff, slotNum: 0, label: null, withPassword: false, numMembers: 0 };
        if (g < req.groupConfigs.length) {
            const cfg = req.groupConfigs[g];
            group.slotNum = cfg.slotCount;
            group.withPassword = cfg.hasPasswd;
            if (cfg.hasLabel) group.label = copyBytes(cfg.label);
        } else {
            group.withPassword = req.roomPasswordPresent;
            if (joinGroupLabel.length > 0) group.label = joinGroupLabel;
        }
        room.groups.push(group);
    }

    for (const a of req.externalSearchIntAttrs) {
        const attrId = a.attrId & 0xffff;
        if (attrId < Attr.SearchInt1 || attrId > Attr.SearchInt8) continue;
        room.searchInt[attrId - Attr.SearchInt1] = a.attrValue;
    }

    const { addr, port } = selfSignalingAddr(session);
    const owner = newMember({
        userId: session.userId,
        npid: session.npid,
        addr,
        port,
        joinDate: timestampUsec(),
        teamId: req.teamId & 0xff,
    });
    owner.flagAttr = MEMBER_FLAG_OWNER;
    if (room.groups.length > 0) {
        let group = room.groups[0];
        if (joinGroupLabel.length > 0) {
            group = room.groups.find((g) => g.label !== null && sameBytes(g.label, joinGroupLabel)) ?? group;
        }
        owner.groupId = group.groupId;
        group.numMembers++;
    }
    if (req.memberBinAttrs.length > 0) {
        const a = req.memberBinAttrs[0];
        owner.binAttr = { attrId: a.attrId & 0xffff, data: copyBytes(a.data), updateDate: owner.joinDate };
    }
    addMember(room, owner);
    room.ownerMemberId = owner.memberId;

    const applyBinAttr = (a) => {
        const attrId = a.attrId & 0xffff;
        const data = copyBytes(a.data);
        if (attrId === Attr.IntBin1 || attrId === Attr.IntBin2) {
            room.internalBin[attrId - Attr.IntBin1] = { data, updateDate: owner.joinDate, updateMemberId: owner.memberId };
        } else if (attrId === Attr.ExtBin1 || attrId === Attr.ExtBin2) {
            room.externalBin[attrId - Attr.ExtBin1] = data;
        } else if (attrId === Attr.SearchBin1) {
            room.searchBin = data;
        }
    };
    req.internalBinAttrs.forEach(applyBinAttr);
    req.externalSearchBinAttrs.forEach(applyBinAttr);
    req.externalBinAttrs.forEach(applyBinAttr);

    hub.matching.create(room);
    enterRoom(ws, session, room);

    return reply(
        ErrorType.NoError,
        encodeProto(shadnet.CreateRoomReply, {
            roomId: u64(room.roomId),
            serverId: room.serverId,
            worldId: room.worldId,
            lobbyId: room.lobbyId,
            memberId: owner.memberId,
            maxSlots: maxSlot,
            flags: room.flagAttr,
            curMembers: 1,
            details: createJoinResponse(room, owner),
        }),
    );
}

export function joinRoom({ hub, ws, session, reader }) {
    const req = decodeProto(shadnet.JoinRoomRequest, reader);
    if (!req) return reply(ErrorType.Malformed);
    const m = session.matching;

    const room = hub.matching.get(m.keyId, big(req.roomId));
    if (!room) return reply(ErrorType.RoomMissing);
    if (room.members.size >= room.maxSlot) return reply(ErrorType.RoomFull);
    if (findByNpid(room, session.npid)) return reply(ErrorType.RoomAlreadyJoined);
    const accountId = BigInt(session.userId);
    if (
        (room.allowedUsers.length > 0 && !room.allowedUsers.includes(session.npid)) ||
        (room.allowedAccountIds.length > 0 && !room.allowedAccountIds.includes(accountId)) ||
        room.blockedUsers.includes(session.npid) ||
        room.blockedAccountIds.includes(accountId)
    ) {
        return reply(ErrorType.Blocked);
    }

    const { addr, port } = selfSignalingAddr(session);
    const joiner = newMember({ userId: session.userId, npid: session.npid, addr, port, joinDate: 0, teamId: 0 });
    joiner.blockedUsers = [...req.blockedOnlineIds];
    joiner.blockedAccountIds = req.blockedAccountIds.map(big);
    for (const member of room.members.values()) {
        if (
            joiner.blockedUsers.includes(member.npid) ||
            joiner.blockedAccountIds.includes(BigInt(member.userId)) ||
            member.blockedUsers.includes(session.npid) ||
            member.blockedAccountIds.includes(accountId)
        ) {
            return reply(ErrorType.Blocked);
        }
    }
    joiner.joinDate = timestampUsec();
    joiner.teamId = req.teamId & 0xff;
    if (req.memberBinAttrs.length > 0) {
        const a = req.memberBinAttrs[0];
        joiner.binAttr = { attrId: a.attrId & 0xffff, data: copyBytes(a.data), updateDate: joiner.joinDate };
    }
    addMember(room, joiner);
    const curMembers = room.members.size;
    if (curMembers >= room.maxSlot) room.flagAttr = (room.flagAttr | RoomFlag.Full) >>> 0;
    hub.matching.save(room);
    enterRoom(ws, session, room);
    hub.matching.countJoin();

    const body = encodeProto(shadnet.JoinRoomReply, {
        roomId: u64(room.roomId),
        memberId: joiner.memberId,
        maxSlots: room.maxSlot,
        flags: room.flagAttr,
        curMembers,
        details: createJoinResponse(room, joiner),
    });
    sendRoomMemberEvent(hub, m.ctxId, room, RoomEvent.MemberJoined, EventCause.ServerOperation, joiner, session.npid);
    return reply(ErrorType.NoError, body);
}

// The removal shared by LeaveRoom and DoLeaveRoom. Returns the leaver's member id, or 0 when
// the room or the membership is missing. `reason` is logged when the room ends with it.
// The PSN rules (a room without OWNER_AUTO_GRANT ends with its owner, a new owner is announced)
// apply only when every other member's client handles those events; otherwise the owner's
// role passes on silently, as in shadNet and RPCN.
function leave(hub, session, room, reason, cause) {
    const me = findByNpid(room, session.npid);
    if (!me) return 0;
    const lifecycle = allHandleLifecycle(hub, room, session.npid);
    const prevOwner = room.ownerMemberId;
    const { ended, newOwner } = removeLeaver(room, me.memberId, lifecycle);
    if (!ended && prevOwner !== me.memberId) {
        hub.matching.countLeave((timestampUsec() - Number(me.joinDate)) / 1e6);
    }
    const ctxId = session.matching.ctxId;
    if (ended) {
        if (room.members.size > 0) {
            sendRoomDestroyed(hub, ctxId, room, cause);
            forgetRoom(hub, room);
        }
        hub.matching.remove(room, reason);
    } else {
        hub.matching.save(room);
        sendRoomMemberEvent(hub, ctxId, room, RoomEvent.MemberLeft, cause, { memberId: me.memberId, npid: session.npid });
        if (newOwner !== 0) sendRoomOwnerChanged(hub, ctxId, room, cause, prevOwner);
    }
    return me.memberId;
}

// ResetMatchingRoomState.
function resetRoom(ws, session, roomId) {
    if (roomId !== 0 && session.matching.roomId === roomId) {
        session.matching.roomId = 0;
        setSession(ws, session);
    }
}

// ResetMatchingRoomState for the members of a room that ended under them.
function forgetRoom(hub, room) {
    const online = onlineSockets(hub.ctx);
    for (const m of room.members.values()) {
        const ws = online.get(m.npid);
        if (ws) resetRoom(ws, getSession(ws), room.roomId);
    }
}

export function leaveRoom({ hub, ws, session, reader }) {
    const req = decodeProto(shadnet.LeaveRoomRequest, reader);
    if (!req) return reply(ErrorType.Malformed);
    const room = hub.matching.get(session.matching.keyId, big(req.roomId));
    if (!room || !findByNpid(room, session.npid)) return reply(ErrorType.RoomMissing);
    leave(hub, session, room, "leave", EventCause.Leave);
    resetRoom(ws, session, room.roomId);
    return reply(ErrorType.NoError, encodeProto(shadnet.LeaveRoomReply, { roomId: req.roomId }));
}

export function kickoutRoomMember({ hub, session, reader }) {
    const req = decodeProto(shadnet.KickoutRoomMemberRequest, reader);
    if (!req) return reply(ErrorType.Malformed);
    const targetMemberId = req.targetMemberId & 0xffff;

    const room = hub.matching.get(session.matching.keyId, big(req.roomId));
    if (!room) return reply(ErrorType.RoomMissing);
    const initiator = findByNpid(room, session.npid);
    if (!initiator) return reply(ErrorType.RoomMissing);
    if (room.ownerMemberId !== initiator.memberId) return reply(ErrorType.Unauthorized);
    if (targetMemberId === 0 || targetMemberId === initiator.memberId) return reply(ErrorType.InvalidInput);
    const target = room.members.get(targetMemberId);
    if (!target) return reply(ErrorType.NotFound);

    if (req.blockKickFlag && !room.blockedUsers.includes(target.npid)) room.blockedUsers.push(target.npid);
    room.members.delete(targetMemberId);
    room.flagAttr = (room.flagAttr & ~RoomFlag.Full) >>> 0;
    hub.matching.save(room);

    const ctxId = session.matching.ctxId;
    sendRoomEventToTarget(hub, ctxId, room.roomId, RoomEvent.KickedOut, EventCause.Kickout, KICKEDOUT_STATUS_CODE, target.npid);
    sendRoomMemberEvent(
        hub,
        ctxId,
        room,
        RoomEvent.MemberLeft,
        EventCause.Kickout,
        { memberId: targetMemberId, npid: target.npid },
        target.npid,
    );
    return reply(ErrorType.NoError, encodeProto(shadnet.KickoutRoomMemberReply, { roomId: req.roomId }));
}

// CleanupMatchingOnDisconnect, only with a started context. Every room the user is in is left, as
// RPCN does: a game can sit in two at once (its squad and a lobby), while the session only tracks
// the last one it entered.
export function cleanupMatchingOnDisconnect(hub, session) {
    const m = session.matching;
    if (!m?.initialized) return;
    // Its socket may already be gone from the list the first load checks members against.
    hub.matching.load(session.npid);
    for (const room of hub.matching.list(m.keyId)) {
        leave(hub, session, room, "disconnect", EventCause.MemberDisappeared);
    }
}
