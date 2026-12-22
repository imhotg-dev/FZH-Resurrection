import { notifyUser } from "../../notify.js";
import { Notification } from "../../protocol.js";
import { webApiPushPayload } from "../../webapi.js";
import { boundaryOf, parseMultipartMixed } from "../multipart.js";
import { isObject, noContent, octets, parseJsonBody, qtStringify, qv } from "../qjson.js";
import { qtInt, qtLongLong, splitList } from "../query.js";
import {
    PLATFORM,
    WEBAPI_INVALID_BODY,
    WEBAPI_INVALID_NUM_ELEMS,
    WEBAPI_RESOURCE_NOT_FOUND,
    WEBAPI_TOO_LARGE_BODY,
    clientOf,
    equalsCI,
    isoUtc,
    jsonError,
    jsonOk,
    lookupId,
} from "./common.js";

// webapi_routes_session.cpp, the session half (invitations.js has the rest).

export const SESSION_NOT_PERMITTED = 2114560;
const SESSION_FULL = 2114561;
const SESSION_ONLY_CREATOR = 2114562;
const SESSION_ONLY_MEMBER = 2114563;
const SESSION_USER_NOT_ONLINE = 2114564;
const SESSION_ALREADY_JOINED = 2114565;
const WEBAPI_QUERY_PARAM_REQUIRED = 2113797;
const WEBAPI_INVALID_BODY_PARAM = 2113922;
const WEBAPI_BODY_PARAM_REQUIRED = 2113926;

const IMAGE_MAX = 160 * 1024;
const DATA_MAX = 1024 * 1024;
const CHANGEABLE_MAX = 1024;

const encoder = new TextEncoder();

export const sessionNotFound = () => jsonError(404, WEBAPI_RESOURCE_NOT_FOUND, "Session not found");
export const notPermitted = () => jsonError(403, SESSION_NOT_PERMITTED, "Not permitted to access the session");
const notOnline = () => jsonError(403, SESSION_USER_NOT_ONLINE, "The current user is not online");
const badIndex = () => jsonError(400, WEBAPI_INVALID_BODY_PARAM, "'index' must be in the range 0-63");

function permissionError(s, userId) {
    if (s.sessionType === "owner-bind") return s.ownerUserId === userId ? 0 : SESSION_ONLY_CREATOR;
    return s.members.some((m) => m.userId === userId) ? 0 : SESSION_ONLY_MEMBER;
}

const permissionResponse = (err) =>
    jsonError(
        403,
        err,
        err === SESSION_ONLY_CREATOR
            ? "Only the session creator is permitted to perform this operation"
            : "Only session members are permitted to perform this operation",
    );

// Removes userId from the session. True when the session is left orphaned and must go: the
// owner-bind owner left, or nobody remains. An owner-migration owner hands over to the next member.
function removeMember(s, userId, index = null) {
    const wasOwner = s.ownerUserId === userId;
    const at = s.members.findIndex((m) => m.userId === userId && (index === null || m.index === index));
    if (at < 0) return { removed: false, orphaned: false };
    s.members.splice(at, 1);
    if ((s.sessionType === "owner-bind" && wasOwner) || s.members.length === 0) return { removed: true, orphaned: true };
    if (wasOwner) {
        s.ownerUserId = s.members[0].userId;
        s.ownerNpid = s.members[0].npid;
    }
    return { removed: true, orphaned: false };
}

function leaveSessionAtIndex(hub, userId, index) {
    const s = hub.sessions.all().find((x) => x.members.some((m) => m.userId === userId && m.index === index));
    if (!s) return;
    if (removeMember(s, userId, index).orphaned) hub.sessions.remove(s.sessionId);
    else hub.sessions.save(s);
}

// ResolveTarget: "me" or the caller's online id, a number, or another online id.
export function resolveTarget(hub, userKey, auth) {
    if (equalsCI(userKey, "me") || equalsCI(userKey, auth.npid)) return auth.userId;
    const asId = qtLongLong(userKey);
    if (asId !== null) return lookupId(asId);
    return hub.db.getUserId(userKey);
}

