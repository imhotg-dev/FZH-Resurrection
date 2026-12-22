import { getSession, socketsOfUser } from "../../session.js";
import { qtJson } from "../qjson.js";
import { qtInt, qtLongLong } from "../query.js";

// webapi_routes_common.h and what the route files share.

export const UP_INVALID_QUERY_PARAM = 2105601;
export const UP_QUERY_PARAM_REQUIRED = 2105605;
export const UP_ACCESS_DENIED_OWNERSHIP = 2105358;
export const UP_NON_FRIEND_NOT_ALLOWED = 2107904;
export const WEBAPI_RESOURCE_NOT_FOUND = 2113549;
export const WEBAPI_TOO_LARGE_BODY = 2113539;
export const WEBAPI_INVALID_BODY = 2113920;
export const WEBAPI_INVALID_NUM_ELEMS = 2113923;

export const DEFAULT_REGION = "us";
// ClientInfo::platform is never set anywhere but its default.
export const PLATFORM = "PS4";

export const jsonError = (status, code, message) => qtJson(status, { error: { code, message } });
export const jsonOk = (body) => qtJson(200, body);
export const accessDenied = () => jsonError(403, UP_ACCESS_DENIED_OWNERSHIP, "Access denied by resource ownership");

// QString::compare with Qt::CaseInsensitive folds each UTF-16 unit on its own.
const fold = (s) => Array.from(s, (ch) => (ch.length === 1 && ch.toLowerCase().length === 1 ? ch.toLowerCase() : ch)).join("");
export const equalsCI = (a, b) => fold(a) === fold(b);
export function compareCI(a, b) {
    const fa = fold(a);
    const fb = fold(b);
    return fa < fb ? -1 : fa > fb ? 1 : 0;
}

export const isSelf = (userKey, auth) =>
    equalsCI(userKey, "me") || equalsCI(userKey, auth.npid) || userKey === String(auth.userId);

export function encodeNpId(onlineId) {
    let binary = "";
    for (const b of new TextEncoder().encode(`${onlineId}@`)) binary += String.fromCharCode(b);
    return btoa(binary);
}

export const usernameOf = (hub, userId) => hub.db.getUsername(userId);

// An account id from QString::toLongLong as a number for lookups; one past the safe range names
// no account.
export const lookupId = (big) => (big >= -(2n ** 53n) && big <= 2n ** 53n ? Number(big) : -1);

// "me", an existing account id or an online id -> the account id, or null.
export function resolveUserKey(hub, userKey, auth) {
    if (equalsCI(userKey, "me")) return auth.userId;
    const asId = qtLongLong(userKey);
    if (asId !== null) {
        const id = lookupId(asId);
        return hub.db.getUsername(id) !== null ? id : null;
    }
    return hub.db.getUserId(userKey);
}

export function parsePaging(query, fallback, maxLimit) {
    let limit = qtInt(query.value("limit")) ?? fallback;
    limit = Math.min(Math.max(limit, 0), maxLimit);
    let offset = qtInt(query.value("offset")) ?? 0;
    if (offset < 0) offset = 0;
    return { limit, offset };
}

// The clients entry of a signed-in user (shadNet's SharedState::clients plus usageClientGame),
// or null when the user is offline.
export function clientOf(hub, userId) {
    const ws = socketsOfUser(hub.ctx, userId)[0];
    if (!ws) return null;
    const s = getSession(ws);
    return {
        userId,
        npid: s.npid,
        appearOffline: s.appearOffline,
        comId: s.comId ?? "",
        npTitleId: s.titleId ?? "",
        titleName: s.titleName ?? "",
        platform: PLATFORM,
        ...hub.presence.get(userId),
    };
}

// The same as other players may see it: null for one that appears offline, also to friends in the
// same game (shadNet shows it to those).
export function visibleClientOf(hub, userId) {
    const client = clientOf(hub, userId);
    return client?.appearOffline ? null : client;
}

export const comIdOf = (hub, userId) => clientOf(hub, userId)?.comId ?? "";

// CallerTitleId: the session's title id, else the one of the last login that named one.
export function callerTitleId(hub, userId) {
    const c = clientOf(hub, userId);
    if (c && c.npTitleId !== "") return c.npTitleId;
    return hub.lastLoginTitleId.get(userId) ?? "";
}

// gameStatus in the first of the comma-separated languages that has one.
export function localizedStatus(gameStatus, localized, npLanguages) {
    if (npLanguages === "" || Object.keys(localized).length === 0) return gameStatus;
    for (const lang of npLanguages.split(",").filter((s) => s !== "")) {
        if (Object.prototype.hasOwnProperty.call(localized, lang)) return localized[lang];
    }
    return gameStatus;
}

export function makePresenceEntry(online, platform, gameStatus, gameData, npTitleId, titleName, includeDetail, forcePlatform) {
    const e = { onlineStatus: online ? "online" : "offline" };
    if (online || forcePlatform) e.platform = platform === "" ? PLATFORM : platform;
    if (online && includeDetail) {
        if (gameStatus !== "") e.gameStatus = gameStatus;
        if (gameData !== "") e.gameData = gameData;
        if (npTitleId !== "" || titleName !== "") {
            const gti = {};
            if (npTitleId !== "") gti.npTitleId = npTitleId;
            if (titleName !== "") gti.titleName = titleName;
            e.gameTitleInfo = gti;
        }
    }
    return e;
}

export function makePresence(presenceType, online, platform, gameStatus, gameData, npTitleId, titleName, detail, inSameGame, platReq) {
    const presence = { onlineStatus: online ? "online" : "offline" };
    if (detail && online) presence.platform = platform === "" ? PLATFORM : platform;
    const platOk = platReq === "" || platReq === PLATFORM;
    if (presenceType === "platform") {
        presence.platformInfoList = platOk
            ? [makePresenceEntry(online, PLATFORM, gameStatus, "", npTitleId, titleName, true, true)]
            : [];
    } else if (presenceType === "incontext") {
        presence.incontextInfoList =
            online && inSameGame && platOk
                ? [makePresenceEntry(online, PLATFORM, gameStatus, gameData, npTitleId, titleName, true, true)]
                : [];
    } else {
        presence.primaryInfo = makePresenceEntry(online, platform, gameStatus, "", npTitleId, titleName, true, false);
    }
    return presence;
}

// Online friends of `userId` in the same game when its game is known, else all online friends:
// who hears a presence update. [{ userId, npid }]
export function presenceRecipients(hub, userId) {
    const comId = comIdOf(hub, userId);
    const out = [];
    for (const f of hub.db.getRelationships(userId).friends) {
        const c = clientOf(hub, f.userId);
        if (!c) continue;
        if (comId !== "" && c.comId !== comId) continue;
        out.push({ userId: f.userId, npid: c.npid });
    }
    return out;
}

// Qt::ISODate of a UTC time; "" for a time QDateTime cannot hold.
export function isoUtc(ms) {
    const d = new Date(ms);
    return Number.isNaN(d.getTime()) ? "" : d.toISOString().replace(/\.\d{3}Z$/, "Z");
}
export const rfc3339 = (secs) => isoUtc(secs * 1000);
