import { buildNotification } from "../framing.js";
import { deliver, notifyNpid } from "../notify.js";
import { encodeProto, shadnet, u64 } from "../proto.js";
import { ClientFeature, Notification } from "../protocol.js";
import { getSession, onlineSockets } from "../session.js";
import { memberData } from "./build.js";
import { RoomEvent } from "./room.js";

// ClientSession::NotifyRoomMembers. `onlyLifecycle` limits it to the members whose client handles
// the RoomDestroyed and RoomOwnerChanged events.
export function notifyRoomMembers(hub, room, type, payload, excludeNpid = null, onlyLifecycle = false) {
    const online = onlineSockets(hub.ctx);
    const packet = buildNotification(type, payload);
    for (const m of room.members.values()) {
        if (m.npid === excludeNpid) continue;
        const ws = online.get(m.npid);
        if (ws && (!onlyLifecycle || handlesLifecycle(ws))) deliver(hub, ws, packet);
    }
}

const handlesLifecycle = (ws) => ((getSession(ws).features ?? 0) & ClientFeature.RoomLifecycleEvents) !== 0;

// True when every member of `room` but `excludeNpid` is online with a client that handles the
// RoomDestroyed and RoomOwnerChanged events.
export function allHandleLifecycle(hub, room, excludeNpid) {
    const online = onlineSockets(hub.ctx);
    for (const m of room.members.values()) {
        if (m.npid === excludeNpid) continue;
        const ws = online.get(m.npid);
        if (!ws || !handlesLifecycle(ws)) return false;
    }
    return true;
}

// RoomDestroyed to the members still listed in the ended room.
export function sendRoomDestroyed(hub, ctxId, room, cause) {
    const payload = encodeProto(shadnet.NotifyRoomEvent, {
        ctxId,
        roomId: u64(room.roomId),
        event: RoomEvent.RoomDestroyed,
        eventCause: cause,
    });
    notifyRoomMembers(hub, room, Notification.RoomEvent, payload);
}

export function sendRoomOwnerChanged(hub, ctxId, room, cause, prevOwnerMemberId) {
    const payload = encodeProto(shadnet.NotifyRoomEvent, {
        ctxId,
        roomId: u64(room.roomId),
        event: RoomEvent.RoomOwnerChanged,
        eventCause: cause,
        member: memberData(room.members.get(room.ownerMemberId)),
        prevOwnerMemberId,
    });
    notifyRoomMembers(hub, room, Notification.RoomEvent, payload, null, true);
}

// SendRoomMemberEvent. The ctx_id is the sending session's, not the recipient's.
export function sendRoomMemberEvent(hub, ctxId, room, event, cause, member, excludeNpid = null) {
    const payload = encodeProto(shadnet.NotifyRoomEvent, {
        ctxId,
        roomId: u64(room.roomId),
        event,
        eventCause: cause,
        member: memberData(member),
    });
    notifyRoomMembers(hub, room, Notification.RoomEvent, payload, excludeNpid);
}

// SendRoomEventToTarget.
export function sendRoomEventToTarget(hub, ctxId, roomId, event, cause, errorCode, npid) {
    const payload = encodeProto(shadnet.NotifyRoomEvent, {
        ctxId,
        roomId: u64(roomId),
        event,
        eventCause: cause,
        errorCode,
    });
    notifyNpid(hub, npid, Notification.RoomEvent, payload);
}