const friendIdsOf = (hub, userId) => new Set(hub.db.getRelationships(userId).friends.map((f) => f.userId));

// Whether the caller must not learn from `s` that `memberId` is in it: that player appears offline,
// the caller was not invited to `s` and the two share no session.
function hiddenMember(hub, s, memberId, callerId) {
    if (memberId === callerId || !clientOf(hub, memberId)?.appearOffline) return false;
    if (hub.sessions.hasActiveInvitation(s.sessionId, callerId)) return false;
    return !hub.sessions.all().some((o) => [memberId, callerId].every((id) => o.members.some((m) => m.userId === id)));
}

const shownMembers = (hub, s, callerId) => s.members.filter((m) => !hiddenMember(hub, s, m.userId, callerId));

// Private sessions are open to members, invitees and friends of a member.
export function canSee(hub, s, callerId, callerFriends) {
    return (
        s.sessionPrivacy !== "private" ||
        s.members.some((m) => m.userId === callerId) ||
        hub.sessions.hasActiveInvitation(s.sessionId, callerId) ||
        s.members.some((m) => callerFriends.has(m.userId))
    );
}

// SendSessionInvitationEvent: a sessionInvitation push to each online recipient.
export function sendSessionEvent(hub, dataType, fromUserId, fromNpid, toUserIds, sessionId, invitationIds = new Map(), validUntil = 0) {
    const fromPlatform = clientOf(hub, fromUserId) ? PLATFORM : "";
    for (const toId of toUserIds) {
        const to = clientOf(hub, toId);
        if (!to) continue;
        const extd = [["fromAccountId", String(fromUserId)]];
        if (fromPlatform !== "") extd.push(["fromPlatform", fromPlatform]);
        extd.push(["toAccountId", String(toId)]);
        if (sessionId !== "") extd.push(["sessionId", sessionId]);
        const invitationId = invitationIds.get(toId) ?? "";
        if (invitationId !== "") extd.push(["invitationId", invitationId]);
        if (validUntil !== 0) extd.push(["validUntil", String(validUntil)]);
        let body = new Uint8Array(0);
        if (invitationId !== "") {
            const b = { invitationId };
            if (sessionId !== "") b.sessionId = sessionId;
            b.receivedDate = isoUtc(Date.now());
            if (validUntil !== 0) b.expired = Date.now() > validUntil;
            b.fromUser = { onlineId: fromNpid, accountId: String(fromUserId) };
            body = encoder.encode(qtStringify(b));
        }
        notifyUser(
            hub,
            toId,
            Notification.WebApiPushEvent,
            webApiPushPayload({
                serviceName: "sessionInvitation",
                dataType,
                data: body,
                fromNpid,
                toNpid: to.npid,
                extd,
                fromAccountId: fromUserId,
                toAccountId: toId,
            }),
        );
    }
}

// CollectUserSessions: the target's sessions the caller may see, then the indices asked for or,
// without a filter, the one of highest priority joined last.
function collectUserSessions(hub, targetId, callerId, indexFilter, includePrivate = false) {
    const rows = [];
    for (const s of hub.sessions.all()) {
        const tm = s.members.findLast((m) => m.userId === targetId);
        if (!tm || hiddenMember(hub, s, targetId, callerId)) continue;
        const callerIsMember = s.members.some((m) => m.userId === callerId);
        if (!includePrivate && s.sessionPrivacy === "private" && !callerIsMember && !hub.sessions.hasActiveInvitation(s.sessionId, callerId)) {
            continue;
        }
        rows.push({
            sessionId: s.sessionId,
            platform: tm.platform,
            sessionName: s.sessionName,
            locName: s.localizedSessionNames,
            createdAt: s.createdAt,
            availablePlatforms: s.availablePlatforms,
            memberCount: s.members.length,
            lockFlag: s.sessionLockFlag,
            index: tm.index,
            priority: tm.priority,
            joinedAt: tm.joinedAt,
        });
    }
    if (indexFilter) return rows.filter((r) => indexFilter.has(r.index));
    let best = null;
    for (const r of rows) {
        if (!best || r.priority > best.priority || (r.priority === best.priority && r.joinedAt > best.joinedAt)) best = r;
    }
    return best ? [best] : [];
}

