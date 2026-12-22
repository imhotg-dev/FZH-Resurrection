import { isValidNpid } from "./account.js";
import { FriendFlag } from "../database.js";
import { reply } from "../dispatcher.js";
import { notifySelf, notifyUser } from "../notify.js";
import { announce, shownOnline } from "../presence.js";
import { decodeProto, encodeProto, shadnet, u64 } from "../proto.js";
import { ErrorType, Notification } from "../protocol.js";
import { setSession } from "../session.js";
import { pushGameTitleInfo, sameGameFriends } from "../usage.js";
import { qtStringify } from "../http/qjson.js";
import { WebApiDataType, friendExtd, webApiPushPayload } from "../webapi.js";

// cmd_friend.cpp, SetAppearOffline and LookupOnlineId. The target npid in notifications to the
// caller is the one the request spelled, as in shadNet, not the stored casing.

const F = FriendFlag.Friend;
const B = FriendFlag.Blocked;

// PushWebApiEvent with an empty sender, as cmd_friend.cpp calls it.
function pushWebApi(hub, dataType, toNpid, toUserId, extd = []) {
    notifyUser(hub, toUserId, Notification.WebApiPushEvent, webApiPushPayload({ dataType, toNpid, toAccountId: toUserId, extd }));
}

// Decodes the request and resolves its target, or returns the error reply.
function target(hub, session, reader) {
    const req = decodeProto(shadnet.FriendCommandRequest, reader);
    if (!req) return { error: reply(ErrorType.Malformed) };
    const userId = hub.db.getUserId(req.npid);
    if (userId === null) return { error: reply(ErrorType.NotFound) };
    if (userId === session.userId) return { error: reply(ErrorType.InvalidInput) };
    return { npid: req.npid, userId };
}

function friendLost(hub, ws, session, other) {
    notifySelf(ws, Notification.FriendLost, encodeProto(shadnet.NotifyFriendLost, { npid: other.npid }));
    notifyUser(hub, other.userId, Notification.FriendLost, encodeProto(shadnet.NotifyFriendLost, { npid: session.npid }));
    pushWebApi(hub, WebApiDataType.Friend, session.npid, session.userId, friendExtd(other.npid, other.userId, "remove"));
    pushWebApi(hub, WebApiDataType.Friend, other.npid, other.userId, friendExtd(session.npid, session.userId, "remove"));
}

export function addFriend({ hub, ws, session, reader }) {
    const other = target(hub, session, reader);
    if (other.error) return other.error;
    const rel = hub.db.getRelStatus(session.userId, other.userId);
    if (rel) {
        if (rel.caller & B || rel.other & B) return reply(ErrorType.Blocked);
        if (rel.caller & F) return reply(ErrorType.AlreadyFriend);
    }
    const newOther = rel ? rel.other : 0;
    hub.db.setRelStatus(session.userId, other.userId, (rel ? rel.caller : 0) | F, newOther);

    if (newOther & F) {
        const online = shownOnline(hub, other.userId);
        notifySelf(ws, Notification.FriendNew, encodeProto(shadnet.NotifyFriendNew, { npid: other.npid, online }));
        notifyUser(hub, other.userId, Notification.FriendNew, encodeProto(shadnet.NotifyFriendNew, { npid: session.npid, online: !session.appearOffline }));
        pushWebApi(hub, WebApiDataType.Friend, session.npid, session.userId, friendExtd(other.npid, other.userId, "add"));
        pushWebApi(hub, WebApiDataType.Friend, other.npid, other.userId, friendExtd(session.npid, session.userId, "add"));
    } else {
        notifyUser(hub, other.userId, Notification.FriendQuery, encodeProto(shadnet.NotifyFriendQuery, { fromNpid: session.npid }));
        pushWebApi(hub, WebApiDataType.Friend, other.npid, other.userId);
    }
    return reply(ErrorType.NoError);
}