function parseIndexFilter(query) {
    if (!query.has("index")) return null;
    const f = new Set();
    for (const tok of splitList(query.value("index"))) {
        const i = qtInt(tok);
        if (i !== null) f.add(i);
    }
    return f;
}

const localizedName = (name, loc, npLanguage) =>
    npLanguage !== "" && Object.prototype.hasOwnProperty.call(loc, npLanguage) ? loc[npLanguage] : name;

function parseLocalized(v, textKey) {
    const out = {};
    if (Array.isArray(v)) {
        for (const e of v) {
            const o = qv.obj(e);
            const lang = qv.str(o.npLanguage);
            if (lang !== "") out[lang] = qv.str(o[textKey]);
        }
    } else if (isObject(v)) {
        for (const [k, val] of Object.entries(v)) out[k] = qv.str(val);
    }
    return out;
}

function sessionList(hub, ctx, auth, query, [userKey]) {
    if (userKey === "@users") return multiUserSessions(hub, auth, query);
    const targetId = resolveTarget(hub, userKey, auth);
    const fields = splitList(query.value("fields"));
    const isDefault = fields.length === 0;
    const selected = targetId === null ? [] : collectUserSessions(hub, targetId, auth.userId, parseIndexFilter(query));
    const sessions = selected.map((r) => {
        const o = {};
        if (isDefault || fields.includes("platform")) o.platform = r.platform;
        if (isDefault || fields.includes("sessionId")) o.sessionId = r.sessionId;
        if (fields.includes("index")) o.index = r.index;
        if (fields.includes("priority")) o.priority = r.priority;
        return o;
    });
    return jsonOk({ sessions, start: 0, size: sessions.length, totalResults: sessions.length });
}

function multiUserSessions(hub, auth, query) {
    if (!query.has("accountIds")) {
        return jsonError(400, WEBAPI_QUERY_PARAM_REQUIRED, "'accountIds' parameter required in query string");
    }
    const ids = splitList(query.value("accountIds"));
    if (ids.length === 0 || ids.length > 50) {
        return jsonError(400, WEBAPI_INVALID_NUM_ELEMS, "'accountIds' must list 1-50 account IDs");
    }
    const fields = splitList(query.value("fields"));
    const isDefault = fields.length === 0 || fields.includes("@default");
    const has = (f) => fields.includes(f);
    const npLanguage = query.value("npLanguage");
    const indexFilter = parseIndexFilter(query);
    const users = [];
    for (const idStr of ids) {
        const accId = qtLongLong(idStr);
        if (accId === null) continue;
        const rows = collectUserSessions(hub, lookupId(accId), auth.userId, indexFilter);
        if (rows.length === 0) continue;
        const sessions = rows.map((r) => {
            const o = {};
            if (isDefault || has("platform")) o.platform = r.platform;
            if (isDefault || has("sessionId")) o.sessionId = r.sessionId;
            if (has("sessionName")) o.sessionName = localizedName(r.sessionName, r.locName, npLanguage);
            if (has("sessionCreateTimestamp")) o.sessionCreateTimestamp = r.createdAt;
            if (has("availablePlatforms")) o.availablePlatforms = [...r.availablePlatforms];
            if (has("memberCount")) o.memberCount = r.memberCount;
            if (has("sessionLockFlag")) o.sessionLockFlag = r.lockFlag;
            if (has("index")) o.index = r.index;
            if (has("priority")) o.priority = r.priority;
            return o;
        });
        users.push({ onlineId: hub.db.getUsername(lookupId(accId)) ?? "", accountId: accId.toString(), sessions });
    }
    return jsonOk({ users });
}

function createSession(hub, ctx, auth) {
    const boundary = boundaryOf(ctx.request);
    if (boundary === "") return jsonError(400, WEBAPI_INVALID_BODY, "Expected multipart/mixed body with a boundary");
    const empty = new Uint8Array(0);
    let json = null;
    let image = empty;
    let data = empty;
    let changeable = empty;
    for (const p of parseMultipartMixed(ctx.body, boundary)) {
        if (p.contentDescription === "session-request") json = p.data;
        else if (p.contentDescription === "session-image") image = p.data;
        else if (p.contentDescription === "session-data") data = p.data;
        else if (p.contentDescription === "changeable-session-data") changeable = p.data;
    }
    if (json === null) return jsonError(400, WEBAPI_BODY_PARAM_REQUIRED, "Missing required multipart part");
    if (image.length > IMAGE_MAX || data.length > DATA_MAX || changeable.length > CHANGEABLE_MAX) {
        return jsonError(400, WEBAPI_TOO_LARGE_BODY, "Multipart part exceeds the size limit");
    }
    const obj = parseJsonBody(json);
    if (!isObject(obj)) return jsonError(400, WEBAPI_INVALID_BODY, "Malformed session-request JSON");

    const sessionType = qv.str(obj.sessionType);
    const sessionPrivacy = qv.str(obj.sessionPrivacy);
    const sessionMaxUser = qv.int(obj.sessionMaxUser);
    const platforms = qv.arr(obj.availablePlatforms).map(qv.str);
    if ((sessionType !== "owner-bind" && sessionType !== "owner-migration") || sessionMaxUser <= 0 || platforms.length === 0) {
        return jsonError(400, WEBAPI_INVALID_BODY_PARAM, "Invalid or missing session-request field");
    }
    const me = clientOf(hub, auth.userId);
    if (!me) return notOnline();
    if (!platforms.includes(me.platform)) {
        return jsonError(400, WEBAPI_INVALID_BODY_PARAM, "availablePlatforms must include the current user's platform");
    }
    const index = qv.int(obj.index, 0);
    const priority = qv.int(obj.priority, 49);
    if (index < 0 || index > 63) return badIndex();

    const now = Date.now();
    const s = {
        sessionId: `001-${crypto.randomUUID()}`,
        ownerUserId: auth.userId,
        ownerNpid: auth.npid,
        sessionName: qv.str(obj.sessionName),
        sessionStatus: qv.str(obj.sessionStatus),
        localizedSessionNames: parseLocalized(obj.localizedSessionNames, "sessionName"),
        localizedSessionStatus: parseLocalized(obj.localizedSessionStatus, "sessionStatus"),
        sessionType,
        sessionPrivacy: sessionPrivacy === "" ? "public" : sessionPrivacy,
        sessionMaxUser,
        availablePlatforms: platforms,
        npTitleId: qv.str(obj.npTitleId),
        sessionLockFlag: qv.bool(obj.sessionLockFlag),
        sendNotificationFlag: qv.bool(obj.sendNotificationFlag),
        createdAt: now,
        members: [{ userId: auth.userId, npid: auth.npid, platform: me.platform, index, priority, joinedAt: now }],
    };
    hub.sessions.transaction(() => {
        leaveSessionAtIndex(hub, auth.userId, index);
        hub.sessions.insert(s, { image, data, changeable });
    });
    if (s.sendNotificationFlag) {
        sendSessionEvent(hub, "np:service:session:game:join:to:member", auth.userId, auth.npid, [auth.userId], s.sessionId);
    }
    return jsonOk({ sessionId: s.sessionId });
}