// Clears the friend flag on both sides, so it also withdraws or declines a pending request.
export function removeFriend({ hub, ws, session, reader }) {
    const other = target(hub, session, reader);
    if (other.error) return other.error;
    const rel = hub.db.getRelStatus(session.userId, other.userId);
    if (!rel || !(rel.caller & F || rel.other & F)) return reply(ErrorType.NotFound);
    const newCaller = rel.caller & ~F;
    const newOther = rel.other & ~F;
    if (newCaller === 0 && newOther === 0) hub.db.deleteRel(session.userId, other.userId);
    else hub.db.setRelStatus(session.userId, other.userId, newCaller, newOther);
    friendLost(hub, ws, session, other);
    return reply(ErrorType.NoError);
}

export function addBlock({ hub, ws, session, reader }) {
    const other = target(hub, session, reader);
    if (other.error) return other.error;
    const rel = hub.db.getRelStatus(session.userId, other.userId) ?? { caller: 0, other: 0 };
    const wasFriend = rel.caller & F && rel.other & F;
    hub.db.setRelStatus(session.userId, other.userId, (rel.caller | B) & ~F, rel.other & ~F);
    if (wasFriend) friendLost(hub, ws, session, other);
    pushWebApi(hub, WebApiDataType.Block, session.npid, session.userId);
    return reply(ErrorType.NoError);
}

export function removeBlock({ hub, session, reader }) {
    const other = target(hub, session, reader);
    if (other.error) return other.error;
    const rel = hub.db.getRelStatus(session.userId, other.userId);
    if (!rel || !(rel.caller & B)) return reply(ErrorType.NotFound);
    const newCaller = rel.caller & ~B;
    if (newCaller === 0 && rel.other === 0) hub.db.deleteRel(session.userId, other.userId);
    else hub.db.setRelStatus(session.userId, other.userId, newCaller, rel.other);
    pushWebApi(hub, WebApiDataType.Block, session.npid, session.userId);
    return reply(ErrorType.NoError);
}

// To friends the change looks like a sign-out or a sign-in. shadNet sends them the WebApi
// onlineStatus push only, which leaves the launcher and the friends window at the old status.
export function setAppearOffline({ hub, ws, session, reader }) {
    const req = decodeProto(shadnet.SetAppearOfflineRequest, reader);
    if (!req) return reply(ErrorType.Malformed);
    if (session.appearOffline === req.appearOffline) return reply(ErrorType.NoError);
    session.appearOffline = req.appearOffline;
    setSession(ws, session);
    announce(hub, session, !req.appearOffline);
    // Friends in the same game also get the in-game pushes: title, then status and data, which
    // carry their value only when the user comes back online and asked for it.
    const p = hub.presence.get(session.userId);
    const withData = !req.appearOffline && p.notifyWithData;
    const inGame = (dataType, body) => (f) =>
        notifyUser(
            hub,
            f.userId,
            Notification.WebApiPushEvent,
            webApiPushPayload({
                serviceName: "inGamePresence",
                dataType,
                data: withData ? new TextEncoder().encode(qtStringify(body)) : new Uint8Array(0),
                fromNpid: session.npid,
                toNpid: f.npid,
                fromAccountId: session.userId,
                toAccountId: f.userId,
            }),
        );
    for (const f of sameGameFriends(hub, session)) {
        if (session.titleId || session.titleName) pushGameTitleInfo(hub, session, f);
        if (p.gameStatus !== "") inGame("np:service:presence:gameStatus", { gameStatus: p.gameStatus })(f);
        if (p.gameData !== "") inGame("np:service:presence:gameData", { gameData: p.gameData })(f);
    }
    return reply(ErrorType.NoError);
}

export function lookupOnlineId({ hub, reader }) {
    const req = decodeProto(shadnet.LookupOnlineIdRequest, reader);
    if (!req) return reply(ErrorType.Malformed);
    if (!isValidNpid(req.npid)) return reply(ErrorType.InvalidInput);
    const userId = hub.db.getUserId(req.npid);
    if (userId === null) return reply(ErrorType.NotFound);
    return reply(
        ErrorType.NoError,
        encodeProto(shadnet.LookupOnlineIdReply, { accountId: u64(userId), npid: hub.db.getUsername(userId) ?? req.npid }),
    );
}