function updateSession(hub, ctx, auth, query, [sessionId]) {
    const obj = parseJsonBody(ctx.body);
    if (!isObject(obj)) return jsonError(400, WEBAPI_INVALID_BODY, "Malformed session-request JSON");
    const s = hub.sessions.get(sessionId);
    if (!s) return sessionNotFound();
    const err = permissionError(s, auth.userId);
    if (err) return permissionResponse(err);
    const oldPrivacy = s.sessionPrivacy;
    const has = (k) => qv.has(obj, k);
    if (has("sessionName") || has("localizedSessionNames")) {
        s.sessionName = qv.str(obj.sessionName);
        s.localizedSessionNames = parseLocalized(obj.localizedSessionNames, "sessionName");
    }
    if (has("sessionStatus") || has("localizedSessionStatus")) {
        s.sessionStatus = qv.str(obj.sessionStatus);
        s.localizedSessionStatus = parseLocalized(obj.localizedSessionStatus, "sessionStatus");
    }
    if (has("sessionPrivacy")) s.sessionPrivacy = qv.str(obj.sessionPrivacy);
    if (has("sessionMaxUser")) s.sessionMaxUser = qv.int(obj.sessionMaxUser);
    if (has("sessionLockFlag")) s.sessionLockFlag = qv.bool(obj.sessionLockFlag);
    hub.sessions.save(s);
    if (s.sendNotificationFlag && s.sessionPrivacy !== oldPrivacy) {
        sendSessionEvent(
            hub,
            "np:service:session:game:update:to:member",
            auth.userId,
            auth.npid,
            s.members.map((m) => m.userId),
            sessionId,
        );
    }
    return noContent();
}

const memberJson = (hub, m) => ({ accountId: String(m.userId), onlineId: hub.db.getUsername(m.userId) ?? m.npid, platform: m.platform });

function getSessionInfo(hub, ctx, auth, query, [sessionId]) {
    const fields = splitList(query.value("fields"));
    const wantDefault = fields.length === 0 || fields.includes("@default");
    const npLanguage = query.value("npLanguage");
    const s = hub.sessions.get(sessionId);
    if (!s) return sessionNotFound();
    if (!canSee(hub, s, auth.userId, friendIdsOf(hub, auth.userId))) return notPermitted();
    const body = {};
    if (wantDefault) {
        const name = localizedName(s.sessionName, s.localizedSessionNames, npLanguage);
        const status = localizedName(s.sessionStatus, s.localizedSessionStatus, npLanguage);
        body.sessionPrivacy = s.sessionPrivacy;
        body.sessionMaxUser = s.sessionMaxUser;
        body.sessionType = s.sessionType;
        if (name !== "") body.sessionName = name;
        if (status !== "") body.sessionStatus = status;
        body.sessionCreateTimestamp = s.createdAt;
        body.sessionCreator = { onlineId: hub.db.getUsername(s.ownerUserId) ?? s.ownerNpid, accountId: String(s.ownerUserId) };
        body.availablePlatforms = [...s.availablePlatforms];
    }
    if (fields.includes("members")) body.members = shownMembers(hub, s, auth.userId).map((m) => memberJson(hub, m));
    if (fields.includes("sessionLockFlag")) body.sessionLockFlag = s.sessionLockFlag;
    if (fields.includes("sendNotificationFlag")) body.sendNotificationFlag = s.sendNotificationFlag;
    return jsonOk(body);
}

function sessionMembers(hub, ctx, auth, query, [sessionId]) {
    const s = hub.sessions.get(sessionId);
    if (!s) return sessionNotFound();
    if (!canSee(hub, s, auth.userId, friendIdsOf(hub, auth.userId))) return notPermitted();
    return jsonOk({ members: shownMembers(hub, s, auth.userId).map((m) => memberJson(hub, m)) });
}

function deleteSession(hub, ctx, auth, query, [sessionId]) {
    const s = hub.sessions.get(sessionId);
    if (!s) return sessionNotFound();
    const err = permissionError(s, auth.userId);
    if (err) return permissionResponse(err);
    hub.sessions.remove(sessionId);
    return noContent();
}

function friendsSessions(hub, ctx, auth, query) {
    const fields = splitList(query.value("fields"));
    const isDefault = fields.length === 0 || fields.includes("@default");
    const has = (f) => fields.includes(f);
    const npLanguage = query.value("npLanguage");
    let limit = 100;
    let offset = 0;
    if (query.has("limit")) {
        const v = qtInt(query.value("limit"));
        if (v !== null) limit = v < 0 ? 0 : v > 100 ? 100 : v;
    }
    if (query.has("offset")) {
        const v = qtInt(query.value("offset"));
        if (v !== null && v >= 0) offset = v;
    }
    const order = [];
    const details = new Map();
    const friendNpid = new Map();
    if (query.value("sessionApplicationType") !== "party") {
        for (const f of hub.db.getRelationships(auth.userId).friends) {
            friendNpid.set(f.userId, f.npid);
            const top = collectUserSessions(hub, f.userId, auth.userId, null, true);
            if (top.length === 0) continue;
            if (!details.has(top[0].sessionId)) {
                details.set(top[0].sessionId, top[0]);
                order.push(top[0].sessionId);
            }
        }
    }
    const total = order.length;
    const sessions = [];
    for (let i = offset; i < total && sessions.length < limit; i++) {
        const r = details.get(order[i]);
        const o = {};
        if (isDefault || has("sessionId")) o.sessionId = r.sessionId;
        if (has("sessionName")) o.sessionName = localizedName(r.sessionName, r.locName, npLanguage);
        if (has("sessionCreateTimestamp")) o.sessionCreateTimestamp = r.createdAt;
        if (has("availablePlatforms")) o.availablePlatforms = [...r.availablePlatforms];
        if (has("memberCount")) o.memberCount = r.memberCount;
        if (has("sessionLockFlag")) o.sessionLockFlag = r.lockFlag;
        if (has("friends")) {
            const s = hub.sessions.get(order[i]);
            o.friends = (s ? shownMembers(hub, s, auth.userId) : [])
                .filter((m) => friendNpid.has(m.userId))
                .map((m) => ({ onlineId: friendNpid.get(m.userId), accountId: String(m.userId), platform: m.platform }));
        }
        sessions.push(o);
    }
    return jsonOk({ sessions, start: offset, size: sessions.length, totalResults: total });
}

function joinSession(hub, ctx, auth, query, [sessionId]) {
    let index = 0;
    if (query.has("index")) index = qtInt(query.value("index")) ?? 0;
    let priority = 49;
    if (query.has("priority")) priority = qtInt(query.value("priority")) ?? 49;
    if (index < 0 || index > 63) return badIndex();
    const me = clientOf(hub, auth.userId);
    if (!me) return notOnline();
    let s = hub.sessions.get(sessionId);
    if (!s) return sessionNotFound();
    const existing = s.members.find((m) => m.userId === auth.userId);
    if (existing) {
        if (existing.index !== index) {
            return jsonError(403, SESSION_ALREADY_JOINED, "Session has already been joined in another index");
        }
        existing.priority = priority;
        existing.joinedAt = Date.now();
        hub.sessions.save(s);
        return noContent();
    }
    const maxUsers = s.sessionMaxUser > 0 && s.sessionMaxUser < 256 ? s.sessionMaxUser : 256;
    if (s.members.length >= maxUsers) return jsonError(403, SESSION_FULL, "The session is already full");
    hub.sessions.transaction(() => {
        leaveSessionAtIndex(hub, auth.userId, index);
        s = hub.sessions.get(sessionId);
        s.members.push({ userId: auth.userId, npid: auth.npid, platform: me.platform, index, priority, joinedAt: Date.now() });
        hub.sessions.save(s);
        hub.sessions.markUsedOnJoin(sessionId, auth.userId, Date.now());
    });
    if (s.sendNotificationFlag) {
        sendSessionEvent(
            hub,
            "np:service:session:game:join:to:member",
            auth.userId,
            auth.npid,
            s.members.filter((m) => m.userId !== auth.userId).map((m) => m.userId),
            sessionId,
        );
    }
    return noContent();
}

function sessionData(changeable) {
    return (hub, ctx, auth, query, [sessionId]) => {
        const callerPlatform = clientOf(hub, auth.userId) ? PLATFORM : "";
        const s = hub.sessions.get(sessionId);
        if (!s) return sessionNotFound();
        const callerIsMember = s.members.some((m) => m.userId === auth.userId);
        let callerInvited = false;
        if (s.sessionPrivacy === "private" && !callerIsMember) {
            const friends = friendIdsOf(hub, auth.userId);
            callerInvited = hub.sessions.hasActiveInvitation(sessionId, auth.userId) || s.members.some((m) => friends.has(m.userId));
        }
        if (callerPlatform !== "" && s.availablePlatforms.length > 0 && !s.availablePlatforms.includes(callerPlatform)) {
            return notPermitted();
        }
        if (s.sessionPrivacy === "private" && !callerIsMember && !callerInvited) return notPermitted();
        return octets(hub.sessions.blob(sessionId, changeable ? "changeable" : "data"));
    };
}

function setChangeable(hub, ctx, auth, query, [sessionId]) {
    if (ctx.body.length > CHANGEABLE_MAX) {
        return jsonError(400, WEBAPI_TOO_LARGE_BODY, "changeableSessionData exceeds the size limit");
    }
    const s = hub.sessions.get(sessionId);
    if (!s) return sessionNotFound();
    const err = permissionError(s, auth.userId);
    if (err) return permissionResponse(err);
    hub.sessions.setChangeable(sessionId, ctx.body);
    return noContent();
}

function leaveSession(hub, ctx, auth, query, [sessionId, memberKey]) {
    const targetId = resolveTarget(hub, memberKey, auth);
    if (targetId === null) return noContent();
    const s = hub.sessions.get(sessionId);
    if (!s) return noContent();
    if (targetId !== auth.userId && s.ownerUserId !== auth.userId) return notPermitted();
    const notify = s.sendNotificationFlag;
    const recipients = s.members.map((m) => m.userId);
    const leftNpid = s.members.findLast((m) => m.userId === targetId)?.npid ?? "";
    const { removed, orphaned } = removeMember(s, targetId);
    if (!removed) return noContent();
    if (orphaned) hub.sessions.remove(sessionId);
    else hub.sessions.save(s);
    if (notify) sendSessionEvent(hub, "np:service:session:game:remove:to:member", targetId, leftNpid, recipients, sessionId);
    return noContent();
}

// PurgeUserFromSessions: on disconnect the user leaves every session.
export function purgeUserFromSessions(hub, userId) {
    const events = [];
    let leaverNpid = "";
    hub.sessions.transaction(() => {
        for (const s of hub.sessions.all()) {
            if (leaverNpid === "") leaverNpid = s.members.find((m) => m.userId === userId)?.npid ?? "";
            const { removed, orphaned } = removeMember(s, userId);
            if (!removed) continue;
            if (s.sendNotificationFlag && s.members.length > 0) {
                events.push({ sessionId: s.sessionId, recipients: s.members.map((m) => m.userId) });
            }
            if (orphaned) hub.sessions.remove(s.sessionId);
            else hub.sessions.save(s);
        }
    });
    for (const e of events) {
        sendSessionEvent(hub, "np:service:session:game:remove:to:member", userId, leaverNpid, e.recipients, e.sessionId);
    }
}

export function register(router, withAuth) {
    router.add("POST", "/v1/sessions", withAuth(createSession));
    router.add("POST", "/v1/sessions/", withAuth(createSession));
    router.add("POST", "/v1/sessions/<arg>/members", withAuth(joinSession));
    router.add("GET", "/v1/sessions/<arg>/members", withAuth(sessionMembers));
}

// The session routes shadNet adds after the invitation ones.
export function registerLate(router, withAuth) {
    router.add("GET", "/v1/sessions/<arg>/sessionData", withAuth(sessionData(false)));
    router.add("GET", "/v1/sessions/<arg>/changeableSessionData", withAuth(sessionData(true)));
    router.add("PUT", "/v1/sessions/<arg>/changeableSessionData", withAuth(setChangeable));
    router.add("DELETE", "/v1/sessions/<arg>/members/<arg>", withAuth(leaveSession));
    router.add(null, "/v1/users/<arg>/sessions", withAuth(sessionList));
    router.add("GET", "/v1/sessions/<arg>", withAuth(getSessionInfo));
    router.add(null, "/v1/users/<arg>/friends/sessions", withAuth(friendsSessions));
    router.add("DELETE", "/v1/sessions/<arg>", withAuth(deleteSession));
    router.add("PUT", "/v1/sessions/<arg>", withAuth(updateSession));
}
